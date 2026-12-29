#include "calls.hpp"
#include "server.hpp"

#include <here.hpp>
#include <journal/guard.hpp>
#include <run.hpp>

#include <atomic>
#include <chrono>
#include <csignal>
#include <cstdlib>
#include <exception>
#include <filesystem>
#include <iostream>
#include <mutex>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

namespace {

constexpr std::string_view kUsage =
    "kapc-agent <folder> [--name <name>] [--port <port>] [--address <host>]\n"
    "           [--ports none|given|any] [--secrets <command>]\n"
    "           [--anywhere <name of a secret>]\n\n"
    "An MCP server on its standard input and output. Each folder is one agent with its own\n"
    "devices. Devices see it by its name. They find it on the same network, and elsewhere at the\n"
    "address and the UDP port, or through a relay.\n\n"
    "With any, the agent can make a port on a device lead to each port of this computer. With\n"
    "given, only where whoever passes its calls on says, in `target`. The usual is none.\n\n"
    "The command for secrets gets a name after it and writes the password, such as: op read.\n"
    "The agent only ever says the name, and it only goes into password fields. With anywhere,\n"
    "that one goes into others too.\n";

// Next to the one of kapc, so that both can run here.
constexpr std::uint16_t kPort = app::kPort + 1;

struct Wish {
  std::filesystem::path folder;
  std::string name;
  std::uint16_t port{kPort};
  std::vector<std::string> addresses;
  agent::Server::Ports ports{};
  std::string secrets{};
  std::set<std::string> anywhere{};
};

std::optional<Wish> toWish(const std::vector<std::string>& given) {
  if (given.empty() || given.size() % 2 == 0 || given.front().starts_with('-')) {
    return std::nullopt;
  }
  Wish wish{.folder = given.front(), .name = {}, .addresses = {}};
  for (std::size_t at = 1; at < given.size(); at += 2) {
    const auto& value = given[at + 1];
    if (given[at] == "--name") {
      wish.name = value;
    } else if (given[at] == "--address") {
      wish.addresses.push_back(value);
    } else if (given[at] == "--secrets") {
      wish.secrets = value;
    } else if (given[at] == "--anywhere") {
      wish.anywhere.insert(value);
    } else if (given[at] == "--ports" && (value == "none" || value == "given" || value == "any")) {
      using Ports = agent::Server::Ports;
      wish.ports = value == "none" ? Ports::none : value == "given" ? Ports::given : Ports::any;
    } else if (const auto port = net::split("host:" + value).port; given[at] == "--port" && port) {
      wish.port = *port;
    } else {
      return std::nullopt;
    }
  }
  return wish;
}

void run(const Wish& wish) {
  const auto file = wish.folder / "settings";
  // It waits for lines, so a signal ends it at once.
  static std::optional<app::Run> thisRun;
  thisRun.emplace(wish.folder, "kapc-agent", KAPC_VERSION);
  std::signal(SIGTERM, [](int) {
    thisRun->endNow();
    std::_Exit(EXIT_SUCCESS);
  });
  auto settings = app::load(file).settings;
  if (!wish.name.empty() || settings.name.empty()) {
    settings.name = wish.name.empty() ? "Agent on " + app::computerName() : wish.name;
  }
  // Large enough to read, and pictures of letters should be sharp.
  settings.stream = {.quality = app::Quality::balanced, .perSecond = app::kPerSecond.front()};
  settings.prefer = session::Prefer::sharp;
  if (!app::save(settings, file)) {
    throw std::runtime_error{"nothing can be stored in " + wish.folder.string()};
  }
  agent::Devices devices{{.port = wish.port,
                          .settings = settings,
                          .onSettings = [&](const auto& changed) { app::save(changed, file); }}};
  auto addresses = wish.addresses;
  addresses.push_back(app::computerName() + ".local"); // On the same network.
  for (auto& address : addresses) {
    if (!net::split(address).port) {
      if (address.find(':') != std::string::npos) { // IPv6
        address.insert(0, 1, '[').push_back(']');
      }
      address.append(":").append(std::to_string(wish.port));
    }
  }
  agent::Server server{devices, addresses, wish.ports,
                       wish.secrets.empty() ? agent::Secrets::Get{}
                                            : agent::Secrets::from(wish.secrets),
                       wish.anywhere};

  std::atomic<bool> isOver{};
  std::thread idle{[&] {
    while (!isOver) {
      std::this_thread::sleep_for(std::chrono::seconds{1});
      journal::guard("idle", [&] { devices.stopIdle(); });
    }
  }};
  std::mutex writing;
  {
    agent::Calls calls{[&](const std::string& message) {
      if (const auto answer = server.handle(message)) {
        const std::scoped_lock lock{writing};
        std::cout << *answer << std::endl;
      }
    }};
    for (std::string line; std::getline(std::cin, line);) {
      if (!line.empty()) {
        calls.add(line, server.queueOf(line));
      }
    }
  }
  isOver = true;
  idle.join();
  std::signal(SIGTERM, SIG_DFL);
  thisRun.reset();
}

} // namespace

int main(const int count, char** const arguments) {
  const auto wish = toWish({arguments + 1, arguments + count});
  if (!wish) {
    std::cerr << kUsage;
    return EXIT_FAILURE;
  }
  try {
    run(*wish);
  } catch (const std::exception& error) {
    std::cerr << "kapc-agent cannot start: " << error.what() << '\n';
    return EXIT_FAILURE;
  }
  return EXIT_SUCCESS;
}
