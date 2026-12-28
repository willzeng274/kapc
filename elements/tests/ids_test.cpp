#include <ids.hpp>

#include <doctest/doctest.h>

#include <string>

TEST_CASE("an element keeps its number for as long as it exists") {
  elements::Ids<std::string> ids;
  ids.begin(1);
  const auto send = ids.add("send");
  const auto field = ids.add("field");
  CHECK(send != field);
  CHECK(ids.add("send") == 0); // It is there already.
  REQUIRE(ids.find(1, field) != nullptr);
  CHECK(*ids.find(1, field) == "field");

  ids.begin(1);
  CHECK(ids.add("new") != send);
  CHECK(ids.add("send") == send);
  CHECK(ids.find(1, field) == nullptr);

  ids.begin(2); // Another window does not change this one.
  CHECK(ids.add("field") != field);
  CHECK(ids.find(1, send) != nullptr);
  CHECK(ids.find(2, send) == nullptr);
}
