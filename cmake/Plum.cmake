# https://github.com/paullouisageneau/libplum, MPL 2.0. Asks routers for a port with PCP,
# NAT-PMP and UPnP.
include(FetchContent)
FetchContent_Declare(
  plum
  URL https://github.com/paullouisageneau/libplum/archive/refs/tags/v0.6.0.tar.gz
  URL_HASH SHA256=f8b2290f94b5b38ab26f5b07cb8204eb3af218adbf434a9f0a227e90d80a320c
  SOURCE_SUBDIR none # Its own build also installs it.
)
FetchContent_MakeAvailable(plum)
file(GLOB PLUM_SOURCES "${plum_SOURCE_DIR}/src/*.c")
find_package(Threads REQUIRED)
add_library(plum STATIC ${PLUM_SOURCES})
target_compile_definitions(plum PUBLIC PLUM_STATIC PRIVATE PLUM_EXPORTS RELEASE=1)
target_include_directories(
  plum SYSTEM PUBLIC "${plum_SOURCE_DIR}/include" PRIVATE "${plum_SOURCE_DIR}/include/plum"
)
target_link_libraries(plum PRIVATE Threads::Threads)
if(WIN32)
  target_compile_definitions(plum PRIVATE WIN32_LEAN_AND_MEAN)
  target_link_libraries(plum PRIVATE bcrypt iphlpapi ws2_32)
endif()
