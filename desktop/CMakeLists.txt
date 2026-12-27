if(APPLE)
  add_library(desktop STATIC desktop_apple.mm)
  target_compile_options(desktop PRIVATE -fobjc-arc)
  target_link_libraries(
    desktop PUBLIC "-framework AVFoundation" "-framework AppKit" "-framework IOKit"
                   "-framework ServiceManagement"
  )
elseif(WIN32)
  add_library(desktop STATIC desktop_windows.cpp)
  target_link_libraries(desktop PUBLIC shell32)
else()
  find_package(X11 REQUIRED COMPONENTS Xext Xfixes Xss)
  add_library(desktop STATIC desktop_linux.cpp)
  target_link_libraries(desktop PRIVATE X11::Xext X11::Xfixes X11::Xss)
endif()
target_include_directories(desktop PUBLIC include)
target_link_libraries(desktop PRIVATE warnings)

if(BUILD_TESTING)
  add_subdirectory(tests)
endif()
