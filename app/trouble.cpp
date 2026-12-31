#include "trouble.hpp"

#include <algorithm>

namespace app {
namespace {

using namespace std::chrono_literals;

// The other computer sends something twice a second while it is used.
constexpr auto kQuiet = 1500ms;
// Less than this does not carry a large screen in motion.
constexpr int kNarrow = 2000;
// From here on people notice that the mouse is late.
constexpr auto kLate = 250ms;
constexpr auto kLasts = 1s; // A short one is over before anyone has read it.
constexpr auto kStays = 2s; // Long enough to read it.

int rounded(const int number, const int step) {
  return std::max((number + step / 2) / step, 1) * step;
}

Trouble troubleOf(const TroubleWatch::Signs& signs) {
  using What = Trouble::What;
  if (signs.quiet >= kQuiet) {
    return {.what = What::silent};
  }
  if (signs.kilobits > 0 && signs.kilobits < kNarrow) {
    return {.what = What::narrow, .amount = rounded(signs.kilobits, 100)};
  }
  if (signs.late >= kLate) {
    const auto time = std::chrono::duration_cast<std::chrono::milliseconds>(signs.late);
    return {.what = What::late, .amount = rounded(static_cast<int>(time.count()), 50)};
  }
  return {};
}

} // namespace

Trouble TroubleWatch::look(const Signs& signs, const net::Time now) {
  const auto trouble = troubleOf(signs);
  if (trouble.what == Trouble::What::none) {
    since_.reset();
    if (now - lastAt_ >= kStays) {
      shown_ = {};
    }
    return shown_;
  }
  since_ = since_.value_or(now);
  lastAt_ = now;
  if (trouble.what == Trouble::What::silent || shown_.what != Trouble::What::none ||
      now - *since_ >= kLasts) {
    shown_ = trouble;
  }
  return shown_;
}

} // namespace app
