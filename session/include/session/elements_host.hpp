#pragma once

#include <behind/behind.hpp>
#include <elements/elements.hpp>
#include <input/injector.hpp>
#include <net/link.hpp>

#include <atomic>
#include <functional>
#include <memory>
#include <optional>

namespace session {

// Tells another computer what is in the windows of this one, and does something with it.
class ElementsHost {
public:
  using Make = std::function<std::unique_ptr<elements::Reader>()>;
  using MakeInjector = std::function<std::optional<input::Injector>()>;
  using MakeHands = std::function<std::unique_ptr<behind::Hands>()>;
  // wake is called on another thread when it is time for update.
  explicit ElementsHost(std::function<void()> wake, Make make = elements::Reader::make,
                        MakeInjector makeInjector = input::Injector::make,
                        MakeHands makeHands = behind::Hands::make);
  ~ElementsHost();

  void allow(bool reading, bool acting);
  // Asked before anything is done in a window. Not empty if it may not be, and why.
  using Ask = std::function<std::string(std::uint32_t window)>;
  void askFirst(Ask ask) { ask_ = std::move(ask); }

  // Where something was done last.
  struct Working {
    std::uint32_t window{};
    std::string app{};
    elements::Place at{}; // On the desktop.
    bool operator==(const Working&) const = default;
  };
  [[nodiscard]] Working working() const;
  // When it last pressed keys of the person's keyboard, on which some fields insist.
  [[nodiscard]] net::Time typedAt() const;
  // False if the message is about something else.
  bool on(net::ByteView message, net::Link& link);
  void update(net::Link& link);

private:
  struct Work;
  struct Tools;
  // Gives the answer, or nothing as long as it has to be tried again.
  using Task = std::function<std::optional<net::Bytes>(Tools& tools)>;
  // On a thread of its own, because apps can take seconds to answer.
  void add(Task task);

  const std::function<void()> wake_;
  const Make make_;
  const MakeInjector makeInjector_;
  const MakeHands makeHands_;
  bool mayRead_{};
  bool mayAct_{};
  Ask ask_;
  std::shared_ptr<Work> work_; // The thread has it too, so nobody waits for that at the end.
};

} // namespace session
