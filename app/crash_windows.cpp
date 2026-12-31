#include "crash.hpp"

#include <array>
#include <cstdio>
#include <exception>
#include <string>

#include <windows.h>

namespace app {
namespace {

std::wstring path;

// Like kapc.exe+0x1234, which stays the same wherever Windows puts the program.
void writePlace(const HANDLE file, const DWORD64 address) {
  HMODULE module = nullptr;
  std::array<char, MAX_PATH> name{};
  GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS |
                         GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                     reinterpret_cast<const char*>(address), &module);
  GetModuleFileNameA(module, name.data(), static_cast<DWORD>(name.size() - 1));
  const std::string whole{name.data()};
  std::array<char, 2 * MAX_PATH> line{};
  const int length = std::snprintf(
      line.data(), line.size(), "%s+0x%llx\r\n", whole.substr(whole.rfind('\\') + 1).c_str(),
      static_cast<unsigned long long>(address - reinterpret_cast<DWORD64>(module)));
  DWORD written = 0;
  WriteFile(file, line.data(), static_cast<DWORD>(length), &written, nullptr);
}

LONG WINAPI onCrash(EXCEPTION_POINTERS* const crash) {
  // What crashed can be a function that calls itself forever.
  constexpr int kMostFrames = 64;
  const auto file = CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS,
                                FILE_ATTRIBUTE_NORMAL, nullptr);
  if (file == INVALID_HANDLE_VALUE) {
    return EXCEPTION_CONTINUE_SEARCH;
  }
  std::array<char, 64> line{};
  const int length = std::snprintf(line.data(), line.size(), "exception 0x%08lx\r\n",
                                   crash->ExceptionRecord->ExceptionCode);
  DWORD written = 0;
  WriteFile(file, line.data(), static_cast<DWORD>(length), &written, nullptr);
  auto context = *crash->ContextRecord;
  for (int frame = 0; frame < kMostFrames && context.Rip != 0; ++frame) {
    writePlace(file, context.Rip);
    DWORD64 base = 0;
    auto* const function = RtlLookupFunctionEntry(context.Rip, &base, nullptr);
    if (function == nullptr) { // It called nothing, so the way back is right there.
      context.Rip = *reinterpret_cast<const DWORD64*>(context.Rsp);
      context.Rsp += sizeof(DWORD64);
      continue;
    }
    void* handler = nullptr;
    DWORD64 establisher = 0;
    RtlVirtualUnwind(UNW_FLAG_NHANDLER, base, context.Rip, function, &context, &handler,
                     &establisher, nullptr);
  }
  CloseHandle(file);
  return EXCEPTION_CONTINUE_SEARCH;
}

} // namespace

void noteCrashesIn(const std::filesystem::path& file) {
  path = file.wstring();
  SetUnhandledExceptionFilter(onCrash);
  std::set_terminate([] { // An exception of C++ that nobody caught is none of Windows.
    constexpr DWORD kNotCaught = 0xE0000001;
    RaiseException(kNotCaught, EXCEPTION_NONCONTINUABLE, 0, nullptr);
  });
}

std::vector<std::filesystem::path> crashesOfSystem() {
  return {};
}

} // namespace app
