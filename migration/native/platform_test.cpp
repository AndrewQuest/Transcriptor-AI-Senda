// Standalone test translation unit. Platform.cpp is compiled below with local
// substitutes for every input, capture and clipboard operation. No system
// keyboard hook, microphone, keystroke injection or system clipboard is used.
#include "platform.h"
#include "senda.h"
#include <UIAutomation.h>
#include <algorithm>
#include <array>
#include <cassert>
#include <cmath>
#include <cstdio>
#include <cwctype>
#include <gdiplus.h>
#include <mmsystem.h>
#include <stdexcept>
#include <utility>
#include <wrl/client.h>

namespace test {
using std::wstring;
HWND target, field, other, selected;
HOOKPROC hook;
bool ctrl, alt, clipboardBusy, partial;
int pastes, enters, releases;
std::vector<WAVEHDR *> buffers;
HGLOBAL localData;
DWORD sequence = 1;
HWND foreground() { return target; }
DWORD thread(HWND hwnd, DWORD *pid) {
  assert(hwnd == target);
  *pid = GetCurrentProcessId() + 1;
  return 1;
}
BOOL focus(DWORD, GUITHREADINFO *info) {
  info->hwndFocus = selected;
  return TRUE;
}
short key(int vk) {
  return ((vk == VK_CONTROL && ctrl) || (vk == VK_MENU && alt)) ? SHRT_MIN : 0;
}
HHOOK install(int id, HOOKPROC callback, HINSTANCE, DWORD) {
  assert(id == WH_KEYBOARD_LL);
  hook = callback;
  return reinterpret_cast<HHOOK>(1);
}
BOOL uninstall(HHOOK) {
  hook = nullptr;
  return TRUE;
}
LRESULT chain(HHOOK, int, WPARAM, LPARAM) { return 0; }
HRESULT unavailable(REFCLSID, IUnknown *, DWORD, REFIID, LPVOID *) {
  return E_FAIL;
}

BOOL open(HWND) { return !clipboardBusy; }
BOOL close() { return TRUE; }
BOOL empty() {
  if (localData)
    GlobalFree(localData);
  localData = nullptr;
  ++sequence;
  return TRUE;
}
UINT formats(UINT) { return 0; }
HANDLE get(UINT) {
  assert(false);
  return nullptr;
}
HANDLE put(UINT format, HANDLE h) {
  assert(format == CF_UNICODETEXT && !localData);
  ++sequence;
  localData = static_cast<HGLOBAL>(h);
  return h;
}
DWORD version() { return sequence; }
UINT dispatch(UINT n, INPUT *input, int size) {
  assert(size == sizeof(INPUT));
  assert(selected == field && IsWindow(field));
  if (n == 1) {
    assert(input[0].ki.dwFlags == KEYEVENTF_KEYUP);
    ++releases;
  } else if (n == 4) {
    ++pastes;
    assert(input[0].ki.wVk == VK_CONTROL && input[1].ki.wVk == 'V');
    assert(input[2].ki.dwFlags == KEYEVENTF_KEYUP &&
           input[3].ki.dwFlags == KEYEVENTF_KEYUP);
    if (partial)
      return 2;
    auto text = static_cast<wchar_t *>(GlobalLock(localData));
    assert(text);
    SendMessageW(field, EM_REPLACESEL, FALSE, reinterpret_cast<LPARAM>(text));
    GlobalUnlock(localData);
  } else {
    assert(n == 2 && input[0].ki.wVk == VK_RETURN &&
           input[1].ki.wVk == VK_RETURN);
    assert(input[0].ki.dwFlags == 0 && input[1].ki.dwFlags == KEYEVENTF_KEYUP);
    ++enters;
    SendMessageW(field, EM_REPLACESEL, FALSE,
                 reinterpret_cast<LPARAM>(L"\r\n"));
  }
  return n;
}

UINT devices() { return 1; }
MMRESULT waveOpen(HWAVEIN *mic, UINT device, WAVEFORMATEX *format, DWORD_PTR,
                  DWORD_PTR, DWORD) {
  assert(device == WAVE_MAPPER && format->nChannels == 1 &&
         format->nSamplesPerSec == 16000);
  assert(format->wBitsPerSample == 16 && format->nAvgBytesPerSec == 32000);
  *mic = reinterpret_cast<HWAVEIN>(1);
  buffers.clear();
  return MMSYSERR_NOERROR;
}
MMRESULT prepare(HWAVEIN, WAVEHDR *header, UINT) {
  header->dwFlags = WHDR_PREPARED;
  return 0;
}
MMRESULT queue(HWAVEIN, WAVEHDR *header, UINT) {
  header->dwFlags = WHDR_PREPARED | WHDR_INQUEUE;
  header->dwBytesRecorded = 0;
  buffers.push_back(header);
  return 0;
}
MMRESULT start(HWAVEIN) {
  assert(buffers.size() >= 8);
  for (int i = 0; i < 8; i++) {
    auto h = buffers[i];
    assert(h->dwBufferLength == 1600);
    for (int j = 0; j < 800; j++) {
      short sample = static_cast<short>(8192 * std::sin(j * 0.1728));
      memcpy(h->lpData + 2 * j, &sample, 2);
    }
    h->dwBytesRecorded = 1600;
    h->dwFlags = WHDR_DONE | WHDR_PREPARED;
  }
  return 0;
}
MMRESULT reset(HWAVEIN) {
  for (auto h : buffers)
    h->dwFlags = WHDR_DONE | WHDR_PREPARED;
  return 0;
}
MMRESULT unprepare(HWAVEIN, WAVEHDR *h, UINT) {
  h->dwFlags = 0;
  return 0;
}
MMRESULT waveClose(HWAVEIN) {
  buffers.clear();
  return 0;
}
} // namespace test

#define GetForegroundWindow test::foreground
#define GetWindowThreadProcessId test::thread
#define GetGUIThreadInfo test::focus
#define GetAsyncKeyState test::key
#define SetWindowsHookExW test::install
#define UnhookWindowsHookEx test::uninstall
#define CallNextHookEx test::chain
#define CoCreateInstance test::unavailable
#define OpenClipboard test::open
#define CloseClipboard test::close
#define EmptyClipboard test::empty
#define EnumClipboardFormats test::formats
#define GetClipboardData test::get
#define SetClipboardData test::put
#define GetClipboardSequenceNumber test::version
#define SendInput test::dispatch
#define waveInGetNumDevs test::devices
#define waveInOpen test::waveOpen
#define waveInPrepareHeader test::prepare
#define waveInAddBuffer test::queue
#define waveInStart test::start
#define waveInReset test::reset
#define waveInUnprepareHeader test::unprepare
#define waveInClose test::waveClose
#include "platform.cpp"
#undef GetForegroundWindow

static void pump(DWORD ms) {
  auto start = GetTickCount();
  do {
    MSG msg;
    while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
      TranslateMessage(&msg);
      DispatchMessageW(&msg);
    }
    Sleep(5);
  } while (GetTickCount() - start < ms);
}

static void validateCapsule() {
  using senda::Platform;
  for (auto v :
       {L"Ctrl + Alt + Space", L"Ctrl + Shift + D", L"F24", L"F1", L"Ctrl + 1",
        L"Ctrl+NumPad1", L"alt + pageDown", L"Mayús + Espacio"})
    assert(Platform::validHotkey(v));
  for (auto v :
       {L"", L"A", L"Shift", L"F0", L"F25", L"Alt+Tab", L"Ctrl+Alt+Delete",
        L"Alt+F4", L"Ctrl+Ctrl+F1", L"Ctrl+Win+G", L"Space"})
    assert(!Platform::validHotkey(v));
  puts("PASS 19 hotkey variants");
  HWND focus = GetForegroundWindow(), own{};
  {
    Platform p(
        nullptr, [] { assert(false); }, [] { assert(false); },
        [] { assert(false); }, [](std::wstring) { assert(false); });
    p.setGlass(true);
    p.processing();
    pump(400);
    EnumThreadWindows(
        GetCurrentThreadId(),
        [](HWND h, LPARAM l) -> BOOL {
          wchar_t c[200]{};
          GetClassNameW(h, c, 200);
          if (!wcscmp(c, L"Senda.Native.Capsule"))
            *reinterpret_cast<HWND *>(l) = h;
          return TRUE;
        },
        reinterpret_cast<LPARAM>(&own));
    assert(own);
    auto flags = GetWindowLongPtrW(own, GWL_EXSTYLE);
    auto required =
        WS_EX_LAYERED | WS_EX_TRANSPARENT | WS_EX_NOACTIVATE | WS_EX_TOPMOST;
    assert((flags & required) == required);
    assert(IsWindowVisible(own));
    assert(GetForegroundWindow() == focus);
    assert(SendMessageW(own, WM_NCHITTEST, 0, 0) == HTTRANSPARENT);
    RECT r{};
    GetWindowRect(own, &r);
    assert(r.right - r.left >= 400 && r.bottom - r.top >= 100);
    MONITORINFO mi{sizeof(mi)};
    assert(GetMonitorInfoW(MonitorFromWindow(own, MONITOR_DEFAULTTONULL), &mi));
    assert(r.bottom <= mi.rcWork.bottom);
    assert(abs(r.right + r.left - mi.rcWork.right - mi.rcWork.left) <= 1);
    puts("PASS layered clickthrough non-activating centered capsule");
    p.setEnglish(true);
    p.setGlass(false);
    p.result(L"Test", L"Senda");
    pump(40);
    RECT r2{};
    GetWindowRect(own, &r2);
    assert(EqualRect(&r, &r2));
    p.cancel();
    pump(300);
    assert(!IsWindowVisible(own));
    bool callback = false;
    p.paste(L"", [&](bool sent, bool enter, std::wstring) {
      assert(!sent && !enter);
      callback = true;
    });
    assert(callback);
    puts("PASS stable result position, cancellation and skipped delivery");
  }
  assert(!IsWindow(own));
  puts("PASS capsule destruction");
}

namespace test {
void fire(DWORD vk, bool pressed) {
  KBDLLHOOKSTRUCT event{};
  event.vkCode = vk;
  assert(hook && hook(HC_ACTION, pressed ? WM_KEYDOWN : WM_KEYUP,
                      reinterpret_cast<LPARAM>(&event)) == 1);
}
void simulate() {
  target = CreateWindowExW(0, L"STATIC", L"", WS_POPUP, 0, 0, 400, 400, nullptr,
                           nullptr, nullptr, nullptr);
  field = CreateWindowExW(0, L"EDIT", L"", WS_CHILD | ES_MULTILINE, 0, 0, 300,
                          100, target, nullptr, nullptr, nullptr);
  other = CreateWindowExW(0, L"EDIT", L"", WS_CHILD | ES_MULTILINE, 0, 100, 300,
                          100, target, nullptr, nullptr, nullptr);
  assert(target && field && other);
  assert(!IsWindowVisible(target));
  bool enter = false, cancelled = false, pasted = false, submitted = false;
  int started = 0, stopped = 0, completed = 0;
  std::unique_ptr<senda::Platform> p;
  p = std::make_unique<senda::Platform>(
      nullptr,
      [&] {
        ++started;
        p->setBusy(true);
        assert(p->start(-1, enter));
      },
      [&] {
        ++stopped;
        auto wav = p->stop();
        assert(wav.size() == 12844 && !memcmp(wav.data(), "RIFF", 4) &&
               !memcmp(wav.data() + 36, "data", 4));
        DWORD length{};
        memcpy(&length, wav.data() + 40, 4);
        assert(length == 12800 && senda_audio(400, 0.25f) == 0);
        assert(wav[46] || wav[47]);
        p->processing();
        p->paste(L"hola", [&](bool sent, bool submittedEnter, wstring) {
          ++completed;
          pasted = sent;
          submitted = submittedEnter;
          p->setBusy(false);
        });
      },
      [&] {
        cancelled = true;
        p->cancel();
        p->setBusy(false);
      },
      [](wstring) { assert(false); });
  assert(p->setHotkey(L"Ctrl + Alt + Space"));
  for (int i = 0; i < 7; i++) {
    enter = i != 0;
    partial = i == 4;
    clipboardBusy = i == 5;
    ctrl = alt = true;
    selected = field;
    pastes = enters = releases = completed = 0;
    pasted = submitted = cancelled = false;
    SetWindowTextW(field, L"");
    fire(VK_SPACE, true);
    fire(VK_SPACE, true);
    pump(i % 2 == 0 ? 100 : 20);
    fire(VK_SPACE, false);
    ctrl = alt = false;
    if (i == 6)
      selected = other;
    pump(50);
    assert(started == i + 1 && stopped == i + 1);
    if (i == 2)
      selected = other;
    if (i == 3) {
      fire(VK_ESCAPE, true);
      fire(VK_ESCAPE, false);
    }
    pump(430);
    assert(completed == (i == 3 ? 0 : 1));
    assert(cancelled == (i == 3));
    assert(!localData);
    assert(pasted == (i < 3));
    assert(submitted == (i == 1));
    assert(enters == (i == 1 ? 1 : 0));
    assert(pastes == (i < 5 ? 1 : 0));
    assert(releases == (partial ? 2 : 0));
    wchar_t text[64]{};
    GetWindowTextW(field, text, 64);
    assert(wstring(text) == (i == 1 ? L"hola\r\n" : i < 4 ? L"hola" : L""));
    assert(GetWindowTextLengthW(other) == 0);
  }
  DestroyWindow(target);
  puts("PASS synthetic hold/release, WAV, Enter once/off, changed field before "
       "and after paste, Escape, partial input and busy clipboard");
}
} // namespace test

int main() {
  SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
  validateCapsule();
  test::simulate();
}
