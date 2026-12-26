#pragma once

#include <cstddef>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace clipboard {

// The same thing in one of several formats, for example text with and without
// its colours. The type is a MIME type where there is one. Others only mean
// something to the same kind of system, and start with its name.
struct Form {
  std::string type;
  std::vector<std::byte> bytes;
  bool operator==(const Form&) const = default;
};
using Item = std::vector<Form>;
using Content = std::vector<Item>;

// More than this is better sent as a file.
inline constexpr std::size_t kMostBytes = std::size_t{64} << 20;

class Clipboard {
public:
  // What is there already is not a change. macOS can have others next to the one
  // that everybody uses, which is good for tests.
  explicit Clipboard(const std::string& name = {});
  ~Clipboard();

  // What was copied since the last time, if anything. Leaves out files, which
  // only exist on this computer, and what its owner marked as secret, as password
  // managers do.
  [[nodiscard]] std::optional<Content> changed();
  // This is not a change.
  void write(const Content& content);

private:
  struct State;
  std::unique_ptr<State> state_;
};

} // namespace clipboard
