if(APPLE)
  add_library(desktop STATIC desktop_apple.mm)
  target_compile_options(desktop PRIVATE -fobjc-arc)
  target_link_libraries(
    desktop PUBLIC "-framework AVFoundation" "-framework AppKit" "-framework CoreWLAN" "-framework IOKit"
                   "-framework Network" "-framework ServiceManagement" "-framework SystemConfiguration"
  )
elseif(WIN32)
  add_library(desktop STATIC desktop_windows.cpp)
  target_link_libraries(desktop PUBLIC iphlpapi shell32 wtsapi32)
else()
  find_package(X11 REQUIRED COMPONENTS Xext Xfixes Xss)
  find_package(PkgConfig REQUIRED)
  pkg_check_modules(SYSTEMD REQUIRED IMPORTED_TARGET libsystemd)
  add_library(desktop STATIC desktop_linux.cpp portal_linux.cpp)
  target_link_libraries(desktop PRIVATE PkgConfig::SYSTEMD X11::Xext X11::Xfixes X11::Xss)
endif()
target_include_directories(desktop PUBLIC include)
target_link_libraries(desktop PRIVATE warnings)

if(BUILD_TESTING)
  add_subdirectory(tests)
endif()
