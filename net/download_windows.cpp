#include <net/download.hpp>

#include <windows.h>

#include <urlmon.h>
#include <wininet.h>

namespace net {

bool download(const std::string& url, const std::filesystem::path& to) {
  const std::wstring wide{url.begin(), url.end()}; // An address only has ASCII letters.
  DeleteUrlCacheEntryW(wide.c_str()); // Windows keeps what it got, and there may be a newer one.
  return (url.starts_with("https://") || url.starts_with("file://")) &&
         URLDownloadToFileW(nullptr, wide.c_str(), to.c_str(), 0, nullptr) == S_OK;
}

} // namespace net
