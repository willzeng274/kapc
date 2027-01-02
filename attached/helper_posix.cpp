#include "helper.hpp"

#include <fcntl.h>
#include <poll.h>
#include <spawn.h>
#include <sys/socket.h>
#include <sys/wait.h>
#include <unistd.h>

#include <algorithm>
#include <array>
#include <cerrno>
#include <chrono>
#include <csignal>
#include <cstddef>
#include <cstdint>
#include <mutex>
#include <system_error>
#include <thread>
#include <utility>

#ifdef __APPLE__
#include <mach-o/dyld.h>

#include <climits>
#endif

extern char** environ;

namespace attached {
namespace {

using namespace std::chrono_literals;

// It lifts the fingers and says goodbye, which takes one answer of the device.
constexpr auto kPatience = 2s;
constexpr int kLookEvery = 100;       // Milliseconds.
constexpr std::size_t kRead = 65'536; // What fits into a pipe.

class PosixHelper final : public Helper {
public:
  explicit PosixHelper(OnOutput onOutput) : shared_{std::make_shared<Shared>()} {
    shared_->onOutput = std::move(onOutput);
  }
  ~PosixHelper() override {
    const std::scoped_lock lock{shared_->mutex};
    shared_->onOutput = nullptr;
    shared_->isLeft = true;
    close(shared_->input);
  }
  PosixHelper(const PosixHelper&) = delete;
  PosixHelper& operator=(const PosixHelper&) = delete;

  bool start(const std::filesystem::path& program, const std::vector<std::string>& words) {
    std::array<int, 2> input{};
    std::array<int, 2> output{};
    // Unlike a pipe, this can be written to after the other one is gone.
    if (socketpair(AF_UNIX, SOCK_STREAM, 0, input.data()) != 0) {
      return false;
    }
    if (pipe(output.data()) != 0) {
      close(input[0]);
      close(input[1]);
      return false;
    }
    for (const int each : {input[0], input[1], output[0], output[1]}) {
      fcntl(each, F_SETFD, FD_CLOEXEC);
    }
#ifdef SO_NOSIGPIPE
    constexpr int kOn = 1;
    setsockopt(input[0], SOL_SOCKET, SO_NOSIGPIPE, &kOn, sizeof kOn);
#endif
    posix_spawn_file_actions_t files{};
    posix_spawn_file_actions_init(&files);
    posix_spawn_file_actions_adddup2(&files, input[1], STDIN_FILENO);
    posix_spawn_file_actions_adddup2(&files, output[1], STDOUT_FILENO);
    std::vector<std::string> all{program.string()};
    all.insert(all.end(), words.begin(), words.end());
    std::vector<char*> arguments;
    for (auto& each : all) {
      arguments.push_back(each.data());
    }
    arguments.push_back(nullptr);
    pid_t child{};
    const int error =
        posix_spawn(&child, all.front().c_str(), &files, nullptr, arguments.data(), environ);
    posix_spawn_file_actions_destroy(&files);
    close(input[1]);
    close(output[1]);
    shared_->input = input[0];
    if (error != 0) {
      close(output[0]);
      return false;
    }
    shared_->isRunning = true;
    std::thread{[shared = shared_, child, from = output[0]] {
      follow(*shared, child, from);
    }}.detach();
    return true;
  }

  void tell(const std::string& line) override {
    const auto all = line + "\n";
    const std::scoped_lock lock{shared_->writing};
#ifdef MSG_NOSIGNAL
    constexpr int kHow = MSG_NOSIGNAL;
#else
    constexpr int kHow = 0;
#endif
    for (std::size_t sent = 0; sent < all.size();) {
      const auto done = send(shared_->input, all.data() + sent, all.size() - sent, kHow);
      if (done < 0 && errno != EINTR) {
        return; // It ended, and says so.
      }
      sent += static_cast<std::size_t>(std::max<ssize_t>(done, 0));
    }
  }

  [[nodiscard]] bool isRunning() const override {
    const std::scoped_lock lock{shared_->mutex};
    return shared_->isRunning;
  }

private:
  struct Shared {
    std::mutex mutex;
    std::mutex writing;
    OnOutput onOutput;
    int input{-1};
    bool isLeft{};
    bool isRunning{};
  };

  // Until it ended. This can take longer than anyone wants to wait for it.
  static void follow(Shared& shared, const pid_t child, const int from) {
    std::vector<std::byte> room(kRead);
    auto endAt = std::chrono::steady_clock::time_point::max();
    while (true) {
      pollfd ready{.fd = from, .events = POLLIN, .revents = 0};
      const int found = poll(&ready, 1, kLookEvery);
      const auto now = std::chrono::steady_clock::now();
      if (now >= endAt) {
        kill(child, SIGKILL);
        break;
      }
      const auto size = found > 0 ? read(from, room.data(), room.size()) : -1;
      if (size == 0 || (found > 0 && size < 0 && errno != EINTR)) {
        break;
      }
      const std::scoped_lock lock{shared.mutex};
      if (shared.isLeft && endAt == std::chrono::steady_clock::time_point::max()) {
        endAt = now + kPatience;
      }
      if (size > 0 && shared.onOutput) {
        shared.onOutput({room.begin(), room.begin() + size});
      }
    }
    close(from);
    while (waitpid(child, nullptr, 0) < 0 && errno == EINTR) {
    }
    const std::scoped_lock lock{shared.mutex};
    shared.isRunning = false;
    if (shared.onOutput) {
      shared.onOutput({});
    }
  }

  std::shared_ptr<Shared> shared_;
};

} // namespace

std::unique_ptr<Helper> startHelper(const std::filesystem::path& program,
                                    const std::vector<std::string>& words,
                                    Helper::OnOutput onOutput) {
  auto helper = std::make_unique<PosixHelper>(std::move(onOutput));
  return helper->start(program, words) ? std::move(helper) : nullptr;
}

std::vector<std::filesystem::path> helpers() {
  std::filesystem::path folder;
  std::error_code ignored;
#ifdef __APPLE__
  std::array<char, PATH_MAX> own{};
  auto size = static_cast<std::uint32_t>(own.size());
  if (_NSGetExecutablePath(own.data(), &size) == 0) {
    folder = std::filesystem::path{own.data()}.parent_path().parent_path() / "Helpers";
  }
#else
  folder = std::filesystem::read_symlink("/proc/self/exe", ignored).parent_path().parent_path() /
           "lib/kapc";
#endif
  std::vector<std::filesystem::path> all;
  for (const auto* const name : {"kapc-iphone", "kapc-android"}) {
    if (std::filesystem::exists(folder / name, ignored)) {
      all.push_back(folder / name);
    }
  }
  return all;
}

} // namespace attached
