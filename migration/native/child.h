#pragma once
#include "common.h"

constexpr UINT received = WM_APP + 41;
struct Packet {
  bool worker;
  unsigned generation;
  J content;
};
// Messages only wake the UI thread. Never trust a pointer passed in a window
// message.
inline mutex incomingLock;
inline deque<Packet> incoming;
struct Handle {
  HANDLE h = nullptr;
  ~Handle() { close(); }
  void close() {
    if (h && h != INVALID_HANDLE_VALUE)
      CloseHandle(h);
    h = nullptr;
  }
  Handle() = default;
  Handle(const Handle &) = delete;
};
struct Child {
  Handle process, read, write, job;
  thread reader, writer;
  mutex mu;
  condition_variable cv;
  deque<Bytes> pending;
  bool closing = false;
  bool worker;
  unsigned generation;
  Child(HWND window, bool backend, unsigned gen, const fs::path &profile)
      : worker(backend), generation(gen) {
    SECURITY_ATTRIBUTES sa{sizeof(sa), nullptr, TRUE};
    Handle input, output, errors;
    require(CreatePipe(&input.h, &write.h, &sa, 65536) &&
            CreatePipe(&read.h, &output.h, &sa, 65536));
    require(SetHandleInformation(write.h, HANDLE_FLAG_INHERIT, 0) &&
            SetHandleInformation(read.h, HANDLE_FLAG_INHERIT, 0));
    errors.h =
        CreateFileW(L"NUL", GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE,
                    &sa, OPEN_EXISTING, 0, nullptr);
    auto path = exe().parent_path() /
                (worker ? L"engine\\Senda.Worker.exe" : L"senda-ui.exe");
    wstring line = L"\"" + path.wstring() + L"\"";
    if (worker)
      line += L" --data-directory \"" + profile.wstring() + L"\"";
    STARTUPINFOW si{sizeof(si)};
    si.dwFlags = STARTF_USESTDHANDLES;
    si.hStdInput = input.h;
    si.hStdOutput = output.h;
    si.hStdError = errors.h;
    job.h = CreateJobObjectW(nullptr, nullptr);
    JOBOBJECT_EXTENDED_LIMIT_INFORMATION limit{};
    limit.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
    require(SetInformationJobObject(job.h, JobObjectExtendedLimitInformation,
                                    &limit, sizeof(limit)));
    PROCESS_INFORMATION pi{};
    require(CreateProcessW(path.c_str(), line.data(), nullptr, nullptr, TRUE,
                           CREATE_NO_WINDOW | CREATE_SUSPENDED, nullptr,
                           path.parent_path().c_str(), &si, &pi),
            "Cannot launch Senda component");
    process.h = pi.hProcess;
    Handle start;
    start.h = pi.hThread;
    if (!AssignProcessToJobObject(job.h, process.h) ||
        ResumeThread(start.h) == DWORD(-1)) {
      TerminateProcess(process.h, 1);
      throw runtime_error("Cannot start child");
    }
    reader = thread([this, window] {
      auto notify = [&](J value) {
        lock_guard lock(incomingLock);
        incoming.push_back({worker, generation, move(value)});
        if (!PostMessageW(window, received, 0, 0))
          incoming.pop_back();
      };
      try {
        if (worker) {
          auto exact = [&](void *dst, DWORD left) {
            while (left) {
              DWORD n = 0;
              require(ReadFile(read.h, dst, left, &n, nullptr) && n);
              left -= n;
              dst = (char *)dst + n;
            }
          };
          for (;;) {
            uint32_t len;
            exact(&len, 4);
            require(len >= 2 && len <= 65536);
            string body(len, 0);
            exact(body.data(), len);
            auto j = J::parse(body);
            require(j.at("version") == 1);
            notify(move(j));
          }
        } else {
          char buf[4096];
          string line;
          DWORD n;
          while (ReadFile(read.h, buf, sizeof(buf), &n, nullptr) && n) {
            for (DWORD i = 0; i < n; ++i) {
              if (buf[i] == '\n') {
                if (!line.empty() && line.front() == '{')
                  notify(J::parse(line));
                line.clear();
              } else {
                require(line.size() < 65536);
                line += buf[i];
              }
            }
          }
        }
      } catch (...) {
      }
      notify(nullptr);
    });
    writer = thread([this] {
      while (true) {
        unique_lock lock(mu);
        cv.wait(lock, [&] { return closing || !pending.empty(); });
        if (closing)
          return;
        auto frame = move(pending.front());
        pending.pop_front();
        lock.unlock();
        size_t pos = 0;
        while (pos < frame.size()) {
          DWORD n = 0;
          if (!WriteFile(write.h, frame.data() + pos, DWORD(frame.size() - pos),
                         &n, nullptr) ||
              !n) {
            TerminateProcess(process.h, 2);
            break;
          }
          pos += n;
        }
        SecureZeroMemory(frame.data(), frame.size());
      }
    });
  }
  void send(J data, Bytes audio = {}) {
    if (worker) {
      data["version"] = 1;
      data["audioBytes"] = audio.size();
    }
    auto header = data.dump();
    uint32_t n = uint32_t(header.size());
    require(!worker || n <= 65536);
    Bytes frame;
    frame.reserve(n + 4 + audio.size());
    if (worker) {
      frame.resize(4);
      memcpy(frame.data(), &n, 4);
    }
    frame.insert(frame.end(), header.begin(), header.end());
    if (!worker)
      frame.push_back('\n');
    if (!audio.empty()) {
      frame.insert(frame.end(), audio.begin(), audio.end());
      SecureZeroMemory(audio.data(), audio.size());
    }
    lock_guard lock(mu);
    require(pending.size() < 32, "Child not responding");
    pending.push_back(move(frame));
    cv.notify_one();
  }
  ~Child() {
    {
      lock_guard lock(mu);
      closing = true;
      cv.notify_one();
    }
    job.close();
    if (writer.joinable())
      writer.join();
    if (reader.joinable())
      reader.join();
    for (auto &frame : pending)
      SecureZeroMemory(frame.data(), frame.size());
  }
};
