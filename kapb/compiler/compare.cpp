#include "compare.hpp"

#include <algorithm>

namespace kapb::compiler {
namespace {

using Problems = std::vector<std::string>;

void compareEnum(const Enum& before, const Enum& after, Problems& problems) {
  if (before.base != after.base) {
    problems.push_back("enum " + before.name + " is now a " + after.base);
  }
  for (const auto& value : before.values) {
    const auto now = std::ranges::find(after.values, value.name, &Enum::Value::name);
    if (now == after.values.end()) {
      problems.push_back(before.name + "." + value.name + " is gone");
    } else if (now->number != value.number) {
      problems.push_back(before.name + "." + value.name + " has another number");
    }
  }
}

void compareFields(const std::string& owner, const std::vector<Field>& before,
                   const std::vector<Field>& after, Problems& problems) {
  for (std::size_t at = 0; at < before.size(); ++at) {
    if (at >= after.size() || after[at].name != before[at].name) {
      problems.push_back(owner + "." + before[at].name + " is gone or has moved");
      return;
    }
    if (after[at].added != before[at].added) {
      problems.push_back(owner + "." + before[at].name +
                         (before[at].added ? " is no longer \"added\""
                                           : " was there from the start, so it is not \"added\""));
    }
    if (after[at].type != before[at].type) {
      problems.push_back(owner + "." + before[at].name + " has another type or limit");
    }
  }
  for (std::size_t at = before.size(); at < after.size(); ++at) {
    if (!after[at].added) {
      problems.push_back(owner + "." + after[at].name + " is new, so it has to be \"added\"");
    }
  }
}

template <typename Item>
const Item* findNamed(const std::vector<Item>& items, const std::string& name) {
  const auto found = std::ranges::find(items, name, &Item::name);
  return found == items.end() ? nullptr : &*found;
}

} // namespace

std::vector<std::string> findBreakingChanges(const Schema& before, const Schema& after) {
  Problems problems;
  if (before.number != after.number) {
    problems.push_back("the schema has another number");
  }
  for (const auto& item : before.enums) {
    if (const auto* now = findNamed(after.enums, item.name)) {
      compareEnum(item, *now, problems);
    } else {
      problems.push_back("enum " + item.name + " is gone");
    }
  }
  for (const auto& item : before.structs) {
    const auto* now = findNamed(after.structs, item.name);
    if (now == nullptr) {
      problems.push_back("struct " + item.name + " is gone");
      continue;
    }
    compareFields(item.name, item.fields, now->fields, problems);
  }
  for (const auto& message : before.messages) {
    const auto* now = findNamed(after.messages, message.name);
    if (now == nullptr) {
      problems.push_back("message " + message.name + " is gone");
      continue;
    }
    if (now->number != message.number) {
      problems.push_back("message " + message.name + " has another number");
    }
    compareFields(message.name, message.fields, now->fields, problems);
  }
  return problems;
}

} // namespace kapb::compiler
