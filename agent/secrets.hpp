#pragma once

#include <functional>
#include <mutex>
#include <set>
#include <string>
#include <utility>
#include <vector>

namespace agent {

// Passwords and the like. A model only gives their names, and never reads what they are.
class Secrets {
public:
  // Gives the secret with that name, or throws a Problem.
  using Get = std::function<std::string(const std::string& name)>;
  // Those in anywhere may go into fields where everyone can read them.
  explicit Secrets(Get get = {}, std::set<std::string> anywhere = {})
      : get_{std::move(get)}, anywhere_{std::move(anywhere)} {}

  [[nodiscard]] std::string get(const std::string& name);
  [[nodiscard]] bool mayGoAnywhere(const std::string& name) const {
    return anywhere_.contains(name);
  }
  // Puts dots in the place of every one that was used so far.
  [[nodiscard]] std::string hide(std::string text) const;
  // Whether one of them can be read in it.
  [[nodiscard]] bool areIn(const std::string& text) const;

  // Runs a command with the name after it, such as: op read. The secret is what it writes.
  [[nodiscard]] static Get from(const std::string& command);

private:
  const Get get_;
  const std::set<std::string> anywhere_;
  mutable std::mutex mutex_;
  std::vector<std::string> used_;
};

} // namespace agent
