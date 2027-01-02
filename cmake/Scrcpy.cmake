# https://github.com/Genymobile/scrcpy, Apache-2.0. The part of it that runs on an Android phone.
set(SCRCPY_VERSION 5.2)
set(SCRCPY_SERVER "${CMAKE_BINARY_DIR}/scrcpy/scrcpy-server")
file(
  DOWNLOAD
  "https://github.com/Genymobile/scrcpy/releases/download/v${SCRCPY_VERSION}/scrcpy-server-v${SCRCPY_VERSION}"
  "${SCRCPY_SERVER}"
  EXPECTED_HASH SHA256=24c077cb675b72adfa759e9d46a561585201a999fba172e196de85c71aae7e56
)
file(
  DOWNLOAD "https://raw.githubusercontent.com/Genymobile/scrcpy/v${SCRCPY_VERSION}/LICENSE"
  "${SCRCPY_SERVER}-license.txt"
  EXPECTED_HASH SHA256=01c12035bf35af37241298dc7ad538eb2a07e5c940437bc6876feeaa9d1951d0
)
