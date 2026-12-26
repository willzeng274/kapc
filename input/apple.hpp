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
