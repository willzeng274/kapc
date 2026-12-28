#pragma once

#include <filesystem>
#include <functional>
#include <memory>
#include <optional>
#include <string>

namespace shell {

struct Wish {
  std::string command;
  std::filesystem::path folder{}; // The home folder if empty.
};

struct Ended {
  enum class How { exited, stopped, notStarted };
  How how{};
  int code{};        // Only if it exited.
  std::string why{}; // Only if it did not start.
  bool operator==(const Ended&) const = default;
};

// A command in the shell of whoever is signed in, with everything it starts. It gets no
// input. Ends with this.
class Command {
public:
  virtual ~Command() = default;
  // Asks it to end, and makes it soon after.
  virtual void stop() = 0;
  // What it wrote since the last call, errors too.
  [[nodiscard]] virtual std::string take() = 0;
  // Nothing while it goes on, or while there is something to take.
  [[nodiscard]] virtual std::optional<Ended> ended() = 0;
};

// Never as root or as an administrator. wake is called on another thread, when there is
// something new.
using Start = std::function<std::unique_ptr<Command>(const Wish&, std::function<void()> wake)>;
[[nodiscard]] std::unique_ptr<Command> start(const Wish& wish, std::function<void()> wake);

} // namespace shell
