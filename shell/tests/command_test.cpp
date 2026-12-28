#include <shell/command.hpp>

#include <doctest/doctest.h>

#include <chrono>
#include <filesystem>
#include <fstream>
#include <thread>

#ifdef _WIN32
#include <windows.h>
#endif

using namespace std::chrono_literals;
using shell::Ended;

namespace {

#ifdef _WIN32
constexpr const char* kSlow = "Write-Output started; Start-Sleep 60";
#else
constexpr const char* kSlow = "echo started; sleep 60";
#endif

// The PowerShell of Wine does nothing.
bool hasShell() {
#ifdef _WIN32
  const bool isWine = GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "wine_get_version") != nullptr;
  if (isWine) {
    MESSAGE("not tested, because Wine has no PowerShell");
  }
  return !isWine;
#else
  return true;
#endif
}

struct Result {
  std::string output;
  Ended ended;
};

// Everything that it wrote, and how it ended.
Result finish(shell::Command& command) {
  Result result;
  const auto end = std::chrono::steady_clock::now() + 20s;
  while (std::chrono::steady_clock::now() < end) {
    result.output += command.take();
    if (const auto ended = command.ended()) {
      result.ended = *ended;
      return result;
    }
    std::this_thread::sleep_for(5ms);
  }
  FAIL("it goes on");
  return result;
}

Result run(const std::string& text, const std::filesystem::path& folder = {}) {
  const auto command = shell::start({text, folder}, [] {});
  return finish(*command);
}

void waitForOutput(shell::Command& command) {
  const auto end = std::chrono::steady_clock::now() + 10s;
  while (command.take().empty() && std::chrono::steady_clock::now() < end) {
    std::this_thread::sleep_for(5ms);
  }
}

} // namespace

TEST_CASE("a command says what it wrote and how it ended") {
  if (!hasShell()) {
    return;
  }
  const auto [output, ended] = run("echo hello; exit 3");
  CHECK(output.starts_with("hello"));
  CHECK(ended == Ended{.how = Ended::How::exited, .code = 3});
}

TEST_CASE("it can be stopped, and its folder has to exist") {
  if (!hasShell()) {
    return;
  }
  const auto command = shell::start({kSlow, {}}, [] {});
  waitForOutput(*command);
  const auto before = std::chrono::steady_clock::now();
  command->stop();
  CHECK(finish(*command).ended.how == Ended::How::stopped);
  CHECK(std::chrono::steady_clock::now() - before < 6s);

  const auto missing = run("echo hello", "/no/such/folder");
  CHECK(missing.ended.how == Ended::How::notStarted);
  CHECK(missing.output.empty());
}

#ifndef _WIN32
TEST_CASE("folders are meant as in a terminal") {
  const auto home = run("pwd").output;
  CHECK(run("pwd", "~").output == home);
  CHECK(run("cd ..; pwd", "/usr/bin").output == "/usr\n");
}

TEST_CASE("everything that it started ends with it") {
  const auto mark = std::filesystem::temp_directory_path() / "kapc-shell-test";
  std::filesystem::remove(mark);
  {
    const auto command = shell::start(
        {"(trap '' TERM; sleep 4; touch '" + mark.string() + "') & echo started; wait", {}}, [] {});
    waitForOutput(*command);
  }
  std::this_thread::sleep_for(2s);
  CHECK(!std::filesystem::exists(mark));
}

TEST_CASE("something left in the background does not keep a command going") {
  const auto before = std::chrono::steady_clock::now();
  const auto [output, ended] = run("sleep 30 & echo done");
  CHECK(output == "done\n");
  CHECK(ended.how == Ended::How::exited);
  CHECK(std::chrono::steady_clock::now() - before < 10s);
}

TEST_CASE("nor when it never stops writing") {
  const auto [output, ended] = run("(yes & yes & yes & yes &); echo done");
  CHECK(ended.how == Ended::How::exited);
}

TEST_CASE("much output waits until someone takes it, and none is lost") {
  const auto command = shell::start({"head -c 5000000 /dev/zero | tr '\\0' x", {}}, [] {});
  std::this_thread::sleep_for(300ms);
  CHECK(finish(*command).output.size() == 5'000'000);
}
#endif
