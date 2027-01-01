cmake_minimum_required(VERSION 3.25)

# Reuse object files between builds and branches when ccache is installed.
find_program(CCACHE ccache)
if(CCACHE AND NOT CMAKE_CXX_COMPILER_LAUNCHER)
  set(CMAKE_C_COMPILER_LAUNCHER "${CCACHE}")
  set(CMAKE_CXX_COMPILER_LAUNCHER "${CCACHE}")
  set(CMAKE_OBJCXX_COMPILER_LAUNCHER "${CCACHE}")
endif()

if(CMAKE_HOST_APPLE)
  set(CMAKE_OSX_DEPLOYMENT_TARGET 14.0 CACHE STRING "The oldest macOS this runs on")
endif()

project(kapc VERSION 0.1.0 LANGUAGES C CXX)
# Each beta has a higher one, so that the one before finds it.
set(KAPC_BETA "" CACHE STRING "The number of a beta")
set(KAPC_VERSION "${PROJECT_VERSION}")
if(KAPC_BETA)
  string(APPEND KAPC_VERSION ".${KAPC_BETA}")
endif()
if(APPLE)
  enable_language(OBJCXX)
endif()

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_CXX_SCAN_FOR_MODULES OFF)
if(NOT MSVC)
  # Some optimisation, because the tests simulate minutes of network traffic.
  set(CMAKE_C_FLAGS_DEBUG "-g -O1")
  set(CMAKE_CXX_FLAGS_DEBUG "-g -O1")
  set(CMAKE_OBJCXX_FLAGS_DEBUG "-g -O1")
endif()
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
if(WIN32)
  # Next to the DLLs they need.
  set(CMAKE_RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
endif()

list(APPEND CMAKE_MODULE_PATH "${CMAKE_CURRENT_SOURCE_DIR}/cmake")
include(CTest)
include(Warnings)

if(BUILD_TESTING)
  include(Doctest)
endif()

option(KAPC_BENCHMARKS "Build the benchmarks, which download what they compare with")

# Its own identifier. It must stay the same, because macOS remembers by it what the
# program may do.
set(KAPC_IDENTIFIER dev.wzeng.kapc)
set(KAPLET_IDENTIFIER inc.orchardst.kaplet)

if(APPLE)
  # Only a real one lets macOS remember, over updates, what the program may do.
  set(KAPC_SIGN_AS "-" CACHE STRING "A Developer ID in the keychain, or - for none")
  set(SIGN codesign --force --sign "${KAPC_SIGN_AS}")
  if(NOT KAPC_SIGN_AS STREQUAL "-")
    list(APPEND SIGN --options runtime --timestamp)
  endif()
endif()

find_package(Qt6 6.8 REQUIRED COMPONENTS Core Gui)

add_subdirectory(kapb)
add_subdirectory(journal)
add_subdirectory(net)
add_subdirectory(video)
add_subdirectory(input)
add_subdirectory(clipboard)
add_subdirectory(sound)
add_subdirectory(desktop)
add_subdirectory(elements)
add_subdirectory(image)
add_subdirectory(behind)
add_subdirectory(attached)
add_subdirectory(shell)
add_subdirectory(session)
add_subdirectory(app)
add_subdirectory(kaplet)
add_subdirectory(agent)

include(Format)
include(Tidy)
include(Package)
