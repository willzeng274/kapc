# cmake --build --preset release --target package
if(APPLE)
  install(TARGETS kapc BUNDLE DESTINATION . COMPONENT kapc)
  install(SCRIPT "${KAPC_DEPLOY_SCRIPT}" COMPONENT kapc)
  install(TARGETS kaplet RUNTIME DESTINATION kapc.app/Contents/MacOS COMPONENT kapc)
  install(
    DIRECTORY "$<TARGET_BUNDLE_DIR:kapc-microphone>"
    DESTINATION kapc.app/Contents/Resources
    COMPONENT kapc
  )
  # From the inside out, as codesign wants it.
  configure_file(cmake/Sign.cmake.in "${CMAKE_BINARY_DIR}/Sign.cmake" @ONLY)
  install(SCRIPT "${CMAKE_BINARY_DIR}/Sign.cmake" COMPONENT kapc)
  set(CPACK_GENERATOR DragNDrop)
elseif(WIN32)
  install(TARGETS kapc kaplet RUNTIME DESTINATION bin COMPONENT kapc)
  install(SCRIPT "${KAPC_DEPLOY_SCRIPT}" COMPONENT kapc)
  install(DIRECTORY "${FFMPEG_DLLS}/" DESTINATION bin COMPONENT kapc FILES_MATCHING PATTERN "*.dll")
  set(CPACK_GENERATOR ZIP)
else()
  install(TARGETS kapc kaplet RUNTIME DESTINATION bin COMPONENT kapc)
  install(FILES app/package/kapc.desktop DESTINATION share/applications COMPONENT kapc)
  install(FILES app/package/kapc.png DESTINATION share/icons/hicolor/256x256/apps COMPONENT kapc)
  set(CPACK_GENERATOR DEB)
  set(CPACK_DEBIAN_PACKAGE_MAINTAINER "https://github.com/willzeng274/kapc")
  set(CPACK_DEBIAN_PACKAGE_SHLIBDEPS ON)
endif()
# Only that, and not the parts of the libraries that others would use to build.
set(CPACK_INSTALL_CMAKE_PROJECTS "${CMAKE_BINARY_DIR};kapc;kapc;/")
set(CPACK_PACKAGE_NAME kapc)
set(CPACK_PACKAGE_VENDOR kapc)
set(CPACK_PACKAGE_DESCRIPTION_SUMMARY "Use one computer from another")
set(CPACK_RESOURCE_FILE_LICENSE "${CMAKE_SOURCE_DIR}/LICENSE")
set(CPACK_DMG_SLA_USE_RESOURCE_FILE_LICENSE OFF)
set(CPACK_VERBATIM_VARIABLES ON)
include(CPack)
