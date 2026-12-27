# Lets others use this computer, without any windows of its own.
add_library(kaplet_core STATIC conversation.cpp)
target_include_directories(kaplet_core PUBLIC .)
target_link_libraries(kaplet_core PUBLIC core PRIVATE warnings)

add_executable(kaplet main.cpp)
if(APPLE)
  target_sources(kaplet PRIVATE events_apple.mm)
  target_compile_options(kaplet PRIVATE $<$<COMPILE_LANGUAGE:OBJCXX>:-fobjc-arc>)
else()
  target_sources(kaplet PRIVATE events_qt.cpp)
endif()
target_link_libraries(kaplet PRIVATE kaplet_core SDL3::SDL3-static warnings)

if(BUILD_TESTING)
  add_subdirectory(tests)
endif()
