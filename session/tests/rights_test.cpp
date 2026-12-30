#include <doctest/doctest.h>
#include <session/rights.hpp>

#include <array>
#include <vector>

using session::Access;
using session::Right;
using session::Rights;
using session::rightsOf;
using session::Standing;

namespace {

constexpr std::array kAll{&Rights::screen, &Rights::mouse, &Rights::keys, &Rights::clipboard,
                          &Rights::voice,  &Rights::look,  &Rights::act};

std::vector<Standing> everyStanding() {
  std::vector<Standing> result;
  for (const auto access : {Access::none, Access::asked, Access::allowed, Access::refused}) {
    for (unsigned bits = 0; bits < 1U << 7U; ++bits) {
      const auto bit = [&](const unsigned number) { return (bits >> number & 1U) != 0; };
      result.push_back(
          {.access = access,
           .may = {.screen = bit(0), .mouse = bit(1), .keys = bit(2), .clipboard = bit(3)},
           .pause = {.byUs = bit(4), .byThem = bit(5)},
           .keepsInput = bit(6)});
    }
  }
  return result;
}

} // namespace

TEST_CASE("nobody can do more here than they were allowed to, whatever else is going on") {
  for (const auto& standing : everyStanding()) {
    const auto rights = rightsOf(standing);
    for (const auto right : kAll) {
      if (standing.access != Access::allowed) {
        CHECK(rights.*right == Right::no);
      }
      if (standing.pause.isOn()) {
        CHECK(rights.*right != Right::yes);
      }
    }
    CHECK((standing.may.screen || (rights.screen == Right::no && rights.look == Right::no)));
    CHECK((standing.may.mouse || rights.mouse == Right::no));
    CHECK((standing.may.keys || rights.keys == Right::no));
    CHECK((standing.may.clipboard || rights.clipboard == Right::no));
    if (standing.keepsInput) {
      CHECK(rights.mouse == Right::no);
      CHECK(rights.keys == Right::no);
      CHECK(rights.act == Right::no);
    }
    // Programs can do nothing in a window that they could not do by hand.
    if (rights.act == Right::yes) {
      CHECK(rights.screen == Right::yes);
      CHECK(rights.mouse == Right::yes);
      CHECK(rights.keys == Right::yes);
    }
  }
}

TEST_CASE("taking something away never gives anything") {
  const auto isMore = [](const Standing& after, const Standing& before) {
    for (const auto right : kAll) {
      if (rightsOf(after).*right > rightsOf(before).*right) {
        return true;
      }
    }
    return false;
  };
  for (const auto& standing : everyStanding()) {
    for (const auto may : {&session::May::screen, &session::May::mouse, &session::May::keys,
                           &session::May::clipboard}) {
      auto less = standing;
      less.may.*may = false;
      CHECK(!isMore(less, standing));
    }
    auto less = standing;
    less.keepsInput = true;
    CHECK(!isMore(less, standing));
    less = standing;
    less.pause.byUs = true;
    CHECK(!isMore(less, standing));
  }
}
