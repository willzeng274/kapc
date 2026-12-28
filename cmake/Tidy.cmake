# cmake --build --preset debug --target tidy
# Homebrew does not put LLVM where programs are usually found.
find_program(RUN_CLANG_TIDY run-clang-tidy HINTS /opt/homebrew/opt/llvm/bin)
find_program(CLANG_TIDY clang-tidy HINTS /opt/homebrew/opt/llvm/bin)
if(RUN_CLANG_TIDY AND CLANG_TIDY)
  if(APPLE)
    execute_process(COMMAND xcrun --show-sdk-path OUTPUT_VARIABLE SDK OUTPUT_STRIP_TRAILING_WHITESPACE)
    set(TIDY_SDK "-extra-arg=-isysroot${SDK}")
  endif()
  add_custom_target(
    tidy
    COMMAND "${RUN_CLANG_TIDY}" -clang-tidy-binary "${CLANG_TIDY}" -p "${CMAKE_BINARY_DIR}" -quiet
            ${TIDY_SDK} "^${CMAKE_SOURCE_DIR}/(?!build/)(?!.*/tests/).*\\.(cpp|mm)$"
    VERBATIM
    USES_TERMINAL
  )
endif()
