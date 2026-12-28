#include <elements/elements.hpp>

namespace elements {

std::string_view nameOf(const Role role) {
  switch (role) {
  case Role::other:
    break;
  case Role::group:
    return "group";
  case Role::window:
    return "window";
  case Role::button:
    return "button";
  case Role::checkBox:
    return "checkbox";
  case Role::radioButton:
    return "radio";
  case Role::field:
    return "field";
  case Role::password:
    return "password";
  case Role::text:
    return "text";
  case Role::heading:
    return "heading";
  case Role::link:
    return "link";
  case Role::image:
    return "image";
  case Role::list:
    return "list";
  case Role::row:
    return "row";
  case Role::cell:
    return "cell";
  case Role::table:
    return "table";
  case Role::tab:
    return "tab";
  case Role::menu:
    return "menu";
  case Role::menuItem:
    return "menuitem";
  case Role::choice:
    return "choice";
  case Role::slider:
    return "slider";
  case Role::toolbar:
    return "toolbar";
  case Role::web:
    return "page";
  }
  return "other";
}

} // namespace elements
