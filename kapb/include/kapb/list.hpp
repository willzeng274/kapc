#pragma once

#include <kapb/value.hpp>

#include <concepts>
#include <cstddef>
#include <iterator>
#include <ranges>

namespace kapb {

// Structs in a message. Like a span it does not own them. In a message that was
// received, each one is read from the message when it is asked for.
template <typename T> class List {
public:
  class Iterator {
  public:
    using value_type = T;
    using difference_type = std::ptrdiff_t;

    Iterator() = default;
    Iterator(const List* list, const std::size_t at) : list_{list}, at_{at} {}
    T operator*() const { return (*list_)[at_]; }
    Iterator& operator++() {
      ++at_;
      return *this;
    }
    Iterator operator++(int) {
      auto before = *this;
      ++at_;
      return before;
    }
    bool operator==(const Iterator&) const = default;

  private:
    const List* list_{};
    std::size_t at_{};
  };

  List() = default;
  // The items must outlive the list, so a temporary container is not accepted.
  template <std::ranges::contiguous_range Items>
    requires std::ranges::borrowed_range<Items> &&
                 std::same_as<std::ranges::range_value_t<Items>, T>
  List(Items&& items) : items_{std::ranges::data(items)}, size_{std::ranges::size(items)} {}

  // The bytes must have been checked already.
  [[nodiscard]] static List received(const std::byte* bytes, const std::size_t size) {
    List list;
    list.bytes_ = bytes;
    list.size_ = size;
    return list;
  }

  [[nodiscard]] std::size_t size() const { return size_; }
  [[nodiscard]] bool empty() const { return size_ == 0; }
  [[nodiscard]] T operator[](const std::size_t at) const {
    return bytes_ != nullptr ? read(at) : items_[at];
  }
  [[nodiscard]] Iterator begin() const { return {this, 0}; }
  [[nodiscard]] Iterator end() const { return {this, size_}; }

private:
  [[nodiscard]] T read(const std::size_t at) const {
    T item;
    detail::StructReader reader{bytes_ + at * T::kSize};
    static_cast<void>(T::visit(item, reader));
    return item;
  }

  const T* items_{};
  const std::byte* bytes_{};
  std::size_t size_{};
};

} // namespace kapb
