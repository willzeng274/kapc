kapb_schema_library(meeting_schema meeting.kapb)
kapb_schema_library(session_schema session.kapb)

add_library(
  session STATIC
  chat.cpp
  clipboard_share.cpp
  commands.cpp
  control_host.cpp
  controller.cpp
  courtesy.cpp
  elements_guest.cpp
  elements_host.cpp
  file_share.cpp
  invitation.cpp
  meeting.cpp
  pointer_share.cpp
  ports.cpp
  screen_host.cpp
  screen_viewer.cpp
  session.cpp
  sound_share.cpp
  voice_call.cpp
)
target_include_directories(session PUBLIC include)
target_link_libraries(session PUBLIC behind clipboard desktop elements image input net shell sound video PRIVATE journal meeting_schema session_schema warnings)

if(BUILD_TESTING)
  add_subdirectory(tests)
endif()

if(KAPC_BENCHMARKS)
  add_subdirectory(bench)
endif()
