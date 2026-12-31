#include <session/file_share.hpp>

#include "send.hpp"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <fstream>
#include <future>
#include <optional>
#include <set>
#include <span>
#include <system_error>

namespace session {
namespace {

using namespace std::chrono_literals;
namespace fs = std::filesystem;

constexpr std::size_t kPart = 262'144; // As in FilePart.
// Enough waits to be sent that the disk is never too late, and not so much that
// stopping takes long.
constexpr std::chrono::duration<double> kReadAhead = 100ms;
constexpr auto kLookAgainAfter = 1ms; // Much less than kReadAhead.

// More that nobody answered are only there to annoy.
constexpr std::ptrdiff_t kMostOffers = 100;
constexpr std::size_t kLongestName = 255; // On most disks, and as in OfferFile.

fs::path partOf(const fs::path& path) {
  auto part = path;
  part += ".part";
  return part;
}

std::string toUtf8(const fs::path& path) {
  const auto text = path.u8string();
  return {text.begin(), text.end()};
}

Why toWhy(const FileState state) {
  return state == FileState::declined    ? Why::declined
         : state == FileState::cancelled ? Why::cancelled
                                         : Why::failed;
}

FileState toState(const Why why) {
  return why == Why::declined    ? FileState::declined
         : why == Why::cancelled ? FileState::cancelled
                                 : FileState::failed;
}

} // namespace

namespace {

std::int64_t changedAt(const fs::path& path) {
  std::error_code error;
  const auto time = fs::last_write_time(path, error);
  return error ? 0 : static_cast<std::int64_t>(time.time_since_epoch().count());
}

// Nothing if it cannot be read, or nobody needs it any more.
std::optional<net::Hash> hashOf(const fs::path& path, const std::atomic<bool>& isOver) {
  // A few milliseconds of work, so that it ends soon when nobody needs it any more.
  constexpr std::size_t kAtOnce = 4'000'000;
  std::ifstream file{path, std::ios::binary};
  net::Hasher hasher;
  std::vector<char> data(kAtOnce);
  while (file && !isOver) {
    file.read(data.data(), static_cast<std::streamsize>(data.size()));
    hasher.add(std::as_bytes(std::span{data}.first(static_cast<std::size_t>(file.gcount()))));
  }
  return file.eof() && !isOver ? std::optional{hasher.finish()} : std::nullopt;
}

// On a thread of its own, because a large file takes a while.
class Hashing {
public:
  explicit Hashing(fs::path path)
      : result_{std::async(std::launch::async,
                           [this, path = std::move(path)] { return hashOf(path, isOver_); })} {}
  ~Hashing() { isOver_ = true; }
  Hashing(const Hashing&) = delete;
  Hashing& operator=(const Hashing&) = delete;

  [[nodiscard]] bool isReady() const { return result_.wait_for(0s) == std::future_status::ready; }
  [[nodiscard]] std::optional<net::Hash> get() { return result_.get(); }

private:
  std::atomic<bool> isOver_{};
  std::future<std::optional<net::Hash>> result_; // Last, because it uses the other.
};

} // namespace

struct FileShare::Transfer {
  File file;
  std::int64_t changedAt{}; // Of one that we send, when it was offered.
  bool checks{};            // Whether the other computer knows about hashes.
  std::ifstream source;
  std::ofstream target;
  std::optional<net::Hash> ours{};   // Of one that we send.
  std::optional<net::Hash> theirs{}; // Of one that arrives.
  std::unique_ptr<Hashing> hashing{};
  bool isHashSent{};

  void end(const FileState state) {
    source.close();
    target.close();
    hashing.reset();
    const bool hasPart = file.state == FileState::moving || file.state == FileState::waiting;
    if (!file.sending && hasPart && state != FileState::done) {
      std::error_code ignored;
      fs::remove(partOf(file.path), ignored);
    }
    file.state = state;
  }
};

FileShare::FileShare(std::vector<UnfinishedFile> before) {
  net::fillRandom(std::as_writable_bytes(std::span{&lastId_, 1}));
  for (auto& each : before) {
    auto transfer = std::make_unique<Transfer>();
    std::error_code error;
    const auto arrived =
        each.sending || !each.accepted ? 0 : fs::file_size(partOf(each.path), error);
    transfer->file = {.id = each.id,
                      .sending = each.sending,
                      .name = std::move(each.name),
                      .size = each.size,
                      .moved = error ? 0 : std::min<std::uint64_t>(arrived, each.size),
                      .state = each.accepted ? FileState::waiting : FileState::offered,
                      .path = std::move(each.path)};
    transfer->changedAt = each.changedAt;
    transfer->checks = each.checks;
    transfers_.push_back(std::move(transfer));
  }
}
FileShare::~FileShare() = default;

std::vector<UnfinishedFile> FileShare::unfinished() const {
  std::vector<UnfinishedFile> result;
  for (const auto& transfer : transfers_) {
    const auto& file = transfer->file;
    if (!isOver(file.state)) {
      result.push_back({.id = file.id,
                        .sending = file.sending,
                        .accepted = file.state != FileState::offered,
                        .checks = transfer->checks,
                        .name = file.name,
                        .size = file.size,
                        .path = file.path,
                        .changedAt = transfer->changedAt});
    }
  }
  return result;
}

void FileShare::forget() {
  for (const auto& transfer : transfers_) {
    if (!isOver(transfer->file.state)) {
      transfer->end(FileState::cancelled);
    }
  }
}

std::vector<File> FileShare::files() const {
  std::vector<File> result;
  for (const auto& transfer : transfers_) {
    result.push_back(transfer->file);
  }
  return result;
}

FileShare::Transfer* FileShare::find(const std::uint32_t id, const bool sending,
                                     const FileState state) {
  for (const auto& transfer : transfers_) {
    const auto& file = transfer->file;
    if (file.id == id && file.sending == sending && file.state == state) {
      return transfer.get();
    }
  }
  return nullptr;
}

bool FileShare::offer(const fs::path& path, net::Link& link) {
  std::error_code error;
  const auto size = fs::is_regular_file(path, error) ? fs::file_size(path, error) : 0;
  if (error || !fs::is_regular_file(path, error)) {
    return false;
  }
  auto transfer = std::make_unique<Transfer>();
  transfer->file = {.id = ++lastId_,
                    .sending = true,
                    .name = safeName(toUtf8(path.filename())),
                    .size = size,
                    .path = path};
  transfer->changedAt = changedAt(path);
  transfer->checks = true;
  const auto& file = transfer->file;
  send(OfferFile{.id = file.id, .size = file.size, .name = file.name, .checks = true},
       net::Stream::control, link);
  transfers_.push_back(std::move(transfer));
  return true;
}

void FileShare::accept(const std::uint32_t id, const fs::path& path, net::Link& link) {
  auto* const transfer = find(id, false, FileState::offered);
  if (transfer == nullptr) {
    return;
  }
  transfer->file.path = path;
  transfer->target.open(partOf(path), std::ios::binary | std::ios::trunc);
  if (!transfer->target) {
    return end(*transfer, FileState::failed, &link);
  }
  transfer->file.state = FileState::moving;
  send(AcceptFile{.id = id}, net::Stream::control, link);
  if (transfer->file.size == 0) {
    receive(*transfer, {}, link);
  }
}

void FileShare::end(Transfer& transfer, const FileState state, net::Link* const link) {
  transfer.end(state);
  if (link != nullptr) {
    send(StopFile{.id = transfer.file.id, .sending = transfer.file.sending, .why = toWhy(state)},
         net::Stream::control, *link);
  }
}

void FileShare::stop(const std::uint32_t id, const bool sending, net::Link* const link) {
  for (const auto state : {FileState::offered, FileState::moving, FileState::waiting}) {
    if (auto* const transfer = find(id, sending, state)) {
      const bool isAnswer = state == FileState::offered && !sending;
      return end(*transfer, isAnswer ? FileState::declined : FileState::cancelled, link);
    }
  }
}

void FileShare::wait() {
  for (const auto& transfer : transfers_) {
    if (transfer->file.state == FileState::moving) {
      transfer->file.state = FileState::waiting;
      transfer->isHashSent = false; // It may have got lost.
    }
  }
}

void FileShare::resume(net::Link& link) {
  std::vector<Sending> files;
  for (const auto& transfer : transfers_) {
    if (transfer->file.sending && !isOver(transfer->file.state)) {
      files.push_back({.id = transfer->file.id});
    }
  }
  send(StillSending{.files = files}, net::Stream::control, link);
}

void FileShare::onStillSending(const std::set<std::uint32_t>& ids, net::Link& link) {
  for (const auto& transfer : transfers_) {
    auto& file = transfer->file;
    if (file.sending) {
      continue;
    }
    if (!ids.contains(file.id)) {
      if (!isOver(file.state)) {
        transfer->end(FileState::failed);
      }
    } else if (file.state == FileState::waiting) {
      file.state = FileState::moving;
      if (!transfer->target.is_open() && file.moved < file.size) {
        // This computer started again. What arrived before is still there.
        transfer->target.open(partOf(file.path), std::ios::binary | std::ios::app);
        if (!transfer->target) {
          end(*transfer, FileState::failed, &link);
          continue;
        }
      }
      send(ResumeFile{.id = file.id, .from = file.moved}, net::Stream::control, link);
    } else if (file.state == FileState::done) {
      send(FileArrived{.id = file.id}, net::Stream::control, link);
    } else if (isOver(file.state)) {
      end(*transfer, file.state, &link); // While there was no connection.
    }
  }
  for (const auto id : ids) {
    if (std::ranges::none_of(transfers_, [&](const auto& transfer) {
          return !transfer->file.sending && transfer->file.id == id;
        })) {
      send(StopFile{.id = id, .sending = false, .why = Why::failed}, net::Stream::control, link);
    }
  }
}

void FileShare::onResume(const std::uint32_t id, const std::uint64_t from, net::Link& link) {
  // It can wait since it was offered, if the answer got lost.
  auto* transfer = find(id, true, FileState::waiting);
  transfer = transfer != nullptr ? transfer : find(id, true, FileState::offered);
  if (transfer == nullptr) {
    return;
  }
  auto& file = transfer->file;
  std::error_code error;
  if (from > file.size || fs::file_size(file.path, error) != file.size || error ||
      changedAt(file.path) != transfer->changedAt) {
    return end(*transfer, FileState::failed, &link);
  }
  if (!transfer->source.is_open()) {
    transfer->source.open(file.path, std::ios::binary);
  }
  transfer->source.clear();
  transfer->source.seekg(static_cast<std::streamoff>(from));
  file.moved = from;
  file.state = FileState::moving;
}

void FileShare::receive(Transfer& transfer, const net::ByteView data, net::Link& link) {
  auto& file = transfer.file;
  if (data.size() > file.size - file.moved) {
    return end(transfer, FileState::failed, &link);
  }
  transfer.target.write(reinterpret_cast<const char*>(data.data()),
                        static_cast<std::streamsize>(data.size()));
  file.moved += data.size();
  if (!transfer.target) {
    return end(transfer, FileState::failed, &link); // The disk is full, or gone.
  }
  if (file.moved == file.size) {
    transfer.target.close();
    check(transfer, link);
  }
}

void FileShare::check(Transfer& transfer, net::Link& link) {
  auto& file = transfer.file;
  if (transfer.checks) {
    if (!transfer.hashing) {
      transfer.hashing = std::make_unique<Hashing>(partOf(file.path));
    }
    if (!transfer.theirs || !transfer.hashing->isReady()) {
      return; // update comes back to it.
    }
    if (transfer.hashing->get() != transfer.theirs) {
      return end(transfer, FileState::failed, &link);
    }
  }
  std::error_code error;
  fs::rename(partOf(file.path), file.path, error);
  if (error || transfer.target.fail()) {
    return end(transfer, FileState::failed, &link);
  }
  transfer.end(FileState::done);
  send(FileArrived{.id = file.id}, net::Stream::control, link);
}

bool FileShare::on(const net::ByteView message, net::Link& link) {
  if (const auto part = kapb::decode<FilePart>(message)) {
    // Some may still be on their way after it was stopped.
    if (auto* const transfer = find(part->id, false, FileState::moving);
        transfer != nullptr && part->at == transfer->file.moved) {
      receive(*transfer, part->data, link);
    }
    return true;
  }
  if (const auto offer = kapb::decode<OfferFile>(message)) {
    const auto open = std::ranges::count_if(transfers_, [](const auto& transfer) {
      return transfer->file.state == FileState::offered && !transfer->file.sending;
    });
    if (open >= kMostOffers) {
      send(StopFile{.id = offer->id, .sending = false, .why = Why::declined}, net::Stream::control,
           link);
      return true;
    }
    auto transfer = std::make_unique<Transfer>();
    transfer->file = {.id = offer->id, .name = safeName(offer->name), .size = offer->size};
    transfer->checks = offer->checks.value_or(false);
    transfers_.push_back(std::move(transfer));
    return true;
  }
  if (const auto accepted = kapb::decode<AcceptFile>(message)) {
    if (auto* const transfer = find(accepted->id, true, FileState::offered)) {
      transfer->source.open(transfer->file.path, std::ios::binary);
      transfer->file.state = FileState::moving;
    }
    return true;
  }
  if (const auto still = kapb::decode<StillSending>(message)) {
    std::set<std::uint32_t> ids;
    for (const auto file : still->files) {
      ids.insert(file.id);
    }
    onStillSending(ids, link);
    return true;
  }
  if (const auto resumed = kapb::decode<ResumeFile>(message)) {
    onResume(resumed->id, resumed->from, link);
    return true;
  }
  if (const auto hash = kapb::decode<FileHash>(message)) {
    if (auto* const transfer = find(hash->id, false, FileState::moving)) {
      transfer->theirs.emplace();
      std::ranges::copy(std::as_bytes(std::span{hash->hash}), transfer->theirs->begin());
    }
    return true;
  }
  if (const auto arrived = kapb::decode<FileArrived>(message)) {
    for (const auto state : {FileState::moving, FileState::waiting}) {
      if (auto* const transfer = find(arrived->id, true, state)) {
        transfer->end(FileState::done);
      }
    }
    return true;
  }
  if (const auto stopped = kapb::decode<StopFile>(message)) {
    for (const auto state : {FileState::offered, FileState::moving, FileState::waiting}) {
      if (auto* const transfer = find(stopped->id, !stopped->sending, state)) {
        transfer->end(toState(stopped->why));
      }
    }
    return true;
  }
  return false;
}

void FileShare::sendPart(Transfer& transfer, net::Link& link) {
  auto& file = transfer.file;
  static thread_local net::Bytes data;
  data.resize(static_cast<std::size_t>(std::min<std::uint64_t>(kPart, file.size - file.moved)));
  transfer.source.read(reinterpret_cast<char*>(data.data()),
                       static_cast<std::streamsize>(data.size()));
  if (!transfer.source) {
    return end(transfer, FileState::failed, &link); // It is gone, or shorter than it was.
  }
  send(FilePart{.id = file.id, .at = file.moved, .data = data}, net::Stream::bulk, link);
  file.moved += data.size();
}

// After the last part. The file may have changed while it was sent.
void FileShare::sendHash(Transfer& transfer, net::Link& link) {
  auto& file = transfer.file;
  if (!transfer.hashing) {
    transfer.hashing = std::make_unique<Hashing>(file.path);
  }
  if (transfer.isHashSent || file.moved < file.size || !transfer.hashing->isReady()) {
    return;
  }
  transfer.ours = transfer.ours ? transfer.ours : transfer.hashing->get();
  if (!transfer.ours || changedAt(file.path) != transfer.changedAt) {
    return end(transfer, FileState::failed, &link);
  }
  FileHash message{.id = file.id};
  std::ranges::copy(*transfer.ours, std::as_writable_bytes(std::span{message.hash}).begin());
  send(message, net::Stream::bulk, link); // Behind all parts.
  transfer.isHashSent = true;
}

net::Time FileShare::update(net::Link& link, const net::Time now) {
  // Nobody notices that a file is done so much later.
  constexpr auto kLookAtHashEvery = 20ms;
  auto next = net::Time::max();
  for (const auto& transfer : transfers_) {
    const auto& file = transfer->file;
    if (file.state != FileState::moving || !transfer->checks) {
      continue;
    }
    if (file.sending) {
      sendHash(*transfer, link);
    } else if (file.moved == file.size) {
      check(*transfer, link);
    }
    const bool isWaiting = file.sending ? !transfer->isHashSent : file.moved == file.size;
    if (isWaiting && file.moved == file.size && !isOver(file.state)) {
      next = now + kLookAtHashEvery;
    }
  }
  const auto isLeft = [](const auto& transfer) {
    const auto& file = transfer->file;
    return file.sending && file.state == FileState::moving && file.moved < file.size;
  };
  const auto most = link.statistics().bytesPerSecond * kReadAhead.count();
  while (static_cast<double>(link.unsent(net::Stream::bulk)) < most) {
    const auto first = std::ranges::find_if(transfers_, isLeft);
    if (first == transfers_.end()) {
      return next;
    }
    sendPart(**first, link);
  }
  return std::ranges::any_of(transfers_, isLeft) ? now + kLookAgainAfter : next;
}

std::string safeName(const std::string_view name) {
  std::string safe;
  for (const char letter : name) {
    // What is special in a path on any system.
    const bool isSpecial = static_cast<unsigned char>(letter) < ' ' ||
                           std::string_view{"/\\:*?\"<>|"}.find(letter) != std::string_view::npos;
    safe += isSpecial ? '_' : letter;
  }
  // Not hidden, and never this or the folder above. Windows drops these at the end.
  safe.erase(0, std::min(safe.find_first_not_of(". "), safe.size()));
  safe.resize(std::min(safe.find_last_not_of(". ") + 1, safe.size()));
  if (safe.size() > kLongestName) {
    // A letter in UTF-8 can have several bytes, and all but the first look like this.
    auto end = kLongestName;
    while (end > 0 && (static_cast<unsigned char>(safe[end]) & 0xC0) == 0x80) {
      --end;
    }
    safe.resize(end);
  }
  return safe.empty() ? "file" : safe;
}

} // namespace session
