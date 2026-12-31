#include <session/clipboard_share.hpp>

#include "send.hpp"

#include <algorithm>
#include <utility>

namespace session {
namespace {

constexpr std::size_t kPart = 1'000'000; // As in CopiedPart.
// More than anyone copies at once.
constexpr std::size_t kMostItems = 1000;
constexpr std::size_t kMostForms = 100; // Apps give a few.

} // namespace

void ClipboardShare::send(const clipboard::Content& content, net::Link& link) {
  constexpr auto kStream = net::Stream::bulk;
  session::send(Copied{}, kStream, link);
  for (std::size_t item = 0; item < content.size(); ++item) {
    for (const auto& form : content[item]) {
      net::ByteView rest{form.bytes};
      do {
        const auto part = rest.first(std::min(rest.size(), kPart));
        rest = rest.subspan(part.size());
        session::send(CopiedPart{.item = static_cast<std::uint16_t>(item),
                                 .type = form.type,
                                 .data = part,
                                 .more = !rest.empty()},
                      kStream, link);
      } while (!rest.empty());
    }
  }
  session::send(CopiedAll{}, kStream, link);
}

bool ClipboardShare::on(const net::ByteView message) {
  if (kapb::decode<Copied>(message)) {
    *this = {};
    return true;
  }
  if (const auto part = kapb::decode<CopiedPart>(message)) {
    size_ += part->data.size();
    const bool fits = size_ <= clipboard::kMostBytes && part->item < kMostItems &&
                      (part->item < coming_.size() ? coming_[part->item].size() : 0) < kMostForms;
    if (!fits) {
      size_ = clipboard::kMostBytes; // Nothing more of this one.
      coming_.clear();
      return true;
    }
    coming_.resize(std::max<std::size_t>(coming_.size(), part->item + 1U));
    auto& item = coming_[part->item];
    if (!continues_ || item.empty()) {
      item.push_back({std::string{part->type}, {}});
    }
    auto& bytes = item.back().bytes;
    bytes.insert(bytes.end(), part->data.begin(), part->data.end());
    continues_ = part->more;
    return true;
  }
  if (kapb::decode<CopiedAll>(message)) {
    complete_ = !coming_.empty();
    return true;
  }
  return false;
}

std::optional<clipboard::Content> ClipboardShare::take() {
  if (!std::exchange(complete_, false)) {
    return std::nullopt;
  }
  return std::exchange(coming_, {});
}

} // namespace session
