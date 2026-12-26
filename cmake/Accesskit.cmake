# https://accesskit.dev, MIT or Apache 2. Ready builds for most systems. Without
# one, screen readers and other programs cannot see what is in the windows.
include(FetchContent)
FetchContent_Declare(
  accesskit
  URL https://github.com/AccessKit/accesskit-c/releases/download/0.24.0/accesskit-c-0.24.0.zip
  URL_HASH SHA256=648da01c966ad94aef91d15b3af3ffb1f988c137368608b441e3ca4e949cc186
  SOURCE_SUBDIR none # Its own CMake files build it with Rust.
)
FetchContent_MakeAvailable(accesskit)
string(TOLOWER "${CMAKE_SYSTEM_PROCESSOR}" PROCESSOR)
string(REPLACE "amd64" "x86_64" PROCESSOR "${PROCESSOR}")
string(REPLACE "aarch64" "arm64" PROCESSOR "${PROCESSOR}")
if(APPLE)
  set(BUILD "macos/${PROCESSOR}/static/libaccesskit.a")
elseif(MSVC)
  set(BUILD "windows/${PROCESSOR}/msvc/static/accesskit.lib")
elseif(WIN32)
  set(BUILD "windows/${PROCESSOR}/mingw/static/libaccesskit.a")
else()
  set(BUILD "linux/${PROCESSOR}/static/libaccesskit.a")
endif()
if(EXISTS "${accesskit_SOURCE_DIR}/lib/${BUILD}")
  add_library(accesskit INTERFACE)
  target_include_directories(accesskit SYSTEM INTERFACE "${accesskit_SOURCE_DIR}/include")
  target_compile_definitions(accesskit INTERFACE KAPC_ACCESSKIT)
  target_link_libraries(accesskit INTERFACE "${accesskit_SOURCE_DIR}/lib/${BUILD}")
  if(WIN32)
    target_link_libraries(
      accesskit INTERFACE bcrypt ntdll ole32 oleaut32 propsys uiautomationcore userenv ws2_32
                          $<IF:$<BOOL:${MSVC}>,synchronization,api-ms-win-core-synch-l1-2-0>
    )
  endif()
endif()
