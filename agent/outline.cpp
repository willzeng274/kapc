#include "outline.hpp"

#include <algorithm>
#include <map>
#include <string_view>
#include <unordered_map>

namespace agent {
namespace {

using elements::Element;
using elements::Role;

// Of one name or value. Whoever wants more can look at the picture, or copy it.
constexpr std::size_t kLongest = 600;

std::string shortened(const std::string& text) {
  std::string result;
  for (const char letter : text.substr(0, kLongest)) {
    result += letter == '\n' || letter == '\r' || letter == '\t' ? ' ' : letter;
  }
  if (text.size() > kLongest) {
    while (!result.empty() && (static_cast<unsigned char>(result.back()) & 0xC0) == 0x80) {
      result.pop_back(); // Not in the middle of a letter.
    }
    result.pop_back();
    result += "… (" + std::to_string(text.size()) + " bytes)";
  }
  return result;
}

bool saysSomething(const Element& element) {
  switch (element.role) {
  case Role::group:
  case Role::other:
  case Role::image:
  case Role::toolbar:
  case Role::cell:
    return !element.name.empty() || element.canPress || element.canFill;
  case Role::text:
  case Role::heading:
    return !element.name.empty() || !element.value.empty();
  default:
    return true;
  }
}

std::string describe(const Element& element) {
  std::string text{elements::nameOf(element.role)};
  if (!element.name.empty()) {
    text += " " + shortened(element.name);
  }
  if (!element.value.empty() && element.value != element.name) {
    text += " = " + shortened(element.value);
  }
  std::string how;
  const auto add = [&](const bool is, const std::string_view word) {
    if (is) {
      how.append(how.empty() ? "" : ", ").append(word);
    }
  };
  add(element.isFocused, "focused");
  add(element.isSelected, "selected");
  add(!element.isEnabled, "disabled");
  return how.empty() ? text : text + " (" + how + ")";
}

// Like 3-7, 9
std::string toRanges(const std::vector<std::uint32_t>& ids) {
  std::string text;
  for (std::size_t at = 0; at < ids.size();) {
    auto end = at;
    while (end + 1 < ids.size() && ids[end + 1] == ids[end] + 1) {
      ++end;
    }
    text += (text.empty() ? "" : ", ") + std::to_string(ids[at]);
    if (end > at) {
      text += "-" + std::to_string(ids[end]);
    }
    at = end + 1;
  }
  return text;
}

std::string toText(const Line& line) {
  return std::string(static_cast<std::size_t>(line.depth), ' ') + std::to_string(line.id) + " " +
         line.text + "\n";
}

} // namespace

std::vector<Line> outline(const elements::Tree& tree) {
  // For each element, the one that is shown in its place.
  struct Shown {
    int depth{-1};
    std::string_view name{};
  };
  std::unordered_map<std::uint32_t, Shown> shown;
  std::vector<Line> lines;
  for (const auto& element : tree.elements) {
    const auto above = shown[element.parent];
    const bool repeats = (element.role == Role::text || element.role == Role::image) &&
                         !element.canPress && element.name == above.name;
    if (repeats || !saysSomething(element)) {
      shown[element.id] = above;
      continue;
    }
    shown[element.id] = {.depth = above.depth + 1, .name = element.name};
    lines.push_back({.id = element.id, .depth = above.depth + 1, .text = describe(element)});
  }
  return lines;
}

std::string toText(const std::vector<Line>& lines) {
  std::string text;
  for (const auto& line : lines) {
    text += toText(line);
  }
  return text;
}

std::string changes(const std::vector<Line>& before, const std::vector<Line>& now) {
  std::map<std::uint32_t, const Line*> gone;
  for (const auto& line : before) {
    gone[line.id] = &line;
  }
  std::string text;
  for (const auto& line : now) {
    const auto old = gone.extract(line.id);
    if (!old || old.mapped()->text != line.text) {
      text += (old ? "~" : "+") + toText(line);
    }
  }
  std::vector<std::uint32_t> ids;
  std::ranges::transform(gone, std::back_inserter(ids),
                         [](const auto& each) { return each.first; });
  if (!ids.empty()) {
    text += "gone: " + toRanges(ids) + "\n";
  }
  auto all = toText(now);
  constexpr double kNotMuchLonger = 1.3; // Without marks it is easier to read.
  return static_cast<double>(text.size()) * kNotMuchLonger < static_cast<double>(all.size())
             ? text
             : std::move(all);
}

} // namespace agent
