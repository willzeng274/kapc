#include "requests.hpp"

#include <algorithm>
#include <utility>

namespace kaplet {

using desktop::Permission;
using desktop::State;

Requests::Requests(Needs needs, Ask ask, Write write)
    : needs_{std::move(needs)}, ask_{std::move(ask)}, write_{std::move(write)} {}

void Requests::look(const std::vector<Permission>& wanted) {
  if (wanted.empty()) {
    return;
  }
  const auto needs = needs_();
  for (const auto& need : needs) {
    if (need.state == State::allowed && waiting_.erase(need.permission) > 0) {
      write_(need.name + " is allowed now.");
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

} // namespace kaplet
