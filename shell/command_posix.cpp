#include "output.hpp"

#include <fcntl.h>
#include <poll.h>
#include <pwd.h>
#include <spawn.h>
#include <sys/wait.h>
#include <unistd.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cerrno>
#include <chrono>
#include <csignal>
#include <cstring>
#include <system_error>
#include <thread>
#include <vector>

#ifdef __APPLE__
#include <mach-o/dyld.h>

#include <climits>
#endif

extern char** environ;

#ifdef __APPLE__
// Not in a header, but Chromium and others use it too.
extern "C" int responsibility_spawnattrs_setdisclaim(posix_spawnattr_t* attributes, int disclaim);
#endif

namespace shell {
namespace {

using namespace std::chrono_literals;

// Enough to save something.
constexpr auto kPatience = 3s;
constexpr auto kLookEvery = 50ms;       // Nobody notices this much.
constexpr std::size_t kInPipe = 65'536; // What fits, on macOS and Linux.

struct Person {
  std::string shell{"/bin/sh"};
  std::string home{"/"};
};

// Whoever this program runs as. What the environment says can be from someone else.
Person person() {
  // What Linux and macOS suggest is less.
  constexpr std::size_t kRoom = 16'384;
  std::array<char, kRoom> room;
  passwd entry{};
  passwd* found = nullptr;
  Person result;
  if (getpwuid_r(getuid(), &entry, room.data(), room.size(), &found) == 0 && found != nullptr) {
    if (*found->pw_shell != '\0' && access(found->pw_shell, X_OK) == 0) {
      result.shell = found->pw_shell;
    }
    result.home = found->pw_dir;
  }
  return result;
}

#ifdef __APPLE__
namespace fs = std::filesystem;

// The app that runs commands comes inside of this one. But there macOS takes both for the same,
// and commands could see the screen because kapc may. So a copy of it is used, which has a name
// and rights of its own. Empty if that did not work.
fs::path placeHelper(const fs::path& home) {
  const fs::path app{"kapc-commands.app"};
  std::array<char, PATH_MAX> own{};
  auto size = static_cast<std::uint32_t>(own.size());
  if (_NSGetExecutablePath(own.data(), &size) != 0) {
    return {};
  }
  const auto from = fs::path{own.data()}.parent_path().parent_path() / "Helpers" / app;
  const auto folder = home / "Library" / "Application Support" / "kapc";
  auto draft = folder / app;
  draft += ".new";
  std::error_code error;
  fs::create_directories(folder, error);
  fs::remove_all(draft, error);
  fs::copy(from, draft, fs::copy_options::recursive | fs::copy_options::copy_symlinks, error);
  if (error) {
    return {};
  }
  // Never written over, because macOS ends programs whose file changed.
  fs::remove_all(folder / app, error);
  fs::rename(draft, folder / app, error);
  return error ? fs::path{} : folder / app / "Contents" / "MacOS" / "kapc-commands";
}
#endif

// What runs the shell, if something has to. Each version places its own once.
std::string helper([[maybe_unused]] const std::string& home) {
#ifdef __APPLE__
  static const auto placed = placeHelper(home);
  return placed.string();
#else
  return {};
#endif
}

class PosixCommand final : public Command {
public:
  PosixCommand(const Wish& wish, std::function<void()> wake) : output_{std::move(wake)} {
    if (const auto problem = begin(wish); !problem.empty()) {
      output_.end({.how = Ended::How::notStarted, .why = problem});
    }
  }
  ~PosixCommand() override {
    output_.leave();
    isStopping_ = true;
    if (reader_.joinable()) {
      reader_.join();
    }
  }

  void stop() override { isStopping_ = true; }
  [[nodiscard]] std::string take() override { return output_.take(); }
  [[nodiscard]] std::optional<Ended> ended() override { return output_.ended(); }

private:
  // Returns why it did not work.
  std::string begin(const Wish& wish) {
    if (geteuid() == 0) {
      return "Commands do not run as root.";
    }
    const auto who = person();
    const auto folder = inHome(who.home, wish.folder);
    std::error_code ignored;
    if (!std::filesystem::is_directory(folder, ignored)) {
      return "There is no folder " + folder.string() + ".";
    }
    std::array<int, 2> pipe{};
    if (::pipe(pipe.data()) != 0) {
      return std::strerror(errno);
    }
    // Others that start at the same moment must not keep it open.
    fcntl(pipe[0], F_SETFD, FD_CLOEXEC);
    fcntl(pipe[1], F_SETFD, FD_CLOEXEC);

    posix_spawn_file_actions_t files;
    posix_spawn_file_actions_init(&files);
#pragma GCC diagnostic push // The new name is only in macOS 26.
#pragma GCC diagnostic ignored "-Wdeprecated-declarations"
    posix_spawn_file_actions_addchdir_np(&files, folder.c_str());
#pragma GCC diagnostic pop
    posix_spawn_file_actions_addopen(&files, STDIN_FILENO, "/dev/null", O_RDONLY, 0);
    posix_spawn_file_actions_adddup2(&files, pipe[1], STDOUT_FILENO);
    posix_spawn_file_actions_adddup2(&files, pipe[1], STDERR_FILENO);
    posix_spawnattr_t how;
    posix_spawnattr_init(&how);
    sigset_t signals;
    sigemptyset(&signals);
    posix_spawnattr_setsigmask(&how, &signals);
    sigaddset(&signals, SIGPIPE);
    posix_spawnattr_setsigdefault(&how, &signals);
    // A group of its own, so that all of it can be stopped.
    int flags = POSIX_SPAWN_SETSID | POSIX_SPAWN_SETSIGMASK | POSIX_SPAWN_SETSIGDEF;
#ifdef __APPLE__
    flags |= POSIX_SPAWN_CLOEXEC_DEFAULT;
    // Otherwise it could do whatever macOS allows this program, such as see the screen.
    responsibility_spawnattrs_setdisclaim(&how, 1);
#endif
    posix_spawnattr_setflags(&how, static_cast<short>(flags));

    // A login shell, so that it finds the same programs as in a terminal.
    std::vector<std::string> words{who.shell, "-l", "-c", wish.command};
    if (const auto between = helper(who.home); !between.empty()) {
      words.insert(words.begin(), between);
    }
    std::vector<char*> arguments;
    for (auto& word : words) {
      arguments.push_back(word.data());
    }
    arguments.push_back(nullptr);
    const int problem = posix_spawn(&child_, arguments[0], &files, &how, arguments.data(), environ);
    posix_spawnattr_destroy(&how);
    posix_spawn_file_actions_destroy(&files);
    close(pipe[1]);
    if (problem != 0) {
      close(pipe[0]);
      return std::strerror(problem);
    }
    reader_ = std::thread{[this, from = pipe[0]] { read(from); }};
    return {};
  }

  void read(const int from) {
    std::optional<std::chrono::steady_clock::time_point> killAt;
    int status = 0;
    bool hasEnded = false;
    auto left = kInPipe; // To read after the end.
    for (bool isOpen = true; isOpen || !hasEnded;) {
      if (isStopping_ && !hasEnded) {
        const auto now = std::chrono::steady_clock::now();
        if (!killAt) {
          killAt = now + kPatience;
          kill(-child_, SIGTERM);
        } else if (now >= *killAt) {
          kill(-child_, SIGKILL);
        }
      }
      // Something that left its group may keep the output open. That is not waited for.
      pollfd waiting{from, POLLIN, 0};
      const auto patience =
          static_cast<int>(std::chrono::milliseconds{hasEnded ? 0ms : kLookEvery}.count());
      if (isOpen && poll(&waiting, 1, patience) > 0) {
        std::array<char, 16'384> part;
        const auto size = ::read(from, part.data(), part.size());
        isOpen = size > 0;
        if (hasEnded && isOpen) {
          left -= std::min(left, static_cast<std::size_t>(size));
          isOpen = left > 0;
        }
        if (size > 0 && !output_.add({part.data(), static_cast<std::size_t>(size)})) {
          isStopping_ = true;
        }
      } else if (hasEnded) {
        isOpen = false;
      } else if (!isOpen) {
        std::this_thread::sleep_for(kLookEvery);
      }
      hasEnded = hasEnded || end(status);
    }
    close(from);
    if (killAt) {
      return output_.end({.how = Ended::How::stopped});
    }
    constexpr int kSignals = 128; // As shells do.
    output_.end({.how = Ended::How::exited,
                 .code = WIFSIGNALED(status) ? kSignals + WTERMSIG(status) : WEXITSTATUS(status)});
  }

  // Whether it is over. Then so is whatever it left running, because nobody could stop that later.
  bool end(int& status) const {
    siginfo_t info{};
    if (waitid(P_PID, static_cast<id_t>(child_), &info, WEXITED | WNOHANG | WNOWAIT) != 0 ||
        info.si_pid != child_) {
      return false;
    }
    kill(-child_, SIGKILL); // Before anything else can get its number.
    return waitpid(child_, &status, 0) == child_;
  }

  Output output_;
  std::atomic<bool> isStopping_{};
  pid_t child_{-1};
  std::thread reader_; // Last, because it uses the others.
};

} // namespace

std::unique_ptr<Command> start(const Wish& wish, std::function<void()> wake) {
  return std::make_unique<PosixCommand>(wish, std::move(wake));
}

} // namespace shell
