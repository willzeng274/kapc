#pragma once

#include <cstdint>
#include <memory>
#include <span>
#include <vector>

namespace video {

struct Size {
  int width{};
  int height{};
  bool operator==(const Size&) const = default;
};

// A picture where the platform keeps it, which is memory that the graphics
// processor can use without a copy. Copying a Picture does not copy the pixels.
class Picture {
public:
  using Native = std::shared_ptr<void>;

  Picture(Native native, const Size size) : native_{std::move(native)}, size_{size} {}

  [[nodiscard]] Size size() const { return size_; }
  // CVPixelBufferRef on macOS.
  [[nodiscard]] void* native() const { return native_.get(); }

private:
  Native native_;
  Size size_;
};

// Pixels from the top left, row by row, as 0xAARRGGBB in sRGB. Slow, so only for
// tests and small pictures.
[[nodiscard]] Picture fromPixels(std::span<const std::uint32_t> pixels, Size size);
[[nodiscard]] std::vector<std::uint32_t> toPixels(const Picture& picture);

} // namespace video
