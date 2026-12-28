#include <net/download.hpp>

#include <curl/curl.h>

#include <cstdio>
#include <memory>

namespace net {

bool download(const std::string& url, const std::filesystem::path& to) {
  const std::unique_ptr<CURL, decltype(&curl_easy_cleanup)> curl{curl_easy_init(),
                                                                 curl_easy_cleanup};
  if (curl == nullptr) {
    return false;
  }
  auto* const file = std::fopen(to.c_str(), "wb");
  if (file == nullptr) {
    return false;
  }
  curl_easy_setopt(curl.get(), CURLOPT_URL, url.c_str());
  curl_easy_setopt(curl.get(), CURLOPT_PROTOCOLS_STR, "https,file");
  curl_easy_setopt(curl.get(), CURLOPT_REDIR_PROTOCOLS_STR, "https");
  curl_easy_setopt(curl.get(), CURLOPT_FOLLOWLOCATION, 1L);
  curl_easy_setopt(curl.get(), CURLOPT_FAILONERROR, 1L);
  curl_easy_setopt(curl.get(), CURLOPT_CONNECTTIMEOUT, 15L);
  // Gives up when almost nothing arrives for a while, however large the file is.
  curl_easy_setopt(curl.get(), CURLOPT_LOW_SPEED_LIMIT, 1000L);
  curl_easy_setopt(curl.get(), CURLOPT_LOW_SPEED_TIME, 30L);
  curl_easy_setopt(curl.get(), CURLOPT_WRITEDATA, file);
  const bool arrived = curl_easy_perform(curl.get()) == CURLE_OK;
  return std::fclose(file) == 0 && arrived;
}

} // namespace net
