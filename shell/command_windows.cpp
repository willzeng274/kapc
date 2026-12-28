#include "output.hpp"

#include <windows.h>

#include <array>
#include <atomic>
#include <cstdlib>
#include <system_error>
#include <thread>
#include <vector>

namespace shell {
namespace {

// Closes itself.
class Handle {
public:
  explicit Handle(const HANDLE handle = nullptr) : handle_{handle} {}
  ~Handle() { close(); }
  Handle(const Handle&) = delete;
  Handle& operator=(const Handle&) = delete;
  void close() {
    if (handle_ != nullptr) {
      CloseHandle(handle_);
      handle_ = nullptr;
    }
  }
  HANDLE* fill() { return &handle_; }
  [[nodiscard]] HANDLE get() const { return handle_; }

private:
  HANDLE handle_;
};

std::wstring toWide(const std::string& text) {
  const auto size =
      MultiByteToWideChar(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), nullptr, 0);
  std::wstring wide(static_cast<std::size_t>(size), L'\0');
  MultiByteToWideChar(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), wide.data(), size);
  return wide;
}

std::string lastProblem() {
  return std::system_category().message(static_cast<int>(GetLastError()));
}

// PowerShell takes this without any rules about quotes: UTF-16 in base 64.
std::wstring encoded(const std::string& command) {
  constexpr std::wstring_view kDigits =
      L"ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
  const auto wide = toWide("$ProgressPreference='SilentlyContinue';"
                           "[Console]::OutputEncoding=[Text.Encoding]::UTF8;" +
                           command + "\nexit $LASTEXITCODE");
  std::vector<unsigned> bytes;
  for (const auto each : wide) {
    bytes.push_back(static_cast<unsigned>(each) & 0xFF);
    bytes.push_back(static_cast<unsigned>(each) >> 8 & 0xFF);
  }
  std::wstring text;
  for (std::size_t at = 0; at < bytes.size(); at += 3) {
    const auto byte = [&](const std::size_t place) {
      return at + place < bytes.size() ? bytes[at + place] : 0U;
    };
    const auto group = byte(0) << 16 | byte(1) << 8 | byte(2);
    text += kDigits[group >> 18];
    text += kDigits[group >> 12 & 0x3F];
    text += at + 1 < bytes.size() ? kDigits[group >> 6 & 0x3F] : L'=';
    text += at + 2 < bytes.size() ? kDigits[group & 0x3F] : L'=';
  }
  return text;
}

// kapc runs as administrator to use every window. A command does not have to, so it gets the
// other half of the same person's rights. False if there is no such half.
bool withoutAdministrator(Handle& token) {
  Handle own;
  TOKEN_ELEVATION elevation{};
  DWORD size = 0;
  if (OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY | TOKEN_DUPLICATE, own.fill()) == FALSE ||
      GetTokenInformation(own.get(), TokenElevation, &elevation, sizeof(elevation), &size) ==
          FALSE) {
    return false;
  }
  if (elevation.TokenIsElevated == 0) {
    return true; // Nothing to take away.
  }
  TOKEN_LINKED_TOKEN linked{};
  if (GetTokenInformation(own.get(), TokenLinkedToken, &linked, sizeof(linked), &size) == FALSE) {
    return false;
  }
  const Handle half{linked.LinkedToken};
  return DuplicateTokenEx(half.get(), MAXIMUM_ALLOWED, nullptr, SecurityImpersonation, TokenPrimary,
                          token.fill()) != FALSE;
}

class WindowsCommand final : public Command {
public:
  WindowsCommand(const Wish& wish, std::function<void()> wake) : output_{std::move(wake)} {
    if (const auto problem = begin(wish); !problem.empty()) {
      output_.end({.how = Ended::How::notStarted, .why = problem});
    }
  }
  ~WindowsCommand() override {
    output_.leave();
    stop();
    if (reader_.joinable()) {
      reader_.join();
    }
  }

  void stop() override {
    if (job_.get() != nullptr && !isStopping_.exchange(true)) {
      TerminateJobObject(job_.get(), 1); // There is nothing gentler for a program without a window.
    }
  }
  [[nodiscard]] std::string take() override { return output_.take(); }
  [[nodiscard]] std::optional<Ended> ended() override { return output_.ended(); }

private:
  // Returns why it did not work.
  std::string begin(const Wish& wish) {
    Handle token;
    if (!withoutAdministrator(token)) {
      return "Commands do not run as administrator, and this person has no other rights.";
    }
    const char* const home = std::getenv("USERPROFILE");
    const auto folder = inHome(home == nullptr ? "" : home, wish.folder);
    std::error_code ignored;
    if (!std::filesystem::is_directory(folder, ignored)) {
      return "There is no folder " + folder.string() + ".";
    }
    SECURITY_ATTRIBUTES inherited{sizeof(inherited), nullptr, TRUE};
    Handle to;
    CreatePipe(from_.fill(), to.fill(), &inherited, 0);
    SetHandleInformation(from_.get(), HANDLE_FLAG_INHERIT, 0);
    const Handle nothing{CreateFileW(L"NUL", GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE,
                                     &inherited, OPEN_EXISTING, 0, nullptr)};
    STARTUPINFOW look{};
    look.cb = sizeof(look);
    look.dwFlags = STARTF_USESTDHANDLES;
    look.hStdInput = nothing.get();
    look.hStdOutput = to.get();
    look.hStdError = to.get();
    std::wstring line = L"powershell.exe -NoLogo -NoProfile -NonInteractive -EncodedCommand " +
                        encoded(wish.command);
    constexpr DWORD kHow = CREATE_NO_WINDOW | CREATE_SUSPENDED | CREATE_UNICODE_ENVIRONMENT;
    PROCESS_INFORMATION made{};
    const auto isMade = token.get() == nullptr
                            ? CreateProcessW(nullptr, line.data(), nullptr, nullptr, TRUE, kHow,
                                             nullptr, folder.c_str(), &look, &made)
                            : CreateProcessWithTokenW(token.get(), 0, nullptr, line.data(), kHow,
                                                      nullptr, folder.c_str(), &look, &made);
    if (isMade == FALSE) {
      return lastProblem();
    }
    // Everything that it starts is in here too, and ends with it.
    *job_.fill() = CreateJobObjectW(nullptr, nullptr);
    JOBOBJECT_EXTENDED_LIMIT_INFORMATION limits{};
    limits.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
    SetInformationJobObject(job_.get(), JobObjectExtendedLimitInformation, &limits, sizeof(limits));
    AssignProcessToJobObject(job_.get(), made.hProcess);
    ResumeThread(made.hThread);
    CloseHandle(made.hThread);
    *process_.fill() = made.hProcess;
    reader_ = std::thread{[this] { read(); }};
    return {};
  }

  void read() {
    constexpr DWORD kLookEvery = 20; // Milliseconds
    for (bool hasEnded = false;;) {
      DWORD waiting = 0;
      if (PeekNamedPipe(from_.get(), nullptr, 0, nullptr, &waiting, nullptr) == FALSE) {
        break;
      }
      if (waiting > 0) {
        std::array<char, 16'384> part;
        DWORD size = 0;
        if (ReadFile(from_.get(), part.data(), static_cast<DWORD>(part.size()), &size, nullptr) ==
                FALSE ||
            !output_.add({part.data(), size})) {
          break;
        }
      } else if (hasEnded) {
        break;
      } else {
        hasEnded = WaitForSingleObject(process_.get(), kLookEvery) == WAIT_OBJECT_0;
      }
    }
    WaitForSingleObject(process_.get(), INFINITE);
    DWORD code = 0;
    GetExitCodeProcess(process_.get(), &code);
    output_.end(isStopping_ ? Ended{.how = Ended::How::stopped}
                            : Ended{.how = Ended::How::exited, .code = static_cast<int>(code)});
  }

  Output output_;
  Handle job_;
  Handle process_;
  Handle from_;
  std::atomic<bool> isStopping_{};
  std::thread reader_; // Last, because it uses the others.
};

} // namespace

std::unique_ptr<Command> start(const Wish& wish, std::function<void()> wake) {
  return std::make_unique<WindowsCommand>(wish, std::move(wake));
}

} // namespace shell
