#include <session/elements_guest.hpp>

#include "send.hpp"

#include <algorithm>
#include <cmath>
#include <string_view>
#include <utility>

namespace session {
namespace {

// Cuts one text after the other from the front.
class Texts {
public:
  explicit Texts(const std::string_view all) : rest_{all} {}
  std::string take(const std::size_t size) {
    const auto text = rest_.substr(0, size);
    rest_.remove_prefix(text.size());
    return std::string{text};
  }

private:
  std::string_view rest_;
};

elements::Place toPlace(const auto& at) {
  return {at.left, at.top, static_cast<int>(at.width), static_cast<int>(at.height)};
}

} // namespace

std::uint32_t ElementsGuest::askWindows(net::Link& link) {
  send(AskWindows{.number = ++number_}, net::Stream::input, link);
  return number_;
}

std::uint32_t ElementsGuest::askElements(const std::uint32_t window,
                                         const std::chrono::milliseconds calm,
                                         const std::chrono::milliseconds most, net::Link& link) {
  send(AskElements{.number = ++number_,
                   .window = window,
                   .calm = static_cast<std::uint32_t>(calm.count()),
                   .most = static_cast<std::uint32_t>(most.count())},
       net::Stream::input, link);
  return number_;
}

std::uint32_t ElementsGuest::await(const Wanted& wanted, net::Link& link) {
  send(AwaitElement{.number = ++number_,
                    .window = wanted.window,
                    .role =
                        static_cast<std::uint8_t>(wanted.role ? static_cast<int>(*wanted.role) : 0),
                    .gone = wanted.isGone,
                    .steady = static_cast<std::uint32_t>(wanted.steady.count()),
                    .most = static_cast<std::uint32_t>(wanted.most.count()),
                    .app = wanted.app,
                    .name = wanted.name},
       net::Stream::input, link);
  return number_;
}

std::uint32_t ElementsGuest::type(const std::uint32_t window, const std::uint32_t element,
                                  const std::string& text, const bool isSecret, net::Link& link) {
  send(ActOn{.number = ++number_,
             .window = window,
             .element = element,
             .what = isSecret ? What::secret : What::type,
             .text = text},
       net::Stream::input, link);
  return number_;
}

std::uint32_t ElementsGuest::act(const std::uint32_t window, const std::uint32_t element,
                                 const elements::Act what, const std::string& text,
                                 net::Link& link) {
  send(ActOn{.number = ++number_,
             .window = window,
             .element = element,
             .what = static_cast<What>(what),
             .text = text},
       net::Stream::input, link);
  return number_;
}

std::uint32_t ElementsGuest::askPicture(const std::uint32_t window, net::Link& link) {
  send(AskPicture{.number = ++number_, .window = window}, net::Stream::input, link);
  return number_;
}

std::uint32_t ElementsGuest::use(const std::uint32_t window, const Use& what, net::Link& link) {
  UseWindow message{.number = ++number_, .window = window};
  const auto scaled = [](const double part) {
    constexpr double kWhole = 65536; // As places are sent.
    return static_cast<std::uint32_t>(std::lround(std::clamp(part, 0.0, 1.0) * kWhole));
  };
  const auto place = [&](const behind::Place& at) {
    message.x = scaled(at.x);
    message.y = scaled(at.y);
  };
  std::vector<Stroke> keys; // Until it is sent.
  if (const auto* const click = std::get_if<Click>(&what)) {
    message.what = InWindow::click;
    message.button = static_cast<std::uint8_t>(click->button);
    message.times = static_cast<std::uint8_t>(click->times);
    place(click->at);
  } else if (const auto* const drag = std::get_if<Drag>(&what)) {
    message.what = InWindow::drag;
    place(drag->from);
    message.toX = scaled(drag->to.x);
    message.toY = scaled(drag->to.y);
  } else if (const auto* const scrolling = std::get_if<Scrolling>(&what)) {
    message.what = InWindow::scroll;
    message.right = scrolling->right;
    message.down = scrolling->down;
    place(scrolling->at);
  } else if (const auto* const point = std::get_if<Point>(&what)) {
    message.what = InWindow::point;
    place(point->at);
  } else if (const auto* const pressed = std::get_if<Keys>(&what)) {
    message.what = InWindow::press;
    for (const auto key : *pressed) {
      keys.push_back({.key = key});
    }
    message.keys = keys;
  } else if (const auto* const text = std::get_if<std::string>(&what)) {
    message.what = InWindow::write;
    message.text = *text;
  } else if (const auto* const open = std::get_if<Open>(&what)) {
    message.what = InWindow::open;
    message.text = open->app;
    message.with = open->what;
  } else {
    message.what = InWindow::front;
  }
  send(message, net::Stream::input, link);
  return number_;
}

std::optional<ElementsGuest::Answer> ElementsGuest::on(const net::ByteView message) {
  if (const auto acted = kapb::decode<Acted>(message)) {
    return Answer{acted->number, Outcome{std::string{acted->why}, acted->taken}};
  }
  if (const auto awaited = kapb::decode<session::Awaited>(message)) {
    return Answer{awaited->number, Awaited{.happened = awaited->happened,
                                           .window = awaited->window,
                                           .element = awaited->element}};
  }
  if (const auto told = kapb::decode<WindowPicture>(message)) {
    return Answer{
        told->number,
        image::Image{.jpeg = {reinterpret_cast<const char*>(told->jpeg.data()), told->jpeg.size()},
                     .size = {static_cast<int>(told->width), static_cast<int>(told->height)}}};
  }
  if (const auto told = kapb::decode<Windows>(message)) {
    std::vector<elements::Window> windows;
    Texts texts{told->texts};
    for (const auto each : told->windows) {
      auto app = texts.take(each.app);
      auto title = texts.take(each.title);
      windows.push_back({.id = each.id,
                         .app = std::move(app),
                         .title = std::move(title),
                         .place = toPlace(each),
                         .isFront = each.front != 0});
    }
    return Answer{told->number, std::move(windows)};
  }
  if (const auto told = kapb::decode<Elements>(message)) {
    elements::Tree tree{.elements = {}, .isWhole = told->whole};
    Texts texts{told->texts};
    for (const auto each : told->elements) {
      auto name = texts.take(each.name);
      auto value = texts.take(each.value);
      constexpr auto kLast = static_cast<std::uint8_t>(elements::Role::web);
      // A newer kapc can know others.
      const auto role = each.role >= 1 && each.role <= kLast
                            ? static_cast<elements::Role>(each.role)
                            : elements::Role::other;
      tree.elements.push_back({.id = each.id,
                               .parent = each.parent,
                               .role = role,
                               .name = std::move(name),
                               .value = std::move(value),
                               .place = toPlace(each),
                               .isEnabled = (each.flags & 1U) != 0,
                               .isFocused = (each.flags & 2U) != 0,
                               .isSelected = (each.flags & 4U) != 0,
                               .canPress = (each.flags & 8U) != 0,
                               .canFill = (each.flags & 16U) != 0});
    }
    return Answer{told->number, std::move(tree)};
  }
  return std::nullopt;
}

} // namespace session
