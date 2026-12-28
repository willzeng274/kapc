#pragma once

#include <video/picture.hpp>

#include <string>

namespace agent {

struct Image {
  std::string jpeg;
  video::Size size{};
};

// A place in a picture, in its pixels.
struct Part {
  int left{};
  int top{};
  int width{};
  int height{};
};

// What a picture has for a model. Models make larger ones smaller by themselves, and then the
// places that they name are not where they mean.
[[nodiscard]] video::Size sizeFor(video::Size size);

[[nodiscard]] Image toImage(const video::Picture& picture);
[[nodiscard]] Image toImage(const video::Picture& picture, const Part& part);

// Whether someone would see no difference. What compressing a video changes does not count.
[[nodiscard]] bool looksSame(const video::Picture& before, const video::Picture& after);
[[nodiscard]] bool looksSame(const video::Picture& before, const video::Picture& after,
                             const Part& part);

[[nodiscard]] std::string toBase64(const std::string& bytes);

} // namespace agent
