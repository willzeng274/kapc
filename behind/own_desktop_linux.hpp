#pragma once

#include "sway_linux.hpp"

#include <string>

namespace behind {

// A desktop for programs that use this computer, which nobody sees. It starts with the first
// use, and ends with this program. Needs Sway to be installed, but not to be used.
class OwnDesktop {
public:
  // Throws an elements::Problem if there is none.
  static OwnDesktop& shared();
  ~OwnDesktop();
  OwnDesktop(const OwnDesktop&) = delete;
  OwnDesktop& operator=(const OwnDesktop&) = delete;

  // Whether shared already started one.
  [[nodiscard]] static bool isRunning();
  [[nodiscard]] const SwayAddress& address() const { return address_; }

private:
  OwnDesktop();
  std::string folder_;
  int process_{};
  SwayAddress address_;
};

// What a person would type to start the app, from what it is called in menus. With something to
// open if that is not empty. Throws a Problem if there is no such app.
[[nodiscard]] std::string commandFor(const std::string& app, const std::string& what);

} // namespace behind
