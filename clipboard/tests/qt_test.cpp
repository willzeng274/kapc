#include <clipboard/clipboard.hpp>

#include <QDeadlineTimer>
#include <QGuiApplication>
#include <doctest/doctest.h>

#include <cstdlib>
#include <string>

namespace {

clipboard::Form form(const std::string& type, const std::string& value) {
  const auto* const start = reinterpret_cast<const std::byte*>(value.data());
  return {type, {start, start + value.size()}};
}

// Only where it cannot get in anyone's way. Uses xclip as the other program.
bool isBusy() {
  return std::getenv("KAPC_TEST_INPUT") == nullptr;
}

void handleEvents() {
  constexpr int kMilliseconds = 200;
  for (const QDeadlineTimer end{kMilliseconds}; !end.hasExpired();) {
    QCoreApplication::processEvents(QEventLoop::AllEvents, 1);
  }
}

} // namespace

TEST_CASE("copying between this and another program" * doctest::skip(isBusy())) {
  int count = 0;
  const QGuiApplication application{count, nullptr};
  clipboard::Clipboard clipboard;
  handleEvents();
  static_cast<void>(clipboard.changed());

  REQUIRE(std::system("printf 'Grüße' | xclip -selection clipboard >/dev/null 2>&1") == 0);
  handleEvents();
  const auto content = clipboard.changed();
  REQUIRE(content);
  CHECK(content->front().front() == form("text/plain", "Grüße"));
  CHECK(!clipboard.changed());

  clipboard.write({{form("text/plain", "back"), form("apple:something", "x")}});
  handleEvents();
  CHECK(!clipboard.changed());
  REQUIRE(std::system("(timeout 2 xclip -selection clipboard -o > /tmp/kapc-copied) &") == 0);
  handleEvents();
  CHECK(std::system("test \"$(cat /tmp/kapc-copied)\" = back") == 0);
}
