#pragma once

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
  // wake is called on another thread when it is time for update.
  explicit ElementsHost(std::function<void()> wake, Make make = elements::Reader::make,
                        MakeInjector makeInjector = input::Injector::make);
  ~ElementsHost();

  void allow(bool reading, bool acting);
  // False if the message is about something else.
  bool on(net::ByteView message, net::Link& link);
  void update(net::Link& link);

private:
  struct Work;
  // Gives the answer, or nothing as long as it has to be tried again.
  using Task = std::function<std::optional<net::Bytes>(elements::Reader& reader,
                                                       const std::atomic<bool>& mayAct)>;
  // On a thread of its own, because apps can take seconds to answer.
  void add(Task task);

  const std::function<void()> wake_;
  const Make make_;
  const MakeInjector makeInjector_;
  bool mayRead_{};
  bool mayAct_{};
  std::shared_ptr<Work> work_; // The thread has it too, so nobody waits for that at the end.
};

} // namespace session
