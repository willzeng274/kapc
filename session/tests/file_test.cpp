#include "connected.hpp"

#include <session/file_share.hpp>

#include <session.hpp>

#include <filesystem>
#include <fstream>
#include <iterator>
#include <random>
#include <string>

namespace fs = std::filesystem;
using session::File;
using session::FileShare;
using session::FileState;

namespace {

// Side a sends files to side b.
struct Sharing {
  Connected both;
  FileShare from;
  FileShare to;
  fs::path folder{fs::temp_directory_path() /
                  ("kapc-files-" + std::to_string(std::random_device{}()))};

  Sharing() {
    fs::create_directory(folder);
    connect(both.a, from);
    connect(both.b, to);
  }
  ~Sharing() { fs::remove_all(folder); }

  void connectAgain() {
    both.~Connected();
    new (&both) Connected;
    connect(both.a, from);
    connect(both.b, to);
    from.resume(both.a.link());
    to.resume(both.b.link());
  }
  static void connect(Connected::Side& side, FileShare& share) {
    side.onMessage = [&](const net::MessageReceived& received) {
      CHECK(share.on(received.message, side.link()));
    };
    side.update = [&](const net::Time now) { return share.update(side.link(), now); };
  }

  // Returns the file as the receiver sees it.
  File offer(const std::string& name, const std::string& content) {
    std::ofstream{folder / name, std::ios::binary} << content;
    const auto before = to.files().size();
    REQUIRE(from.offer(folder / name, both.a.link()));
    REQUIRE(both.runUntil([&] { return to.files().size() > before; }));
    return to.files().back();
  }
  bool both_are(const FileState state) {
    return both.runUntil(
        [&] { return from.files().back().state == state && to.files().back().state == state; });
  }
  static std::string read(const fs::path& path) {
    std::ifstream file{path, std::ios::binary};
    return {std::istreambuf_iterator<char>{file}, {}};
  }
};

std::string noise(const std::size_t size) {
  std::minstd_rand random{1};
  std::string result(size, '\0');
  for (auto& letter : result) {
    letter = static_cast<char>(random());
  }
  return result;
}

} // namespace

TEST_CASE("a file arrives as it was") {
  Sharing test;
  for (const auto size :
       {std::size_t{0}, std::size_t{1}, std::size_t{262'144}, std::size_t{5'000'000}}) {
    CAPTURE(size);
    const auto content = noise(size);
    const auto offered = test.offer("photo.jpg", content);
    CHECK(offered.state == FileState::offered);
    CHECK(offered.name == "photo.jpg");
    CHECK(offered.size == size);
    const auto target = test.folder / "received.jpg";
    test.to.accept(offered.id, target, test.both.b.link());
    CHECK(test.both_are(FileState::done));
    CHECK(Sharing::read(target) == content);
    CHECK(!fs::exists(test.folder / "received.jpg.part"));
  }
}

TEST_CASE("a file that is stopped leaves nothing behind") {
  Sharing test;
  const auto offered = test.offer("large", noise(50'000'000));
  const auto target = test.folder / "received";
  test.to.accept(offered.id, target, test.both.b.link());
  REQUIRE(test.both.runUntil([&] { return test.to.files().back().moved > 0; }));
  SUBCASE("by the one that sends it") {
    test.from.stop(offered.id, true, &test.both.a.link());
  }
  SUBCASE("by the one that wants it") {
    test.to.stop(offered.id, false, &test.both.b.link());
  }
  CHECK(test.both_are(FileState::cancelled));
  CHECK(!fs::exists(target));
  CHECK(!fs::exists(test.folder / "received.part"));
}

TEST_CASE("a file goes on where it was after the connection was lost") {
  Sharing test;
  const auto content = noise(50'000'000);
  const auto offered = test.offer("large", content);
  const auto target = test.folder / "received";
  test.to.accept(offered.id, target, test.both.b.link());
  REQUIRE(test.both.runUntil([&] { return test.to.files().back().moved > 1'000'000; }));
  test.from.wait();
  test.to.wait();
  const auto moved = test.to.files().back().moved;
  CHECK(test.to.files().back().state == FileState::waiting);
  CHECK(!fs::exists(target));

  SUBCASE("it arrives as it was") {
    test.connectAgain();
    REQUIRE(
        test.both.runUntil([&] { return test.from.files().back().state == FileState::moving; }));
    CHECK(test.from.files().back().moved >= moved);
    CHECK(test.both_are(FileState::done));
    CHECK(Sharing::read(target) == content);
  }
  SUBCASE("unless it was changed") {
    std::ofstream{test.folder / "large", std::ios::binary} << noise(50'000'001);
    test.connectAgain();
    CHECK(test.both_are(FileState::failed));
  }
  SUBCASE("unless someone stopped it before") {
    test.to.stop(offered.id, false, nullptr);
    test.connectAgain();
    CHECK(test.both_are(FileState::cancelled));
  }
  SUBCASE("unless the one that sends it started again") {
    test.from.~FileShare();
    new (&test.from) FileShare;
    test.connectAgain();
    CHECK(test.both.runUntil([&] { return test.to.files().back().state == FileState::failed; }));
  }
  SUBCASE("a new one is not taken for one from before a restart") {
    test.connectAgain();
    REQUIRE(test.both_are(FileState::done));
    test.from.~FileShare();
    new (&test.from) FileShare;
    test.connectAgain();
    const auto next = test.offer("next", content);
    test.to.accept(next.id, test.folder / "next copy", test.both.b.link());
    REQUIRE(test.both.runUntil([&] { return test.to.files().back().moved > 1'000'000; }));
    test.from.wait();
    test.to.wait();
    test.connectAgain();
    CHECK(test.both_are(FileState::done));
    CHECK(Sharing::read(test.folder / "next copy") == content);
  }
  SUBCASE("also when both started again") {
    const auto restart = [](FileShare& share) {
      const auto before = share.unfinished();
      share.~FileShare();
      new (&share) FileShare{before};
    };
    restart(test.from);
    restart(test.to);
    CHECK(test.to.files().back().moved == moved); // From the disk.
    SUBCASE("it arrives as it was") {
      test.connectAgain();
      CHECK(test.both_are(FileState::done));
      CHECK(Sharing::read(target) == content);
    }
    SUBCASE("unless it was changed") {
      std::ofstream{test.folder / "large", std::ios::binary} << noise(50'000'001);
      test.connectAgain();
      CHECK(test.both_are(FileState::failed));
    }
    SUBCASE("unless what had arrived is not the same any more") {
      std::fstream part{test.folder / "received.part",
                        std::ios::binary | std::ios::in | std::ios::out};
      part.put(static_cast<char>(content.front() + 1));
      part.close();
      test.connectAgain();
      CHECK(test.both_are(FileState::failed));
      CHECK(!fs::exists(target));
    }
    SUBCASE("unless it was forgotten") {
      test.to.forget();
      test.connectAgain();
      CHECK(test.both_are(FileState::cancelled));
    }
  }
  SUBCASE("unless the one that wants it lost everything") {
    test.to.forget();
    test.to.~FileShare();
    new (&test.to) FileShare;
    test.connectAgain();
    CHECK(test.both.runUntil([&] { return test.from.files().back().state == FileState::failed; }));
  }
  CHECK(!fs::exists(test.folder / "received.part"));
}

TEST_CASE("an answer that got lost with the connection still counts") {
  Sharing test;
  const auto offered = test.offer("a", "content");
  test.to.accept(offered.id, test.folder / "b", test.both.b.link());
  test.from.wait();
  test.to.wait();
  test.connectAgain();
  CHECK(test.both_are(FileState::done));
  CHECK(Sharing::read(test.folder / "b") == "content");
}

TEST_CASE("a file that nobody wants does not move") {
  Sharing test;
  const auto offered = test.offer("a", "content");
  test.to.stop(offered.id, false, &test.both.b.link());
  CHECK(test.both_are(FileState::declined));
  CHECK(test.from.files().back().moved == 0);
}

TEST_CASE("a file that is gone or cannot be written stops") {
  Sharing test;
  const auto offered = test.offer("a", "content");
  SUBCASE("gone") {
    fs::remove(test.folder / "a");
    test.to.accept(offered.id, test.folder / "b", test.both.b.link());
  }
  SUBCASE("cannot be written") {
    test.to.accept(offered.id, test.folder / "no such folder" / "b", test.both.b.link());
  }
  CHECK(test.both_are(FileState::failed));
  CHECK(!test.from.offer(test.folder / "missing", test.both.a.link()));
  CHECK(!test.from.offer(test.folder, test.both.a.link()));
}

TEST_CASE("nothing arrives that was not accepted") {
  Sharing test;
  const auto offered = test.offer("a", "content");
  net::Bytes message;
  const net::Bytes data(7, std::byte{1});
  REQUIRE(kapb::encode(session::FilePart{.id = offered.id, .at = 0, .data = data}, message));
  CHECK(test.to.on(message, test.both.b.link()));
  CHECK(test.to.files().back().moved == 0);
  CHECK(test.to.files().back().state == FileState::offered);
}

TEST_CASE("names from another computer are safe") {
  CHECK(session::safeName("Résumé 2.pdf") == "Résumé 2.pdf");
  CHECK(session::safeName("../../.zshrc") == "_.._.zshrc");
  CHECK(session::safeName("..") == "file");
  CHECK(session::safeName("") == "file");
  CHECK(session::safeName("C:\\a\nb") == "C__a_b");
  CHECK(session::safeName("name. . ") == "name");
  std::string umlauts;
  for (int letter = 0; letter < 200; ++letter) {
    umlauts += "ü";
  }
  CHECK(session::safeName(umlauts).size() == 254);
}
