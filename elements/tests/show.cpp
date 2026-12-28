#include <elements/elements.hpp>

#include <chrono>
#include <cstdlib>
#include <iostream>
#include <map>
#include <string>

// elements_show                        lists the windows
// elements_show <window>               what is in one
// elements_show <window> <act> <name> [text]  does something with the first of that name
int main(const int count, char** const arguments) {
  using namespace elements;
  const auto reader = Reader::make();
  try {
    const auto windows = reader->windows();
    if (count < 2) {
      for (const auto& window : windows) {
        std::cout << window.id << (window.isFront ? " * " : "   ") << window.app << ": "
                  << window.title << " " << window.place.width << "x" << window.place.height
                  << '\n';
      }
      return EXIT_SUCCESS;
    }
    const auto window = static_cast<std::uint32_t>(std::stoul(arguments[1]));
    const auto start = std::chrono::steady_clock::now();
    const auto tree = reader->read(window);
    const std::chrono::duration<double, std::milli> took = std::chrono::steady_clock::now() - start;
    std::map<std::uint32_t, int> depth;
    for (const auto& each : tree.elements) {
      depth[each.id] = each.parent == 0 ? 0 : depth[each.parent] + 1;
      if (count < 4) {
        std::cout << std::string(static_cast<std::size_t>(depth[each.id]), ' ') << each.id << ' '
                  << nameOf(each.role) << " \"" << each.name << "\" = \"" << each.value << "\""
                  << (each.canPress ? " press" : "") << (each.canFill ? " fill" : "")
                  << (each.isSelected ? " selected" : "") << (each.isFocused ? " focused" : "")
                  << (each.isEnabled ? "" : " disabled") << '\n';
      } else if (each.name == arguments[3] || std::to_string(each.id) == arguments[3]) {
        reader->act(window, each.id, static_cast<Act>(std::stoi(arguments[2])),
                    count > 4 ? arguments[4] : "");
        std::cout << "done with " << each.id << '\n';
        return EXIT_SUCCESS;
      }
    }
    std::cout << tree.elements.size() << " elements in " << took.count() << " ms\n";
  } catch (const Problem& problem) {
    std::cerr << problem.what() << '\n';
    return EXIT_FAILURE;
  }
  return EXIT_SUCCESS;
}
