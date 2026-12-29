#pragma once

#include "node.hpp"

#include <desktop/permission.hpp>

#include <functional>
#include <set>
#include <string>
#include <vector>

namespace app {

// What the system has to allow for those who use this computer now, the most important
// first. With early, also for those who may do it at any time.
[[nodiscard]] std::vector<desktop::Permission> neededFor(const View& view, bool early);
// Whether this program could start again without disturbing anyone.
[[nodiscard]] bool isQuiet(const View& view);

// Asks the system for what other computers may do here, once it is needed, and for one
// thing at a time. Otherwise someone finds several windows on top of each other.
class Requests {
public:
  using Needs = std::function<std::vector<desktop::Need>()>;
  using Ask = std::function<void(desktop::Permission)>;
  using Write = std::function<void(const std::string& line)>;
  Requests(Needs needs, Ask ask, Write write);

  // Call it from time to time, because systems do not tell when someone allowed something.
  // The most important one first.
  void look(const std::vector<desktop::Permission>& wanted);
  // What it asked for and waits for.
  [[nodiscard]] bool isWaiting() const { return !waiting_.empty(); }
  [[nodiscard]] bool isWaitingFor(const desktop::Permission permission) const {
    return waiting_.contains(permission);
  }

private:
  Needs needs_;
  Ask ask_;
  Write write_;
  std::set<desktop::Permission> told_;
  std::set<desktop::Permission> allowed_;
  std::set<desktop::Permission> waiting_; // One at most.
};

} // namespace app
