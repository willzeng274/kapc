# cmake --build --preset release --target package
if(APPLE)
  install(TARGETS kapc BUNDLE DESTINATION . COMPONENT kapc)
  install(SCRIPT "${KAPC_DEPLOY_SCRIPT}" COMPONENT kapc)
  install(
    DIRECTORY "$<TARGET_BUNDLE_DIR:kapc-microphone>"
    DESTINATION kapc.app/Contents/Resources
    COMPONENT kapc
  )
  install(TARGETS kapc-commands BUNDLE DESTINATION kapc.app/Contents/Helpers COMPONENT kapc)
  if(KAPC_IPHONE_HELPER)
    install(PROGRAMS "${KAPC_IPHONE_HELPER}" DESTINATION kapc.app/Contents/Helpers COMPONENT kapc)
  endif()
  install(TARGETS kapc-android RUNTIME DESTINATION kapc.app/Contents/Helpers COMPONENT kapc)
  install(
    FILES "${KAPC_ANDROID_SERVER}" "${KAPC_ANDROID_SERVER}-license.txt"
    DESTINATION kapc.app/Contents/Resources
    COMPONENT kapc
  )
  include(Sparkle)
  # The services are for programs in a sandbox, which kapc is not.
  install(
    DIRECTORY "${sparkle_SOURCE_DIR}/Sparkle.framework"
    DESTINATION kapc.app/Contents/Frameworks
    USE_SOURCE_PERMISSIONS
    COMPONENT kapc
    PATTERN XPCServices EXCLUDE
  )
  # From the inside out, as codesign wants it.
  set(APP kapc.app)
  set(ENTITLEMENTS --entitlements "${CMAKE_SOURCE_DIR}/app/package/entitlements.plist")
  configure_file(cmake/Sign.cmake.in "${CMAKE_BINARY_DIR}/Sign.cmake" @ONLY)
  install(SCRIPT "${CMAKE_BINARY_DIR}/Sign.cmake" COMPONENT kapc)

  # On its own, for computers that only have to be used by others:
  # cmake --build --preset release --target package-kaplet
  install(TARGETS kaplet BUNDLE DESTINATION . COMPONENT kaplet)
  install(TARGETS kapc-commands BUNDLE DESTINATION kaplet.app/Contents/Helpers COMPONENT kaplet)
  set(APP kaplet.app)
  set(ENTITLEMENTS)
  configure_file(cmake/Sign.cmake.in "${CMAKE_BINARY_DIR}/SignKaplet.cmake" @ONLY)
  install(SCRIPT "${CMAKE_BINARY_DIR}/SignKaplet.cmake" COMPONENT kaplet)
  set(KAPLET_FOLDER "${CMAKE_BINARY_DIR}/kaplet-${KAPC_VERSION}")
  add_custom_target(
    package-kaplet
    COMMAND "${CMAKE_COMMAND}" --install . --component kaplet --prefix "${KAPLET_FOLDER}"
    COMMAND ditto -c -k --norsrc --noextattr --keepParent "${KAPLET_FOLDER}/kaplet.app" "${KAPLET_FOLDER}.zip"
    DEPENDS kaplet kapc-commands
    WORKING_DIRECTORY "${CMAKE_BINARY_DIR}"
    VERBATIM
  )
  set(CPACK_GENERATOR DragNDrop)
elseif(WIN32)
  install(TARGETS kapc kaplet kapc-agent RUNTIME DESTINATION bin COMPONENT kapc)
  if(CMAKE_CROSSCOMPILING)
    # Qt only finds its own tool for this on Windows. It runs in Wine too.
    configure_file(cmake/DeployCross.cmake.in "${CMAKE_BINARY_DIR}/DeployCross.cmake" @ONLY)
    install(SCRIPT "${CMAKE_BINARY_DIR}/DeployCross.cmake" COMPONENT kapc)
    install(
      FILES "${Qt6_DIR}/../../../bin/libc++.dll" "${Qt6_DIR}/../../../bin/libunwind.dll"
      DESTINATION bin
      COMPONENT kapc
    )
  else()
    install(SCRIPT "${KAPC_DEPLOY_SCRIPT}" COMPONENT kapc)
  endif()
  install(DIRECTORY "${FFMPEG_DLLS}/" DESTINATION bin COMPONENT kapc FILES_MATCHING PATTERN "*.dll")
  set(CPACK_GENERATOR ZIP)
else()
  install(TARGETS kapc kaplet kapc-agent RUNTIME DESTINATION bin COMPONENT kapc)
  install(TARGETS kapc-android RUNTIME DESTINATION lib/kapc COMPONENT kapc)
  install(
    FILES "${KAPC_ANDROID_SERVER}" "${KAPC_ANDROID_SERVER}-license.txt"
    DESTINATION lib/kapc
    COMPONENT kapc
  )
  install(FILES app/package/kapc.desktop DESTINATION share/applications COMPONENT kapc)
  install(FILES app/package/kapc.png DESTINATION share/icons/hicolor/256x256/apps COMPONENT kapc)
  # Gets new versions without asking anyone for a password. It only takes what we signed.
  install(
    FILES app/package/linux/kapc-update.service app/package/linux/kapc-update.timer
    DESTINATION lib/systemd/system
    COMPONENT kapc
  )
  set(CPACK_DEBIAN_PACKAGE_CONTROL_EXTRA
      "${CMAKE_SOURCE_DIR}/app/package/linux/postinst;${CMAKE_SOURCE_DIR}/app/package/linux/prerm"
  )
  set(CPACK_GENERATOR DEB)
  set(CPACK_DEBIAN_FILE_NAME DEB-DEFAULT)
  set(CPACK_DEBIAN_PACKAGE_MAINTAINER "https://github.com/willzeng274/kapc")
  # That finds the libraries. What only the windows load has to be named.
  set(CPACK_DEBIAN_PACKAGE_SHLIBDEPS ON)
  foreach(MODULE qtcore qtqml-workerscript qtquick qtquick-controls qtquick-dialogs qtquick-layouts
                 qtquick-shapes qtquick-templates qtquick-window)
    list(APPEND QML_PACKAGES "qml6-module-${MODULE}")
  endforeach()
  # Without it Qt goes through X11 on Wayland, where the desktop keeps its shortcuts.
  list(APPEND QML_PACKAGES qt6-wayland)
  list(JOIN QML_PACKAGES ", " CPACK_DEBIAN_PACKAGE_DEPENDS)
  # For the apps of programs that use this computer.
  set(CPACK_DEBIAN_PACKAGE_RECOMMENDS "sway, xwayland")
endif()
# Only that, and not the parts of the libraries that others would use to build.
set(CPACK_INSTALL_CMAKE_PROJECTS "${CMAKE_BINARY_DIR};kapc;kapc;/")
set(CPACK_PACKAGE_NAME kapc)
set(CPACK_PACKAGE_VERSION "${KAPC_VERSION}")
set(CPACK_PACKAGE_VENDOR kapc)
set(CPACK_PACKAGE_DESCRIPTION_SUMMARY "Use one computer from another")
set(CPACK_RESOURCE_FILE_LICENSE "${CMAKE_SOURCE_DIR}/LICENSE")
set(CPACK_DMG_SLA_USE_RESOURCE_FILE_LICENSE OFF)
set(CPACK_VERBATIM_VARIABLES ON)
include(CPack)
