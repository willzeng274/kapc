# https://github.com/doctest/doctest, MIT
include(FetchContent)
FetchContent_Declare(
  doctest
  URL https://github.com/doctest/doctest/archive/refs/tags/v2.4.12.tar.gz
  URL_HASH SHA256=73381c7aa4dee704bd935609668cf41880ea7f19fa0504a200e13b74999c2d70
  SYSTEM
)
set(DOCTEST_WITH_TESTS OFF)
set(CMAKE_POLICY_VERSION_MINIMUM 3.25) # it asks for one that is no longer supported
FetchContent_MakeAvailable(doctest)
