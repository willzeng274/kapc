#include "helper.hpp"

// There is no helper for Windows yet.
namespace attached {

std::unique_ptr<Helper> startHelper(const std::filesystem::path&, const std::vector<std::string>&,
                                    Helper::OnOutput) {
  return nullptr;
}

std::vector<std::filesystem::path> helpers() {
  return {};
}

} // namespace attached
