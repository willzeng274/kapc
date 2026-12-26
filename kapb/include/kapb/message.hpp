#pragma once

#include <kapb/bytes.hpp>
#include <kapb/format.hpp>
#include <kapb/list.hpp>
#include <kapb/text.hpp>
#include <kapb/value.hpp>

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <optional>
#include <span>
#include <string_view>
#include <vector>

namespace kapb {
namespace detail {

// A generated message has a visit function, which passes each of its fields to
// one of these, with its limit if it has one. They return false to stop.

// Adds up the tail, and checks every limit.
class Measure {
public:
  template <typename T> bool operator()(const T&) { return true; }
  bool operator()(const std::string_view text, const std::uint32_t most) {
    tail += text.size();
    return text.size() <= most && isUtf8(text);
  }
  bool operator()(const std::span<const std::byte> bytes, const std::uint32_t most) {
    tail += bytes.size();
    return bytes.size() <= most;
  }
  template <typename T, typename... Limit>
  bool operator()(const std::optional<T>& added, const Limit... most) {
    return added && (*this)(*added, most...);
  }
  template <typename T> bool operator()(const List<T>& list, const std::uint32_t most) {
    tail += list.size() * T::kSize;
    return list.size() <= most;
  }

  std::size_t tail{};
};

class Writer {
public:
  Writer(std::byte* fixed, std::byte* tail) : fixed_{fixed}, tail_{tail} {}

  template <typename T> bool operator()(const T& value) {
    const bool valid = storeValue(fixed_, value);
    fixed_ += kSizeOf<T>;
    return valid;
  }
  template <typename T, typename... Limit>
  bool operator()(const std::optional<T>& added, const Limit... most) {
    return (*this)(*added, most...);
  }
  bool operator()(const std::string_view text, std::uint32_t) {
    return copy(text.data(), text.size());
  }
  bool operator()(const std::span<const std::byte> bytes, std::uint32_t) {
    return copy(bytes.data(), bytes.size());
  }
  template <typename T> bool operator()(const List<T>& list, std::uint32_t) {
    length(list.size());
    for (const T& item : list) {
      StructWriter writer{tail_};
      if (!T::visit(item, writer)) {
        return false;
      }
      tail_ += T::kSize;
    }
    return true;
  }

private:
  void length(const std::size_t size) {
    store(fixed_, static_cast<std::uint32_t>(size));
    fixed_ += kLengthSize;
  }
  bool copy(const void* from, const std::size_t size) {
    length(size);
    if (size != 0) {
      std::memcpy(tail_, from, size);
      tail_ += size;
    }
    return true;
  }

  std::byte* fixed_;
  std::byte* tail_;
};

class Reader {
public:
  Reader(const std::span<const std::byte> fixed, const std::span<const std::byte> tail)
      : fixed_{fixed}, tail_{tail} {}

  template <typename T> bool operator()(T& value) {
    const std::byte* from = take(kSizeOf<T>);
    return from != nullptr && loadValue(from, value);
  }
  // An older version of the message ends just before a field that was added.
  template <typename T, typename... Limit>
  bool operator()(std::optional<T>& added, const Limit... most) {
    return fixed_.empty() || (*this)(added.emplace(), most...);
  }
  bool operator()(std::string_view& text, const std::uint32_t most) {
    std::span<const std::byte> bytes;
    if (!(*this)(bytes, most)) {
      return false;
    }
    text = {reinterpret_cast<const char*>(bytes.data()), bytes.size()};
    return isUtf8(text);
  }
  bool operator()(std::span<const std::byte>& bytes, const std::uint32_t most) {
    const std::byte* from = take(kLengthSize);
    if (from == nullptr) {
      return false;
    }
    const auto size = load<std::uint32_t>(from);
    if (size > most || size > tail_.size()) {
      return false;
    }
    bytes = tail_.first(size);
    tail_ = tail_.subspan(size);
    return true;
  }
  template <typename T> bool operator()(List<T>& list, const std::uint32_t most) {
    const std::byte* from = take(kLengthSize);
    if (from == nullptr) {
      return false;
    }
    const auto size = load<std::uint32_t>(from);
    if (size > most || size > tail_.size() / T::kSize) {
      return false;
    }
    for (std::size_t at = 0; at < size; ++at) {
      T item;
      StructReader reader{tail_.data() + at * T::kSize};
      if (!T::visit(item, reader)) {
        return false;
      }
    }
    list = List<T>::received(tail_.data(), size);
    tail_ = tail_.subspan(size * T::kSize);
    return true;
  }

  // Anything left over must belong to fields this version does not know.
  [[nodiscard]] bool finished() const { return !fixed_.empty() || tail_.empty(); }

private:
  const std::byte* take(const std::size_t size) {
    if (fixed_.size() < size) {
      return nullptr;
    }
    const std::byte* from = fixed_.data();
    fixed_ = fixed_.subspan(size);
    return from;
  }

  std::span<const std::byte> fixed_;
  std::span<const std::byte> tail_;
};

} // namespace detail

struct Identity {
  std::uint16_t schema{};
  std::uint16_t message{};
  bool operator==(const Identity&) const = default;
};

// Which message this is, so it can be passed to the right decode.
[[nodiscard]] inline std::optional<Identity> identify(const std::span<const std::byte> bytes) {
  if (bytes.size() < kHeaderSize) {
    return std::nullopt;
  }
  return Identity{.schema = load<std::uint16_t>(bytes.data() + kSchemaOffset),
                  .message = load<std::uint16_t>(bytes.data() + kMessageOffset)};
}

// Replaces what is in out. Returns false, and leaves out empty, when a field is
// over its limit or not set, a string is not UTF-8 or an enum has no such value. Reusing
// the same vector avoids allocating.
template <typename Message>
[[nodiscard]] bool encode(const Message& message, std::vector<std::byte>& out) {
  out.clear();
  detail::Measure measure;
  if (!Message::visit(message, measure)) {
    return false;
  }
  out.resize(kHeaderSize + Message::kFixedSize + measure.tail);
  store(out.data() + kSchemaOffset, Message::kIdentity.schema);
  store(out.data() + kMessageOffset, Message::kIdentity.message);
  store(out.data() + kFixedSizeOffset, static_cast<std::uint16_t>(Message::kFixedSize));
  detail::Writer writer{out.data() + kHeaderSize, out.data() + kHeaderSize + Message::kFixedSize};
  if (!Message::visit(message, writer)) {
    out.clear();
    return false;
  }
  return true;
}

// Checks everything before returning, so the result is safe to use whoever sent
// it. Strings, bytes and lists in it point into the bytes that were passed in.
template <typename Message>
[[nodiscard]] std::optional<Message> decode(const std::span<const std::byte> bytes) {
  if (identify(bytes) != Message::kIdentity) {
    return std::nullopt;
  }
  const std::size_t fixedSize = load<std::uint16_t>(bytes.data() + kFixedSizeOffset);
  const auto body = bytes.subspan(kHeaderSize);
  if (fixedSize > body.size()) {
    return std::nullopt;
  }
  std::optional<Message> message{std::in_place};
  detail::Reader reader{body.first(fixedSize), body.subspan(fixedSize)};
  if (!Message::visit(*message, reader) || !reader.finished()) {
    return std::nullopt;
  }
  return message;
}

} // namespace kapb
