#pragma once

#include <net/crypto.hpp>

#include <chrono>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace session {

// Pairs without a code. One computer makes it, and whoever gives it to the other one can be
// sure of both: the key in it can only belong to the computer that made it, and only
// someone who got it knows the secret. It is good for one computer.
struct Invitation {
  net::Key key{}; // Of the computer that invites.
  net::Key secret{};
  std::vector<std::string> addresses{};
  std::string relay{}; // Its URL, or empty for the usual one.
  bool operator==(const Invitation&) const = default;
};

// Enough to send it to someone who has to install kapc first.
inline constexpr std::chrono::hours kInvitationIsGoodFor{1};

// Every text of one starts with this, also as a link.
inline constexpr std::string_view kInvitationStart = "kaplet:";
[[nodiscard]] std::string toText(const Invitation& invitation);
// Nothing if it is not one. Spaces and lines around it do not matter.
[[nodiscard]] std::optional<Invitation> toInvitation(std::string_view text);

// Shows that one has the secret, but only on this connection.
[[nodiscard]] net::Hash proofOf(const net::Key& secret, const net::Hash& transcript);

} // namespace session
