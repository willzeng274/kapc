#include "requests.hpp"

#include <algorithm>
#include <utility>

namespace app {

using desktop::Permission;
using desktop::State;

std::vector<Permission> neededFor(const View& view, const bool early) {
  const auto may = [&](bool session::May::* const what) {
    return std::ranges::any_of(view.computers, [&](const auto& computer) {
      const auto* const known = view.settings.find(computer.key);
      return known != nullptr && known->may.*what &&
             (computer.theirs == session::Access::allowed || (early && known->withoutAsking));
    });
  };
  std::vector needed{Permission::localNetwork}; // Nothing else works without.
  if (may(&session::May::screen)) {
    needed.push_back(Permission::seeScreen);
  }
  if (may(&session::May::mouse) || may(&session::May::keys)) {
    needed.insert(needed.end(), {Permission::useInput, Permission::administrators});
  }
  return needed;
}

bool isQuiet(const View& view) {
  const auto& call = view.call;
  return !call.isIn && !call.ringing && call.calling.empty() &&
         std::ranges::none_of(view.computers, [](const auto& computer) {
           using session::Access;
           return computer.use || computer.theirs == Access::asked ||
                  computer.theirs == Access::allowed || !computer.commands.empty() ||
                  !computer.openPorts.empty() ||
                  std::ranges::any_of(computer.files, [](const auto& file) {
                    return file.state == session::FileState::moving;
                  });
         });
}

Requests::Requests(Needs needs, Ask ask, Write write)
    : needs_{std::move(needs)}, ask_{std::move(ask)}, write_{std::move(write)} {}

void Requests::look(const std::vector<Permission>& wanted) {
  if (wanted.empty()) {
    return;
  }
  const auto needs = needs_();
  for (const auto& need : needs) {
    if (need.state == State::allowed) {
      if (waiting_.erase(need.permission) > 0) {
        write_(need.name + " is allowed now.");
      }
      allowed_.insert(need.permission);
    } else if (waiting_.empty() && allowed_.erase(need.permission) > 0) {
      // Whoever takes it back does not want to be asked at once. While something is asked for,
      // Wayland takes back the rest until there is an answer.
      told_.insert(need.permission);
      write_(need.name + " is not allowed any more. " + need.help);
    }
  }
  for (const auto permission : wanted) {
    const auto found = std::ranges::find(needs, permission, &desktop::Need::permission);
    if (found == needs.end() || found->state == State::allowed || told_.contains(permission)) {
      continue;
    }
    const auto& need = *found;
    if (need.state == State::missing && !need.isOptional) {
      if (!waiting_.empty()) {
        continue;
      }
      waiting_.insert(permission);
    }
    told_.insert(permission);
    write_("Not allowed yet: " + need.name + ". " + need.why + ". " + need.help);
    if (need.state == State::missing) {
      ask_(permission);
    }
  }
}

} // namespace app
