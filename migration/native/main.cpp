#include "child.h"
#include "profile.h"

constexpr UINT trayMessage = WM_APP + 42;
const UINT taskbar = RegisterWindowMessageW(L"TaskbarCreated");
struct App : Profile {
  HWND hwnd;
  bool preview;
  unique_ptr<senda::Platform> platform;
  unique_ptr<Child> ui, worker;
  unsigned uiId = 0, workerId = 0;
  NOTIFYICONDATAW tray{sizeof(tray)};
  J display = J::object();
  int state = 0;
  bool delivering = false, capturing = false, downloading = false,
       dialog = false, cancelling = false;
  string request, lastId, expected;
  Bytes awaiting;
  App(HWND h, fs::path dir, bool sandbox)
      : Profile(dir), hwnd(h), preview(sandbox) {
    display["Status"] =
        historyOK ? tr("Todo se procesa en tu equipo.",
                       "Everything runs on this device.")
                  : tr("Historial no disponible. Se conservó el archivo.",
                       "History unavailable. Original file preserved.");
    display["StateLabel"] = ready();
    platform = make_unique<senda::Platform>(
        hwnd, [this] { protect([&] { begin(); }); },
        [this] { protect([&] { release(); }); },
        [this] { protect([&] { cancel(); }); },
        [this](wstring msg) { protect([&] { fail(u8(msg)); }); });
    apply();
    if (!preview) {
      tray.hWnd = hwnd;
      tray.uID = 1;
      tray.uFlags = NIF_MESSAGE | NIF_ICON | NIF_TIP;
      tray.uCallbackMessage = trayMessage;
      tray.hIcon = LoadIconW(GetModuleHandleW(nullptr), MAKEINTRESOURCEW(101));
      wcscpy_s(tray.szTip, L"Senda");
      Shell_NotifyIconW(NIM_ADD, &tray);
    }
  }
  ~App() {
    if (!preview)
      Shell_NotifyIconW(NIM_DELETE, &tray);
    worker.reset();
    ui.reset();
    platform.reset();
    wipe();
  }
  void wipe() {
    if (!awaiting.empty())
      SecureZeroMemory(awaiting.data(), awaiting.size());
    awaiting.clear();
  }
  void protect(function<void()> fn) {
    try {
      fn();
    } catch (...) {
      try {
        fail(tr("No se pudo completar la operación.",
                "Could not complete the operation."));
      } catch (...) {
        PostQuitMessage(1);
      }
    }
  }
  void apply() {
    platform->setEnglish(english());
    platform->setGlass(saved.at("UseGlassEffects"));
    if (!preview)
      require(platform->setHotkey(wide(saved.at("Hotkey"))), "Shortcut failed");
  }
  string ready() {
    return tr("Listo cuando tú lo estés", "Ready when you are");
  }
  bool activeSession() const { return state == 1 || state == 2 || state == 6; }
  bool busy() const { return activeSession() || delivering || downloading; }
  void advance(int event) {
    int next = checked(senda_transition(state, event));
    require(next > 0);
    state = next;
  }
  void refresh(string page = "", bool rows = false) {
    if (!ui)
      return;
    J j = display;
    update(j);
    if (page.size())
      j["Page"] = page;
    if (page.size() || rows)
      historyView(j);
    j["Busy"] = busy();
    j["CanManageModels"] = !busy() && !capturing;
    j["Downloading"] = downloading;
    j["CapturingHotkey"] = capturing;
    if (capturing)
      j["HotkeyDisplay"] = tr("Pulsa la combinación…", "Press your shortcut…");
    ui->send(move(j));
  }
  void open(bool settings = false) {
    if (!ui)
      ui = make_unique<Child>(hwnd, false, ++uiId, root);
    AllowSetForegroundWindow(GetProcessId(ui->process.h));
    mics = senda::Platform::microphones();
    refresh(settings ? "settings" : "home");
  }
  void capture(bool flag) {
    capturing = flag;
    platform->enableHotkey(!flag && !preview);
  }
  void fail(string message) {
    if (activeSession())
      advance(5);
    if (downloading || !request.empty())
      worker.reset();
    wipe();
    request.clear();
    downloading = delivering = false;
    platform->cancel();
    platform->setBusy(false);
    display["Status"] = message;
    display["StateLabel"] = ready();
    platform->result(wide(tr("No se pudo completar", "Could not finish")),
                     wide(message));
    if (!expected.empty()) {
      PostQuitMessage(3);
      return;
    }
    refresh();
  }
  void cancel() {
    if (!busy())
      return;
    if (downloading && worker) {
      if (!cancelling) {
        cancelling = true;
        worker->send({{"operation", "cancel"}, {"id", uid()}});
        display["Status"] = tr("Cancelando descarga…", "Cancelling download…");
        refresh();
      }
      return;
    }
    if (activeSession())
      advance(4);
    if (!request.empty())
      worker.reset();
    wipe();
    request.clear();
    downloading = delivering = false;
    platform->cancel();
    platform->setBusy(false);
    display["StateLabel"] = ready();
    display["Status"] = tr("Cancelado", "Cancelled");
    refresh();
  }
  void begin() {
    if (preview || busy() || capturing || dialog)
      return;
    if (!validModel(active())) {
      open(true);
      return;
    }
    mics = senda::Platform::microphones();
    int input = mic(saved);
    if (input < -1) {
      fail(tr("Micrófono no disponible", "Microphone unavailable"));
      return;
    }
    advance(0);
    platform->setBusy(true);
    if (!platform->start(input, saved["PressEnterAfterPaste"])) {
      if (activeSession())
        fail(tr("Revisa el micrófono", "Check microphone"));
      return;
    }
    if (state == 6) {
      advance(1);
      display["StateLabel"] = tr("Te escucho…", "Listening…");
      refresh();
    }
  }
  void release() {
    if (state != 1)
      return;
    auto wav = platform->stop();
    if (state != 1)
      return;
    transcribe(move(wav));
  }
  void startWorker() {
    if (!worker)
      worker = make_unique<Child>(hwnd, true, ++workerId, root);
    request = uid();
    SetTimer(hwnd, 1, 180000, nullptr);
  }
  void transcribe(Bytes audio) {
    advance(2);
    require(audio.size() >= 44 && audio.size() <= 3840044);
    int peak = 0;
    for (size_t i = 44; i + 1 < audio.size(); i += 2) {
      int16_t sample;
      memcpy(&sample, &audio[i], 2);
      peak = max(peak, abs(int(sample)));
    }
    int ms = int((audio.size() - 44) / 32);
    int gate = checked(senda_audio(ms, peak / 32768.f));
    if (gate != 0) {
      SecureZeroMemory(audio.data(), audio.size());
      fail(gate == 1 ? tr("Dictado demasiado corto", "Dictation too short")
                     : tr("No se detectó voz", "No speech detected"));
      return;
    }
    if (!preview)
      platform->processing();
    display["StateLabel"] = tr("Transcribiendo…", "Transcribing…");
    display["LastCaptureDetails"] = number(ms / 1000.) + " s";
    awaiting = move(audio);
    startWorker();
    worker->send(
        {{"operation", "configure"}, {"id", request}, {"settings", saved}});
    refresh();
  }
  void response(const J &message) {
    string kind = message.at("kind");
    if (kind == "ready" || request.empty() ||
        message.value("id", "") != request)
      return;
    if (cancelling && downloading && kind != "progress") {
      KillTimer(hwnd, 1);
      request.clear();
      cancelling = downloading = false;
      platform->setBusy(false);
      display["Status"] = tr("Descarga cancelada.", "Download cancelled.");
      refresh();
      return;
    }
    if (kind == "configured" && state == 2 && !awaiting.empty()) {
      request = uid();
      worker->send({{"operation", "transcribe"}, {"id", request}},
                   move(awaiting));
      return;
    }
    if (kind == "progress" && downloading) {
      SetTimer(hwnd, 1, 180000, nullptr);
      display["DownloadProgress"] =
          message.at("data").at("progress").get<double>() * 100;
      refresh();
      return;
    }
    KillTimer(hwnd, 1);
    request.clear();
    if (kind == "downloaded" && downloading) {
      downloading = false;
      platform->setBusy(false);
      auto name = message.at("data").at("model").get<string>();
      require(name == draft.at("DownloadModelFile"));
      activate(models / wide(name));
      display["Status"] = tr("Modelo preparado.", "Model ready.");
      refresh();
      return;
    }
    if (kind != "transcript" || state != 2) {
      fail(tr("Comprueba el modelo o la conexión de descarga.",
              "Check the model or the download connection."));
      return;
    }
    auto data = message.at("data");
    string text = data.at("text");
    if (text.empty()) {
      fail(tr("No se reconoció texto.", "No text recognized."));
      return;
    }
    advance(3);
    lastId = uid();
    display["LastText"] = text;
    double load = data.at("loadSeconds"), total = data.at("processingSeconds");
    display["LastRunDetails"] = data.at("engine").get<string>() +
                                tr(" · carga ", " · load ") + number(load, 2) +
                                tr(" s · inferencia ", " s · inference ") +
                                number(total - load, 2) + " s";
    if (!expected.empty()) {
      fprintf(stderr, "%s\n", data.at("engine").get<string>().c_str());
      record(lastId, data);
      PostQuitMessage(text.find(expected) != string::npos ? 0 : 4);
      return;
    }
    delivering = true;
    platform->paste(wide(text), [this, data](bool pasted, bool enter,
                                             wstring status) {
      protect([&] {
        delivering = false;
        platform->setBusy(false);
        display["StateLabel"] =
            pasted ? tr("Tu texto está listo", "Text ready")
                   : tr("Texto listo para copiar", "Ready to copy");
        display["Status"] = u8(status);
        platform->result(enter ? wide(tr("Pegado + Enter despachados",
                                         "Paste + Enter dispatched"))
                               : wide(display["StateLabel"]),
                         status);
        try {
          record(lastId, data);
        } catch (...) {
          display["Status"] =
              tr("No se pudo guardar el historial.", "Could not save history.");
        }
        refresh("", true);
      });
    });
  }
  void correct() {
    if (busy() || lastId.empty())
      return;
    auto id = lastId;
    platform->correct(wide(display.at("LastText")),
                      [this, id](wstring replacement) {
                        protect([&] {
                          if (lastId != id)
                            return;
                          display["LastText"] = u8(replacement);
                          for (auto &row : history)
                            if (row["Id"] == id) {
                              row["Text"] = u8(replacement);
                              writeHistory();
                              break;
                            }
                          refresh("", true);
                        });
                      });
  }
  bool confirm(string message) {
    dialog = true;
    bool yes = MessageBoxW(hwnd, wide(message).c_str(), L"Senda",
                           MB_YESNO | MB_ICONQUESTION | MB_DEFBUTTON2 |
                               MB_SETFOREGROUND) == IDYES;
    dialog = false;
    return yes;
  }
  void importModel() {
    wchar_t path[32768] = {};
    OPENFILENAMEW ofn{sizeof(ofn)};
    ofn.hwndOwner = hwnd;
    ofn.lpstrFilter = L"Whisper GGML (*.bin)\0*.bin\0\0";
    ofn.lpstrFile = path;
    ofn.nMaxFile = 32768;
    ofn.Flags = OFN_FILEMUSTEXIST | OFN_NOCHANGEDIR;
    dialog = true;
    auto chosen = GetOpenFileNameW(&ofn);
    dialog = false;
    if (!chosen)
      return;
    require(validModel(path) && plain(models));
    auto target = models / fs::path(path).filename();
    if (!same(path, target)) {
      if (fs::exists(target))
        target = models / (wide(uid()) + L"-" + target.filename().wstring());
      auto tmp = target;
      tmp += L".partial-" + wide(uid());
      try {
        fs::copy_file(path, tmp);
        require(MoveFileW(tmp.c_str(), target.c_str()));
      } catch (...) {
        DeleteFileW(tmp.c_str());
        throw;
      }
    }
    worker.reset();
    activate(target);
    display["Status"] = tr("Modelo importado.", "Model imported.");
  }
  void command(const J &cmd) {
    string a = cmd.at("Action"), key = cmd.value("Key", ""),
           v = cmd.value("Value", "");
    bool rows = false;
    if (a == "exit") {
      PostQuitMessage(0);
      return;
    }
    if (a == "cancel" && downloading) {
      cancel();
      return;
    }
    if (a == "correct") {
      correct();
      return;
    }
    if (a == "copy" || a == "copyHistory") {
      string text;
      if (a == "copy")
        text = display.value("LastText", "");
      else
        for (auto &row : history)
          if (row["Id"] == v)
            text = row["Text"];
      display["Status"] = clipboard(hwnd, text)
                              ? tr("Texto copiado.", "Text copied.")
                              : tr("Portapapeles ocupado.", "Clipboard busy.");
    } else if (a == "set" && key == "Search") {
      set(key, v);
      rows = true;
    } else if (busy() || dialog)
      return;
    else if (a == "capture") {
      capture(v == "true");
      display["ShortcutError"] = "";
    } else if (a == "gesture" && capturing) {
      capture(false);
      if (senda::Platform::validHotkey(wide(v))) {
        draft["Hotkey"] = v;
        preset = "custom";
        display["ShortcutError"] = "";
      } else
        display["ShortcutError"] = tr("Atajo no válido.", "Invalid shortcut.");
    } else if (a == "set")
      set(key, v);
    else if (a == "save" && !capturing) {
      if (saved["SaveHistory"] == true && draft["SaveHistory"] == false &&
          !confirm(tr("¿Borrar todo el historial?", "Delete all history?")))
        return;
      require(senda::Platform::validHotkey(wide(draft.at("Hotkey"))));
      if (saved["Acceleration"] != draft["Acceleration"])
        worker.reset();
      save(preview);
      apply();
      rows = true;
      display["StateLabel"] = ready();
      display["Status"] = tr("Ajustes guardados.", "Settings saved.");
    } else if (a == "refresh") {
      mics = senda::Platform::microphones();
    } else if (a == "clear" &&
               confirm(tr("¿Borrar el historial?", "Clear history?"))) {
      history = J::array();
      historyOK = true;
      writeHistory();
      rows = true;
    } else if (a == "use") {
      worker.reset();
      activate(wide(selected));
      display["Status"] = tr("Modelo activo.", "Model activated.");
    } else if (a == "delete") {
      fs::path item = wide(selected);
      require(plain(models) && same(item.parent_path(), models) &&
              validModel(item) && !same(item, active()));
      if (confirm(tr("¿Borrar ", "Delete ") + modelName(item) + "?")) {
        fs::remove(item);
        selected = saved["ModelPath"];
      }
    } else if (a == "import")
      importModel();
    else if (a == "download") {
      worker.reset();
      startWorker();
      cancelling = false;
      downloading = true;
      platform->setBusy(true);
      display["DownloadProgress"] = 0;
      display["Status"] = tr("Descargando y verificando el modelo…",
                             "Downloading and verifying model…");
      worker->send({{"operation", "download"},
                    {"id", request},
                    {"model", draft.at("DownloadModelFile")}});
    }
    refresh("", rows);
  }

  void packet(Packet &p) {
    auto &child = p.worker ? worker : ui;
    if (!child || child->generation != p.generation)
      return;
    if (p.content.is_null()) {
      child.reset();
      if (p.worker) {
        if (!request.empty())
          fail(tr("Se cerró el motor local.", "Local engine stopped."));
      } else {
        capture(false);
        if (preview)
          PostQuitMessage(0);
      }
      return;
    }
    if (p.worker)
      response(p.content);
    else
      command(p.content);
  }
  void menu() {
    HMENU menu = CreatePopupMenu();
    AppendMenuW(menu, MF_STRING, 1,
                wide(tr("Abrir Senda", "Open Senda")).c_str());
    AppendMenuW(menu, MF_STRING, 2, wide(tr("Ajustes", "Settings")).c_str());
    AppendMenuW(
        menu, MF_STRING | (lastId.empty() ? MF_GRAYED : 0), 3,
        wide(tr("Corregir último dictado", "Correct last dictation")).c_str());
    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(menu, MF_STRING, 4, wide(tr("Salir", "Exit")).c_str());
    POINT pt;
    GetCursorPos(&pt);
    SetForegroundWindow(hwnd);
    int item = TrackPopupMenu(menu, TPM_RIGHTBUTTON | TPM_RETURNCMD, pt.x, pt.y,
                              0, hwnd, nullptr);
    DestroyMenu(menu);
    PostMessageW(hwnd, WM_NULL, 0, 0);
    if (item == 1 || item == 2)
      open(item == 2);
    if (item == 3)
      correct();
    if (item == 4)
      PostQuitMessage(0);
  }
  void handle(UINT msg, WPARAM w, LPARAM l) {
    if (msg == received) {
      unique_lock lock(incomingLock);
      if (incoming.empty())
        return;
      auto p = move(incoming.front());
      incoming.pop_front();
      lock.unlock();
      packet(p);
    }
    if (msg == taskbar && !preview)
      Shell_NotifyIconW(NIM_ADD, &tray);
    if (msg == trayMessage) {
      if (l == WM_LBUTTONDBLCLK)
        open();
      if (l == WM_RBUTTONUP)
        menu();
    }
    if (msg == WM_TIMER && w == 1) {
      KillTimer(hwnd, 1);
      if (!request.empty())
        fail(tr("Se agotó el tiempo de espera.", "Operation timed out."));
    }
    if (msg == WM_SETTINGCHANGE)
      refresh();
    if (msg == WM_POWERBROADCAST &&
        (w == PBT_APMSUSPEND || w == PBT_APMRESUMEAUTOMATIC)) {
      cancel();
      worker.reset();
      if (downloading)
        fail(tr("Descarga interrumpida.", "Download interrupted."));
      if (w == PBT_APMRESUMEAUTOMATIC) {
        mics = senda::Platform::microphones();
        apply();
        refresh();
      }
    }
    if (msg == WM_CLOSE || msg == WM_ENDSESSION && w)
      PostQuitMessage(0);
  }
};

LRESULT CALLBACK dispatch(HWND hwnd, UINT msg, WPARAM w, LPARAM l) {
  auto app = (App *)GetWindowLongPtrW(hwnd, GWLP_USERDATA);
  if (app && (msg == received || msg == taskbar || msg == trayMessage ||
              msg == WM_TIMER || msg == WM_POWERBROADCAST || msg == WM_CLOSE ||
              msg == WM_ENDSESSION || msg == WM_SETTINGCHANGE)) {
    app->protect([&] { app->handle(msg, w, l); });
    return msg == WM_POWERBROADCAST ? TRUE : 0;
  }
  return DefWindowProcW(hwnd, msg, w, l);
}
static void tests(App &app) {
  auto &a = app;
  require(senda::Platform::validHotkey(L"Ctrl + Alt + Space") &&
          !senda::Platform::validHotkey(L"Z"));
  require(parseDate("2026-01-02T02:02:03.123+01:00") ==
          parseDate("2026-01-02T01:02:03Z"));
  require(!a.saved.at("PressEnterAfterPaste").get<bool>());
  a.saved["Extra"] = 42;
  a.draft = a.saved;
  a.command({{"Action", "set"}, {"Key", "InterfaceLanguage"}, {"Value", "en"}});
  a.command(
      {{"Action", "set"}, {"Key", "PressEnterAfterPaste"}, {"Value", "true"}});
  a.command({{"Action", "save"}});
  auto sample = a.models / L"ggml-small-q5_1.bin";
  auto tmp = string(1000000, 0);
  tmp.replace(0, 4, "lmgg");
  atomicWrite(sample, tmp);
  a.activate(sample);
  string marker = "Prueba de voz en español";
  a.record(uid(), {{"text", marker},
                   {"audioSeconds", 1.5},
                   {"processingSeconds", 0.5},
                   {"engine", "test"}});
  require(readFile(a.log()).find(marker) == string::npos);
  for (int i = 0; i < 3; i++) {
    Profile loaded(a.root);
    J j;
    loaded.update(j);
    loaded.historyView(j);
    require(loaded.saved["Extra"] == 42 &&
            loaded.saved["PressEnterAfterPaste"] == true && loaded.english() &&
            loaded.historyOK && loaded.history.at(0)["Text"] == marker &&
            same(sample, loaded.active()));
    require(j["InstalledModels"].size() == 1 && j["TotalDictations"] == "1");
  }
  atomicWrite(a.log(), "broken");
  Profile damaged(a.root);
  require(!damaged.historyOK && readFile(a.log()) == "broken");
}
int WINAPI wWinMain(HINSTANCE instance, HINSTANCE, PWSTR, int) {
  SetDefaultDllDirectories(LOAD_LIBRARY_SEARCH_APPLICATION_DIR |
                           LOAD_LIBRARY_SEARCH_SYSTEM32);
  int count;
  auto argv = CommandLineToArgvW(GetCommandLineW(), &count);
  vector<wstring> args(argv, argv + count);
  LocalFree(argv);
  auto has = [&](wstring flag) {
    return find(args.begin(), args.end(), flag) != args.end();
  };
  bool smoke = count == 5 && args[1] == L"--smoke", test = has(L"--self-test"),
       preview = has(L"--preview") || test || smoke;
  Handle mutex;
  fs::path dir;
  int result = 1;
  OleInitialize(nullptr);
  try {
    require(checked(senda_abi()) == 1 && checked(senda_enter(1, 0, 0, 1)) == 0,
            "Blood ABI mismatch");
    if (preview) {
      wchar_t temp[32768];
      require(GetTempPathW(32768, temp) > 0);
      auto created = fs::path(temp) / (L"Senda-check-" + wide(uid()));
      require(fs::create_directory(created));
      dir = created;
    } else {
      mutex.h = CreateMutexW(nullptr, FALSE, L"Local\\Senda.Dictation.Desktop");
      if (!mutex.h || GetLastError() == ERROR_ALREADY_EXISTS) {
        MessageBoxW(nullptr,
                    L"Senda ya está activa. · Senda is already running.",
                    L"Senda", MB_OK);
        return 0;
      }
      PWSTR path = nullptr;
      require(SUCCEEDED(
          SHGetKnownFolderPath(FOLDERID_LocalAppData, 0, nullptr, &path)));
      dir = fs::path(path) / L"Senda";
      CoTaskMemFree(path);
    }
    WNDCLASSW wc{};
    wc.lpfnWndProc = dispatch;
    wc.hInstance = instance;
    wc.lpszClassName = L"SendaNativeHost";
    require(RegisterClassW(&wc));
    auto hwnd = CreateWindowExW(WS_EX_TOOLWINDOW, wc.lpszClassName,
                                L"Senda native", WS_POPUP, 0, 0, 0, 0, nullptr,
                                nullptr, instance, nullptr);
    require(hwnd != nullptr);
    {
      App app(hwnd, dir, preview);
      SetWindowLongPtrW(hwnd, GWLP_USERDATA, (LONG_PTR)&app);
      if (test) {
        tests(app);
        result = 0;
      } else {
        if (smoke) {
          app.expected = u8(args[4]);
          require(!app.expected.empty());
          app.saved["ModelPath"] = u8(fs::absolute(args[2]).wstring());
          app.saved["Acceleration"] =
              has(L"--smoke") &&
                      GetEnvironmentVariableW(L"SENDA_SMOKE_VULKAN", nullptr, 0)
                  ? "vulkan"
                  : "cpu";
          auto audio = readFile(args[3], 3840044);
          app.advance(0);
          app.advance(1);
          app.transcribe(Bytes(audio.begin(), audio.end()));
        } else if (preview || !has(L"--background"))
          app.open(!validModel(app.active()));
        MSG msg{};
        while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
          TranslateMessage(&msg);
          DispatchMessageW(&msg);
        }
        result = (int)msg.wParam;
      }
      SetWindowLongPtrW(hwnd, GWLP_USERDATA, 0);
    }
    DestroyWindow(hwnd);
  } catch (const exception &ex) {
    if (test || smoke)
      fprintf(stderr, "%s\n", ex.what());
    else
      MessageBoxW(nullptr,
                  (L"Senda no pudo iniciarse. / Could not start Senda.\n" +
                   wide(ex.what()))
                      .c_str(),
                  L"Senda", MB_ICONERROR);
    result = 1;
  }
  if (preview && !dir.empty() &&
      dir.filename().wstring().find(L"Senda-check-") == 0) {
    error_code ec;
    fs::remove_all(dir, ec);
  }
  OleUninitialize();
  return result;
}
