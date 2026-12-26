#include <hello.hpp>

#include <doctest/doctest.h>

#include <array>
#include <cstdint>
#include <random>
#include <vector>

namespace {

using Bytes = std::vector<std::byte>;

// Enough for every kind of damage to hit every byte of the message many times,
// and still under a second with the sanitizers on.
constexpr int kRounds = 200'000;
constexpr int kMostChanges = 4;

class Damage {
public:
  explicit Damage(const std::uint64_t seed) : random_{seed} {}

  Bytes apply(Bytes bytes) {
    const auto changes = 1 + pick(kMostChanges);
    for (std::size_t change = 0; change < changes; ++change) {
      switch (pick(4)) {
      case 0: // any byte
        if (!bytes.empty()) {
          bytes[pick(bytes.size())] = static_cast<std::byte>(random_());
        }
        break;
      case 1: // small numbers, which are the ones that look like real lengths
        if (!bytes.empty()) {
          bytes[pick(bytes.size())] = static_cast<std::byte>(pick(20));
        }
        break;
      case 2:
        bytes.resize(pick(bytes.size() + 1));
        break;
      case 3:
        bytes.insert(bytes.begin() + static_cast<std::ptrdiff_t>(pick(bytes.size() + 1)),
                     static_cast<std::byte>(random_()));
        break;
      }
    }
    // Exactly the right size, so the sanitizer sees a read past the end.
    bytes.shrink_to_fit();
    return bytes;
  }

private:
  std::size_t pick(const std::size_t below) { return static_cast<std::size_t>(random_() % below); }

  std::mt19937_64 random_;
};

} // namespace

TEST_CASE("whatever arrives is refused or is a real message") {
  const std::array screens{hello::Screen{.width = 1920, .height = 1080}, hello::Screen{}};
  const Bytes icon(3);
  Bytes sent;
  REQUIRE(kapb::encode(hello::Hello{.system = hello::System::macos,
                                    .ready = true,
                                    .key = {1, 2},
                                    .name = "name",
                                    .icon = icon,
                                    .screens = screens},
                       sent));

  Damage damage{1};
  int accepted = 0;
  for (int round = 0; round < kRounds; ++round) {
    const auto received = damage.apply(sent);
    const auto message = kapb::decode<hello::Hello>(received);
    if (!message) {
      continue;
    }
    ++accepted;
    // Accepted means it obeys the schema, and there is only one way to write it.
    Bytes again;
    REQUIRE(kapb::encode(*message, again));
    const auto fixedSize = kapb::load<std::uint16_t>(received.data() + kapb::kFixedSizeOffset);
    if (fixedSize == hello::Hello::kFixedSize) {
      REQUIRE(again == received);
    }
  }
  // Both outcomes have to happen for this to test anything.
  CHECK(accepted > kRounds / 100);
  CHECK(accepted < kRounds);
}
