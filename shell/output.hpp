#pragma once

#include <shell/command.hpp>

#include <condition_variable>
#include <functional>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <utility>

namespace shell {

// What people write for a folder: ~ and names alone are inside the home folder.
inline std::filesystem::path inHome(const std::filesystem::path& home,
                                    const std::filesystem::path& written) {
  auto part = written.begin();
  if (part == written.end() || *part != "~") {
    return home / written; // Only that, if it says everything.
  }
  auto result = home;
  while (++part != written.end()) {
    result /= *part;
  }
  return result;
}

// Between the thread that reads what a command writes, and whoever wants it.
class Output {
public:
  explicit Output(std::function<void()> wake) : wake_{std::move(wake)} {}

  // Waits while nobody takes it, and so does the command. False once it should end.
  bool add(const std::string_view text) {
    // More than what is sent in a second on most networks, so the command seldom waits.
    constexpr std::size_t kMost = 1 << 20;
    {
      std::unique_lock lock{mutex_};
      taken_.wait(lock, [&] { return text_.size() < kMost || isOver_; });
      if (isOver_) {
        return false;
      }
      text_ += text;
    }
    wake_();
    return true;
  }
  void end(Ended ended) {
    {
      const std::scoped_lock lock{mutex_};
      ended_ = std::move(ended);
    }
    wake_();
  }
  // Nobody will take anything any more.
  void leave() {
    {
      const std::scoped_lock lock{mutex_};
      isOver_ = true;
    }
    taken_.notify_one();
  }

  [[nodiscard]] std::string take() {
    std::string text;
    {
      const std::scoped_lock lock{mutex_};
      text = std::exchange(text_, {});
    }
    taken_.notify_one();
    return text;
  }
  [[nodiscard]] std::optional<Ended> ended() const {
    const std::scoped_lock lock{mutex_};
    return text_.empty() ? ended_ : std::nullopt;
  }

private:
  const std::function<void()> wake_;
  mutable std::mutex mutex_; // For all of these.
  std::condition_variable taken_;
  std::string text_;
  std::optional<Ended> ended_;
  bool isOver_{};
};

} // namespace shell
