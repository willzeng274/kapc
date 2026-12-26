kapb_schema_library(stored_schema stored.kapb)

# Everything but the windows.
add_library(core STATIC node.cpp node_thread.cpp records.cpp settings.cpp shortcuts.cpp talks.cpp)
target_include_directories(core PUBLIC .)
target_link_libraries(core PUBLIC session PRIVATE stored_schema warnings)

find_package(Qt6 6.8 REQUIRED COMPONENTS Core Gui Qml Quick QuickControls2 ShaderTools)
qt_policy(SET QTP0001 NEW)
set(CMAKE_AUTOMOC ON)

# What the windows show, without the windows.
qt_add_library(view STATIC)
qt_add_qml_module(
  view
  URI kapc.view
  SOURCES
    view/device.cpp
    view/device.hpp
    view/preferences.cpp
    view/preferences.hpp
    view/program.cpp
    view/program.hpp
    view/rows.hpp
    view/tailnet.cpp
    view/tailnet.hpp
)
target_include_directories(view PRIVATE view)
target_link_libraries(view PUBLIC core Qt6::Core Qt6::Qml PRIVATE warnings)

if(BUILD_TESTING)
  add_subdirectory(tests)
endif()
