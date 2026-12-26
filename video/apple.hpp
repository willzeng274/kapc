#pragma once

#include <video/picture.hpp>

#include <CoreFoundation/CoreFoundation.h>
#include <CoreVideo/CoreVideo.h>

#include <utility>

namespace video {

// Releases a Core Foundation object when it is no longer used.
template <typename Ref> class Owned {
public:
  Owned() = default;
  explicit Owned(const Ref ref) : ref_{ref} {}
  ~Owned() { reset(); }
  Owned(Owned&& other) noexcept : ref_{std::exchange(other.ref_, nullptr)} {}
  Owned& operator=(Owned&& other) noexcept {
    std::swap(ref_, other.ref_);
    return *this;
  }

  void reset() {
    if (ref_ != nullptr) {
      CFRelease(std::exchange(ref_, nullptr));
    }
  }
  // For functions that create an object and write it to a pointer.
  [[nodiscard]] Ref* out() {
    reset();
    return &ref_;
  }
  [[nodiscard]] Ref get() const { return ref_; }
  explicit operator bool() const { return ref_ != nullptr; }

private:
  Ref ref_{};
};

[[nodiscard]] inline CVPixelBufferRef pixelBuffer(const Picture& picture) {
  return static_cast<CVPixelBufferRef>(picture.native());
}

[[nodiscard]] inline Picture toPicture(const CVPixelBufferRef buffer) {
  CFRetain(buffer);
  return Picture{Picture::Native{buffer, [](void* native) { CFRelease(native); }},
                 {static_cast<int>(CVPixelBufferGetWidth(buffer)),
                  static_cast<int>(CVPixelBufferGetHeight(buffer))}};
}

} // namespace video
