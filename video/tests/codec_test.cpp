#include "drawing.hpp"

#include <video/codec.hpp>

#include <doctest/doctest.h>

#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <random>
#include <thread>
#include <vector>

using video::Codec;
using video::Decoder;
using video::Encoder;
using video::Picture;
using video::Size;

namespace {

constexpr double kBytesPerSecond = 20e6 / 8;
constexpr int kFramesPerSecond = 60;

// Every computer can encode H.264, and those with the right hardware H.265 too.
std::vector<Codec> usable() {
  std::vector<Codec> result{Codec::h264};
  if (Encoder::make(Codec::hevc, {640, 360}, {.most = kFramesPerSecond})) {
    result.push_back(Codec::hevc);
  }
  return result;
}

// Every picture is different and has many edges.
std::vector<Picture> makeNoise() {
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
  return noise;
}

// How many bytes the pictures of a second take. At their real times, because encoders use them.
double second(Encoder& encoder, const std::vector<Picture>& pictures, const int perSecond,
              const double bytesPerSecond) {
  std::size_t bytes = 0;
  const auto start = std::chrono::steady_clock::now();
  for (int number = 0; number < perSecond; ++number) {
    std::this_thread::sleep_until(start + std::chrono::duration_cast<std::chrono::nanoseconds>(
                                              std::chrono::duration<double>{number} / perSecond));
    const auto frame = encoder.encode(pictures[static_cast<std::size_t>(number) % pictures.size()],
                                      bytesPerSecond, false);
    REQUIRE(frame);
    bytes += frame->bytes.size();
  }
  std::this_thread::sleep_until(start + std::chrono::seconds{1});
  return static_cast<double>(bytes);
}

} // namespace

TEST_CASE("a picture keeps its pixels") {
  const Size size{101, 37}; // Rows are longer in memory than this.
  const auto original = pixels(size, 1);
  CHECK(toPixels(fromPixels(original, size)) == original);
}

TEST_CASE("a single pixel makes another picture") {
  constexpr Size kSize{66, 34};
  std::vector<std::uint32_t> pixels(std::size_t{66} * 34, 0xFF204060);
  const auto one = fromPixels(pixels, kSize);
  CHECK(video::isSame(one, one));
  CHECK(video::isSame(one, fromPixels(pixels, kSize)));
  pixels.back() = 0xFF204061;
  CHECK_FALSE(video::isSame(one, fromPixels(pixels, kSize)));
  CHECK_FALSE(video::isSame(one, video::fromPixels(pixels, {34, 66})));
}

TEST_CASE("an edge can be cut off") {
  constexpr Size kAll{80, 64};
  constexpr Size kPart{72, 50};
  std::vector<std::uint32_t> pixels;
  for (int y = 0; y < kAll.height; ++y) {
    for (int x = 0; x < kAll.width; ++x) {
      const bool isEdge = x >= kPart.width || y >= kPart.height;
      pixels.push_back(isEdge ? 0xFF000000
                              : 0xFF000000 | static_cast<unsigned>(x * 3) << 16 |
                                    static_cast<unsigned>(y));
    }
  }
  const auto all = fromPixels(pixels, kAll);
  const auto part = video::cut(all, kPart);
  REQUIRE(part.size() == kPart);
  const auto left = toPixels(part);
  for (const auto& [x, y] : {std::pair{0, 0}, {71, 0}, {0, 49}, {71, 49}, {30, 20}}) {
    CHECK(left[static_cast<std::size_t>(y * kPart.width + x)] ==
          pixels[static_cast<std::size_t>(y * kAll.width + x)]);
  }
  CHECK(video::cut(part, kAll).size() == kPart);
}

TEST_CASE("pictures look the same after encoding and decoding") {
  for (const auto codec : usable()) {
    for (const auto size : {Size{640, 360}, Size{1366, 768}}) {
      CAPTURE(static_cast<int>(codec));
      CAPTURE(size.width);
      auto encoder = Encoder::make(codec, size, {.most = kFramesPerSecond});
      REQUIRE(encoder);
      Decoder decoder{codec};
      for (int step = 0; step < 10; ++step) {
        const auto original = pixels(size, step);
        const auto frame = encoder->encode(fromPixels(original, size), kBytesPerSecond, false);
        REQUIRE(frame);
        const auto decoded = decoder.decode(frame->bytes);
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
    auto encoder = Encoder::make(codec, size, {.most = kFramesPerSecond});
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
    const auto decoded = Decoder{codec}.decode(frame->bytes);
    REQUIRE(decoded);
    CHECK(decoded->size() == size);
    CHECK(looksLike(*decoded, small));
  }
}

TEST_CASE("a decoder can start at any whole frame, also one of another size") {
  for (const auto codec : usable()) {
    Decoder decoder{codec};
    for (const auto size : {Size{640, 360}, Size{800, 600}}) {
      auto encoder = Encoder::make(codec, size, {.most = kFramesPerSecond});
      REQUIRE(encoder);
      static_cast<void>(encoder->encode(fromPixels(pixels(size, 0), size), kBytesPerSecond, false));
      const auto original = pixels(size, 1);
      const auto frame = encoder->encode(fromPixels(original, size), kBytesPerSecond, true);
      REQUIRE(frame);
      const auto decoded = decoder.decode(frame->bytes);
      REQUIRE(decoded);
      CHECK(looksLike(*decoded, original));
    }
  }
}

TEST_CASE("a decoder without a whole frame has nothing to show") {
  const Size size{640, 360};
  for (const auto codec : usable()) {
    auto encoder = Encoder::make(codec, size, {.most = kFramesPerSecond});
    REQUIRE(encoder);
    static_cast<void>(encoder->encode(fromPixels(pixels(size, 0), size), kBytesPerSecond, false));
    const auto second = encoder->encode(fromPixels(pixels(size, 1), size), kBytesPerSecond, false);
    REQUIRE(second);
    CHECK(!Decoder{codec}.decode(second->bytes));
  }
}

TEST_CASE("frames follow the rate they are given") {
  const auto noise = makeNoise();
  for (const auto codec : usable()) {
    CAPTURE(static_cast<int>(codec));
    auto encoder = Encoder::make(codec, noise.front().size(), {.most = kFramesPerSecond});
    REQUIRE(encoder);
    // The first second at a new rate may still be off.
    const double high = 1e6;
    const double low = 4e5;
    second(*encoder, noise, kFramesPerSecond, high);
    const auto before = second(*encoder, noise, kFramesPerSecond, high);
    CHECK(before < high * 1.2);
    CHECK(before > high * 0.5);
    second(*encoder, noise, kFramesPerSecond, low);
    CHECK(second(*encoder, noise, kFramesPerSecond, low) < low * 1.2);
    second(*encoder, noise, kFramesPerSecond, high);
    CHECK(second(*encoder, noise, kFramesPerSecond, high) > high * 0.5);
  }
}

TEST_CASE("a few pictures a second may use as much as many") {
  // A slow network has no time for more of them. Then each has to look better.
  constexpr int kFew = 10;
  const auto noise = makeNoise();
  for (const auto codec : usable()) {
    CAPTURE(static_cast<int>(codec));
    auto encoder = Encoder::make(codec, noise.front().size(), {kFramesPerSecond, kFew});
    REQUIRE(encoder);
    const double rate = 2.5e5;
    second(*encoder, noise, kFew, rate);
    const auto used =
        (second(*encoder, noise, kFew, rate) + second(*encoder, noise, kFew, rate)) / 2;
    CHECK(used < rate * 1.2);
    CHECK(used > rate * 0.5);
  }
}

TEST_CASE("damaged frames do no harm") {
  const Size size{640, 360};
  std::mt19937 random{1};
  for (const auto codec : usable()) {
    auto encoder = Encoder::make(codec, size, {.most = kFramesPerSecond});
    REQUIRE(encoder);
    const auto original = pixels(size, 1);
    const auto frame = encoder->encode(fromPixels(original, size), kBytesPerSecond, false);
    REQUIRE(frame);
    Decoder decoder{codec};
    CHECK(!decoder.decode({}));
    for (int round = 0; round < 100; ++round) {
      auto damaged = frame->bytes;
      for (int change = 0; change < 5; ++change) {
        damaged[random() % damaged.size()] = static_cast<std::byte>(random());
      }
      damaged.resize(random() % damaged.size());
      static_cast<void>(decoder.decode(damaged));
    }
    const auto decoded = decoder.decode(frame->bytes);
    REQUIRE(decoded);
    CHECK(looksLike(*decoded, original));
  }
}
