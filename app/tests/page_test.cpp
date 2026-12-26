#include "ui/main_page.hpp"

#include <SDL3/SDL.h>
#include <doctest/doctest.h>

#include <cstdlib>
#include <string>

using app::Computer;
using app::Model;
using app::Stage;
using session::Access;
using session::FileState;

namespace {

constexpr std::uint16_t kPort = 48663;

net::Key keyOf(const char letter) {
  net::Key key{};
  key.fill(static_cast<std::byte>(letter));
  return key;
}

// With KAPC_SHOW set to a folder, it leaves pictures of the pages there.
void keep(SDL_Renderer* const renderer, const std::string& name) {
  if (const char* const folder = std::getenv("KAPC_SHOW")) {
    SDL_Surface* const picture = SDL_RenderReadPixels(renderer, nullptr);
    SDL_SavePNG(picture, (std::string{folder} + "/" + name + ".png").c_str());
    SDL_DestroySurface(picture);
  }
}

} // namespace

TEST_CASE("every page can be drawn") {
  if (!SDL_Init(SDL_INIT_VIDEO)) {
    MESSAGE("there is no screen here");
    return;
  }
  {
    app::Node node{{.secret = net::makeKeyPair().secret, .name = "Laptop"},
                   {.onChange = [] {},
                    .onPicture = [](const auto&, const auto&) {},
                    .onCopied = [](const auto&) {},
                    .onSettings = [](const auto&) {},
                    .onFailed = [](const auto&) {},
                    .port = kPort}};
    app::Window window{"kapc", 860, 600, SDL_WINDOW_HIDDEN};
    app::MainPage page{node, window.native()};
    Model model{.computers = {}, .settings = node.settings(), .problem = {}};
    const auto draw = [&](const std::string& name) {
      for (int frame = 0; frame < 3; ++frame) {
        window.draw([] {}, [&] { page.draw(model); });
      }
      keep(window.renderer(), name);
      window.present();
    };
    draw("empty");

    Computer desk{.key = keyOf('d'), .name = "Desk", .known = true, .nearby = true};
    Computer laptop{.key = keyOf('l'), .name = "Old laptop", .nearby = true};
    Computer office{.key = keyOf('o'), .name = "Büro", .known = true};
    model.computers = {desk, office, laptop};
    page.select(desk.key);
    draw("away");
    page.select(laptop.key);
    draw("new");
    model.computers[2].stage = Stage::typeCode;
    draw("type");
    model.computers[2].stage = Stage::showCode;
    model.computers[2].code = "493027";
    draw("show");

    auto& connected = model.computers[0];
    connected.stage = Stage::connected;
    connected.roundTrip = std::chrono::microseconds{4200};
    connected.theirs = Access::asked;
    connected.said = {
        {true, "Did you get the photo?"},
        {false,
         "Yes, it is great. I put it into the presentation, on the page after the introduction."}};
    connected.files = {{.id = 1,
                        .sending = false,
                        .name = "notes.pdf",
                        .size = 2'400'000,
                        .state = FileState::offered},
                       {.id = 1,
                        .sending = true,
                        .name = "photo.heic",
                        .size = 5'000'000,
                        .moved = 3'100'000,
                        .state = FileState::moving}};
    model.problem = "It did not work with Attic.";
    page.select(connected.key);
    draw("connected");
    page.showSettings(model);
    draw("settings");
  }
  SDL_Quit();
}
