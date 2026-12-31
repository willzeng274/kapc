#include <session/invitation.hpp>

#include <meeting.hpp>

#include <algorithm>
#include <cstring>

namespace session {
namespace {

// Base 64 for addresses, from RFC 4648. Nothing in it has to be escaped anywhere.
constexpr std::string_view kDigits =
    "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-_";
constexpr unsigned kBitsInDigit = 6; // 64 digits.
constexpr unsigned kBitsInByte = 8;  // As everywhere.

// Takes numbers of some bits, and gives numbers of some others.
template <typename Give> class Regroup {
public:
  Regroup(const unsigned from, const unsigned to, Give give) : from_{from}, to_{to}, give_{give} {}
  void take(const unsigned number) {
    rest_ = rest_ << from_ | number;
    for (bits_ += from_; bits_ >= to_;) {
      bits_ -= to_;
      give_(rest_ >> bits_);
      rest_ &= (1U << bits_) - 1;
    }
  }
  // Fills up the last one.
  void finish() {
    if (bits_ > 0) {
      give_(rest_ << (to_ - bits_));
    }
  }

private:
  unsigned from_;
  unsigned to_;
  Give give_;
  unsigned rest_{};
  unsigned bits_{};
};

using WireKey = decltype(meeting::Invitation::key);

template <typename To> To copy(const auto& from) {
  To to{};
  static_assert(sizeof(to) == sizeof(from));
  std::memcpy(to.data(), from.data(), sizeof(to));
  return to;
}

} // namespace

std::string toText(const Invitation& invitation) {
  std::string addresses;
  for (const auto& address : invitation.addresses) {
    addresses += address + "\n";
  }
  net::Bytes bytes;
  if (!kapb::encode(meeting::Invitation{.key = copy<WireKey>(invitation.key),
                                        .secret = copy<WireKey>(invitation.secret),
                                        .addresses = addresses,
                                        .relay = invitation.relay},
                    bytes)) {
    return {};
  }
  std::string text{kInvitationStart};
  Regroup digits{kBitsInByte, kBitsInDigit, [&](const unsigned digit) { text += kDigits[digit]; }};
  for (const auto byte : bytes) {
    digits.take(std::to_integer<unsigned>(byte));
  }
  digits.finish();
  return text;
}

std::optional<Invitation> toInvitation(std::string_view text) {
  constexpr std::string_view kSpace = " \t\r\n";
  text.remove_prefix(std::min(text.find_first_not_of(kSpace), text.size()));
  text = text.substr(0, text.find_last_not_of(kSpace) + 1);
  if (!text.starts_with(kInvitationStart)) {
    return std::nullopt;
  }
  net::Bytes bytes;
  Regroup groups{kBitsInDigit, kBitsInByte,
                 [&](const unsigned byte) { bytes.push_back(static_cast<std::byte>(byte)); }};
  for (const char each : text.substr(kInvitationStart.size())) {
    const auto digit = kDigits.find(each);
    if (digit == std::string_view::npos) {
      return std::nullopt;
    }
    groups.take(static_cast<unsigned>(digit));
  }
  const auto read = kapb::decode<meeting::Invitation>(bytes);
  if (!read) {
    return std::nullopt;
  }
  Invitation invitation{.key = copy<net::Key>(read->key),
                        .secret = copy<net::Key>(read->secret),
                        .relay = std::string{read->relay.value_or("")}};
  for (std::string_view rest = read->addresses; !rest.empty();) {
    const auto end = std::min(rest.find('\n'), rest.size());
    invitation.addresses.emplace_back(rest.substr(0, end));
    rest.remove_prefix(std::min(end + 1, rest.size()));
  }
  return invitation;
}

net::Hash proofOf(const net::Key& secret, const net::Hash& transcript) {
  return net::hash(secret, transcript);
}

} // namespace session
