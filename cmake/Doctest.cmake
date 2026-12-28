# https://github.com/doctest/doctest, MIT
include(FetchContent)
FetchContent_Declare(
  doctest
  URL https://github.com/doctest/doctest/archive/refs/tags/v2.5.3.tar.gz
  URL_HASH SHA256=174ebc4e769928959614789c5b4e9c3d0a0f81a62bb608756b127bfebfb21331
  SYSTEM
)
set(DOCTEST_WITH_TESTS OFF)
set(CMAKE_POLICY_VERSION_MINIMUM 3.25) # it asks for one that is no longer supported
FetchContent_MakeAvailable(doctest)
