#include <session/invitation.hpp>

#include <doctest/doctest.h>

using session::Invitation;

TEST_CASE("an invitation can be passed on as a text") {
  const Invitation invitation{.key = net::makeKeyPair().open,
                              .secret = net::makeKeyPair().secret,
                              .addresses = {"mini.local", "fd7a:115c:a1e0::1", "10.0.0.7"},
                              .relay = "https://relay.example.org/"};
  const auto text = session::toText(invitation);
  CHECK(text.starts_with("kaplet:"));
  CHECK(session::toInvitation(text) == invitation);
  CHECK(session::toInvitation("  " + text + "\r\n") == invitation);
}

TEST_CASE("anything else is not an invitation") {
  const auto text = session::toText({.key = net::makeKeyPair().open,
                                     .secret = net::makeKeyPair().secret,
                                     .addresses = {"mini.local"}});
  for (const std::string& wrong :
       {std::string{}, std::string{"   "}, std::string{"kaplet:"}, std::string{"kaplet:AAAA"},
        text.substr(0, text.size() / 2), text.substr(1), text + "!", "https://" + text}) {
    CHECK(!session::toInvitation(wrong));
  }
}
