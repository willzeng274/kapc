#pragma once

#include <video/screen.hpp>

#include <atomic>

namespace video {

// What the portal of a Wayland desktop shows. Until it is no longer wanted, or ends.
void captureFromPortal(std::uint32_t screen, int mostPerSecond, const std::atomic<bool>& wanted,
                       const Capture::OnPicture& onPicture);
[[nodiscard]] std::vector<Screen> screensOfPortal();

} // namespace video
