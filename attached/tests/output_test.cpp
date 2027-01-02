#include <output.hpp>

#include <doctest/doctest.h>

#include <span>
#include <string_view>

namespace {

std::span<const std::byte> bytes(const std::string_view text) {
  return std::as_bytes(std::span{text});
}

} // namespace

TEST_CASE("a list counts once all of it is there") {
  attached::ListReader reader;
  CHECK_FALSE(reader.read(bytes("one\tcable\t1320\t2868\t3\tiOS 27.3\tWilliam's iPhone\ntwo\twi")));
  const auto list = reader.read(bytes("fi\t1668\t2388\t2\tiPadOS 27\tiPad\n\n"));
  REQUIRE(list);
  REQUIRE(list->size() == 2);
  CHECK(list->front() == attached::Found{.id = "one",
                                         .byCable = true,
                                         .pixels = {1320, 2868},
                                         .scale = 3,
                                         .system = "iOS 27.3",
                                         .name = "William's iPhone"});
  CHECK_FALSE(list->back().byCable);
  CHECK_FALSE(list->back().isElsewhere);

  const auto none = reader.read(bytes("\n"));
  REQUIRE(none);
  CHECK(none->empty());
}

TEST_CASE("a line that makes no sense is left out") {
  attached::ListReader reader;
  const auto list = reader.read(bytes("one\tcable\t0\t10\t3\tiOS\tno width\n"
                                      "two\tcable\t10\t10\t99\tiOS\tscale\n"
                                      "three\tcable\t10\n"
                                      "four\tcable\t10\t10\t1\tiOS\tgood\n\n"));
  REQUIRE(list);
  REQUIRE(list->size() == 1);
  CHECK(list->front().id == "four");
}

TEST_CASE("pictures come out whole, however they are cut") {
  using namespace std::string_view_literals;
  constexpr auto kAll = "\x03\0\0\0\x01"
                        "abc"
                        "\0\0\0\0\0"
                        "\x01\0\0\0\x02"
                        "d"sv;
  for (std::size_t size = 1; size <= kAll.size(); ++size) {
    attached::PictureReader reader;
    std::vector<video::Frame> frames;
    for (std::size_t at = 0; at < kAll.size(); at += size) {
      CHECK(reader.read(bytes(kAll.substr(at, size)),
                        [&](video::Frame frame) { frames.push_back(std::move(frame)); }));
    }
    REQUIRE(frames.size() == 3);
    CHECK(frames[0].whole);
    CHECK(frames[0].bytes.size() == 3);
    CHECK(frames[1].bytes.empty());
    CHECK_FALSE(frames[2].whole);
    CHECK(frames[0].codec == video::Codec::hevc);
    CHECK(frames[2].codec == video::Codec::h264);
    CHECK(frames[2].bytes == std::vector{std::byte{'d'}});
  }
  attached::PictureReader reader;
  CHECK_FALSE(reader.read(bytes("\xFF\xFF\xFF\xFF\x01"), [](const auto&) {}));
}

TEST_CASE("text stays on one line") {
  CHECK(attached::escaped("a\\n\nb\r") == "a\\\\n\\nb");
}
