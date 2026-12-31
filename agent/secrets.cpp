#include "secrets.hpp"

#include "devices.hpp"

#include <shell/command.hpp>

#include <algorithm>
#include <cctype>
#include <chrono>
#include <condition_variable>
#include <string_view>
#include <utility>

namespace agent {
namespace {

using namespace std::chrono_literals;

// Someone may have to unlock it with a finger first.
constexpr auto kPatience = 60s;
// Shorter ones are in too many words, and nobody should have them.
constexpr std::size_t kShortest = 4;

// Only what no shell understands as anything else.
bool isPlain(const std::string_view name) {
  return !name.empty() && name.front() != '-' &&
         std::ranges::all_of(name, [](const unsigned char letter) {
           return std::isalnum(letter) != 0 || letter >= 0x80 ||
                  std::string_view{" ._-/:@"}.find(static_cast<char>(letter)) !=
                      std::string_view::npos;
         });
}

} // namespace

std::string Secrets::get(const std::string& name) {
  if (!get_) {
    throw Problem{"There are no secrets here. Whoever runs kapc-agent has to set where they are."};
  }
  auto secret = get_(name);
  if (secret.size() >= kShortest) {
    const std::scoped_lock lock{mutex_};
    if (std::ranges::find(used_, secret) == used_.end()) {
      used_.push_back(secret);
    }
  }
  return secret;
}

std::string Secrets::hide(std::string text) const {
  const std::scoped_lock lock{mutex_};
  for (const auto& secret : used_) {
    for (auto at = text.find(secret); at != std::string::npos; at = text.find(secret, at)) {
      text.replace(at, secret.size(), "•••");
    }
  }
  return text;
}

bool Secrets::areIn(const std::string& text) const {
  const std::scoped_lock lock{mutex_};
  return std::ranges::any_of(
      used_, [&](const auto& secret) { return text.find(secret) != std::string::npos; });
}

Secrets::Get Secrets::from(const std::string& command) {
  return [command](const std::string& name) {
    if (!isPlain(name)) {
      throw Problem{"This is no name of a secret."};
    }
#ifdef _WIN32
    constexpr const char* kQuiet = "' 2>$null";
#else
    constexpr const char* kQuiet = "' 2>/dev/null"; // An error is no part of the secret.
#endif
    std::mutex mutex;
    std::condition_variable changed;
    bool isNew = false;
    const auto running = shell::start({.command = command + " '" + name + kQuiet}, [&] {
      const std::scoped_lock lock{mutex};
      isNew = true;
      changed.notify_all();
    });
    std::string secret;
    const auto end = std::chrono::steady_clock::now() + kPatience;
    std::optional<shell::Ended> ended;
    while (!(ended = running->ended()) && std::chrono::steady_clock::now() < end) {
      secret += running->take();
      std::unique_lock lock{mutex};
      // Also when it writes nothing, to see that it ended.
      changed.wait_for(lock, 100ms, [&] { return std::exchange(isNew, false); });
    }
    while (secret.ends_with('\n') || secret.ends_with('\r')) {
      secret.pop_back();
    }
    // Nothing that it wrote, because that could be a part of the secret.
    if (!ended || ended->how != shell::Ended::How::exited || ended->code != 0 || secret.empty()) {
      throw Problem{"The secret " + name + " could not be read."};
    }
    return secret;
  };
}

} // namespace agent
