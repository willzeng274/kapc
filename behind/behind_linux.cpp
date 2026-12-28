#include <behind/behind.hpp>

namespace behind {
namespace {

// X11 programs ignore events that others send them, and Wayland has none.
class None final : public Hands {
public:
  video::Picture picture(std::uint32_t) override { fail(); }
  void click(std::uint32_t, const Place&, input::Button, int) override { fail(); }
  void drag(std::uint32_t, const Place&, const Place&) override { fail(); }
  void scroll(std::uint32_t, const Place&, int, int) override { fail(); }
  void press(std::uint32_t, const std::vector<input::Key>&) override { fail(); }
  void write(std::uint32_t, const std::string&) override { fail(); }

private:
  [[noreturn]] static void fail() {
    throw elements::Problem{"on Linux only elements can be used behind others, so bring the window "
                            "to the front and go on without it"};
  }
};

} // namespace

std::unique_ptr<Hands> Hands::make() {
  return std::make_unique<None>();
}

} // namespace behind
