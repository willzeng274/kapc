#include <journal/journal.hpp>

#include <algorithm>
#include <atomic>
#include <condition_variable>
#include <ctime>
#include <fstream>
#include <iomanip>
#include <mutex>
#include <sstream>
#include <system_error>
#include <thread>
#include <utility>
#include <vector>

namespace journal {
namespace {

namespace fs = std::filesystem;

class File {
public:
  ~File() { close(); }
  void open(const fs::path& path, const std::size_t largest) {
    close();
    path_ = path;
    largest_ = largest;
    std::error_code ignored;
    fs::create_directories(path.parent_path(), ignored);
    start();
    isOpen_ = out_.is_open();
    if (isOpen_) {
      thread_ = std::thread{[this] { run(); }};
    }
  }
  void close() {
    {
      const std::scoped_lock lock{mutex_};
      isOpen_ = false;
      changed_.notify_one();
    }
    if (thread_.joinable()) {
      thread_.join();
    }
    out_.close();
  }
  void write(std::string line) {
    constexpr std::size_t kMostWaiting = 10'000; // While the disk hangs.
    const std::scoped_lock lock{mutex_};
    if (isOpen_ && lines_.size() < kMostWaiting) {
      lines_.push_back(std::move(line));
      changed_.notify_one();
    }
  }

private:
  void run() {
    std::unique_lock lock{mutex_};
    while (isOpen_ || !lines_.empty()) {
      if (lines_.empty()) {
        changed_.wait(lock);
        continue;
      }
      const auto lines = std::exchange(lines_, {});
      lock.unlock();
      for (const auto& line : lines) {
        add(line);
      }
      out_ << std::flush; // It matters most right before a crash.
      lock.lock();
    }
  }

  // The rest is only used by the thread while there is one.
  void add(const std::string& line) {
    if (size_ + line.size() > largest_) {
      out_.close();
      auto before = path_;
      before += ".old";
      std::error_code ignored;
      fs::rename(path_, before, ignored);
      start();
    }
    out_ << line;
    size_ += line.size();
  }
  void start() {
    std::error_code error;
    const auto size = fs::file_size(path_, error);
    size_ = error ? 0 : static_cast<std::size_t>(size);
    out_.open(path_, std::ios::app);
  }

  std::mutex mutex_; // For these.
  std::condition_variable changed_;
  std::vector<std::string> lines_;
  bool isOpen_{};

  fs::path path_;
  std::size_t largest_{};
  std::size_t size_{};
  std::ofstream out_;
  std::thread thread_;
};

std::atomic<bool> detailed{true};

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
  file().write(std::move(line));
}

void setDetailed(const bool on) {
  detailed = on;
}
bool isDetailed() {
  return detailed;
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
