include(Aspl)

add_library(kapc-microphone MODULE driver.cpp)
target_link_libraries(kapc-microphone PRIVATE aspl warnings)
set_target_properties(
  kapc-microphone
  PROPERTIES BUNDLE ON
             BUNDLE_EXTENSION driver
             CXX_VISIBILITY_PRESET hidden
             MACOSX_BUNDLE_INFO_PLIST "${CMAKE_CURRENT_SOURCE_DIR}/Info.plist.in"
)
add_custom_command(
  TARGET kapc-microphone POST_BUILD COMMAND ${SIGN} "$<TARGET_BUNDLE_DIR:kapc-microphone>" VERBATIM
)
