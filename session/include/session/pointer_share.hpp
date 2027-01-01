#pragma once

#include <desktop/pointer.hpp>
#include <net/link.hpp>
#include <video/screen.hpp>

#include <functional>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace session {

// The mouse pointer of a computer that another one sees. Whoever sees it draws it, and not the
// video, so there is always exactly one, and it is never late where someone moves it.
class PointerHost {
public:
  using Look = std::function<std::optional<desktop::Pointer>()>;
  using Where = std::function<std::optional<desktop::PointerPlace>()>;
  using Place = std::pair<double, double>; // On the desktop.

  PointerHost(Look look, Where where) : look_{std::move(look)}, where_{std::move(where)} {}

  void setScreens(std::vector<video::Screen> screens) { screens_ = std::move(screens); }
  // Whether the other computer draws it. An older one only does while it has the mouse.
  [[nodiscard]] bool isDrawnThere() const { return isDrawnThere_; }
  void stop();
  // Tells everything again.
  void startAgain();
  // For what a request for pictures says about it.
  void look(net::ByteView message);

  struct Now {
    bool isWatched{};
    bool isControlled{};
    std::optional<Place> theirs{}; // Where the other computer moved it last.
    net::Time movedAt{net::Time::min()};
    std::uint32_t moves{};         // By the other computer.
    std::optional<Place> others{}; // Where someone else did.
    std::string who{};             // That one.
  };
  // Returns when to call it again.
  [[nodiscard]] net::Time update(const Now& state, net::Link& link, net::Time now);

private:
  void sendShape(const desktop::Pointer& pointer, net::Link& link);

  Look look_;
  Where where_;
  std::vector<video::Screen> screens_;
  bool isDrawnThere_{};
  // What is seen has no pointer, such as a phone. The other computer shows where its mouse is.
  bool isApart_{};
  bool isHidden_{};
  std::optional<desktop::Pointer> shape_; // As the other computer knows it.
  struct Told {
    std::uint32_t screen{};
    std::uint16_t x{};
    std::uint16_t y{};
    bool isHidden{};
    bool isTheirs{};
    bool staysHidden{}; // Although the other computer moved it. Only tells it again.
    std::string who;
    bool operator==(const Told&) const = default;
  };
  void tell(const Told& next, std::uint32_t moves, net::Link& link);
  std::optional<Told> told_;
  std::optional<std::uint32_t> hidAfter_; // So many moves.
  net::Time lookAt_{};
};

// The one of a computer that we see.
struct SeenPointer {
  std::uint32_t screen{};
  double x{}; // From 0 to 1.
  double y{};
  bool isHidden{};
  bool isOurs{};     // It is where we moved it.
  std::string who{}; // Someone else who did, if there is one.
  bool operator==(const SeenPointer&) const = default;
};

class PointerGuest {
public:
  // Before the first picture is asked for.
  void startAgain();
  // Nothing from an older computer. Then it is in the pictures, except while we have the mouse.
  [[nodiscard]] std::optional<SeenPointer> seen(std::uint32_t movesSent) const;
  [[nodiscard]] const std::optional<desktop::Pointer>& shape() const { return shape_; }
  void forgetShape() { shape_.reset(); }
  bool on(net::ByteView message);

private:
  std::optional<desktop::Pointer> shape_;
  std::optional<SeenPointer> seen_;
  std::uint32_t moves_{};
  std::optional<std::uint32_t> hidAfter_; // So many moves.
};

} // namespace session
