#pragma once
#include "platform.h"
#include "senda.h"
#include <algorithm>
#include <atomic>
#include <commdlg.h>
#include <condition_variable>
#include <ctime>
#include <deque>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iomanip>
#include <json.hpp>
#include <memory>
#include <mutex>
#include <shellapi.h>
#include <shlobj.h>
#include <sstream>
#include <thread>
#include <vector>
#include <wincrypt.h>
#include <windows.h>
#pragma comment(lib, "crypt32.lib")
#pragma comment(lib, "shell32.lib")
#pragma comment(lib, "ole32.lib")
#pragma comment(lib, "advapi32.lib")
#pragma comment(lib, "comdlg32.lib")
#pragma comment(lib, "user32.lib")
#pragma comment(lib, "gdi32.lib")

using namespace std;
using J = nlohmann::json;
namespace fs = std::filesystem;
using Bytes = vector<unsigned char>;

inline void require(bool valid, const char *error = "Invalid data") {
  if (!valid)
    throw runtime_error(error);
}
inline int checked(int result) {
  require(!blood_last_trap_code(), "Blood runtime trap");
  return result;
}
inline string u8(const wstring &text) {
  if (text.empty())
    return {};
  int size =
      WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, text.data(),
                          int(text.size()), nullptr, 0, nullptr, nullptr);
  require(size > 0);
  string out(size, 0);
  WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, text.data(),
                      int(text.size()), out.data(), size, nullptr, nullptr);
  return out;
}
inline wstring wide(const string &text) {
  if (text.empty())
    return {};
  int size = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, text.data(),
                                 int(text.size()), nullptr, 0);
  require(size > 0);
  wstring out(size, 0);
  MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, text.data(),
                      int(text.size()), out.data(), size);
  return out;
}
inline string uid() {
  GUID id;
  require(SUCCEEDED(CoCreateGuid(&id)));
  wchar_t buf[40];
  StringFromGUID2(id, buf, 40);
  return u8(wstring(buf + 1, 36));
}
inline string number(double x, int places = 1) {
  ostringstream s;
  s << fixed << setprecision(places) << x;
  return s.str();
}
inline fs::path exe() {
  wchar_t path[32768];
  require(GetModuleFileNameW(nullptr, path, 32768) > 0);
  return path;
}
inline bool same(const fs::path &a, const fs::path &b) {
  return _wcsicmp(a.c_str(), b.c_str()) == 0;
}
inline bool plain(const fs::path &path) {
  DWORD attrs = GetFileAttributesW(path.c_str());
  return attrs != INVALID_FILE_ATTRIBUTES &&
         !(attrs & FILE_ATTRIBUTE_REPARSE_POINT);
}
inline void atomicWrite(const fs::path &file, const string &bytes) {
  auto tmp = file;
  tmp += L"." + wide(uid()) + L".tmp";
  try {
    ofstream out(tmp, ios::binary);
    out.exceptions(ios::badbit | ios::failbit);
    out.write(bytes.data(), bytes.size());
    out.close();
    require(MoveFileExW(tmp.c_str(), file.c_str(),
                        MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH),
            "Cannot save data");
  } catch (...) {
    DeleteFileW(tmp.c_str());
    throw;
  }
}
inline string readFile(const fs::path &file,
                       size_t maxBytes = 64 * 1024 * 1024) {
  require(plain(file));
  auto size = fs::file_size(file);
  require(size <= maxBytes);
  string contents(size, 0);
  ifstream input(file, ios::binary);
  input.exceptions(ios::badbit | ios::failbit);
  input.read(contents.data(), size);
  return contents;
}
inline string dpapi(const string &bytes, bool encrypt) {
  DATA_BLOB input{DWORD(bytes.size()), (BYTE *)bytes.data()}, output{};
  require(encrypt
              ? CryptProtectData(&input, nullptr, nullptr, nullptr, nullptr,
                                 CRYPTPROTECT_UI_FORBIDDEN, &output)
              : CryptUnprotectData(&input, nullptr, nullptr, nullptr, nullptr,
                                   CRYPTPROTECT_UI_FORBIDDEN, &output),
          "History unavailable");
  string result((char *)output.pbData, output.cbData);
  SecureZeroMemory(output.pbData, output.cbData);
  LocalFree(output.pbData);
  return result;
}
inline string isoDate(time_t value) {
  tm t{};
  gmtime_s(&t, &value);
  char out[32];
  strftime(out, sizeof(out), "%Y-%m-%dT%H:%M:%SZ", &t);
  return out;
}
inline time_t parseDate(const string &value) {
  tm t{};
  istringstream s(value);
  s >> get_time(&t, "%Y-%m-%dT%H:%M:%S");
  require(!s.fail());
  auto offset = value.find_first_of("+-", 19);
  int delta = 0;
  if (offset != string::npos)
    delta = (stoi(value.substr(offset + 1, 2)) * 60 +
             stoi(value.substr(offset + 4, 2))) *
            60 * (value[offset] == '+' ? 1 : -1);
  return _mkgmtime64(&t) - delta;
}
inline string localDate(const string &value) {
  auto ts = parseDate(value);
  tm t{};
  localtime_s(&t, &ts);
  char out[32];
  strftime(out, sizeof(out), "%Y-%m-%d   %H:%M", &t);
  return out;
}
inline bool clipboard(HWND owner, const string &text) {
  if (text.empty())
    return false;
  auto w = wide(text);
  auto bytes = (w.size() + 1) * sizeof(wchar_t);
  HGLOBAL data = GlobalAlloc(GMEM_MOVEABLE, bytes);
  if (!data)
    return false;
  auto p = GlobalLock(data);
  if (!p) {
    GlobalFree(data);
    return false;
  }
  memcpy(p, w.c_str(), bytes);
  GlobalUnlock(data);
  bool ok = false;
  if (OpenClipboard(owner)) {
    ok = EmptyClipboard() && SetClipboardData(CF_UNICODETEXT, data);
    CloseClipboard();
  }
  if (!ok)
    GlobalFree(data);
  return ok;
}
inline void startup(bool enable) {
  HKEY key;
  require(RegCreateKeyExW(HKEY_CURRENT_USER,
                          L"Software\\Microsoft\\Windows\\CurrentVersion\\Run",
                          0, nullptr, 0, KEY_SET_VALUE, nullptr, &key,
                          nullptr) == ERROR_SUCCESS);
  auto cmd = L"\"" + exe().wstring() + L"\" --background";
  auto status =
      enable ? RegSetValueExW(key, L"Senda", 0, REG_SZ, (BYTE *)cmd.c_str(),
                              DWORD((cmd.size() + 1) * 2))
             : RegDeleteValueW(key, L"Senda");
  RegCloseKey(key);
  require(status == ERROR_SUCCESS ||
          (!enable && status == ERROR_FILE_NOT_FOUND));
}
