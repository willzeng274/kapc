#include "run.hpp"

#include "crash.hpp"

#include <desktop/status.hpp>
#include <journal/build.hpp>
#include <journal/journal.hpp>

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <fstream>
#include <iterator>
#include <system_error>
#include <utility>
#include <vector>

namespace app {
namespace {

namespace fs = std::filesystem;

// There while it runs.
constexpr const char* kRunning = "running";
constexpr const char* kCrash = "crash";
constexpr const char* kCrashBefore = "crash.old";

std::string read(const fs::path& file) {
  std::ifstream in{file, std::ios::binary};
  return {std::istreambuf_iterator<char>{in}, {}};
}

} // namespace

Run::Run(fs::path folder, const std::string& program, const std::string& version)
    : folder_{std::move(folder)}, running_{(folder_ / kRunning).string()} {
  journal::open(folder_ / "journal");
  std::error_code error;
  const bool endedBadly = fs::exists(folder_ / kRunning, error);
  if (endedBadly) {
    // Crashed, or was killed, or the computer lost its power.
    const bool crashed = fs::exists(folder_ / kCrash, error);
    journal::write("did_not_end_by_itself", {{"left_a_crash", crashed}});
    if (crashed) {
      fs::rename(folder_ / kCrash, folder_ / kCrashBefore, error);
    }
  }
  std::ofstream{folder_ / kRunning} << program << '\n';
  journal::write("started",
                 {{"program", program}, {"version", version}, {"commit", journal::commit()}});
  noteCrashesIn(folder_ / kCrash);
}

Run::~Run() {
  journal::write("ended");
  journal::close();
  std::error_code ignored;
  fs::remove(folder_ / kRunning, ignored);
}

void Run::endNow() const noexcept {
  std::remove(running_.c_str());
}

std::string report(const fs::path& folder, const std::string& version) {
  std::string text = "kapc " + version + " " + std::string{journal::commit()} + "\n" +
                     desktop::currentStatus().system + "\n" +
                     journal::toText(std::chrono::system_clock::now()) + "\n";
  const auto add = [&](const fs::path& file) {
    if (const auto content = read(file); !content.empty()) {
      text += "\n==== " + file.filename().string() + "\n" + content;
    }
  };
  add(folder / kCrash);
  add(folder / kCrashBefore);
  std::ranges::for_each(crashesOfSystem(), add);
  add(folder / "journal.old");
  add(folder / "journal");
  return text;
}

} // namespace app
