#include "machine.hpp"

#include <doctest/doctest.h>

#include <algorithm>
#include <array>
#include <cstdlib>
#include <functional>
#include <iostream>
#include <string>

// Computers do anything to each other in any order, while they crash and the network fails. What
// goes wrong goes wrong again with the same seed.
//
//   chaos [first seed] [how many]
namespace {

using namespace std::chrono_literals;

class Chaos {
public:
  explicit Chaos(const std::uint64_t seed) : world_{seed} {
    for (auto* const each : all_) {
      each->pointer = desktop::PointerPlace{.x = 10, .y = 10};
      each->pointerShape = desktop::Pointer{.width = 1, .height = 1, .pixels = {0xFF000000}};
    }
    pair(laptop_, desk_);
    pair(tablet_, desk_);
    pair(tablet_, laptop_);
    world_.options.loss = static_cast<double>(pick(3)) * 0.05;
    world_.options.jitter = std::chrono::milliseconds{pick(60)};
  }

  // What is wrong at the end. Empty if nothing is.
  std::string run() {
    constexpr int kSteps = 400;
    for (int step = 0; step < kSteps; ++step) {
      act();
      world_.run(std::chrono::microseconds{world_.random()() % 400'000});
      controlled_ += std::ranges::any_of(all_, &Machine::controlled) ? 1 : 0;
      inCall_ +=
          std::ranges::any_of(all_, [](const auto* each) { return each->view.call.isIn; }) ? 1 : 0;
    }
    return settle();
  }
  // After how many steps someone used the mouse of someone else. Otherwise it tests nothing.
  [[nodiscard]] int controlled() const { return controlled_; }
  [[nodiscard]] int inCall() const { return inCall_; }

private:
  std::size_t pick(const std::size_t most) { return world_.random()() % most; }
  bool toss() { return pick(2) == 0; }

  void pair(Machine& one, Machine& other) {
    one.node().pair(other.address());
    world_.runUntil([&] { return other.sees(one).stage == app::Stage::showCode; }, 1min);
    one.node().enter(other.key(), other.sees(one).code);
    other.node().approve(one.key());
    world_.run(5s);
  }

  Machine& any() { return *all_.at(pick(all_.size())); }

  void act() {
    auto& one = any();
    auto& other = any();
    if (&one == &other) {
      return;
    }
    const auto key = other.key();
    auto& node = one.node();
    const std::array<std::function<void()>, 39> actions{
        [&] { node.pair(other.address()); },
        [&] { node.pair(key); },
        [&] { node.enter(key, other.sees(one).code); },
        [&] { node.enter(key, "123456"); },
        [&] { node.approve(key); },
        [&] { node.cancel(key); },
        [&] { node.invite({one.address()}, 60s, [&](const auto& made) { invitation_ = made; }); },
        [&] { node.join(invitation_); },
        [&] { node.share(key, {.invitation = invitation_}); },
        [&] { node.refuseShare(key); },
        [&] { pick(6) == 0 ? node.forget(key) : node.refresh(key); },
        [&] { node.use(key); },
        [&] { node.use(key); },
        [&] { node.answer(key, pick(4) != 0); },
        [&] { node.answer(key, true); },
        [&] { node.stopUsing(key); },
        [&] {
          node.changeUse(key, [&](app::Use& use) {
            (toss() ? use.control : toss() ? use.show : toss() ? use.paused : use.listen) = toss();
            use.screen = 7 + static_cast<std::uint32_t>(pick(3));
          });
        },
        [&] {
          node.changeSettings([&](app::Settings& settings) {
            if (auto* const known = settings.find(key)) {
              auto& may = known->may;
              (toss()   ? may.screen
               : toss() ? may.mouse
               : toss() ? may.keys
               : toss() ? may.shell
                        : may.clipboard) = pick(4) != 0;
              known->withoutAsking = toss();
            }
          });
        },
        [&] { node.close(pick(4) == 0); },
        [&] { node.pauseForThem(key, toss()); },
        [&] { node.stopShowing(key); },
        [&] { node.keepInput(key, toss()); },
        [&] { node.takeOver(key, toss()); },
        [&] { node.keepAwake(key, toss()); },
        [&] { use(node, key); },
        [&] { use(node, key); },
        [&] { use(node, key); },
        [&] { node.say(key, std::string(pick(3000), 'x')); },
        [&] { node.run(key, {static_cast<unsigned char>(pick(5))}, {.command = "x"}); },
        [&] { node.stopCommand(key, {static_cast<unsigned char>(pick(5))}); },
        [&] { node.ringUp(key); },
        [&] { node.answerCall(key, pick(4) != 0); },
        [&] { node.answerCall(key, true); },
        [&] { toss() ? node.muteInCall(toss()) : node.leaveCall(); },
        [&] { node.muteOther(session::VoiceCall::idOf(key)); },
        [&] { world_.cut(one.host(), toss()); },
        [&] { toss() ? world_.move(one.host()) : world_.leaveLocalNetwork(one.host(), toss()); },
        [&] {
          one.crash();
          world_.run(std::chrono::milliseconds{pick(3000)});
          one.start();
        },
        [&] {
          one.pointer->isHidden = toss();
          one.pointer->x = static_cast<double>(pick(700));
        }};
    actions.at(pick(actions.size()))();
  }

  void use(app::Node& node, const net::Key& key) {
    node.control(key, [&](auto& controller, auto& link) {
      const auto letter = static_cast<input::Key>(0x70004 + pick(4));
      const auto button = static_cast<input::Button>(1 + pick(3));
      switch (pick(6)) {
      case 0:
        return controller.key(toss() ? letter : 0x700E1, toss(), link);
      case 1:
        return controller.button(button, toss(), 1, link);
      case 2:
        return controller.write(std::string(pick(50), 'y'), link);
      case 3:
        return controller.scroll(120, -120, toss(), link);
      default:
        return controller.move({.screen = 7, .x = static_cast<double>(pick(100)) / 100, .y = 0.5},
                               link);
      }
    });
  }

  std::string settle() {
    world_.options = {};
    for (auto* const each : all_) {
      world_.cut(each->host(), false);
      world_.leaveLocalNetwork(each->host(), false);
      each->node().close(false);
      each->node().leaveCall();
      for (auto* const other : all_) {
        each->node().stopUsing(other->key());
      }
    }
    world_.run(2min);
    std::string wrong;
    for (const auto* const each : all_) {
      wrong += each->keysDown.empty() ? "" : " a key is down";
      wrong += each->buttonsDown.empty() ? "" : " a button is down";
      wrong += each->watching == 0 ? "" : " someone still watches";
      wrong += each->controlled ? " someone still has the mouse" : "";
      wrong += each->isMicrophoneOpen ? " a microphone is open" : "";
      wrong += each->hears == 0 ? "" : " something still plays";
    }
    return wrong;
  }

  World world_;
  Machine desk_{world_, "Desk"};
  Machine laptop_{world_, "Laptop"};
  Machine tablet_{world_, "Tablet"};
  std::array<Machine*, 3> all_{&desk_, &laptop_, &tablet_};
  session::Invitation invitation_;
  int controlled_{};
  int inCall_{};
};

} // namespace

int main(const int count, char** const arguments) {
  doctest::Context context; // The network of the tests checks some things itself.
  context.setAsDefaultForAssertsOutOfTestCases();
  const auto numberIn = [&](const int place, const std::uint64_t otherwise) {
    return count > place ? std::stoull(arguments[place]) : otherwise;
  };
  const auto first = numberIn(1, 1);
  const auto most = numberIn(2, 20);
  int failed = 0;
  for (auto seed = first; seed < first + most; ++seed) {
    std::cout << "seed " << seed << std::flush;
    Chaos chaos{seed};
    const auto wrong = chaos.run();
    std::cout << " used " << chaos.controlled() << " in a call " << chaos.inCall() << wrong << '\n';
    failed += wrong.empty() ? 0 : 1;
  }
  return failed == 0 ? EXIT_SUCCESS : EXIT_FAILURE;
}
