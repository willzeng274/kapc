#include <journal/journal.hpp>

#include <algorithm>
#include <ctime>
#include <fstream>
#include <iomanip>
#include <mutex>
#include <sstream>
#include <system_error>

namespace journal {
namespace {

namespace fs = std::filesystem;

class File {
public:
  void open(const fs::path& path, const std::size_t largest) {
    const std::scoped_lock lock{mutex_};
    path_ = path;
    largest_ = largest;
    std::error_code ignored;
    fs::create_directories(path.parent_path(), ignored);
    start();
  }
  void close() {
    const std::scoped_lock lock{mutex_};
    out_.close();
  }
  void write(const std::string& line) {
    const std::scoped_lock lock{mutex_};
    if (!out_.is_open()) {
      return;
    }
    if (size_ + line.size() > largest_) {
      out_.close();
      auto before = path_;
      before += ".old";
      std::error_code ignored;
      fs::rename(path_, before, ignored);
      start();
    }
    out_ << line << std::flush; // It matters most right before a crash.
    size_ += line.size();
  }

private:
  // The lock has to be held.
  void start() {
    std::error_code error;
    const auto size = fs::file_size(path_, error);
    size_ = error ? 0 : static_cast<std::size_t>(size);
    out_.open(path_, std::ios::app);
  }

  std::mutex mutex_;
  fs::path path_;
  std::size_t largest_{};
  std::size_t size_{};
  std::ofstream out_;
};

File& file() {
  static File only;
  return only;
}

// So that each stays one word, and each line one line.
std::string toWord(std::string text) {
  std::ranges::replace_if(
      text, [](const char letter) { return static_cast<unsigned char>(letter) <= ' '; }, '_');
  return text;
}

} // namespace

void open(const fs::path& path, const std::size_t largest) {
  file().open(path, largest);
}
void close() {
  file().close();
}

void write(const std::string_view what, const std::initializer_list<Field> fields) {
  std::string line = toText(std::chrono::system_clock::now());
  line.append(" ").append(what);
  for (const auto& field : fields) {
    line.append(" ").append(field.name).append("=").append(toWord(field.value));
  }
  line += '\n';
  file().write(line);
}

std::string toText(const std::chrono::system_clock::time_point time) {
  const auto seconds = std::chrono::floor<std::chrono::seconds>(time);
  const auto whole = std::chrono::system_clock::to_time_t(seconds);
  std::tm parts{};
#ifdef _WIN32
  gmtime_s(&parts, &whole);
#else
  gmtime_r(&whole, &parts);
#endif
  std::ostringstream out;
  out << std::put_time(&parts, "%FT%T") << '.' << std::setw(3) << std::setfill('0')
      << std::chrono::floor<std::chrono::milliseconds>(time - seconds).count() << 'Z';
  return out.str();
}

} // namespace journal
