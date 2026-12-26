kapb_schema_library(session_schema session.kapb)

add_library(
  session STATIC
  clipboard_share.cpp
  control_host.cpp
  controller.cpp
  file_share.cpp
  screen_host.cpp
  screen_viewer.cpp
  session.cpp
  sound_share.cpp
)
target_include_directories(session PUBLIC include)
target_link_libraries(session PUBLIC clipboard desktop input net sound video PRIVATE session_schema warnings)

if(BUILD_TESTING)
  add_subdirectory(tests)
endif()

if(KAPC_BENCHMARKS)
  add_subdirectory(bench)
endif()
