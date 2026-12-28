#include <journal/journal.hpp>

#include <doctest/doctest.h>

#include <fstream>
#include <iterator>
#include <random>

using namespace std::chrono_literals;
namespace fs = std::filesystem;

namespace {

struct Folder {
  fs::path path{fs::temp_directory_path() /
                ("kapc-journal-" + std::to_string(std::random_device{}()))};
  ~Folder() {
    journal::close();
    fs::remove_all(path);
  }
};

std::string read(const fs::path& path) {
  std::ifstream file{path};
  return {std::istreambuf_iterator<char>{file}, {}};
}

} // namespace

TEST_CASE("each thing that happened is one line, whatever is in it") {
  const Folder folder;
  const auto file = folder.path / "new" / "journal";
  journal::write("too early");
  journal::open(file);
  journal::write("connected", {{"route", "local network\n2"}, {"delay_ms", 1500us}, {"new", true}});
  journal::close();
  const auto text = read(file);
  CHECK(text.ends_with("Z connected route=local_network_2 delay_ms=2 new=yes\n"));
  CHECK(text.find("early") == std::string::npos);
  CHECK(journal::toText({}) == "1970-01-01T00:00:00.000Z");
}

TEST_CASE("it never gets large, and keeps what was just before") {
  const Folder folder;
  const auto file = folder.path / "journal";
  journal::open(file, 1000);
  for (int each = 0; each < 100; ++each) {
    journal::write("line", {{"number", each}});
  }
  journal::close();
  CHECK(fs::file_size(file) <= 1000);
  CHECK(fs::file_size(file.string() + ".old") <= 1000);
  CHECK(read(file).find("number=99\n") != std::string::npos);
}
