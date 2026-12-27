#include <requests.hpp>

#include <doctest/doctest.h>

#include <algorithm>
#include <map>
#include <string>
#include <vector>

using desktop::Permission;
using desktop::State;

namespace {

// A system with a user who allows things.
struct System {
  std::map<Permission, State> states{{Permission::seeScreen, State::missing},
                                     {Permission::useInput, State::missing}};
  std::vector<Permission> asked;
  std::vector<std::string> lines;
  bool isOptional{};
  app::Requests requests{[this] {
                           std::vector<desktop::Need> needs;
                           for (const auto& [permission, state] : states) {
                             needs.push_back({.permission = permission,
                                              .state = state,
                                              .name = "It",
                                              .why = "Because",
                                              .help = "Do this.",
                                              .isOptional = isOptional});
                           }
                           return needs;
                         },
                         [this](const auto permission) { asked.push_back(permission); },
                         [this](const std::string& line) { lines.push_back(line); }};
};

const std::vector kBoth{Permission::seeScreen, Permission::useInput};

} // namespace

TEST_CASE("the system is not asked for anything that nobody needs") {
  System system;
  system.requests.look({});
  CHECK(system.asked.empty());
  system.requests.look({Permission::useInput});
  CHECK(system.asked == std::vector{Permission::useInput});
}

TEST_CASE("the system is asked for one thing at a time, and once") {
  System system;
  system.requests.look(kBoth);
  system.requests.look(kBoth);
  CHECK(system.asked == std::vector{Permission::seeScreen});
  CHECK(system.requests.isWaiting());
  system.states[Permission::seeScreen] = State::allowed;
  system.requests.look(kBoth);
  CHECK(system.asked == std::vector{Permission::seeScreen, Permission::useInput});
  CHECK(std::ranges::count(system.lines, "It is allowed now.") == 1);
  system.states[Permission::useInput] = State::allowed;
  system.requests.look(kBoth);
  CHECK(!system.requests.isWaiting());
}

TEST_CASE("what cannot be allowed is only explained") {
  System system;
  system.states = {{Permission::seeScreen, State::impossible},
                   {Permission::useInput, State::impossible}};
  system.requests.look(kBoth);
  system.requests.look(kBoth);
  CHECK(system.asked.empty());
  CHECK(system.lines.size() == 2);
}

TEST_CASE("nothing waits for what is optional") {
  System system;
  system.isOptional = true;
  system.requests.look(kBoth);
  CHECK(system.lines.size() == 2);
  CHECK(!system.requests.isWaiting());
}

TEST_CASE("what the user takes back is not asked for again") {
  System system;
  system.states = {{Permission::seeScreen, State::allowed}, {Permission::useInput, State::allowed}};
  system.requests.look(kBoth);
  CHECK(system.lines.empty());
  system.states = {{Permission::seeScreen, State::missing}, {Permission::useInput, State::missing}};
  system.requests.look(kBoth);
  system.requests.look(kBoth);
  CHECK(system.asked.empty());
  CHECK(system.lines == std::vector<std::string>(2, "It is not allowed any more. Do this."));
}

TEST_CASE("a question about one thing does not take back another") {
  System system;
  system.states[Permission::seeScreen] = State::allowed;
  system.requests.look(kBoth);
  CHECK(system.asked == std::vector{Permission::useInput});
  system.states[Permission::seeScreen] = State::missing;
  system.requests.look(kBoth);
  system.states[Permission::seeScreen] = State::allowed;
  system.states[Permission::useInput] = State::allowed;
  system.requests.look(kBoth);
  CHECK(std::ranges::count(system.lines, "It is not allowed any more. Do this.") == 0);
}
