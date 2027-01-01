#include "platform.h"
#include "senda.h"
#include <UIAutomation.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <cwctype>
#include <gdiplus.h>
#include <mmsystem.h>
#include <stdexcept>
#include <utility>
#include <wrl/client.h>
#pragma comment(lib, "winmm")
#pragma comment(lib, "gdiplus")
#pragma comment(lib, "gdi32")
#pragma comment(lib, "user32")
#pragma comment(lib, "ole32")
#pragma comment(lib, "oleaut32")
#pragma comment(lib, "uiautomationcore")

namespace senda {
using Microsoft::WRL::ComPtr;
using std::wstring;
namespace {
constexpr int Ctrl = 1, Alt = 2, Shift = 4;
bool down(int vk) { return (GetAsyncKeyState(vk) & 0x8000) != 0; }
int modifiers() {
  return (down(VK_CONTROL) ? Ctrl : 0) | (down(VK_MENU) ? Alt : 0) |
         (down(VK_SHIFT) ? Shift : 0) |
         (down(VK_LWIN) || down(VK_RWIN) ? 8 : 0);
}
bool parse(wstring gesture, int &mods, int &key) {
  gesture.erase(std::remove_if(gesture.begin(), gesture.end(),
                               [](auto c) { return !!iswspace(c); }),
                gesture.end());
  for (auto &c : gesture)
    c = c == L'ú' ? L'Ú' : towupper(c);
  mods = key = 0;
  while (true) {
    auto at = gesture.find(L'+');
    if (at == wstring::npos)
      break;
    auto s = gesture.substr(0, at);
    int bit = s == L"CTRL" || s == L"CONTROL"                   ? Ctrl
              : s == L"ALT"                                     ? Alt
              : s == L"SHIFT" || s == L"MAYÚS" || s == L"MAYUS" ? Shift
                                                                : 0;
    if (!bit || (mods & bit))
      return false;
    mods |= bit;
    gesture.erase(0, at + 1);
  }
  static const std::pair<const wchar_t *, int> names[] = {
      {L"SPACE", VK_SPACE},   {L"ESPACIO", VK_SPACE}, {L"BACKSPACE", VK_BACK},
      {L"TAB", VK_TAB},       {L"ENTER", VK_RETURN},  {L"PAGEUP", VK_PRIOR},
      {L"PAGEDOWN", VK_NEXT}, {L"END", VK_END},       {L"HOME", VK_HOME},
      {L"LEFT", VK_LEFT},     {L"UP", VK_UP},         {L"RIGHT", VK_RIGHT},
      {L"DOWN", VK_DOWN},     {L"INSERT", VK_INSERT}, {L"DELETE", VK_DELETE}};
  for (auto &item : names)
    if (gesture == item.first)
      key = item.second;
  if (gesture.size() == 1 && ((gesture[0] >= 'A' && gesture[0] <= 'Z') ||
                              (gesture[0] >= '0' && gesture[0] <= '9')))
    key = gesture[0];
  for (int i = 1; i <= 24; i++)
    if (gesture == L"F" + std::to_wstring(i))
      key = VK_F1 + i - 1;
  for (int i = 0; i < 10; i++)
    if (gesture == L"NUMPAD" + std::to_wstring(i))
      key = VK_NUMPAD0 + i;
  if ((mods & Alt) && (key == VK_TAB || key == VK_F4))
    return false;
  if ((mods & (Ctrl | Alt)) == (Ctrl | Alt) && key == VK_DELETE)
    return false;
  return key && (mods || (key >= VK_F1 && key <= VK_F24));
}

INPUT keyEvent(WORD key, bool up = false) {
  INPUT e{};
  e.type = INPUT_KEYBOARD;
  e.ki.wVk = key;
  e.ki.dwFlags = up ? KEYEVENTF_KEYUP : 0;
  return e;
}
bool dispatch(bool enter) {
  INPUT paste[] = {keyEvent(VK_CONTROL), keyEvent('V'), keyEvent('V', true),
                   keyEvent(VK_CONTROL, true)};
  INPUT submit[] = {keyEvent(VK_RETURN), keyEvent(VK_RETURN, true)};
  UINT count = enter ? 2 : 4;
  UINT sent = SendInput(count, enter ? submit : paste, sizeof(INPUT));
  if (sent == count)
    return true;
  // A partial sequence may leave a key down. Only release keys we actually
  // injected.
  if (sent && enter)
    SendInput(1, &submit[1], sizeof(INPUT));
  if (sent && !enter) {
    if (sent == 2)
      SendInput(1, &paste[2], sizeof(INPUT));
    SendInput(1, &paste[3], sizeof(INPUT));
  }
  return false;
}

class Clipboard {
  UINT sequence = 0;
  struct Format {
    UINT id;
    HANDLE handle;
  };
  std::vector<Format> saved;
  void clear() {
    for (auto &f : saved) {
      if (!f.handle)
        continue;
      if (f.id == CF_BITMAP || f.id == CF_PALETTE)
        DeleteObject(f.handle);
      else if (f.id == CF_ENHMETAFILE)
        DeleteEnhMetaFile(static_cast<HENHMETAFILE>(f.handle));
      else
        GlobalFree(f.handle);
    }
    saved.clear();
    sequence = 0;
  }
  void putBack() {
    if (EmptyClipboard())
      for (auto &f : saved)
        if (SetClipboardData(f.id, f.handle))
          f.handle = nullptr;
  }

public:
  ~Clipboard() { clear(); }
  bool put(HWND owner, const wstring &text, bool backup) {
    if (!OpenClipboard(owner))
      return false;
    struct Close {
      ~Close() { CloseClipboard(); }
    } close;
    clear();
    if (backup) {
      for (UINT id = 0; (id = EnumClipboardFormats(id)) != 0;) {
        // Do not replace a clipboard we cannot safely duplicate and restore.
        if (id == CF_OWNERDISPLAY || id == CF_METAFILEPICT ||
            id == CF_DSPMETAFILEPICT || id == CF_DSPBITMAP ||
            id == CF_DSPENHMETAFILE ||
            (id >= CF_PRIVATEFIRST && id <= CF_GDIOBJLAST)) {
          clear();
          return false;
        }
        auto data = GetClipboardData(id);
        auto copy = data ? OleDuplicateData(data, static_cast<CLIPFORMAT>(id),
                                            GMEM_MOVEABLE)
                         : nullptr;
        if (!copy) {
          clear();
          return false;
        }
        saved.push_back({id, copy});
      }
    }
    const auto bytes = (text.size() + 1) * sizeof(wchar_t);
    HGLOBAL data = GlobalAlloc(GMEM_MOVEABLE, bytes);
    void *ptr = data ? GlobalLock(data) : nullptr;
    if (!ptr) {
      if (data)
        GlobalFree(data);
      clear();
      return false;
    }
    memcpy(ptr, text.c_str(), bytes);
    GlobalUnlock(data);
    bool emptied = !!EmptyClipboard();
    if (!emptied || !SetClipboardData(CF_UNICODETEXT, data)) {
      if (emptied && backup)
        putBack();
      GlobalFree(data);
      clear();
      return false;
    }
    if (backup)
      sequence = GetClipboardSequenceNumber();
    return true;
  }
  bool unchanged() const {
    return sequence && sequence == GetClipboardSequenceNumber();
  }
  bool restore(HWND owner) {
    if (!sequence)
      return true;
    if (!OpenClipboard(owner))
      return false;
    bool ok = true;
    if (unchanged()) {
      putBack();
      for (const auto &f : saved)
        if (f.handle)
          ok = false;
    }
    CloseClipboard();
    clear();
    return ok;
  }
};

HWND focusedWindow() {
  GUITHREADINFO g{sizeof(g)};
  return GetGUIThreadInfo(0, &g) ? g.hwndFocus : nullptr;
}
using Element = ComPtr<IUIAutomationElement>;
using Range = ComPtr<IUIAutomationTextRange>;
bool safeElement(IUIAutomationElement *e) {
  BOOL password = TRUE;
  return e && SUCCEEDED(e->get_CurrentIsPassword(&password)) && !password;
}
bool nativeEditor(HWND field) {
  wchar_t cls[80]{};
  if (!GetClassNameW(field, cls, 80))
    return false;
  // A browser renderer or other shared child HWND cannot identify one input.
  return (!_wcsicmp(cls, L"Edit") || !_wcsnicmp(cls, L"RichEdit", 8)) &&
         !(GetWindowLongPtrW(field, GWL_STYLE) & ES_PASSWORD);
}
struct Target {
  HWND window{}, field{};
  DWORD process{};
  Element element;
  bool native() const {
    DWORD pid{};
    return window && field && GetForegroundWindow() == window &&
           GetWindowThreadProcessId(window, &pid) && pid == process &&
           focusedWindow() == field;
  }
  bool initial(HWND handle, IUIAutomation *uia) {
    window = handle;
    field = focusedWindow();
    GetWindowThreadProcessId(window, &process);
    if (!native() || process == GetCurrentProcessId())
      return false;
    element.Reset();
    if (uia)
      uia->GetFocusedElement(&element);
    return element ? safeElement(element.Get()) && native()
                   : field != window && nativeEditor(field);
  }
  bool current(IUIAutomation *uia) const {
    if (!native())
      return false;
    if (!element)
      return field != window && nativeEditor(field);
    Element now;
    BOOL equal = FALSE;
    return uia && SUCCEEDED(uia->GetFocusedElement(&now)) &&
           safeElement(now.Get()) &&
           SUCCEEDED(uia->CompareElements(element.Get(), now.Get(), &equal)) &&
           equal && native();
  }
};
bool readText(IUIAutomationTextRange *range, wstring &out) {
  BSTR text = nullptr;
  if (!range || FAILED(range->GetText(200001, &text)))
    return false;
  out.assign(text ? text : L"", SysStringLen(text));
  SysFreeString(text);
  return out.size() <= 200000;
}
struct Receipt {
  Range range;
  wstring document, original;
  ComPtr<IUIAutomationTextPattern> pattern;
  bool capture(const Target &target, const wstring &text) {
    if (text.empty() || text.size() > 200000 ||
        !safeElement(target.element.Get()) ||
        FAILED(target.element->GetCurrentPatternAs(UIA_TextPatternId,
                                                   IID_PPV_ARGS(&pattern))) ||
        !pattern)
      return false;
    ComPtr<IUIAutomationTextRangeArray> selection;
    Range doc;
    int count{}, moved{};
    wstring check;
    if (FAILED(pattern->GetSelection(&selection)) || !selection ||
        FAILED(selection->get_Length(&count)) || count != 1 ||
        FAILED(selection->GetElement(0, &range)) ||
        !readText(range.Get(), check) || !check.empty() ||
        FAILED(range->MoveEndpointByUnit(
            TextPatternRangeEndpoint_Start, TextUnit_Character,
            -static_cast<int>(text.size()), &moved)) ||
        !readText(range.Get(), check) || check != text ||
        FAILED(pattern->get_DocumentRange(&doc)) ||
        !readText(doc.Get(), document))
      return false;
    original = text;
    return true;
  }
  bool valid() const {
    Range doc;
    wstring s;
    return pattern && range && !original.empty() &&
           SUCCEEDED(pattern->get_DocumentRange(&doc)) &&
           readText(doc.Get(), s) && s == document &&
           readText(range.Get(), s) && s == original;
  }
  bool selected() const {
    ComPtr<IUIAutomationTextRangeArray> selection;
    Range current;
    int count{};
    BOOL equal = FALSE;
    return valid() && SUCCEEDED(pattern->GetSelection(&selection)) &&
           selection && SUCCEEDED(selection->get_Length(&count)) &&
           count == 1 && SUCCEEDED(selection->GetElement(0, &current)) &&
           current && SUCCEEDED(range->Compare(current.Get(), &equal)) && equal;
  }
};
} // namespace

struct Platform::Impl {
  static inline Impl *active{};
  static constexpr UINT press = WM_APP + 1, release = WM_APP + 2,
                        escape = WM_APP + 3;
  enum Timer : UINT_PTR {
    Capture = 1,
    Hide,
    Animation,
    WaitModifiers,
    Finish,
    Replace,
    Restore
  };
  HWND owner{}, capsule{}, editor{}, edit{}, feedback{}, initialFocus{};
  HHOOK hook{};
  bool enabled = true, busy{}, english{}, glass = true, autoEnter{}, abort{},
       dispatching{}, replacing{};
  int hotMods = Ctrl | Alt, hotKey = VK_SPACE, held{}, swallow{};
  bool escaped{};
  Action pressed, released, cancelled;
  Message error, replaced;
  Delivery done;
  Clipboard clipboard;
  Target target;
  Receipt receipt;
  ComPtr<IUIAutomation> uia;
  bool ole{};
  ULONG_PTR gdip{};
  HMONITOR monitor{};
  wstring title, detail, pending;
  DWORD started{}, lastData{}, waitStarted{}, animationStart{};
  float level{};
  bool fading{};
  int restoreRetries{};
  HWAVEIN mic{};
  struct Block {
    WAVEHDR hdr{};
    char samples[1600];
  };
  std::array<Block, 12> blocks{};
  size_t head{};
  std::vector<unsigned char> pcm;
  const wchar_t *tr(const wchar_t *es, const wchar_t *en) const {
    return english ? en : es;
  }

  static LRESULT CALLBACK keyboard(int code, WPARAM msg, LPARAM ptr) {
    auto s = active;
    if (s && code == HC_ACTION) {
      auto k = reinterpret_cast<KBDLLHOOKSTRUCT *>(ptr);
      if (!(k->flags & LLKHF_INJECTED)) {
        const int key = static_cast<int>(k->vkCode);
        const bool pressed = msg == WM_KEYDOWN || msg == WM_SYSKEYDOWN;
        if (key == VK_ESCAPE &&
            (s->escaped ||
             (pressed && (s->busy || s->held || s->dispatching)))) {
          if (pressed && !s->escaped) {
            s->abort = true;
            s->swallow = s->held;
            s->held = 0;
            PostMessageW(s->capsule, escape, 0, 0);
          }
          s->escaped = pressed;
          return 1;
        }
        if (s->swallow == key) {
          if (!pressed)
            s->swallow = 0;
          return 1;
        }
        if (s->held == key) {
          if (!pressed) {
            s->held = 0;
            PostMessageW(s->capsule, release, 0, 0);
          }
          return 1;
        }
        if (pressed && !s->held && !s->busy && !s->dispatching && s->enabled &&
            key == s->hotKey && modifiers() == s->hotMods) {
          s->held = key;
          s->abort = false;
          s->initialFocus = focusedWindow();
          PostMessageW(s->capsule, press, 0,
                       reinterpret_cast<LPARAM>(GetForegroundWindow()));
          return 1;
        }
      }
    }
    return CallNextHookEx(nullptr, code, msg, ptr);
  }

  static LRESULT CALLBACK wnd(HWND h, UINT m, WPARAM w, LPARAM l) {
    auto s = reinterpret_cast<Impl *>(GetWindowLongPtrW(h, GWLP_USERDATA));
    if (m == WM_NCCREATE) {
      s = static_cast<Impl *>(
          reinterpret_cast<CREATESTRUCTW *>(l)->lpCreateParams);
      SetWindowLongPtrW(h, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(s));
    }
    if (!s)
      return DefWindowProcW(h, m, w, l);
    if (h == s->editor) {
      if (m == WM_COMMAND && HIWORD(w) == BN_CLICKED) {
        if (LOWORD(w) == 1)
          s->copyCorrection();
        if (LOWORD(w) == 2 && !s->dispatching && !s->busy)
          s->beginReplace();
        return 0;
      }
      if (m == WM_CLOSE) {
        ShowWindow(h, SW_HIDE);
        return 0;
      }
      return DefWindowProcW(h, m, w, l);
    }
    switch (m) {
    case WM_NCHITTEST:
      return HTTRANSPARENT;
    case WM_MOUSEACTIVATE:
      return MA_NOACTIVATE;
    case WM_CLOSE:
      return 0;
    case WM_POWERBROADCAST:
      if (w == PBT_APMRESUMEAUTOMATIC) {
        s->swallow = s->held = 0;
        s->escaped = false;
      }
      return TRUE;
    case WM_DISPLAYCHANGE:
    case WM_DPICHANGED:
    case WM_SETTINGCHANGE:
      if (IsWindowVisible(h))
        s->paint();
      return 0;
    case press:
      if (s->held && !s->abort && !s->busy && s->enabled) {
        s->target = {};
        s->target.window = reinterpret_cast<HWND>(l);
        s->pressed();
      }
      return 0;
    case release:
      if (!s->abort && s->mic)
        s->released();
      return 0;
    case escape:
      if (s->replacing)
        s->cancel();
      else
        s->cancelled();
      return 0;
    case WM_TIMER:
      s->timer(w);
      return 0;
    }
    return DefWindowProcW(h, m, w, l);
  }
  Impl(HWND o, Action a, Action b, Action c, Message e)
      : owner(o), pressed(std::move(a)), released(std::move(b)),
        cancelled(std::move(c)), error(std::move(e)) {
    HINSTANCE instance = GetModuleHandleW(nullptr);
    WNDCLASSW cls{};
    cls.lpfnWndProc = wnd;
    cls.hInstance = instance;
    cls.lpszClassName = L"Senda.Native.Capsule";
    RegisterClassW(&cls);
    cls.lpszClassName = L"Senda.Native.Correction";
    cls.hbrBackground = GetSysColorBrush(COLOR_WINDOW);
    cls.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    RegisterClassW(&cls);
    capsule =
        CreateWindowExW(WS_EX_LAYERED | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE |
                            WS_EX_TOPMOST | WS_EX_TRANSPARENT,
                        L"Senda.Native.Capsule", L"Senda", WS_POPUP, 0, 0, 0, 0,
                        nullptr, nullptr, instance, this);
    if (!capsule)
      throw std::runtime_error("Senda capsule creation failed");
    ole = SUCCEEDED(OleInitialize(nullptr));
    if (FAILED(CoCreateInstance(CLSID_CUIAutomation8, nullptr,
                                CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&uia))))
      CoCreateInstance(CLSID_CUIAutomation, nullptr, CLSCTX_INPROC_SERVER,
                       IID_PPV_ARGS(&uia));
    ComPtr<IUIAutomation2> settings;
    if (uia && SUCCEEDED(uia.As(&settings))) {
      settings->put_ConnectionTimeout(600);
      settings->put_TransactionTimeout(600);
    }
    Gdiplus::GdiplusStartupInput input;
    Gdiplus::GdiplusStartup(&gdip, &input, nullptr);
  }
  ~Impl() {
    if (active == this)
      active = nullptr;
    if (hook)
      UnhookWindowsHookEx(hook);
    cancel();
    if (editor)
      DestroyWindow(editor);
    DestroyWindow(capsule);
    if (gdip)
      Gdiplus::GdiplusShutdown(gdip);
    target = {};
    receipt = {};
    uia.Reset();
    if (ole)
      OleUninitialize();
  }
  bool hotkey(const wstring &value) {
    int key, mods;
    if (!parse(value, mods, key))
      return false;
    if (!hook) {
      if (active && active != this)
        return false;
      hook = SetWindowsHookExW(WH_KEYBOARD_LL, keyboard,
                               GetModuleHandleW(nullptr), 0);
      if (!hook)
        return false;
      active = this;
    }
    hotKey = key;
    hotMods = mods;
    return true;
  }

  void paint(BYTE opacity = 255) {
    using namespace Gdiplus;
    if (!gdip || !capsule)
      return;
    MONITORINFO mi{sizeof(mi)};
    if (!monitor || !GetMonitorInfoW(monitor, &mi)) {
      POINT cursor{};
      GetCursorPos(&cursor);
      monitor = MonitorFromPoint(cursor, MONITOR_DEFAULTTONEAREST);
      if (!GetMonitorInfoW(monitor, &mi))
        return;
    }
    UINT dpiX = 96, dpiY = 96;
    if (auto shcore = LoadLibraryExW(L"shcore.dll", nullptr,
                                     LOAD_LIBRARY_SEARCH_SYSTEM32)) {
      using ReadDpi = HRESULT(WINAPI *)(HMONITOR, int, UINT *, UINT *);
      auto read =
          reinterpret_cast<ReadDpi>(GetProcAddress(shcore, "GetDpiForMonitor"));
      if (read)
        read(monitor, 0, &dpiX, &dpiY);
      FreeLibrary(shcore);
    }
    float scale = dpiX / 96.f;
    int w = static_cast<int>(400 * scale), h = static_cast<int>(100 * scale);
    POINT dest{mi.rcWork.left + (mi.rcWork.right - mi.rcWork.left - w) / 2,
               mi.rcWork.bottom - h - static_cast<int>(14 * scale)};
    SIZE size{w, h};
    BITMAPINFO info{};
    info.bmiHeader = {sizeof(BITMAPINFOHEADER), w, -h, 1, 32, BI_RGB};
    void *pixels{};
    HDC dc = CreateCompatibleDC(nullptr);
    HBITMAP dib =
        CreateDIBSection(dc, &info, DIB_RGB_COLORS, &pixels, nullptr, 0);
    if (!dib || !pixels) {
      if (dib)
        DeleteObject(dib);
      DeleteDC(dc);
      return;
    }
    auto old = SelectObject(dc, dib);
    {
      Bitmap bitmap(w, h, w * 4, PixelFormat32bppPARGB,
                    static_cast<BYTE *>(pixels));
      Graphics g(&bitmap);
      g.Clear(Color(0, 0, 0, 0));
      g.ScaleTransform(scale, scale);
      g.SetSmoothingMode(SmoothingModeAntiAlias);
      g.SetTextRenderingHint(TextRenderingHintAntiAliasGridFit);
      auto pill = [&](float padding, float dy, Color color) {
        GraphicsPath path;
        float diameter = 68.f + 2 * padding;
        path.AddArc(16.f - padding, 16.f - padding + dy, diameter, diameter,
                    90.f, 180.f);
        path.AddArc(316.f - padding, 16.f - padding + dy, diameter, diameter,
                    -90.f, 180.f);
        path.CloseFigure();
        SolidBrush brush(color);
        g.FillPath(&brush, &path);
      };
      for (int i = 10; i > 0; --i)
        pill(float(i), 4.f, Color(BYTE(11 - i), 0, 0, 0));
      pill(0, 0, Color(glass ? 218 : 255, 22, 25, 32));
      SolidBrush accent(Color(255, 250, 175, 127)),
          ink(Color(255, 249, 249, 251)), muted(Color(255, 195, 202, 217));
      for (int i = 0; i < 5; ++i) {
        float radius = (i == 2 ? 8.f : i % 2 ? 5.f : 3.f) * (1 + level);
        g.FillRectangle(&accent, 37.f + 5 * i, 50.f - radius, 3.f, radius * 2);
      }
      Font main(L"Segoe UI", 15.f, FontStyleBold, UnitPixel);
      Font sub(L"Segoe UI", 12.f, FontStyleRegular, UnitPixel);
      StringFormat fmt;
      fmt.SetFormatFlags(StringFormatFlagsNoWrap);
      fmt.SetTrimming(StringTrimmingEllipsisCharacter);
      g.DrawString(title.c_str(), -1, &main, RectF(74, 28, 286, 23), &fmt,
                   &ink);
      g.DrawString(detail.c_str(), -1, &sub, RectF(74, 51, 286, 22), &fmt,
                   &muted);
    }
    BLENDFUNCTION blend{AC_SRC_OVER, 0, opacity, AC_SRC_ALPHA};
    POINT zero{};
    UpdateLayeredWindow(capsule, nullptr, &dest, &size, dc, &zero, 0, &blend,
                        ULW_ALPHA);
    SelectObject(dc, old);
    DeleteObject(dib);
    DeleteDC(dc);
  }
  void display(wstring a, wstring b, bool timeout = false) {
    KillTimer(capsule, Hide);
    title = std::move(a);
    detail = std::move(b);
    if (!IsWindowVisible(capsule) || fading) {
      fading = false;
      animationStart = GetTickCount();
      paint(1);
      ShowWindow(capsule, SW_SHOWNOACTIVATE);
      SetTimer(capsule, Animation, 16, nullptr);
    } else
      paint();
    if (timeout)
      SetTimer(capsule, Hide, 4000, nullptr);
  }
  void hide() {
    KillTimer(capsule, Hide);
    if (!IsWindowVisible(capsule))
      return;
    fading = true;
    animationStart = GetTickCount();
    SetTimer(capsule, Animation, 16, nullptr);
  }

  bool consume(bool requeue) {
    if (!mic)
      return false;
    for (size_t n = 0; n < blocks.size(); ++n) {
      auto &block = blocks[head];
      if (!(block.hdr.dwFlags & WHDR_DONE))
        break;
      auto bytes = block.hdr.dwBytesRecorded & ~1u;
      if (bytes > sizeof block.samples || pcm.size() + bytes > 3840044)
        return false;
      if (bytes) {
        lastData = GetTickCount();
        bool first = pcm.size() == 44;
        pcm.insert(pcm.end(), block.samples, block.samples + bytes);
        float peak = 0;
        for (DWORD i = 0; i < bytes; i += 2) {
          short sample;
          memcpy(&sample, block.samples + i, 2);
          peak = std::max(peak, std::abs(sample / 32768.f));
        }
        level = std::min(1.f, peak * 3);
        if (first && requeue)
          display(tr(L"Te escucho…", L"Listening…"),
                  autoEnter ? tr(L"Al terminar: pegar + Enter · Esc cancela",
                                 L"On release: paste + Enter · Esc cancels")
                            : tr(L"Suelta para pegar · Esc cancela",
                                 L"Release to paste · Esc cancels"));
      }
      head = (head + 1) % blocks.size();
      if (requeue &&
          waveInAddBuffer(mic, &block.hdr, sizeof(WAVEHDR)) != MMSYSERR_NOERROR)
        return false;
    }
    return true;
  }
  bool closeMic(bool flush) {
    KillTimer(capsule, Capture);
    bool ok = false;
    if (mic) {
      ok = waveInReset(mic) == MMSYSERR_NOERROR;
      if (ok && flush)
        ok = consume(false);
      for (auto &block : blocks) {
        if (block.hdr.dwFlags & WHDR_PREPARED)
          waveInUnprepareHeader(mic, &block.hdr, sizeof(WAVEHDR));
        SecureZeroMemory(block.samples, sizeof block.samples);
      }
      waveInClose(mic);
      mic = nullptr;
    }
    if (!flush || !ok) {
      if (!pcm.empty())
        SecureZeroMemory(pcm.data(), pcm.size());
      pcm.clear();
    }
    level = 0;
    return ok;
  }
  bool fail(const wchar_t *es, const wchar_t *en) {
    closeMic(false);
    error(tr(es, en));
    return false;
  }
  bool start(int index, bool enter) {
    if (mic || dispatching)
      return false;
    receipt = {};
    if (editor)
      ShowWindow(editor, SW_HIDE);
    monitor = MonitorFromWindow(target.window, MONITOR_DEFAULTTONULL);
    if (!target.initial(target.window, uia.Get()) ||
        target.field != initialFocus || abort)
      return fail(L"Campo protegido o destino no disponible.",
                  L"Protected field or target unavailable.");
    autoEnter = enter;
    if (index < -1 || index >= int(waveInGetNumDevs()))
      return fail(L"Micrófono no disponible.", L"Microphone unavailable.");
    WAVEFORMATEX format{WAVE_FORMAT_PCM, 1, 16000, 32000, 2, 16, 0};
    if (waveInOpen(&mic, index == -1 ? WAVE_MAPPER : UINT(index), &format, 0, 0,
                   CALLBACK_NULL) != MMSYSERR_NOERROR)
      return fail(L"No se pudo abrir el micrófono.",
                  L"Could not open the microphone.");
    head = 0;
    pcm.clear();
    pcm.reserve(3840044);
    pcm.resize(44);
    for (auto &block : blocks) {
      block.hdr = {};
      block.hdr.lpData = block.samples;
      block.hdr.dwBufferLength = sizeof block.samples;
      if (waveInPrepareHeader(mic, &block.hdr, sizeof(WAVEHDR)) !=
              MMSYSERR_NOERROR ||
          waveInAddBuffer(mic, &block.hdr, sizeof(WAVEHDR)) != MMSYSERR_NOERROR)
        return fail(L"Error al preparar el audio.",
                    L"Could not prepare audio buffers.");
    }
    started = lastData = GetTickCount();
    if (waveInStart(mic) != MMSYSERR_NOERROR ||
        !SetTimer(capsule, Capture, 40, nullptr))
      return fail(L"No se pudo iniciar la grabación.",
                  L"Recording could not start.");
    display(tr(L"Abriendo micrófono…", L"Opening microphone…"),
            tr(L"Espera a «Te escucho» antes de hablar",
               L"Wait for Listening before speaking"));
    return true;
  }
  std::vector<unsigned char> stop() {
    if (!closeMic(true) || pcm.size() <= 44) {
      error(tr(L"El micrófono no entregó audio.",
               L"No audio received from the microphone."));
      return {};
    }
    auto data = pcm.data();
    memcpy(data, "RIFF    WAVEfmt ", 16);
    auto field = [&](size_t at, DWORD value, size_t len = 4) {
      memcpy(data + at, &value, len);
    };
    field(4, DWORD(pcm.size() - 8));
    field(16, 16);
    field(20, 1, 2);
    field(22, 1, 2);
    field(24, 16000);
    field(28, 32000);
    field(32, 2, 2);
    field(34, 16, 2);
    memcpy(data + 36, "data", 4);
    field(40, DWORD(pcm.size() - 44));
    return std::move(pcm);
  }

  void restore() {
    KillTimer(capsule, Restore);
    if (!clipboard.restore(capsule) && ++restoreRetries <= 10)
      SetTimer(capsule, Restore, 50, nullptr);
  }
  void cancel() {
    abort = true;
    if (held) {
      swallow = held;
      held = 0;
    }
    closeMic(false);
    KillTimer(capsule, WaitModifiers);
    KillTimer(capsule, Finish);
    KillTimer(capsule, Replace);
    restore();
    dispatching = replacing = false;
    pending.clear();
    done = {};
    receipt = {};
    hide();
  }
  void complete(bool pasted, bool entered, const wchar_t *status) {
    KillTimer(capsule, WaitModifiers);
    KillTimer(capsule, Finish);
    KillTimer(capsule, Replace);
    dispatching = false;
    auto cb = std::move(done);
    wstring text = std::move(pending);
    if (std::exchange(replacing, false)) {
      if (pasted) {
        ShowWindow(editor, SW_HIDE);
        if (replaced)
          replaced(text);
      } else {
        SetWindowTextW(feedback, status);
        ShowWindow(editor, SW_SHOW);
        SetForegroundWindow(editor);
      }
    } else if (cb)
      cb(pasted, entered, status);
  }
  void refused() {
    complete(
        false, false,
        tr(L"Cambió el campo o el texto. Copia la corrección o el dictado.",
           L"Field or text changed. Copy the correction or dictation."));
  }
  void pasteNow() {
    if (!dispatching || abort)
      return;
    if (modifiers() || down('V')) {
      if (GetTickCount() - waitStarted < 1000) {
        SetTimer(capsule, WaitModifiers, 50, nullptr);
        return;
      }
      complete(false, false,
               tr(L"Suelta las teclas. Texto listo para copiar.",
                  L"Release held keys. Text ready to copy."));
      return;
    }
    KillTimer(capsule, WaitModifiers);
    if (!target.current(uia.Get()) || (replacing && !receipt.selected()) ||
        abort || pending.empty()) {
      refused();
      return;
    }
    if (!clipboard.put(capsule, pending, true)) {
      complete(false, false,
               tr(L"Portapapeles ocupado. Texto listo para copiar.",
                  L"Clipboard unavailable. Text ready to copy."));
      return;
    }
    restoreRetries = 0;
    if (!target.current(uia.Get()) || (replacing && !receipt.selected()) ||
        !target.native() || abort || modifiers() || down('V') ||
        !clipboard.unchanged() || !dispatch(false)) {
      restore();
      complete(false, false,
               tr(L"No se pudo pegar. Copia el texto.",
                  L"Paste could not be dispatched. Copy the text."));
      return;
    }
    receipt = {};
    SetTimer(capsule, Finish, 350, nullptr);
  }
  void finish() {
    KillTimer(capsule, Finish);
    if (!dispatching || abort)
      return;
    bool intact = clipboard.unchanged();
    restore();
    bool same = intact && target.current(uia.Get()) && !modifiers() &&
                !down(VK_RETURN) && !down('V');
    bool enter = autoEnter && !replacing;
    auto decision = senda_enter(1, enter, abort, same);
    if (blood_last_trap_code() != 0)
      decision = -1;
    if (enter) {
      receipt = {};
      bool sent = decision == 3 && !abort && target.native() && !modifiers() &&
                  !down(VK_RETURN) && dispatch(true);
      complete(true, sent,
               sent ? tr(L"Pegado y Enter despachados.",
                         L"Paste and Enter dispatched.")
                    : tr(L"Pegado despachado. Se omitió Enter.",
                         L"Paste dispatched. Enter skipped."));
    } else {
      if (same && !abort && !receipt.capture(target, pending))
        receipt = {};
      complete(true, false,
               tr(L"Pegado despachado a la aplicación.",
                  L"Paste dispatched to the app."));
    }
  }

  wstring correctionText() const {
    int count = GetWindowTextLengthW(edit);
    wstring text(size_t(count) + 1, L'\0');
    text.resize(GetWindowTextW(edit, text.data(), count + 1));
    return text;
  }
  void copyCorrection() {
    auto text = correctionText();
    Clipboard copy;
    auto ok = !text.empty() && copy.put(editor, text, false);
    SetWindowTextW(feedback,
                   ok ? tr(L"Corrección copiada.", L"Correction copied.")
                      : tr(L"No se pudo copiar.", L"Could not copy."));
  }
  void beginReplace() {
    auto text = correctionText();
    if (text.find_first_not_of(L" \r\n\t") == wstring::npos ||
        !receipt.valid() || !SetForegroundWindow(target.window)) {
      SetWindowTextW(
          feedback,
          tr(L"No se puede reemplazar con seguridad. Copia la corrección.",
             L"Cannot safely replace the original. Copy the correction."));
      return;
    }
    pending = std::move(text);
    abort = false;
    dispatching = replacing = true;
    SetTimer(capsule, Replace, 100, nullptr);
  }
  void selectReplacement() {
    KillTimer(capsule, Replace);
    if (!replacing || abort)
      return;
    if (!receipt.valid() || GetForegroundWindow() != target.window ||
        !target.element || FAILED(target.element->SetFocus()) ||
        !target.current(uia.Get()) || !receipt.valid() ||
        FAILED(receipt.range->Select())) {
      refused();
      return;
    }
    waitStarted = GetTickCount();
    pasteNow();
  }
  void correct(const wstring &text, Message callback) {
    if (busy || dispatching || text.empty())
      return;
    if (!editor) {
      HINSTANCE instance = GetModuleHandleW(nullptr);
      editor = CreateWindowExW(
          WS_EX_TOOLWINDOW, L"Senda.Native.Correction", L"Senda",
          WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU, CW_USEDEFAULT, CW_USEDEFAULT,
          630, 390, nullptr, nullptr, instance, this);
      if (!editor)
        return;
      auto control = [&](const wchar_t *cls, DWORD style, int x, int y, int w,
                         int h, int id) {
        auto widget = CreateWindowExW(
            id == 3 ? WS_EX_CLIENTEDGE : 0, cls, L"",
            WS_CHILD | WS_VISIBLE | style, x, y, w, h, editor,
            reinterpret_cast<HMENU>(INT_PTR(id)), instance, nullptr);
        SendMessageW(widget, WM_SETFONT,
                     reinterpret_cast<WPARAM>(GetStockObject(DEFAULT_GUI_FONT)),
                     TRUE);
        return widget;
      };
      edit = control(L"EDIT",
                     WS_TABSTOP | ES_MULTILINE | ES_AUTOVSCROLL |
                         ES_WANTRETURN | WS_VSCROLL,
                     16, 16, 578, 220, 3);
      SendMessageW(edit, EM_SETLIMITTEXT, 200000, 0);
      feedback = control(L"STATIC", 0, 16, 246, 578, 38, 4);
      control(L"BUTTON", WS_TABSTOP, 222, 288, 126, 34, 1);
      control(L"BUTTON", WS_TABSTOP, 360, 288, 234, 34, 2);
    }
    if (!IsWindowVisible(editor)) {
      replaced = std::move(callback);
      SetWindowTextW(edit, text.c_str());
      SetWindowTextW(feedback,
                     tr(L"Solo se reemplaza si el texto sigue intacto.",
                        L"Replace is only available for unchanged text."));
    }
    SetWindowTextW(
        editor, tr(L"Corregir dictado — Senda", L"Correct dictation — Senda"));
    SetDlgItemTextW(editor, 1, tr(L"Copiar", L"Copy"));
    SetDlgItemTextW(editor, 2,
                    tr(L"Reemplazar inserción", L"Replace insertion"));
    ShowWindow(editor, SW_SHOW);
    SetForegroundWindow(editor);
    SetFocus(edit);
  }

  void timer(UINT_PTR id) {
    switch (id) {
    case Capture:
      if (!mic)
        return;
      if (!consume(true) || GetTickCount() - started > 120000)
        fail(L"Límite de grabación o micrófono desconectado.",
             L"Recording limit reached or microphone disconnected.");
      else if (GetTickCount() - lastData > 5000)
        fail(L"El micrófono dejó de responder.",
             L"The microphone stopped responding.");
      else if (pcm.size() > 44)
        paint();
      break;
    case Hide:
      hide();
      break;
    case Animation: {
      auto elapsed = GetTickCount() - animationStart;
      if (elapsed >= 150) {
        KillTimer(capsule, Animation);
        if (fading)
          ShowWindow(capsule, SW_HIDE);
        else
          paint();
      } else {
        BYTE a = BYTE(255 * elapsed / 150);
        paint(fading ? BYTE(255 - a) : a);
      }
      break;
    }
    case WaitModifiers:
      pasteNow();
      break;
    case Finish:
      finish();
      break;
    case Replace:
      selectReplacement();
      break;
    case Restore:
      restore();
      break;
    }
  }
};

Platform::Platform(HWND o, Action a, Action b, Action c, Message e)
    : p(std::make_unique<Impl>(o, std::move(a), std::move(b), std::move(c),
                               std::move(e))) {}
Platform::~Platform() = default;
bool Platform::validHotkey(wstring gesture) {
  int mods, key;
  return parse(std::move(gesture), mods, key);
}
bool Platform::setHotkey(wstring gesture) { return p->hotkey(gesture); }
void Platform::enableHotkey(bool enabled) { p->enabled = enabled; }
void Platform::setBusy(bool value) { p->busy = value; }
void Platform::setEnglish(bool value) { p->english = value; }
void Platform::setGlass(bool value) { p->glass = value; }
std::vector<wstring> Platform::microphones() {
  std::vector<wstring> names;
  for (UINT i = 0; i < waveInGetNumDevs(); ++i) {
    WAVEINCAPSW info{};
    waveInGetDevCapsW(i, &info, sizeof info);
    names.emplace_back(info.szPname);
  }
  return names;
}
bool Platform::start(int index, bool enter) { return p->start(index, enter); }
std::vector<unsigned char> Platform::stop() { return p->stop(); }
void Platform::cancel() { p->cancel(); }
void Platform::processing() {
  p->display(p->tr(L"Preparando tus palabras…", L"Preparing your words…"),
             p->tr(L"Procesamiento local · Esc cancela",
                   L"Local processing · Esc cancels"));
}
void Platform::result(wstring label, wstring detail) {
  p->display(std::move(label), std::move(detail), true);
}
void Platform::paste(const wstring &text, Delivery done) {
  if (p->dispatching || p->abort || text.empty()) {
    done(false, false,
         p->tr(L"Texto listo para copiar.", L"Text ready to copy."));
    return;
  }
  p->done = std::move(done);
  p->pending = text;
  p->waitStarted = GetTickCount();
  p->dispatching = true;
  p->pasteNow();
}
void Platform::correct(const wstring &text, Message replaced) {
  p->correct(text, std::move(replaced));
}
} // namespace senda
