# wayland_protocols(<target> <name>...): code for the parts of Wayland that only some desktops have.
include(FetchContent)
find_package(PkgConfig REQUIRED)
pkg_check_modules(WAYLAND REQUIRED IMPORTED_TARGET wayland-client)
pkg_get_variable(WAYLAND_SCANNER wayland-scanner wayland_scanner)

# https://gitlab.freedesktop.org/wlroots/wlr-protocols and wlroots, MIT and similar
set(WLROOTS https://gitlab.freedesktop.org/wlroots)
set(WLR_PROTOCOLS ${WLROOTS}/wlr-protocols/-/raw/1106a4a1c57562ddd438c547da4c0d6dc150d624/unstable)
FetchContent_Declare(
  virtual_pointer
  URL ${WLR_PROTOCOLS}/wlr-virtual-pointer-unstable-v1.xml
  URL_HASH SHA256=3ff6d540be0bc5228195bf072bde42117ea17945a5c2061add5d3cf97d6bb524
  DOWNLOAD_NO_EXTRACT ON
)
FetchContent_Declare(
  screencopy
  URL ${WLR_PROTOCOLS}/wlr-screencopy-unstable-v1.xml
  URL_HASH SHA256=131b8f9b4aad0c8a9cf705e90d2a1511a5ca0c477637fd3400cf1cc4fa963fb8
  DOWNLOAD_NO_EXTRACT ON
)
FetchContent_Declare(
  virtual_keyboard
  URL ${WLROOTS}/wlroots/-/raw/0.18.2/protocol/virtual-keyboard-unstable-v1.xml
  URL_HASH SHA256=7ad7870003ecd592cae47dc19d277a609b7f18fd7b7be012623cf3225a7294f5
  DOWNLOAD_NO_EXTRACT ON
)
# https://gitlab.freedesktop.org/wayland/wayland-protocols, MIT
FetchContent_Declare(
  shortcuts_inhibit
  URL https://gitlab.freedesktop.org/wayland/wayland-protocols/-/raw/1.45/unstable/keyboard-shortcuts-inhibit/keyboard-shortcuts-inhibit-unstable-v1.xml
  URL_HASH SHA256=9117d9e8ec02e9a3c3c55803b41e1227e76986f555f7c12eeb29f796fa63e69b
  DOWNLOAD_NO_EXTRACT ON
)
FetchContent_MakeAvailable(virtual_pointer screencopy virtual_keyboard shortcuts_inhibit)

function(wayland_protocols TARGET)
  enable_language(C)
  foreach(NAME ${ARGN})
    file(GLOB FILE "${${NAME}_SOURCE_DIR}/*.xml")
    set(OUT "${CMAKE_CURRENT_BINARY_DIR}/wayland/${NAME}")
    add_custom_command(
      OUTPUT "${OUT}.h" "${OUT}.c"
      COMMAND "${CMAKE_COMMAND}" -E make_directory "${CMAKE_CURRENT_BINARY_DIR}/wayland"
      COMMAND "${WAYLAND_SCANNER}" client-header "${FILE}" "${OUT}.h"
      COMMAND "${WAYLAND_SCANNER}" private-code "${FILE}" "${OUT}.c"
      DEPENDS "${FILE}"
      VERBATIM
    )
    list(APPEND CODE "${OUT}.c" "${OUT}.h")
  endforeach()
  add_library(${TARGET}_wayland STATIC ${CODE})
  target_include_directories(${TARGET}_wayland SYSTEM PUBLIC "${CMAKE_CURRENT_BINARY_DIR}/wayland")
  target_link_libraries(${TARGET}_wayland PUBLIC PkgConfig::WAYLAND)
  target_link_libraries(${TARGET} PRIVATE ${TARGET}_wayland)
endfunction()
