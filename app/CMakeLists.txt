kapb_schema_library(stored_schema stored.kapb)

# Everything but the windows.
add_library(core STATIC desk.cpp here.cpp moving.cpp node.cpp node_thread.cpp phones.cpp questions.cpp records.cpp requests.cpp run.cpp settings.cpp shortcuts.cpp started.cpp talks.cpp trouble.cpp)
if(APPLE)
  target_sources(core PRIVATE crash_apple.cpp)
elseif(WIN32)
  target_sources(core PRIVATE crash_windows.cpp)
else()
  target_sources(core PRIVATE crash_linux.cpp)
endif()
target_include_directories(core PUBLIC .)
target_link_libraries(core PUBLIC attached journal session PRIVATE stored_schema warnings)

find_package(Qt6 6.8 REQUIRED COMPONENTS Core Gui Network Qml Quick QuickControls2 ShaderTools)
# The graphics interface can change with each version, so kapc comes with its own Qt.
set(QT_NO_PRIVATE_MODULE_WARNING ON)
if(Qt6_VERSION VERSION_GREATER_EQUAL 6.10)
  find_package(Qt6 REQUIRED COMPONENTS GuiPrivate)
endif()
qt_policy(SET QTP0001 NEW)
if(QT_KNOWN_POLICY_QTP0005)
  qt_policy(SET QTP0005 NEW)
endif()
set(CMAKE_AUTOMOC ON)

add_subdirectory(view)
add_subdirectory(ui)

qt_add_executable(kapc WIN32 MACOSX_BUNDLE ui/main.cpp)
target_compile_definitions(kapc PRIVATE KAPC_VERSION="${KAPC_VERSION}")
target_link_libraries(kapc PRIVATE ui uiplugin viewplugin SDL3::SDL3-static warnings)
if(APPLE)
  # For others. A version that someone built stays as it is.
  option(KAPC_UPDATES "Look for newer versions")
  if(KAPC_UPDATES)
    file(READ package/updates.plist UPDATE_KEYS)
  endif()
  set(ICON "${CMAKE_CURRENT_SOURCE_DIR}/package/kapc.icns")
  target_sources(kapc PRIVATE "${ICON}")
  set_source_files_properties("${ICON}" PROPERTIES MACOSX_PACKAGE_LOCATION Resources)
  set_target_properties(
    kapc PROPERTIES MACOSX_BUNDLE_INFO_PLIST "${CMAKE_CURRENT_SOURCE_DIR}/package/Info.plist.in"
  )
elseif(WIN32)
  target_link_libraries(kapc PRIVATE kaplet_core) # Puts a newer version in place at the start.
  enable_language(RC)
  target_sources(kapc PRIVATE package/kapc.rc)
endif()
# Puts what it needs of Qt next to it, when it is installed.
qt_generate_deploy_qml_app_script(
  TARGET kapc OUTPUT_SCRIPT DEPLOY_SCRIPT NO_TRANSLATIONS NO_COMPILER_RUNTIME
  NO_UNSUPPORTED_PLATFORM_ERROR
)
set(KAPC_DEPLOY_SCRIPT "${DEPLOY_SCRIPT}" PARENT_SCOPE)

if(BUILD_TESTING)
  add_subdirectory(tests)
endif()
