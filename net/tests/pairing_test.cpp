#include <net/pairing.hpp>

#include <doctest/doctest.h>

#include <algorithm>
#include <set>

TEST_CASE("the pairing code is six digits that depend on everything") {
  const net::Hash transcript{std::byte{1}};
  const auto callers = net::makeNonce();
  const auto answerers = net::makeNonce();
  const auto code = net::pairingCode(transcript, callers, answerers);
  CHECK(code.size() == 6);
  CHECK(std::ranges::all_of(code, [](const char c) { return c >= '0' && c <= '9'; }));
  CHECK(code == net::pairingCode(transcript, callers, answerers));

  // Two may be the same by chance, but not all of them.
  std::set<std::string> codes{code};
  codes.insert(net::pairingCode({}, callers, answerers));
  codes.insert(net::pairingCode(transcript, answerers, callers));
  codes.insert(net::pairingCode(transcript, callers, net::makeNonce()));
  CHECK(codes.size() > 2);
  CHECK(net::promiseOf(callers) != net::promiseOf(answerers));
}
