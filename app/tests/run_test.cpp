#include "run.hpp"

#include <doctest/doctest.h>

#include <fstream>
#include <random>

namespace fs = std::filesystem;

TEST_CASE("a run says whether the one before ended by itself, and all of it is in the report") {
  const auto folder =
      fs::temp_directory_path() / ("kapc-run-" + std::to_string(std::random_device{}()));
  fs::create_directories(folder);
  const auto text = [&] { return app::report(folder, "1.2.3"); };
  {
    const app::Run first{folder, "kapc", "1.2.3"};
  }
  {
    const app::Run second{folder, "kapc", "1.2.3"};
  }
  CHECK(text().starts_with("kapc 1.2.3 "));
  CHECK(text().find("==== journal\n") != std::string::npos);
  CHECK(text().find("did_not_end_by_itself") == std::string::npos);

  std::ofstream{folder / "running"} << "kapc\n"; // As a crash leaves it.
  std::ofstream{folder / "crash"} << "kapc.exe+0x1234\n";
  {
    const app::Run third{folder, "kapc", "1.2.3"};
  }
  CHECK(text().find("did_not_end_by_itself left_a_crash=yes") != std::string::npos);
  CHECK(text().find("kapc.exe+0x1234") != std::string::npos);
  {
    const app::Run fourth{folder, "kapc", "1.2.3"};
  }
  CHECK(text().find("left_a_crash=no") == std::string::npos);
  fs::remove_all(folder);
}
