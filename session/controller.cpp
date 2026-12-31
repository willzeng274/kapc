#include <session/controller.hpp>

#include "send.hpp"

#include <algorithm>
#include <cmath>
#include <vector>

namespace session {
namespace {

constexpr double kWhole = 65536; // One more than the largest place in Move.
constexpr double kMillion = 1e6;
constexpr double kPart = 256;             // Of a unit, as in MoveBy.
constexpr std::size_t kMostAtOnce = 1000; // Bytes of text in one message.

std::uint16_t scaled(const double place) {
  return static_cast<std::uint16_t>(std::clamp(place * kWhole, 0.0, kWhole - 1));
}

} // namespace

void Controller::take(net::Link& link) {
  allowed_.reset();
  moves_ = 0;
  place_.reset();
  right_ = 0;
  down_ = 0;
  send(TakeControl{}, net::Stream::input, link);
}

void Controller::stop(net::Link& link) {
  allowed_.reset();
  moves_ = 0;
  place_.reset();
  right_ = 0;
  down_ = 0;
  send(StopControl{}, net::Stream::input, link);
}

void Controller::move(const Place& place, net::Link& link) {
  place_ = place;
  update(link);
}

void Controller::moveBy(const double right, const double down, net::Link& link) {
  sendPlace(link);
  right_ += right;
  down_ += down;
  update(link);
}

void Controller::sendMove(net::Link& link) {
  sendPlace(link);
  const auto right = std::lround(right_ * kPart);
  const auto down = std::lround(down_ * kPart);
  if (right != 0 || down != 0) {
    ++sent_;
    ++moves_;
    send(MoveBy{.right = static_cast<std::int32_t>(right), .down = static_cast<std::int32_t>(down)},
         net::Stream::input, link);
  }
  right_ = 0;
  down_ = 0;
}

void Controller::sendPlace(net::Link& link) {
  if (const auto place = std::exchange(place_, std::nullopt)) {
    ++sent_;
    ++moves_;
    send(Move{.screen = place->screen, .x = scaled(place->x), .y = scaled(place->y)},
         net::Stream::input, link);
  }
}

void Controller::button(const input::Button button, const bool down, const int clicks,
                        net::Link& link) {
  ++sent_;
  sendMove(link); // It has to be in the right place.
  send(Press{.button = static_cast<Button>(button),
             .down = down,
             .clicks = static_cast<std::uint8_t>(clicks)},
       net::Stream::input, link);
}

void Controller::key(const input::Key key, const bool down, net::Link& link) {
  ++sent_;
  sendMove(link);
  send(Type{.key = key, .down = down}, net::Stream::input, link);
}

void Controller::setLocks(const input::Locks& locks, net::Link& link) {
  send(Locks{.caps = locks.caps, .num = locks.num}, net::Stream::input, link);
}

void Controller::write(const std::string& text, net::Link& link) {
  ++sent_;
  sendMove(link);
  for (std::size_t at = 0; at < text.size();) {
    auto end = std::min(at + kMostAtOnce, text.size());
    while (end < text.size() && (static_cast<unsigned char>(text[end]) & 0xC0) == 0x80) {
      --end; // Not in the middle of a letter.
    }
    send(Write{.text = text.substr(at, end - at)}, net::Stream::input, link);
    at = end;
  }
}

void Controller::scroll(const int right, const int down, const bool smooth, net::Link& link) {
  ++sent_;
  sendMove(link);
  send(Scroll{.right = right, .down = down, .smooth = smooth}, net::Stream::input, link);
}

void Controller::pinch(const input::Phase phase, const double larger, net::Link& link) {
  sendMove(link);
  send(Pinch{.phase = static_cast<Phase>(phase),
             .larger = static_cast<std::int32_t>(std::lround(larger * kMillion))},
       net::Stream::input, link);
}

void Controller::swipe(const input::SwipeMove& move, net::Link& link) {
  constexpr double kMostSpeed = 1000; // Nobody is that fast, and it still fits.
  sendMove(link);
  send(Swipe{.phase = static_cast<Phase>(move.phase),
             .vertical = move.isVertical,
             .way = static_cast<std::int32_t>(
                 std::lround(std::clamp(move.way, -kMostSpeed, kMostSpeed) * kMillion)),
             .speed = static_cast<std::int32_t>(
                 std::lround(std::clamp(move.speed, -kMostSpeed, kMostSpeed) * kMillion))},
       net::Stream::input, link);
}

bool Controller::on(const net::ByteView message, net::Link& link) {
  if (const auto check = kapb::decode<CheckInput>(message)) {
    // A coalesced move also belongs before the reply.
    sendMove(link);
    send(InputAlive{.sequence = check->sequence}, net::Stream::input, link);
    return true;
  }
  if (const auto clicks = kapb::decode<ClicksLeftOut>(message)) {
    clicksLeftOut_ += clicks->count;
    return true;
  }
  if (const auto controlled = kapb::decode<Controlled>(message)) {
    allowed_ = controlled->allowed;
    mayUseMouse_ = controlled->mouse.value_or(true);
    mayUseKeys_ = controlled->keys.value_or(true);
    return true;
  }
  return false;
}

void Controller::update(net::Link& link) {
  if (link.unsent(net::Stream::input) == 0) {
    sendMove(link);
  }
}

} // namespace session
