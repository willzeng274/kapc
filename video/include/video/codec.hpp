#pragma once

#include <video/picture.hpp>

#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <span>
#include <vector>

namespace video {

enum class Codec : std::uint8_t { h264, hevc };

// A frame describes what changed since the one before it, so all of them have to
// arrive in order. A whole frame does not depend on any other, and is much larger.
//
// It is in the byte stream format of H.264 and H.265 (their Annex B), with
// everything a decoder needs in front of each whole frame.
struct Frame {
  Codec codec{};
  bool whole{};
  std::vector<std::byte> bytes;
};

class Encoder {
public:
  // How many pictures come in a second. With fewer of them each may take more, but not more than
  // least leaves for one, or few pictures would become large and even fewer.
  struct Pace {
    int most{60};
    int least{15};
  };
  // Nothing if this computer cannot do it. Pictures of another size are scaled.
  [[nodiscard]] static std::optional<Encoder> make(Codec codec, Size size, Pace pace);
  ~Encoder();
  Encoder(Encoder&&) noexcept;
  Encoder& operator=(Encoder&&) noexcept;

  // Waits for the frame. The first one is always whole. It is empty if there was
  // no room for it at this rate, so try the picture again later. Nothing if it
  // failed, so start again with a new encoder.
  [[nodiscard]] std::optional<Frame> encode(const Picture& picture, double bytesPerSecond,
                                            bool whole);

private:
  struct State;
  explicit Encoder(std::unique_ptr<State> state);
  std::unique_ptr<State> state_;
};

class Decoder {
public:
  explicit Decoder(Codec codec);
  ~Decoder();
  Decoder(Decoder&&) noexcept;
  Decoder& operator=(Decoder&&) noexcept;

  // Whether the graphics processor does the work. Known after the first picture.
  [[nodiscard]] bool isInHardware() const;

  // Waits for the picture. If this fails, ask for a whole frame.
  [[nodiscard]] std::optional<Picture> decode(std::span<const std::byte> frame);

private:
  struct State;
  std::unique_ptr<State> state_;
};

} // namespace video
