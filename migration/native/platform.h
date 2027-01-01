#pragma once
#include <functional>
#include <memory>
#include <string>
#include <vector>
#include <windows.h>

namespace senda {
// Construct and use on the application's STA message-loop thread.
class Platform {
public:
  using Action = std::function<void()>;
  using Message = std::function<void(std::wstring)>;
  using Delivery =
      std::function<void(bool pasted, bool enter, std::wstring status)>;
  Platform(HWND owner, Action pressed, Action released, Action cancelled,
           Message error);
  ~Platform();
  static bool validHotkey(std::wstring gesture);
  bool setHotkey(std::wstring gesture);
  void enableHotkey(bool enabled);
  void setBusy(bool busy);
  void setEnglish(bool english);
  void setGlass(bool glass);
  static std::vector<std::wstring> microphones(); // indices 0+, -1 for default
  bool start(int microphone, bool enter);
  std::vector<unsigned char> stop(); // WAV, mono PCM16 16 kHz
  void cancel();
  void processing();
  void result(std::wstring label, std::wstring detail);
  void paste(const std::wstring &text, Delivery done);
  void correct(const std::wstring &text, Message replaced);

private:
  struct Impl;
  std::unique_ptr<Impl> p;
};
} // namespace senda
