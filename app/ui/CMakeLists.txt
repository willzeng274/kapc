# The windows.
qt_add_library(ui STATIC)
file(GLOB QML_FILES RELATIVE "${CMAKE_CURRENT_SOURCE_DIR}" CONFIGURE_DEPENDS qml/*.qml)
foreach(FILE ${QML_FILES})
  get_filename_component(NAME "${FILE}" NAME)
  set_source_files_properties("${FILE}" PROPERTIES QT_RESOURCE_ALIAS "${NAME}")
endforeach()
set_source_files_properties(qml/Theme.qml PROPERTIES QT_QML_SINGLETON_TYPE TRUE)
qt_add_qml_module(
  ui
  URI kapc.ui
  OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/kapc/ui"
  DEPENDENCIES QtQuick TARGET view
  QML_FILES ${QML_FILES}
  SOURCES
    application.cpp
    application.hpp
    hover.cpp
    hover.hpp
    keys.cpp
    keys.hpp
    permissions.cpp
    permissions.hpp
    picture_node.cpp
    picture_node.hpp
    pointer_image.cpp
    pointer_image.hpp
    remote_screen.cpp
    remote_screen.hpp
    shortcut_input.cpp
    shortcut_input.hpp
    updates.cpp
    updates.hpp
    windows.cpp
    windows.hpp
)
if(APPLE)
  include(Sparkle)
  target_sources(ui PRIVATE planes_apple.mm updates_apple.mm windows_apple.mm)
  set_source_files_properties(
    planes_apple.mm updates_apple.mm windows_apple.mm PROPERTIES COMPILE_OPTIONS -fobjc-arc
  )
  target_link_libraries(ui PRIVATE "-framework Carbon" "-framework CoreVideo" "-framework Metal"
                                   "${sparkle_SOURCE_DIR}/Sparkle.framework")
else()
  target_sources(ui PRIVATE planes_ffmpeg.cpp updates_other.cpp windows_other.cpp)
  target_link_libraries(ui PRIVATE kaplet_core) # Gets newer versions.
  if(NOT WIN32)
    include(WaylandProtocols)
    wayland_protocols(ui shortcuts_inhibit)
    target_sources(ui PRIVATE key_grab_linux.cpp key_grab_linux.hpp)
  endif()
endif()
qt_add_shaders(
  ui shaders
  BATCHABLE # Qt draws it together with others, and stops the program if it cannot.
  PREFIX /kapc
  FILES shaders/picture.frag shaders/picture.vert
)
target_include_directories(ui PRIVATE .)
target_link_libraries(
  ui PUBLIC view Qt6::Quick Qt6::QuickControls2 PRIVATE Qt6::GuiPrivate warnings
)
