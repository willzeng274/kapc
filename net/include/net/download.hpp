#pragma once

#include <filesystem>
#include <string>

namespace net {

// Over HTTPS, also after redirects, or from a file:// address. False if the file is not there
// completely.
[[nodiscard]] bool download(const std::string& url, const std::filesystem::path& to);

} // namespace net
