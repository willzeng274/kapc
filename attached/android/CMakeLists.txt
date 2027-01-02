# Android phones and tablets, through the tools of Google and the server of scrcpy.
include(Scrcpy)
add_library(android_control STATIC control.cpp)
target_include_directories(android_control PUBLIC .)
target_link_libraries(android_control PRIVATE warnings)

add_executable(kapc-android main.cpp adb.cpp)
target_compile_definitions(kapc-android PRIVATE SCRCPY_VERSION="${SCRCPY_VERSION}")
target_link_libraries(kapc-android PRIVATE android_control Threads::Threads warnings)
set(KAPC_ANDROID_SERVER "${SCRCPY_SERVER}" PARENT_SCOPE) # To install it.
