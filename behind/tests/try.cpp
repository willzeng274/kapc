#include <behind/behind.hpp>
#include <image/image.hpp>

#include <cstdlib>
#include <fstream>
#include <iostream>
#include <string>
#include <vector>

// behind_try <window> picture <file>
// behind_try <window> click <x> <y>        from 0 to 1
// behind_try <window> drag <x> <y> <x> <y>
// behind_try <window> scroll <x> <y> <down>
// behind_try <window> write <text>
// behind_try <window> press <key> ...      numbers of input::Key
int main(const int count, char** const arguments) {
  const std::vector<std::string> given{arguments + 1, arguments + count};
  if (given.size() < 3) {
    std::cerr << "behind_try <window> <what> ...\n";
    return EXIT_FAILURE;
  }
  const auto number = [&](const std::size_t at) { return std::stod(given.at(at)); };
  try {
    const auto hands = behind::Hands::make();
    const auto window = static_cast<std::uint32_t>(std::stoul(given[0]));
    const auto& what = given[1];
    if (what == "picture") {
      const auto picture = image::toImage(hands->picture(window));
      std::ofstream{given[2], std::ios::binary} << picture.jpeg;
      std::cout << picture.size.width << " x " << picture.size.height << '\n';
    } else if (what == "click") {
      hands->click(window, {number(2), number(3)}, input::Button::left, 1);
    } else if (what == "drag") {
      hands->drag(window, {number(2), number(3)}, {number(4), number(5)});
    } else if (what == "scroll") {
      hands->scroll(window, {number(2), number(3)}, 0, std::stoi(given.at(4)));
    } else if (what == "write") {
      hands->write(window, given[2]);
    } else if (what == "press") {
      std::vector<input::Key> keys;
      for (std::size_t at = 2; at < given.size(); ++at) {
        keys.push_back(static_cast<input::Key>(std::stoul(given[at], nullptr, 0)));
      }
      hands->press(window, keys);
    }
  } catch (const elements::Problem& problem) {
    std::cerr << problem.what() << '\n';
    return EXIT_FAILURE;
  }
  return EXIT_SUCCESS;
}
