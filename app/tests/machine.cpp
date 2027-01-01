#include "machine.hpp"

#include <input/native.hpp>

#include <algorithm>

// The mouse and keyboard.
class Machine::Hands final : public input::Injector::Native {
public:
  explicit Hands(Machine& machine) : machine_{machine} { machine_.controlled = true; }
  ~Hands() override { machine_.controlled = false; }

  void move(const double x, const double y, const std::set<input::Button>&) override {
    if (machine_.pointer) {
      machine_.pointer->x = x;
      machine_.pointer->y = y;
    }
  }
  void moveBy(int, int, const std::set<input::Button>&) override {}
  void button(const input::Button button, const bool down, int) override {
    down ? static_cast<void>(machine_.buttonsDown.insert(button))
         : static_cast<void>(machine_.buttonsDown.erase(button));
  }
  void scroll(int, int, bool) override {}
  void key(int, const input::Key key, const bool down, bool) override {
    if (down) {
      machine_.pressed.push_back(key);
    }
    down ? static_cast<void>(machine_.keysDown.insert(key))
         : static_cast<void>(machine_.keysDown.erase(key));
  }

private:
  Machine& machine_;
};

namespace {

net::Key makeSecret(std::mt19937_64& random) {
  net::Key secret;
  std::ranges::generate(secret, [&] { return static_cast<std::byte>(random()); });
  return secret;
}

} // namespace

Machine::Machine(World& world, const std::string& name)
    : settings{.secret = makeSecret(world.random()), .name = name, .known = {}},
      seat_{std::make_unique<input::Injector::Seat>()}, world_{world}, host_{world.add()} {
  start();
}
Machine::~Machine() {
  crash();
}

namespace {

class Script final : public shell::Command {
public:
  explicit Script(std::shared_ptr<Machine::Running> running) : running_{std::move(running)} {}
  ~Script() override { running_->isGone = true; }
  void stop() override { running_->ended = {.how = shell::Ended::How::stopped}; }
  std::string take() override { return std::exchange(running_->output, {}); }
  std::optional<shell::Ended> ended() override {
    return running_->output.empty() ? running_->ended : std::nullopt;
  }

private:
  std::shared_ptr<Machine::Running> running_;
};

} // namespace

net::Key Machine::key() const {
  return net::keyPairFrom(settings.secret).open;
}

std::string Machine::tailnetAddress() const {
  const auto written = net::toString(world_.tailnetAddress(host_));
  return written.substr(1, written.rfind(']') - 1);
}

session::Session::Parts Machine::parts() {
  const auto silence = [](const auto&) { return std::make_shared<int>(); };
  return {
      .wake = {},
      .onPicture = {},
      .take =
          [this](const auto& wanted, const auto&) {
            ++watching;
            showsPointer = wanted.withPointer;
            return std::shared_ptr<session::ScreenHost::Pictures>{new session::ScreenHost::Pictures,
                                                                  [this](auto* gone) {
                                                                    --watching;
                                                                    delete gone;
                                                                  }};
          },
      .makeInjector =
          [this] { return seat_->join([this] { return std::make_unique<Hands>(*this); }); },
      .look = [this] { return pointerShape; },
      .whereIsPointer = [this] { return pointer; },
      .devices = {.system = silence, .microphone = silence, .speaker = silence, .voice = silence}};
}

void Machine::waitAtRelay() {
  waitsAtRelay_ = true;
  node_->setMeetingPlace({.address = net::toString(world_.relayAddress(host_))});
  node_->setStatus({.system = "Test"}, true, true);
}

void Machine::start() {
  crash();
  node_ = std::make_unique<app::Node>(
      world_.plug(host_), settings, talks,
      app::Node::Parts{
          .onView =
              [this](app::View now) {
                view = std::move(now);
                onView();
              },
          .onPicture = [](const net::Key&, const video::Picture&) {},
          .onCopied = [this](clipboard::Content content) { copied = std::move(content); },
          .onSettings = [this](const app::Settings& changed) { settings = changed; },
          .onTalk = [this](const net::Key& key, const session::Talk& talk) { talks[key] = talk; },
          .onNotice =
              [this](const app::Notice& notice) {
                notices.push_back(notice);
                onNotice(notice);
              },
          .onOrder = [this](const net::Key&,
                            const session::Order& order) { orders[order.id] = order; },
          .files = files,
          .onFiles = [this](const net::Key& key, const auto& now) { files[key] = now; },
          .isFirstTime = [this](const session::CommandId& id) { return started.insert(id).second; },
          .lookUp = [this](const std::string& host, std::uint16_t,
                           const auto& done) { done(world_.lookUp(host)); },
          .portOfOthers = World::kPort,
          .session = [this] { return parts(); },
          .startCommand =
              [this](const shell::Wish& wish, const auto&) {
                commands.push_back(std::make_shared<Running>(Running{.text = wish.command}));
                return std::make_unique<Script>(commands.back());
              },
          .callDevices = {.speaker =
                              [this](const auto&) {
                                ++hears;
                                return sound::Device{this, [this](void*) { --hears; }};
                              },
                          .microphone =
                              [this](const auto&) {
                                isMicrophoneOpen = true;
                                return sound::Device{this,
                                                     [this](void*) { isMicrophoneOpen = false; }};
                              },
                          .clock = [](const auto&) { return sound::Device{}; }}});
  node_->setScreens(
      {{.id = 7, .name = "Main", .pixels = {320, 180}, .place = {320, 180}},
       {.id = 8, .name = "Side", .pixels = {320, 180}, .left = 320, .place = {320, 180}}});
  world_.start(host_, [this] { node_->run(); });
  if (waitsAtRelay_) {
    waitAtRelay();
  }
}

void Machine::stop() {
  node_->sayGoodbye();
  crash();
}

void Machine::crash() {
  world_.crash(host_);
  node_.reset();
  view = {};
}

app::Computer Machine::sees(const Machine& other) const {
  const auto found = std::ranges::find(view.computers, other.key(), &app::Computer::key);
  return found == view.computers.end() ? app::Computer{} : *found;
}

bool Machine::wasTold(const app::Notice::What what) const {
  return std::ranges::find(notices, what, &app::Notice::what) != notices.end();
}
