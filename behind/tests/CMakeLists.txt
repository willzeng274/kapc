# Not a test: uses a window of this computer that is behind others.
add_executable(behind_try try.cpp)
target_link_libraries(behind_try PRIVATE behind image warnings)
