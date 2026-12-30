#include <behind/behind.hpp>
#include <image/image.hpp>

#include <algorithm>
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>
#include <thread>
#include <vector>

// Uses windows behind others, as its input says, line by line. A window is a part of its title or
// the name of its app. Places are from 0 to 1.
//
//   open <app> [what]
//   windows
//   picture <window> <file>
//   click <window> <x> <y>
//   point <window> <x> <y>
//   drag <window> <x> <y> <x> <y>
//   scroll <window> <x> <y> <down>
//   write <window> <text>
//   press <window> <key> ...            numbers of input::Key
//   sleep <milliseconds>
namespace {

elements::Window find(elements::Reader& reader, const std::string& name) {
  const auto windows = reader.windows();
  const auto found = std::ranges::find_if(windows, [&](const auto& each) {
    return (each.app + ": " + each.title).find(name) != std::string::npos;
  });
  if (found == windows.end()) {
    throw elements::Problem{"there is no window " + name};
  }
  return *found;
}

void run(std::istringstream& line, elements::Reader& reader, behind::Hands& hands) {
  std::string what;
  std::string name;
  line >> what >> name;
  const auto number = [&] {
    double value{};
    line >> value;
    return value;
  };
  const auto place = [&] {
    const double x = number();
    return behind::Place{x, number()};
  };
  const auto rest = [&] {
    std::string text;
    std::getline(line >> std::ws, text);
    return text;
  };
  if (what == "windows") {
    for (const auto& each : reader.windows()) {
      std::cout << each.id << (each.isFront ? " * " : "   ") << each.app << ": " << each.title
                << " " << each.place.width << "x" << each.place.height << '\n';
    }
  } else if (what == "open") {
    hands.open(name, rest());
  } else if (what == "sleep") {
    std::this_thread::sleep_for(std::chrono::milliseconds{std::stoi(name)});
  } else if (const auto window = find(reader, name); what == "picture") {
    const auto picture = image::toImage(hands.picture(window));
    std::ofstream{rest(), std::ios::binary} << picture.jpeg;
    std::cout << picture.size.width << " x " << picture.size.height << '\n';
  } else if (what == "click") {
    hands.click(window, place(), input::Button::left, 1);
  } else if (what == "point") {
    hands.point(window, place());
  } else if (what == "drag") {
    const auto from = place();
    hands.drag(window, from, place());
  } else if (what == "scroll") {
    const auto at = place();
    hands.scroll(window, at, 0, static_cast<int>(number()));
  } else if (what == "write") {
    hands.write(window, rest());
  } else if (what == "press") {
    std::vector<input::Key> keys;
    for (std::string key; line >> key;) {
      keys.push_back(static_cast<input::Key>(std::stoul(key, nullptr, 0)));
    }
    hands.press(window, keys);
  } else {
    throw elements::Problem{"nobody knows " + what};
  }
}

} // namespace

int main() {
  const auto reader = elements::Reader::make();
  const auto hands = behind::Hands::make();
  for (std::string line; std::getline(std::cin, line);) {
    std::cout << "> " << line << std::endl;
    try {
      std::istringstream words{line};
      run(words, *reader, *hands);
    } catch (const elements::Problem& problem) {
      std::cout << "  " << problem.what() << '\n';
    }
  }
  return EXIT_SUCCESS;
}
