# Run by every build. Writes a header only when the commit is another one, so that nothing else is
# compiled again.
execute_process(
  COMMAND git describe --always --dirty --exclude=* WORKING_DIRECTORY "${SOURCE}"
  OUTPUT_VARIABLE COMMIT OUTPUT_STRIP_TRAILING_WHITESPACE ERROR_QUIET
)
if(NOT COMMIT)
  set(COMMIT "unknown")
endif()
file(CONFIGURE OUTPUT "${OUTPUT}" CONTENT "#define KAPC_COMMIT \"@COMMIT@\"\n" @ONLY)
