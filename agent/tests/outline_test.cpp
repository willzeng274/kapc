#include <outline.hpp>

#include <doctest/doctest.h>

using elements::Element;
using elements::Role;
using elements::Tree;

namespace {

// A window with a form, inside of groups that say nothing.
Tree form() {
  return {.elements = {{.id = 1, .role = Role::window, .name = "Mail"},
                       {.id = 2, .parent = 1, .role = Role::group},
                       {.id = 3, .parent = 2, .role = Role::group},
                       {.id = 4,
                        .parent = 3,
                        .role = Role::field,
                        .name = "To",
                        .value = "Zoë",
                        .isFocused = true,
                        .canFill = true},
                       {.id = 5,
                        .parent = 3,
                        .role = Role::button,
                        .name = "Send",
                        .isEnabled = false,
                        .canPress = true},
                       {.id = 6, .parent = 5, .role = Role::text, .name = "Send"},
                       {.id = 7, .parent = 5, .role = Role::image},
                       {.id = 8, .parent = 1, .role = Role::text, .name = "Two\nlines"}}};
}

} // namespace

TEST_CASE("an outline has only what says something") {
  CHECK(agent::toText(agent::outline(form())) == "1 window Mail\n"
                                                 " 4 field To = Zoë (focused)\n"
                                                 " 5 button Send (disabled)\n"
                                                 " 8 text Two lines\n");
  const Tree letters{
      .elements = {{.id = 1, .role = Role::text, .name = std::string(599, 'x') + "üü"}}};
  const auto text = agent::outline(letters)[0].text;
  CHECK(text.ends_with("x… (603 bytes)"));
}

TEST_CASE("later only what changed") {
  auto tree = form();
  for (std::uint32_t id = 20; id < 60; ++id) {
    tree.elements.push_back({.id = id, .parent = 1, .role = Role::row, .name = "A long message"});
  }
  const auto before = agent::outline(tree);
  CHECK(agent::changes(before, before).empty());
  tree.elements[4].isEnabled = true;
  std::erase_if(tree.elements,
                [](const auto& each) { return each.id == 8 || (each.id >= 30 && each.id < 34); });
  tree.elements.push_back({.id = 70, .parent = 1, .role = Role::button, .name = "Undo"});
  CHECK(agent::changes(before, agent::outline(tree)) == "~ 5 button Send\n"
                                                        "+ 70 button Undo\n"
                                                        "gone: 8, 30-33\n");
  // Another page is shown whole.
  const auto other = agent::outline(form());
  CHECK(agent::changes(before, {{.id = 90, .text = "window Other"}}) == "90 window Other\n");
  CHECK(agent::changes({}, other) == agent::toText(other));
}
