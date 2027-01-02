# Phones and tablets that are connected to this computer.
find_package(Threads REQUIRED)
add_library(attached STATIC devices.cpp output.cpp)
if(WIN32)
  target_sources(attached PRIVATE helper_windows.cpp)
else()
  target_sources(attached PRIVATE helper_posix.cpp)
endif()
target_include_directories(attached PUBLIC include PRIVATE .)
target_link_libraries(attached PUBLIC input video PRIVATE Threads::Threads journal warnings)

if(NOT WIN32 AND NOT IOS)
  add_subdirectory(android)
  set(KAPC_ANDROID_SERVER "${KAPC_ANDROID_SERVER}" PARENT_SCOPE)
endif()

# The libraries that know Apple's protocols are in Rust.
if(APPLE)
  find_program(CARGO cargo)
  if(CARGO)
    set(HAS_CARGO ON)
  endif()
  option(KAPC_IPHONES "Share the screens of iPhones" ${HAS_CARGO})
  if(KAPC_IPHONES)
    if(NOT CARGO)
      message(FATAL_ERROR "KAPC_IPHONES needs Rust: brew install rust")
    endif()
    set(CRATE "${CMAKE_CURRENT_SOURCE_DIR}/iphone")
    set(IPHONE "${CMAKE_BINARY_DIR}/cargo/release/kapc-iphone")
    set(KAPC_IPHONE_HELPER "${IPHONE}" PARENT_SCOPE) # To install it.
    if(CMAKE_OSX_DEPLOYMENT_TARGET)
      set(OLDEST "MACOSX_DEPLOYMENT_TARGET=${CMAKE_OSX_DEPLOYMENT_TARGET}")
    endif()
    file(GLOB SOURCES CONFIGURE_DEPENDS "${CRATE}/src/*.rs")
    add_custom_command(
      OUTPUT "${IPHONE}"
      COMMAND
        "${CMAKE_COMMAND}" -E env ${OLDEST} "${CARGO}" build --release --locked --quiet
        --manifest-path "${CRATE}/Cargo.toml" --target-dir "${CMAKE_BINARY_DIR}/cargo"
      DEPENDS ${SOURCES} "${CRATE}/Cargo.toml" "${CRATE}/Cargo.lock"
      VERBATIM
    )
    add_custom_target(iphone ALL DEPENDS "${IPHONE}")
  endif()
endif()

if(BUILD_TESTING)
  add_subdirectory(tests)
endif()
