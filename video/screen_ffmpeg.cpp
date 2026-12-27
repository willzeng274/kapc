#include "ffmpeg.hpp"

#include <video/screen.hpp>

extern "C" {
#include <libavdevice/avdevice.h>
#include <libavformat/avformat.h>
}

#ifdef _WIN32
#include <windows.h>
#else
#include "capture_pipewire.hpp"

#include <desktop/permission.hpp>
#include <desktop/portal.hpp>

#include <X11/extensions/Xrandr.h>
#endif

#include <algorithm>
#include <atomic>
#include <cstring>
#include <thread>

namespace video {

// ---- which screens there are ----

bool maySeeScreens() {
#ifdef _WIN32
  return true; // It does not ask.
#else
  return desktop::isAllowed(desktop::Permission::seeScreen);
#endif
}

#ifdef _WIN32

namespace {

constexpr const char* kGrabber = "gdigrab";
constexpr const char* kSource = "desktop";
constexpr const char* kLeft = "offset_x";
constexpr const char* kTop = "offset_y";

} // namespace

std::vector<Screen> screens() {
  std::vector<Screen> result;
  EnumDisplayMonitors(
      nullptr, nullptr,
      [](const HMONITOR monitor, HDC, LPRECT, const LPARAM context) -> BOOL {
        auto& found = *reinterpret_cast<std::vector<Screen>*>(context);
        MONITORINFOEXA info{};
        info.cbSize = sizeof(info);
        if (GetMonitorInfoA(monitor, &info) == 0) {
          return TRUE;
        }
        const auto& place = info.rcMonitor;
        const Size size{place.right - place.left, place.bottom - place.top};
        // The number at the end of \\.\DISPLAY1 stays the same.
        const std::string name{info.szDevice};
        const auto number = name.find_last_not_of("0123456789") + 1;
        const Screen screen{.id = static_cast<std::uint32_t>(std::atoi(name.c_str() + number)),
                            .name = "Screen " + name.substr(number),
                            .pixels = size,
                            .left = place.left,
                            .top = place.top,
                            .place = size};
        const bool isMain = (info.dwFlags & MONITORINFOF_PRIMARY) != 0;
        found.insert(isMain ? found.begin() : found.end(), screen);
        return TRUE;
      },
      reinterpret_cast<LPARAM>(&result));
  return result;
}

#else

namespace {

constexpr const char* kGrabber = "x11grab";
constexpr const char* kSource = ""; // The one in DISPLAY.
constexpr const char* kLeft = "grab_x";
constexpr const char* kTop = "grab_y";

} // namespace

std::vector<Screen> screens() {
  if (desktop::usesWayland()) {
    return screensOfPortal();
  }
  std::vector<Screen> result;
  const std::unique_ptr<Display, int (*)(Display*)> display{XOpenDisplay(nullptr), &XCloseDisplay};
  if (!display) {
    return result;
  }
  int count = 0;
  const std::unique_ptr<XRRMonitorInfo, void (*)(XRRMonitorInfo*)> monitors{
      XRRGetMonitors(display.get(), DefaultRootWindow(display.get()), True, &count),
      &XRRFreeMonitors};
  for (const auto& monitor : std::span{monitors.get(), static_cast<std::size_t>(count)}) {
    const std::unique_ptr<char, int (*)(void*)> name{XGetAtomName(display.get(), monitor.name),
                                                     &XFree};
    const Size size{monitor.width, monitor.height};
    const Screen screen{.id = static_cast<std::uint32_t>(monitor.name),
                        .name = name ? name.get() : "Screen",
                        .pixels = size,
                        .left = monitor.x,
                        .top = monitor.y,
                        .place = size};
    result.insert(monitor.primary != 0 ? result.begin() : result.end(), screen);
  }
  return result;
}

#endif

// ---- pictures of one ----

namespace {

using OwnedInput = std::unique_ptr<AVFormatContext, Free<avformat_close_input>>;

OwnedInput openGrabber(const Screen& screen, const bool withPointer, const int mostPerSecond) {
  avdevice_register_all();
  AVDictionary* options = nullptr;
  const auto size =
      std::to_string(screen.pixels.width) + "x" + std::to_string(screen.pixels.height);
  av_dict_set(&options, "video_size", size.c_str(), 0);
  av_dict_set_int(&options, "framerate", mostPerSecond, 0);
  av_dict_set_int(&options, "draw_mouse", withPointer ? 1 : 0, 0);
  av_dict_set_int(&options, kLeft, screen.left, 0);
  av_dict_set_int(&options, kTop, screen.top, 0);
  AVFormatContext* input = nullptr;
  avformat_open_input(&input, kSource, av_find_input_format(kGrabber), &options);
  av_dict_free(&options);
  return OwnedInput{input};
}

OwnedContext openDecoder(const AVFormatContext& input) {
  const auto& parameters = *input.streams[0]->codecpar;
  const auto* const codec = avcodec_find_decoder(parameters.codec_id);
  OwnedContext decoder{avcodec_alloc_context3(codec)};
  if (avcodec_parameters_to_context(decoder.get(), &parameters) < 0 ||
      avcodec_open2(decoder.get(), codec, nullptr) < 0) {
    decoder.reset();
  }
  return decoder;
}

bool isSame(const AVPacket& one, const AVPacket& other) {
  return one.size == other.size &&
         std::memcmp(one.data, other.data, static_cast<std::size_t>(one.size)) == 0;
}

} // namespace

struct Capture::State {
  std::atomic<bool> wanted{true};
  std::thread thread;

  // Until it is no longer wanted, or fails.
  void grab(const std::uint32_t id, const bool withPointer, const int mostPerSecond,
            const OnPicture& onPicture) const {
#ifndef _WIN32
    if (desktop::usesWayland()) {
      return captureFromPortal(id, mostPerSecond, wanted, onPicture);
    }
#endif
    const auto all = screens();
    const auto screen = std::ranges::find(all, id, &Screen::id);
    if (screen == all.end()) {
      return;
    }
    const auto input = openGrabber(*screen, withPointer, mostPerSecond);
    const auto decoder = input ? openDecoder(*input) : nullptr;
    if (!decoder) {
      return;
    }
    OwnedPacket packet{av_packet_alloc()};
    OwnedPacket last{av_packet_alloc()};
    while (wanted) {
      av_packet_unref(packet.get());
      // Waits until it is time for the next one.
      if (av_read_frame(input.get(), packet.get()) < 0) {
        return;
      }
      if (isSame(*packet, *last)) {
        continue;
      }
      OwnedFrame frame{av_frame_alloc()};
      if (avcodec_send_packet(decoder.get(), packet.get()) < 0 ||
          avcodec_receive_frame(decoder.get(), frame.get()) < 0) {
        return;
      }
      std::swap(packet, last);
      onPicture(toPicture(std::move(frame)));
    }
  }
};

Capture::Capture(const std::uint32_t screen, const bool withPointer, const int mostPerSecond,
                 OnPicture onPicture)
    : state_{std::make_shared<State>()} {
  state_->thread = std::thread{
      [&state = *state_, screen, withPointer, mostPerSecond, onPicture = std::move(onPicture)] {
        state.grab(screen, withPointer, mostPerSecond, onPicture);
        if (state.wanted) {
          onPicture(std::nullopt);
        }
      }};
}
bool Capture::showPointer(bool) {
  return false;
}
Capture::~Capture() {
  if (state_) {
    state_->wanted = false;
    state_->thread.join();
  }
}
Capture::Capture(Capture&&) noexcept = default;
Capture& Capture::operator=(Capture&&) noexcept = default;

} // namespace video
