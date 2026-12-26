#include <video/codec.hpp>

#include <doctest/doctest.h>

#include <algorithm>
#include <cstdlib>
#include <random>
#include <vector>

using video::Codec;
using video::Decoder;
using video::Encoder;
using video::Picture;
using video::Size;

namespace {

constexpr double kBytesPerSecond = 20e6 / 8;
constexpr int kFramesPerSecond = 60;

// Four colours, one in each corner, with a square that moves.
std::vector<std::uint32_t> pixels(const Size size, const int step) {
  std::vector<std::uint32_t> result;
  for (int y = 0; y < size.height; ++y) {
    for (int x = 0; x < size.width; ++x) {
      const bool right = x >= size.width / 2;
      const bool low = y >= size.height / 2;
      const bool square = x / 16 == step && y / 16 == 2;
      result.push_back(square  ? 0xFF000000
                       : low   ? (right ? 0xFF3060C0 : 0xFFFFFFFF)
                       : right ? 0xFF20A040
                               : 0xFFC03020);
    }
  }
  return result;
}

int difference(const std::uint32_t one, const std::uint32_t other) {
  int most = 0;
  for (const int shift : {0, 8, 16}) {
    most = std::max(most, std::abs(static_cast<int>(one >> shift & 0xFF) -
                                   static_cast<int>(other >> shift & 0xFF)));
  }
  return most;
}

// Colours next to an edge are mixed, so a few pixels may differ a lot.
bool looksLike(const Picture& picture, const std::vector<std::uint32_t>& expected) {
  const auto actual = toPixels(picture);
  REQUIRE(actual.size() == expected.size());
  std::size_t wrong = 0;
  for (std::size_t at = 0; at < actual.size(); ++at) {
    wrong += difference(actual[at], expected[at]) > 12 ? 1 : 0;
  }
  return wrong < actual.size() / 50;
}

// Every computer can encode H.264, and those with the right hardware H.265 too.
std::vector<Codec> usable() {
  std::vector<Codec> result{Codec::h264};
  if (Encoder::make(Codec::hevc, {640, 360}, kFramesPerSecond)) {
    result.push_back(Codec::hevc);
  }
  return result;
}

} // namespace

TEST_CASE("a picture keeps its pixels") {
  const Size size{101, 37}; // Rows are longer in memory than this.
  const auto original = pixels(size, 1);
  CHECK(toPixels(fromPixels(original, size)) == original);
}

TEST_CASE("pictures look the same after encoding and decoding") {
  for (const auto codec : usable()) {
    for (const auto size : {Size{640, 360}, Size{1366, 768}}) {
      CAPTURE(static_cast<int>(codec));
      CAPTURE(size.width);
      auto encoder = Encoder::make(codec, size, kFramesPerSecond);
      REQUIRE(encoder);
      Decoder decoder{codec};
      for (int step = 0; step < 10; ++step) {
        const auto original = pixels(size, step);
        const auto frame = encoder->encode(fromPixels(original, size), kBytesPerSecond, false);
        REQUIRE(frame);
        const auto decoded = decoder.decode(*frame);
        REQUIRE(decoded);
        CHECK(decoded->size() == size);
        CHECK(looksLike(*decoded, original));
      }
    }
  }
}

TEST_CASE("pictures are scaled to the size of the encoder") {
  const Size size{640, 360};
  for (const auto codec : usable()) {
    auto encoder = Encoder::make(codec, size, kFramesPerSecond);
    REQUIRE(encoder);
    const Size large{1280, 720};
    std::vector<std::uint32_t> original;
    const auto small = pixels(size, 1);
    for (int y = 0; y < large.height; ++y) {
      for (int x = 0; x < large.width; ++x) {
        original.push_back(small[static_cast<std::size_t>(y / 2 * size.width + x / 2)]);
      }
    }
    const auto frame = encoder->encode(fromPixels(original, large), kBytesPerSecond, false);
    REQUIRE(frame);
    const auto decoded = Decoder{codec}.decode(*frame);
    REQUIRE(decoded);
    CHECK(decoded->size() == size);
    CHECK(looksLike(*decoded, small));
  }
}

TEST_CASE("a decoder can start at any whole frame, also one of another size") {
  for (const auto codec : usable()) {
    Decoder decoder{codec};
    for (const auto size : {Size{640, 360}, Size{800, 600}}) {
      auto encoder = Encoder::make(codec, size, kFramesPerSecond);
      REQUIRE(encoder);
      static_cast<void>(encoder->encode(fromPixels(pixels(size, 0), size), kBytesPerSecond, false));
      const auto original = pixels(size, 1);
      const auto frame = encoder->encode(fromPixels(original, size), kBytesPerSecond, true);
      REQUIRE(frame);
      const auto decoded = decoder.decode(*frame);
      REQUIRE(decoded);
      CHECK(looksLike(*decoded, original));
    }
  }
}

TEST_CASE("a decoder without a whole frame has nothing to show") {
  const Size size{640, 360};
  for (const auto codec : usable()) {
    auto encoder = Encoder::make(codec, size, kFramesPerSecond);
    REQUIRE(encoder);
    static_cast<void>(encoder->encode(fromPixels(pixels(size, 0), size), kBytesPerSecond, false));
    const auto second = encoder->encode(fromPixels(pixels(size, 1), size), kBytesPerSecond, false);
    REQUIRE(second);
    CHECK(!Decoder{codec}.decode(*second));
  }
}

TEST_CASE("frames follow the rate they are given") {
  // Every picture is different and has many edges.
  constexpr int kBlock = 8;
  const Size size{640, 360};
  std::mt19937 random{1};
  std::vector<Picture> noise;
  for (int picture = 0; picture < 10; ++picture) {
    std::vector<std::uint32_t> blocks(static_cast<std::size_t>(size.width / kBlock));
    std::vector<std::uint32_t> pixels;
    for (int y = 0; y < size.height; ++y) {
      if (y % kBlock == 0) {
        std::ranges::generate(blocks, [&] { return 0xFF000000 | random(); });
      }
      for (int x = 0; x < size.width; ++x) {
        pixels.push_back(blocks[static_cast<std::size_t>(x / kBlock)]);
      }
    }
    noise.push_back(fromPixels(pixels, size));
  }
  for (const auto codec : usable()) {
    CAPTURE(static_cast<int>(codec));
    auto encoder = Encoder::make(codec, size, kFramesPerSecond);
    REQUIRE(encoder);
    const auto second = [&](const double bytesPerSecond) {
      std::size_t bytes = 0;
      for (std::size_t frame = 0; frame < kFramesPerSecond; ++frame) {
        const auto encoded = encoder->encode(noise[frame % noise.size()], bytesPerSecond, false);
        REQUIRE(encoded);
        bytes += encoded->size();
      }
      return static_cast<double>(bytes);
    };
    // The first second at a new rate may still be off.
    const double high = 1e6;
    const double low = 4e5;
    second(high);
    const auto before = second(high);
    CHECK(before < high * 1.2);
    CHECK(before > high * 0.5);
    second(low);
    CHECK(second(low) < low * 1.2);
    second(high);
    CHECK(second(high) > high * 0.5);
  }
}

TEST_CASE("damaged frames do no harm") {
  const Size size{640, 360};
  std::mt19937 random{1};
  for (const auto codec : usable()) {
    auto encoder = Encoder::make(codec, size, kFramesPerSecond);
    REQUIRE(encoder);
    const auto original = pixels(size, 1);
    const auto frame = encoder->encode(fromPixels(original, size), kBytesPerSecond, false);
    REQUIRE(frame);
    Decoder decoder{codec};
    CHECK(!decoder.decode({}));
    for (int round = 0; round < 100; ++round) {
      auto damaged = *frame;
      for (int change = 0; change < 5; ++change) {
        damaged[random() % damaged.size()] = static_cast<std::byte>(random());
      }
      damaged.resize(random() % damaged.size());
      static_cast<void>(decoder.decode(damaged));
    }
    const auto decoded = decoder.decode(*frame);
    REQUIRE(decoded);
    CHECK(looksLike(*decoded, original));
  }
}
