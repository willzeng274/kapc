#include "phones.hpp"

#include "here.hpp"

#include <desktop/power.hpp>
#include <elements/elements.hpp>
#include <journal/guard.hpp>
#include <net/crypto.hpp>

#include <algorithm>
#include <chrono>
#include <mutex>
#include <optional>
#include <span>
#include <utility>

namespace app {
namespace {

using namespace std::chrono_literals;

// The other one connects within seconds, or not with this invitation.
constexpr auto kInviteAgainAfter = 30s;
constexpr auto kInvitationIsGoodFor = 60s;
// A port that is taken can be free a little later.
constexpr auto kStartAgainAfter = 30s;

// The same whenever it comes back, and next to those of kapc and kapc-agent.
std::uint16_t portOf(const std::string& id) {
  constexpr std::uint16_t kFirst = kPort + 16; // Those before it are for programs of kapc.
  constexpr std::uint16_t kPorts = 1024;       // So that two phones rarely want the same one.
  const auto hash = net::hash({}, std::as_bytes(std::span{id}));
  const auto number = std::to_integer<unsigned>(hash[0]) << 8 | std::to_integer<unsigned>(hash[1]);
  return static_cast<std::uint16_t>(kFirst + number % kPorts);
}

// The same on every computer, and nobody can find out the identifier from it.
std::string nameless(const std::string& id) {
  constexpr std::string_view kWhat = "kapc phone";
  const auto hash = net::hash(std::as_bytes(std::span{kWhat}), std::as_bytes(std::span{id}));
  constexpr std::string_view kDigits = "0123456789abcdef";
  std::string text;
  for (const auto byte : std::span{hash}.first<16>()) {
    text += kDigits[std::to_integer<unsigned>(byte) >> 4];
    text += kDigits[std::to_integer<unsigned>(byte) & 0xF];
  }
  return text;
}

// A phone plays and hears nothing here.
session::SoundShare::Devices silent() {
  const auto none = [](const auto&) { return sound::Device{}; };
  return {.system = none, .microphone = none, .speaker = none, .voice = none};
}

// Its windows cannot be read yet, and those of this computer are not its own.
class Nothing final : public elements::Reader {
public:
  [[nodiscard]] std::vector<elements::Window> windows() override { refuse(); }
  [[nodiscard]] elements::Tree read(std::uint32_t) override { refuse(); }
  void act(std::uint32_t, std::uint32_t, elements::Act, const std::string&) override { refuse(); }
  void bringToFront(std::uint32_t) override { refuse(); }
  [[nodiscard]] Field field(std::uint32_t, std::uint32_t) override { refuse(); }
  [[nodiscard]] std::string keyboardOwner() override { refuse(); }

private:
  [[noreturn]] static void refuse() {
    throw elements::Problem{"only pictures show what is on a phone, so use look"};
  }
};

} // namespace

session::Session::Parts partsOfPhone(const std::shared_ptr<attached::Devices>& devices,
                                     const std::string& id) {
  using session::ScreenHost;
  struct Shown final : ScreenHost::Pictures {
    std::shared_ptr<void> shown;
    explicit Shown(std::shared_ptr<void> showing) : shown{std::move(showing)} {}
    bool showPointer(bool) override { return true; } // It has none.
  };
  return {.wake = {},
          .onPicture = {},
          .take =
              [devices, id](const ScreenHost::Wanted&, video::Capture::OnPicture onPicture) {
                return std::make_shared<Shown>(devices->show(id, std::move(onPicture)));
              },
          .makeInjector = [devices, id] { return devices->injector(id); },
          .look = [] { return std::nullopt; },
          .whereIsPointer =
              [devices, id] {
                const auto [x, y] = devices->pointer(id);
                return std::optional{desktop::PointerPlace{.x = x, .y = y}};
              },
          .devices = silent(),
          .makeReader = [] { return std::make_unique<Nothing>(); },
          .makeHands = [] { return nullptr; },
          .lookForPerson = [] { return std::nullopt; }};
}

desktop::Status statusOfPhone(const attached::Device& device) {
  return {.system = device.system,
          .followsSwipes = true,
          .phone = nameless(device.id),
          .byCable = device.byCable};
}

struct Phones::Phone {
  std::uint16_t port{};
  net::Key key{};
  net::Time startedAt{};
  std::map<net::Key, net::Time> invitedAt;
  std::optional<desktop::Status> told;       // To others.
  std::unique_ptr<desktop::StayAwake> awake; // While someone uses it, this computer has to.

  // From its own thread.
  struct Known {
    std::mutex mutex;
    std::vector<app::Known> known;
    bool isUsed{};
  };
  std::shared_ptr<Known> state{std::make_shared<Known>()};
  std::unique_ptr<NodeThread> node; // Last, because it calls the others.
};

Phones::Phones(NodeThread& host, std::shared_ptr<attached::Devices> devices,
               std::filesystem::path folder, const std::uint16_t portOfOthers)
    : host_{host}, devices_{std::move(devices)}, folder_{std::move(folder)},
      portOfOthers_{portOfOthers} {}
Phones::~Phones() = default;

void Phones::set(const View& view) {
  view_ = view;
}

void Phones::start(const attached::Device& device) {
  auto& phone = phones_[device.id];
  if (!phone) {
    phone = std::make_unique<Phone>();
  } else if (phone->node || net::Clock::now() < phone->startedAt + kStartAgainAfter) {
    return;
  }
  phone->startedAt = net::Clock::now();
  phone->port = portOf(device.id);
  const auto file = folder_ / device.id / "settings";
  auto settings = load(file).settings;
  settings.name = device.name;
  settings.relay = view_.settings.relay;
  settings.fromAnywhere = view_.settings.fromAnywhere;
  save(settings, file);
  phone->key = net::keyPairFrom(settings.secret).open;
  phone->state->known = settings.known;
  journal::guard("phone", [&] {
    phone->node = std::make_unique<NodeThread>(
        phone->port, settings, Node::Talks{},
        Node::Parts{.onView =
                        [state = phone->state](const View& view) {
                          const std::scoped_lock lock{state->mutex};
                          state->isUsed = std::ranges::any_of(view.computers, [](const auto& each) {
                            return each.watchesUs || each.controlsUs;
                          });
                        },
                    .onPicture = [](const auto&, const auto&) {},
                    .onCopied = [](const auto&) {},
                    .onSettings =
                        [state = phone->state, file](const Settings& changed) {
                          save(changed, file);
                          const std::scoped_lock lock{state->mutex};
                          state->known = changed.known;
                        },
                    .onTalk = [](const auto&, const auto&) {},
                    .onNotice = [](const auto&) {},
                    .portOfOthers = portOfOthers_,
                    .session = [parts = partsOfPhone(devices_, device.id)] { return parts; },
                    .takesCalls = false});
  });
}

std::map<net::Key, session::May> Phones::allowed() const {
  std::map<net::Key, session::May> all{
      {net::keyPairFrom(view_.settings.secret).open, {.clipboard = false}}};
  for (const auto& known : view_.settings.known) {
    if (known.withoutAsking && known.may.screen) {
      all[known.key] = {.mouse = known.may.mouse, .keys = known.may.keys, .clipboard = false};
    }
  }
  return all;
}

bool Phones::isSharedElsewhere(const attached::Device& device) const {
  const auto own = phones_.find(device.id);
  const auto name = nameless(device.id);
  return std::ranges::any_of(view_.computers, [&](const Computer& other) {
    if (other.stage != Stage::connected || !other.about || other.about->status.phone != name ||
        (own != phones_.end() && own->second->key == other.key)) {
      return false;
    }
    if (other.about->status.isItself) { // It needs nobody.
      return true;
    }
    const bool isWired = other.about->status.byCable;
    // Both decide the same. Without a difference, the one that is there already goes on.
    return isWired != device.byCable
               ? isWired
               : own == phones_.end() || !own->second->node || other.key < own->second->key;
  });
}

void Phones::introduce(Phone& phone) {
  const auto now = net::Clock::now();
  std::vector<Known> known;
  {
    const std::scoped_lock lock{phone.state->mutex};
    known = phone.state->known;
  }
  const auto wanted = allowed();
  for (const auto& each : known) {
    const auto may = wanted.find(each.key);
    if (may == wanted.end()) {
      phone.node->tell([key = each.key](Node& node) { node.forget(key); });
    } else if (!each.withoutAsking || each.may != may->second) {
      phone.node->tell([key = each.key, rights = may->second](Node& node) {
        node.changeSettings([&](Settings& settings) {
          if (auto* const one = settings.find(key)) {
            one->withoutAsking = true;
            one->may = rights;
          }
        });
      });
    }
  }
  const auto isHere = [&](const net::Key& key) {
    const auto computer = std::ranges::find(view_.computers, key, &Computer::key);
    return net::keyPairFrom(view_.settings.secret).open == key ||
           (computer != view_.computers.end() && computer->stage == Stage::connected);
  };
  for (const auto& [key, may] : wanted) {
    auto& invitedAt = phone.invitedAt[key];
    if (std::ranges::find(known, key, &Known::key) != known.end() || !isHere(key) ||
        (invitedAt != net::Time{} && now < invitedAt + kInviteAgainAfter)) {
      continue;
    }
    invitedAt = now;
    const auto here = computerName() + ".local:" + std::to_string(phone.port);
    std::vector<std::string> places{here};
    if (const auto address = phone.node->relayAddress()) {
      places.push_back(*address);
    }
    phone.node->tell([&host = host_, places, to = key, port = phone.port](Node& node) {
      node.invite(places, kInvitationIsGoodFor,
                  [&host, to, port](const session::Invitation& invitation) {
                    host.tell([=](Node& each) {
                      each.bring(to, {.invitation = invitation, .port = port});
                    });
                  });
    });
  }
}

void Phones::lookAt(std::vector<std::string> addresses) {
  addresses_ = std::move(addresses);
}

void Phones::look() {
  if (!devices_) {
    return;
  }
  auto places = addresses_;
  for (const auto& computer : view_.computers) {
    if (computer.wayToPhone) {
      places.push_back("127.0.0.1:" + std::to_string(*computer.wayToPhone));
    }
  }
  devices_->lookAt(std::move(places));
  devices_->look(true, folder_);
  const auto list = devices_->list();
  std::erase_if(phones_, [&](const auto& entry) {
    return std::ranges::find(list, entry.first, &attached::Device::id) == list.end();
  });
  for (const auto& device : list) {
    if (isSharedElsewhere(device)) {
      const auto own = phones_.find(device.id);
      const bool isUsed = own != phones_.end() && own->second->awake != nullptr;
      if (!isUsed) { // Nobody loses the one that they look at.
        phones_.erase(device.id);
        continue;
      }
    }
    start(device);
    auto& phone = *phones_.at(device.id);
    if (!phone.node) {
      continue;
    }
    introduce(phone);
    const auto status = statusOfPhone(device);
    if (phone.told != status) {
      phone.told = status;
      phone.node->tell([screen = device.screen, status](Node& node) {
        node.setScreens({screen});
        node.setStatus(status, true, true);
      });
    }
    const std::scoped_lock lock{phone.state->mutex};
    if (phone.state->isUsed != (phone.awake != nullptr)) {
      phone.awake = phone.state->isUsed ? std::make_unique<desktop::StayAwake>(false) : nullptr;
    }
  }
}

} // namespace app
