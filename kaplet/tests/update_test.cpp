#include <update.hpp>

#include <doctest/doctest.h>
#include <monocypher-ed25519.h>

#include <array>
#include <cstring>
#include <span>
#include <string>

namespace {

// Whoever makes versions.
struct Maker {
  std::array<std::uint8_t, 64> secret{};
  net::Key open{};

  Maker() {
    std::array<std::uint8_t, 32> seed{1, 2, 3};
    std::array<std::uint8_t, 32> half{};
    crypto_ed25519_key_pair(secret.data(), half.data(), seed.data());
    std::memcpy(open.data(), half.data(), half.size());
  }
  [[nodiscard]] net::Bytes sign(const std::string& text) const {
    net::Bytes signature(64);
    crypto_ed25519_sign(reinterpret_cast<std::uint8_t*>(signature.data()), secret.data(),
                        reinterpret_cast<const std::uint8_t*>(text.data()), text.size());
    return signature;
  }
};

} // namespace

TEST_CASE("only a list that we signed counts") {
  const Maker maker;
  const std::string hash(128, 'a');
  const auto list = "0.3.0\nmacos-arm64 kaplet.zip " + hash + "\nlinux-x64 kapc.deb " + hash + "\n";
  const auto signature = maker.sign(list);
  const auto release = kaplet::readRelease(list, signature, maker.open, "linux-x64");
  REQUIRE(release);
  CHECK(release->version == "0.3.0");
  CHECK(release->file == "kapc.deb");
  CHECK(release->hash[63] == std::byte{0xAA});

  CHECK(!kaplet::readRelease(list, signature, maker.open, "windows-x64"));
  CHECK(!kaplet::readRelease(list + " ", signature, maker.open, "linux-x64"));
  CHECK(!kaplet::readRelease(list, signature, {}, "linux-x64"));
  CHECK(!kaplet::readRelease(list, std::span{signature}.first(63), maker.open, "linux-x64"));
  const auto outside = "0.3.0\nlinux-x64 ../kapc.deb " + hash + "\n";
  CHECK(!kaplet::readRelease(outside, maker.sign(outside), maker.open, "linux-x64"));
}

TEST_CASE("versions are compared by their numbers") {
  CHECK(kaplet::isNewer("0.10.0", "0.9.1"));
  CHECK(kaplet::isNewer("1.0", "0.9.9"));
  CHECK(!kaplet::isNewer("0.1.0", "0.1.0"));
  CHECK(!kaplet::isNewer("0.1.0", "0.2.0"));
  CHECK(kaplet::isNewer("0.1.0.7", "0.1.0")); // A beta.
  CHECK(kaplet::isNewer("0.1.0.10", "0.1.0.9"));
  CHECK(!kaplet::isNewer("0.1.0.9", "0.1.0.9"));
  CHECK(kaplet::isNewer("0.1.1", "0.1.0.9"));
}
