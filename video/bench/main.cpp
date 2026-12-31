// Measures encoding and decoding a moving screen.

#include <video/codec.hpp>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <numeric>
#include <optional>
#include <thread>
#include <utility>
#include <vector>

namespace {

using Clock = std::chrono::steady_clock;
using video::Codec;
using video::Picture;
using video::Size;

constexpr int kPictures = 60;
constexpr int kFrames = 300;
constexpr int kFramesPerSecond = 60;

// Something like a page of text, scrolled a bit further in each picture.
Picture page(const Size size, const int scrolled) {
  constexpr int kLine = 32;
  constexpr int kLetter = 14;
  const auto width = static_cast<std::size_t>(size.width);
  std::vector<std::uint32_t> pixels(width * static_cast<std::size_t>(size.height), 0xFFFFFFFF);
  for (int y = 0; y < size.height; ++y) {
    const int line = (y + scrolled) / kLine;
    const int row = (y + scrolled) % kLine;
    if (row >= 20) {
      continue; // Between two lines.
    }
    for (int x = 0; x < size.width; ++x) {
      const auto letter = static_cast<unsigned>(line * 7919 + x / kLetter) * 2654435761U;
      const int stroke = (x % kLetter) / 3 + row / 4 * 5;
      if (x % kLetter < 11 && (letter >> (stroke % 25) & 1) != 0) {
        pixels[static_cast<std::size_t>(y) * width + static_cast<std::size_t>(x)] = 0xFF202428;
      }
    }
  }
  return fromPixels(pixels, size);
}

double milliseconds(const Clock::duration time) {
  return std::chrono::duration<double, std::milli>(time).count();
}

double at(std::vector<double>& values, const std::size_t percent) {
  std::ranges::sort(values);
  return values[(values.size() - 1) * percent / 100];
}

double error(const Picture& one, const Picture& other) {
  const auto a = toPixels(one);
  const auto b = toPixels(other);
  double sum = 0;
  for (std::size_t pixel = 0; pixel < a.size(); ++pixel) {
    const double green = static_cast<double>(a[pixel] >> 8 & 0xFF) - (b[pixel] >> 8 & 0xFF);
    sum += green * green;
  }
  return sum / static_cast<double>(a.size());
}

void measure(const Codec codec, const Size size, const double megabits) {
  std::vector<Picture> pictures;
  for (int index = 0; index < kPictures; ++index) {
    pictures.push_back(page(size, index * 6));
  }
  auto encoder = video::Encoder::make(codec, size, {.most = kFramesPerSecond});
  video::Decoder decoder{codec};
  std::vector<double> encoding;
  std::vector<double> decoding;
  std::vector<double> sizes;
  std::optional<std::pair<Picture, Picture>> last;
  int leftOut = 0;
  auto next = Clock::now();
  for (int frame = 0; frame < kFrames; ++frame) {
    // Up and down, at the speed of a real screen, so the processors do not sleep
    // or run faster than they would.
    const int place = frame % (2 * kPictures);
    const auto& picture =
        pictures[static_cast<std::size_t>(place < kPictures ? place : 2 * kPictures - 1 - place)];
    std::this_thread::sleep_until(next);
    next += std::chrono::microseconds{1'000'000 / kFramesPerSecond};
    const auto start = Clock::now();
    const auto encoded =
        encoder ? encoder->encode(picture, megabits * 1e6 / 8, false) : std::nullopt;
    const auto between = Clock::now();
    if (encoded && encoded->bytes.empty()) {
      ++leftOut;
      continue;
    }
    const auto decoded = encoded ? decoder.decode(encoded->bytes) : std::nullopt;
    const auto end = Clock::now();
    if (!decoded) {
      std::printf("failed at frame %d\n", frame);
      return;
    }
    encoding.push_back(milliseconds(between - start));
    decoding.push_back(milliseconds(end - between));
    sizes.push_back(static_cast<double>(encoded->bytes.size()) / 1000);
    if (frame >= kFrames - kFramesPerSecond) {
      last = {picture, *decoded};
    }
  }
  const double first = sizes.front();
  const double total = std::accumulate(sizes.begin() + 1, sizes.end(), 0.0);
  constexpr double kSeconds = static_cast<double>(kFrames) / kFramesPerSecond;
  std::printf("| %s | %d x %d | %.0f | %.1f | %.1f | %.1f | %.1f | %.1f | %.0f | %d | %.0f |\n",
              codec == Codec::hevc ? "H.265" : "H.264", size.width, size.height, megabits,
              total * 8 / 1000 / kSeconds, at(encoding, 50), at(encoding, 99), at(decoding, 50),
              at(decoding, 99), first, leftOut,
              last ? 10 * std::log10(255 * 255 / error(last->first, last->second)) : 0);
  std::fflush(stdout);
}

} // namespace

int main() {
  std::printf("| Codec | Size | Asked (Mbps) | Got (Mbps) | Encode, usual (ms) | 99%% | "
              "Decode, usual (ms) | 99%% | First frame (kB) | Left out | Quality (dB) |\n");
  std::printf("| --- | --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |\n");
  for (const auto codec : {Codec::h264, Codec::hevc}) {
    for (const auto size : {Size{1920, 1080}, Size{3840, 2160}}) {
      for (const double megabits : {5.0, 20.0, 60.0}) {
        measure(codec, size, megabits);
      }
    }
  }
}
