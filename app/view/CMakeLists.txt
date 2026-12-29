# What the windows show, without the windows.
qt_add_library(view STATIC)
qt_add_qml_module(
  view
  URI kapc.view
  OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/kapc/view"
  SOURCES
    call.cpp
    call.hpp
    device.cpp
    device.hpp
    preferences.cpp
    preferences.hpp
    program.cpp
    program.hpp
    rows.hpp
    tailnet.cpp
    tailnet.hpp
)
target_include_directories(view PRIVATE .)
target_link_libraries(view PUBLIC core Qt6::Core Qt6::Qml PRIVATE warnings)
