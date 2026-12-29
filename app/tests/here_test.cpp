#include "here.hpp"

#include <doctest/doctest.h>

TEST_CASE("an invitation only names a relay that the other computer can use, and needs to know") {
  CHECK(app::relayForOthers("").empty());
  CHECK(app::relayForOthers("https://relay.awz.run").empty());
  CHECK(app::relayForOthers("https://relay.example.org/") == "https://relay.example.org/");
  CHECK(app::relayForOthers("http://203.0.113.7:7072/") == "http://203.0.113.7:7072/");
  for (const auto* const here :
       {"http://100.89.47.104:7070/relay", "http://192.168.1.7:7072", "http://mini.local:7072/",
        "http://localhost:7072", "http://127.0.0.1:7072/"}) {
    CAPTURE(here);
    CHECK(app::relayForOthers(here).empty());
  }
}
