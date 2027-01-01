#pragma once
#include "common.h"
inline const vector<pair<string, string>> catalog = {
    {"ggml-tiny-q5_1.bin", "Tiny"},
    {"ggml-base-q5_1.bin", "Base"},
    {"ggml-small-q5_1.bin", "Small"},
    {"ggml-medium-q5_0.bin", "Medium"},
    {"ggml-large-v3-turbo-q5_0.bin", "Large v3 Turbo"}};
inline string modelName(const fs::path &file) {
  for (auto &[name, label] : catalog)
    if (same(file.filename(), wide(name)))
      return "Whisper " + label + " · OpenAI";
  return u8(file.filename());
}
inline bool validModel(const fs::path &path) {
  if (path.empty() || !plain(path) || !fs::is_regular_file(path) ||
      !same(path.extension(), L".bin"))
    return false;
  uint32_t magic = 0;
  ifstream s(path, ios::binary);
  s.read((char *)&magic, 4);
  return s && checked(senda_model(fs::file_size(path), magic)) == 1;
}
inline J choice(string value, string label) {
  return J{{"Value", value}, {"Label", label}};
}
inline J defaults() {
  return {{"InterfaceLanguage", "es"},
          {"Theme", "dark"},
          {"Language", "auto"},
          {"SaveHistory", true},
          {"HistoryRetentionDays", 30},
          {"UseGlassEffects", true},
          {"LaunchAtLogin", false},
          {"Acceleration", "cpu"},
          {"PressEnterAfterPaste", false},
          {"UsePunctuationPrompt", false},
          {"Hotkey", "Ctrl + Alt + Space"},
          {"MicrophoneIndex", -1},
          {"MicrophoneName", ""},
          {"UnloadAfterMinutes", 5},
          {"CpuThreads", clamp(int(thread::hardware_concurrency() / 2), 1, 4)},
          {"DownloadModelFile", catalog[1].first},
          {"ModelPath", ""}};
}
struct Profile {
  fs::path root, models;
  J saved = defaults(), draft, history = J::array();
  bool historyOK = true;
  string selected, search, preset;
  vector<wstring> mics;
  string tr(const string &es, const string &en) const {
    return saved.at("InterfaceLanguage") == "en" ? en : es;
  }
  bool english() const { return saved.at("InterfaceLanguage") == "en"; }
  fs::path active() const { return wide(saved.at("ModelPath").get<string>()); }
  fs::path file() const { return root / L"settings.json"; }
  fs::path log() const { return root / L"history.dat"; }
  int mic(const J &settings) const {
    int i = settings.at("MicrophoneIndex");
    if (i == -1)
      return -1;
    auto name = wide(settings.at("MicrophoneName"));
    if (i >= 0 && size_t(i) < mics.size() && (name.empty() || mics[i] == name))
      return i;
    auto match = find(mics.begin(), mics.end(), name);
    return match == mics.end() ? -2 : int(match - mics.begin());
  }
  explicit Profile(fs::path dir) : root(dir), models(root / L"models") {
    fs::create_directories(models);
    require(plain(root) && plain(models), "Linked profile");
    if (fs::exists(file())) {
      auto data = J::parse(readFile(file(), 1024 * 1024));
      require(data.is_object());
      for (auto &[k, v] : saved.items())
        if (data.contains(k))
          require(data[k].type() == v.type() ||
                      (v.is_number_integer() && data[k].is_number_integer()),
                  "Settings type");
      saved.update(data);
    }
    draft = saved;
    selected = saved["ModelPath"];
    auto hk = saved["Hotkey"].get<string>();
    preset = hk == "Ctrl + Alt + Space" || hk == "Ctrl + Shift + Space"
                 ? hk
                 : "custom";
    mics = senda::Platform::microphones();
    draft["MicrophoneIndex"] = mic(saved);
    if (fs::exists(log()) && saved["SaveHistory"] == true) {
      try {
        auto stored = J::parse(dpapi(readFile(log()), false));
        require(stored.is_array());
        auto cutoff =
            time(nullptr) -
            86400LL * clamp(saved.at("HistoryRetentionDays").get<int>(), 1, 30);
        for (auto &entry : stored) {
          require(entry.at("Text").is_string() && entry.at("Id").is_string() &&
                  entry.at("Engine").is_string() &&
                  entry.at("AudioSeconds").is_number() &&
                  entry.at("ProcessingSeconds").is_number());
          if (checked(senda_history(parseDate(entry.at("CreatedAt")), cutoff,
                                    int(history.size()))) == 1)
            history.push_back(entry);
        }
        if (stored.size() != history.size())
          writeHistory();
      } catch (...) {
        historyOK = false;
        history = J::array();
      }
    }
  }
  void writeHistory() {
    require(historyOK);
    if (history.empty()) {
      fs::remove(log());
      return;
    }
    atomicWrite(log(), dpapi(history.dump(), true));
  }
  void record(string id, const J &data) {
    if (!saved.at("SaveHistory").get<bool>())
      return;
    require(historyOK);
    J entry = {{"Id", id},
               {"Text", data.at("text")},
               {"AudioSeconds", data.at("audioSeconds")},
               {"ProcessingSeconds", data.at("processingSeconds")},
               {"Engine", data.at("engine")},
               {"CreatedAt", isoDate(time(nullptr))}};
    history.insert(history.begin(), entry);
    while (history.size() > 500)
      history.erase(history.end() - 1);
    writeHistory();
  }
  void activate(const fs::path &path) {
    require(same(path.parent_path(), models) && plain(models) &&
            validModel(path));
    auto next = saved;
    next["ModelPath"] = u8(path.wstring());
    for (auto &[name, _] : catalog)
      if (same(path.filename(), wide(name)))
        next["DownloadModelFile"] = name;
    atomicWrite(file(), next.dump());
    saved = next;
    selected = saved["ModelPath"];
    draft["ModelPath"] = selected;
    draft["DownloadModelFile"] = saved["DownloadModelFile"];
  }
  void save(bool preview) {
    auto next = draft;
    int idx = next["MicrophoneIndex"];
    if (idx == -2) {
      next["MicrophoneIndex"] = saved["MicrophoneIndex"];
      next["MicrophoneName"] = saved["MicrophoneName"];
    } else
      next["MicrophoneName"] = idx < 0 ? "" : u8(mics.at(idx));
    bool changed = !preview && next["LaunchAtLogin"] != saved["LaunchAtLogin"];
    if (changed)
      startup(next["LaunchAtLogin"]);
    try {
      atomicWrite(file(), next.dump());
    } catch (...) {
      if (changed)
        startup(saved["LaunchAtLogin"]);
      throw;
    }
    bool clear = saved["SaveHistory"] == true && next["SaveHistory"] == false;
    saved = next;
    if (clear) {
      history = J::array();
      historyOK = true;
      writeHistory();
    }
  }
  J options() {
    J j = J::object();
    for (auto key : {"ThreadOptions", "UnloadOptions", "DownloadModels"})
      j[key] = J::array();
    j["Languages"] = {choice("auto", tr("Detectar idioma", "Detect language")),
                      choice("es", "Español"), choice("en", "English")};
    j["InterfaceLanguages"] = {choice("es", "Español"),
                               choice("en", "English")};
    j["Themes"] = {choice("dark", tr("Oscuro", "Dark")),
                   choice("light", tr("Claro", "Light")),
                   choice("system", "Windows")};
    j["AccelerationModes"] = {choice("cpu", "CPU"),
                              choice("vulkan", "GPU · Vulkan")};
    j["HotkeyChoices"] = {
        choice("Ctrl + Alt + Space", "Ctrl + Alt + Space"),
        choice("Ctrl + Shift + Space", "Ctrl + Shift + Space"),
        choice("custom", tr("Personalizado…", "Custom…"))};
    for (unsigned n = 1; n <= max(1u, thread::hardware_concurrency()); n++)
      j["ThreadOptions"].push_back(choice(to_string(n), to_string(n)));
    for (int n : {1, 5, 10})
      j["UnloadOptions"].push_back(choice(to_string(n), to_string(n)));
    j["Microphones"] = J::array(
        {choice("-1", tr("Micrófono predeterminado", "Default microphone"))});
    for (size_t i = 0; i < mics.size(); i++)
      j["Microphones"].push_back(choice(to_string(i), u8(mics[i])));
    if (draft["MicrophoneIndex"] == -2)
      j["Microphones"].push_back(
          choice("-2", tr("No disponible", "Unavailable")));
    int sizes[] = {31, 57, 181, 514, 548};
    int index = 0;
    for (auto &[name, label] : catalog)
      j["DownloadModels"].push_back(
          choice(name, "Whisper " + label + " · OpenAI · " +
                           to_string(sizes[index++]) + " MiB"));
    j["InstalledModels"] = J::array();
    require(plain(models));
    for (auto &item : fs::directory_iterator(models)) {
      auto path = item.path();
      if (!validModel(path))
        continue;
      j["InstalledModels"].push_back(choice(
          u8(path.wstring()),
          modelName(path) + " · " + to_string(item.file_size() / 1048576) +
              " MiB" +
              (same(active(), path) ? tr(" · Predeterminado", " · Default")
                                    : "")));
    }
    return j;
  }
  void update(J &j) {
    if (j.is_null())
      j = J::object();
    j.update(draft);
    j.update(options());
    j["AppVersion"] = "Senda 0.4.0 α2";
    j["AppliedLanguage"] = saved["InterfaceLanguage"];
    j["AppliedTheme"] = saved["Theme"];
    if (saved["Theme"] == "system") {
      DWORD light = 0, sz = 4;
      RegGetValueW(
          HKEY_CURRENT_USER,
          L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize",
          L"AppsUseLightTheme", RRF_RT_REG_DWORD, nullptr, &light, &sz);
      j["AppliedTheme"] = light ? "light" : "dark";
    }
    j["HotkeyPreset"] = preset;
    j["ActiveHotkey"] = saved["Hotkey"];
    j["HotkeyDisplay"] = draft["Hotkey"];
    j["UnloadMinutes"] = draft["UnloadAfterMinutes"];
    j["SelectedInstalledModel"] = selected;
    j["ModelReady"] = validModel(active());
    j["ModelName"] =
        active().empty() ? tr("Sin modelo", "No model") : modelName(active());
    j["Search"] = search;
  }
  void set(const string &key, const string &v) {
    if (key == "Search") {
      search = v;
      return;
    }
    static const vector<string> toggles = {
        "SaveHistory", "UseGlassEffects", "UsePunctuationPrompt",
        "LaunchAtLogin", "PressEnterAfterPaste"};
    if (find(toggles.begin(), toggles.end(), key) != toggles.end()) {
      require(v == "true" || v == "false");
      draft[key] = v == "true";
      return;
    }
    static const map<string, string> selectors = {
        {"InterfaceLanguage", "InterfaceLanguages"},
        {"Theme", "Themes"},
        {"Acceleration", "AccelerationModes"},
        {"Language", "Languages"},
        {"HotkeyPreset", "HotkeyChoices"},
        {"CpuThreads", "ThreadOptions"},
        {"UnloadMinutes", "UnloadOptions"},
        {"MicrophoneIndex", "Microphones"},
        {"DownloadModelFile", "DownloadModels"},
        {"SelectedInstalledModel", "InstalledModels"}};
    auto list = options().at(selectors.at(key));
    require(any_of(list.begin(), list.end(),
                   [&](const J &item) { return item["Value"] == v; }));
    if (key == "HotkeyPreset") {
      preset = v;
      if (v != "custom")
        draft["Hotkey"] = v;
    } else if (key == "SelectedInstalledModel")
      selected = v;
    else if (key == "CpuThreads" || key == "MicrophoneIndex")
      draft[key] = stoi(v);
    else if (key == "UnloadMinutes")
      draft["UnloadAfterMinutes"] = stoi(v);
    else
      draft[key] = v;
  }
  void historyView(J &j) {
    j["History"] = J::array();
    size_t words = 0;
    double seconds = 0;
    for (auto &entry : history) {
      auto text = entry.at("Text").get<string>();
      istringstream stream(text);
      string word;
      while (stream >> word)
        ++words;
      double audio = entry.at("AudioSeconds");
      seconds += audio;
      auto w = wide(text), q = wide(search);
      if (!q.empty() &&
          FindNLSStringEx(LOCALE_NAME_USER_DEFAULT,
                          FIND_FROMSTART | NORM_IGNORECASE, w.c_str(), -1,
                          q.c_str(), -1, nullptr, nullptr, nullptr, 0) < 0)
        continue;
      j["History"].push_back(
          {{"Id", entry["Id"]},
           {"Text", text},
           {"Date", localDate(entry.at("CreatedAt"))},
           {"Details", number(audio) + " s · " +
                           number(entry.at("ProcessingSeconds"), 2) + " s · " +
                           entry.at("Engine").get<string>()}});
    }
    j["TotalWords"] = to_string(words);
    j["TotalMinutes"] = number(seconds / 60);
    j["TotalDictations"] = to_string(history.size());
  }
};
