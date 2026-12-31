#pragma once

#include <input/keys.hpp>

#include <CoreGraphics/CoreGraphics.h>
#include <IOKit/hidsystem/IOLLEvent.h>
#include <IOKit/hidsystem/ev_keymap.h>

namespace input {

// Media keys come in events that Apple does not document.
inline constexpr auto kSystemDefined = static_cast<CGEventType>(NX_SYSDEFINED);
inline constexpr auto kSystemSubtype = static_cast<CGEventField>(83);
inline constexpr auto kSystemData1 = static_cast<CGEventField>(149);
inline constexpr auto kSystemData2 = static_cast<CGEventField>(150);

// How macOS tells the Dock about swipes of several fingers, also undocumented.
struct DockSwipe {
  // The numbers of real ones, which made the Dock of macOS 26 follow.
  static constexpr auto kType = static_cast<CGEventType>(30);
  static constexpr auto kKind = static_cast<CGEventField>(110);
  static constexpr std::int64_t kOfDock = 23;
  static constexpr auto kDirection = static_cast<CGEventField>(123);
  static constexpr std::int64_t kHorizontal = 1;
  static constexpr std::int64_t kVertical = 2;
  static constexpr auto kFar = static_cast<CGEventField>(124);
  static constexpr auto kSpeedAcross = static_cast<CGEventField>(129);
  static constexpr auto kSpeedUp = static_cast<CGEventField>(130);
  static constexpr auto kPhase = static_cast<CGEventField>(132);
  static constexpr std::int64_t kBegin = 1;
  static constexpr std::int64_t kChange = 2;
  static constexpr std::int64_t kEnd = 4;
  static constexpr std::int64_t kCancel = 8;
  // Whether it opens Mission Control. Otherwise it closes it, and the Dock ignores the wrong one.
  static constexpr auto kOpens = static_cast<CGEventField>(136);
  // The Dock only looks at these too.
  static constexpr auto kPhaseAgain = static_cast<CGEventField>(134);
};

// The first bit is the same for left and right, and the second tells them apart.
struct ModifierFlags {
  Key key;
  std::uint32_t bits;
  std::uint32_t side;
};
inline constexpr ModifierFlags kModifierFlags[]{
    {0x700E0, NX_CONTROLMASK, NX_DEVICELCTLKEYMASK},
    {0x700E1, NX_SHIFTMASK, NX_DEVICELSHIFTKEYMASK},
    {0x700E2, NX_ALTERNATEMASK, NX_DEVICELALTKEYMASK},
    {0x700E3, NX_COMMANDMASK, NX_DEVICELCMDKEYMASK},
    {0x700E4, NX_CONTROLMASK, NX_DEVICERCTLKEYMASK},
    {0x700E5, NX_SHIFTMASK, NX_DEVICERSHIFTKEYMASK},
    {0x700E6, NX_ALTERNATEMASK, NX_DEVICERALTKEYMASK},
    {0x700E7, NX_COMMANDMASK, NX_DEVICERCMDKEYMASK},
};

} // namespace input
