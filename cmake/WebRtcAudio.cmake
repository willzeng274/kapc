# Takes the echo out of a microphone. A part of WebRTC, as PulseAudio publishes it, BSD 3-clause.
# https://gitlab.freedesktop.org/pulseaudio/webrtc-audio-processing
include(FetchContent)
FetchContent_Declare(
  abseil
  URL https://github.com/abseil/abseil-cpp/releases/download/20240722.0/abseil-cpp-20240722.0.tar.gz
  URL_HASH SHA256=f50e5ac311a81382da7fa75b97310e4b9006474f9560ac46f54a9967f07d4ae3
  SYSTEM EXCLUDE_FROM_ALL
)
set(ABSL_PROPAGATE_CXX_STD ON)
set(ABSL_ENABLE_INSTALL OFF)
block()
  set(BUILD_TESTING OFF)
  FetchContent_MakeAvailable(abseil)
endblock()
if(WIN32)
  # The compiler for Windows on other systems has no headers for this. Nobody asks for time zones.
  target_compile_definitions(absl_time_zone PRIVATE _WIN32_WINNT=0x0603 WINVER=0x0603)
endif()

# It is made with Meson, so its own build files are of no use here.
FetchContent_Declare(
  webrtc_audio
  URL https://gitlab.freedesktop.org/pulseaudio/webrtc-audio-processing/-/archive/v2.1/webrtc-audio-processing-v2.1.tar.gz
  URL_HASH SHA256=2358883a8551711f3b6169f6799c003dc1a6efd37bdb24a135a015cc9e3d7713
  SOURCE_SUBDIR none
)
FetchContent_MakeAvailable(webrtc_audio)

set(WEBRTC "${webrtc_audio_SOURCE_DIR}/webrtc")
file(GLOB_RECURSE SOURCES "${WEBRTC}/*.cc" "${WEBRTC}/*.c")
# What is only for other processors comes back below.
list(FILTER SOURCES EXCLUDE REGEX "_(mips|neon|sse|sse2|avx2)\\.cc?$")
list(FILTER SOURCES EXCLUDE REGEX "(warn_current_thread_is_deadlocked|test_utils)")
if(CMAKE_SYSTEM_PROCESSOR MATCHES "arm64|aarch64|ARM64")
  file(GLOB_RECURSE NEON "${WEBRTC}/*_neon.cc" "${WEBRTC}/*_neon.c")
  list(APPEND SOURCES ${NEON})
else()
  file(GLOB_RECURSE SSE "${WEBRTC}/*_sse.cc" "${WEBRTC}/*_sse2.cc")
  file(GLOB_RECURSE AVX "${WEBRTC}/*_avx2.cc") # Only used where the processor has it.
  list(APPEND SOURCES ${SSE} ${AVX})
  set_source_files_properties(${AVX} PROPERTIES COMPILE_OPTIONS "-mavx2;-mfma")
endif()

add_library(webrtc_audio STATIC ${SOURCES})
target_include_directories(webrtc_audio SYSTEM PUBLIC "${webrtc_audio_SOURCE_DIR}" "${WEBRTC}")
target_compile_options(webrtc_audio PRIVATE -w)
target_compile_definitions(
  webrtc_audio
  PUBLIC WEBRTC_LIBRARY_IMPL
         $<$<PLATFORM_ID:Darwin>:WEBRTC_MAC>
         $<$<PLATFORM_ID:Linux>:WEBRTC_LINUX>
         $<IF:$<PLATFORM_ID:Windows>,WEBRTC_WIN,WEBRTC_POSIX>
  PRIVATE RTC_DISABLE_LOGGING WEBRTC_APM_DEBUG_DUMP=0 _GNU_SOURCE NOMINMAX WIN32_LEAN_AND_MEAN _USE_MATH_DEFINES __STDC_FORMAT_MACROS=1
)
if(CMAKE_SYSTEM_PROCESSOR MATCHES "arm64|aarch64|ARM64")
  target_compile_definitions(webrtc_audio PRIVATE WEBRTC_ARCH_ARM64 WEBRTC_HAS_NEON)
else()
  target_compile_definitions(webrtc_audio PRIVATE WEBRTC_ENABLE_AVX2)
endif()
target_link_libraries(
  webrtc_audio
  PUBLIC absl::base absl::flags absl::strings absl::synchronization absl::optional
  PRIVATE $<$<PLATFORM_ID:Darwin>:-framework\ Foundation> $<$<PLATFORM_ID:Windows>:winmm>
)
