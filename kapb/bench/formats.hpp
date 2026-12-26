#pragma once

#include "samples.hpp"

#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <span>
#include <vector>

// What each format has to do. Writing ends with the message in one buffer,
// ready to send. Reading checks a message nobody trusts yet, then uses every
// field, and returns their sum, or nothing if the message was refused.

class Format {
public:
  virtual ~Format() = default;

  virtual std::span<const std::byte> writeInput(const std::vector<samples::Event>& events) = 0;
  virtual std::span<const std::byte> writeVideo(const std::vector<std::uint8_t>& data) = 0;
  virtual std::span<const std::byte> writeIntroduction(const std::vector<std::uint8_t>& device,
                                                       const std::vector<std::uint8_t>& key) = 0;

  virtual std::optional<std::uint64_t> readInput(std::span<const std::byte> message) = 0;
  virtual std::optional<std::uint64_t> readVideo(std::span<const std::byte> message) = 0;
  virtual std::optional<std::uint64_t> readIntroduction(std::span<const std::byte> message) = 0;
};

std::unique_ptr<Format> makeKapb();
std::unique_ptr<Format> makeFlatBuffers();
std::unique_ptr<Format> makeCapnProto();

// Uses a string or bytes without the time depending on how long they are.
template <typename Bytes> std::uint64_t ends(const Bytes& bytes) {
  return bytes.size() == 0 ? 0
                           : bytes.size() + static_cast<std::uint8_t>(bytes[0]) +
                                 static_cast<std::uint8_t>(bytes[bytes.size() - 1]);
}
