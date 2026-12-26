#include <session/file_share.hpp>

#include "send.hpp"

#include <algorithm>
#include <fstream>
#include <system_error>

namespace session {
namespace {

using namespace std::chrono_literals;
namespace fs = std::filesystem;

constexpr std::size_t kPart = 262'144; // As in FilePart.
// Enough waits to be sent that the disk is never too late, and not so much that
// stopping takes long.
constexpr std::chrono::duration<double> kReadAhead = 100ms;
constexpr auto kLookAgainAfter = 1ms;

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

struct FileShare::Transfer {
  File file;
  std::ifstream source;
  std::ofstream target;

  void end(const FileState state) {
    source.close();
    target.close();
    if (!file.sending && file.state == FileState::moving && state != FileState::done) {
      std::error_code ignored;
      fs::remove(partOf(file.path), ignored);
    }
    file.state = state;
  }
};

FileShare::FileShare() = default;
FileShare::~FileShare() {
  failAll();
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
  const auto& file = transfer->file;
  send(OfferFile{.id = file.id, .size = file.size, .name = file.name}, net::Stream::control, link);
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
    return end(*transfer, FileState::failed, link);
  }
  transfer->file.state = FileState::moving;
  send(AcceptFile{.id = id}, net::Stream::control, link);
  if (transfer->file.size == 0) {
    receive(*transfer, {}, link);
  }
}

void FileShare::end(Transfer& transfer, const FileState state, net::Link& link) {
  transfer.end(state);
  send(StopFile{.id = transfer.file.id, .sending = transfer.file.sending, .why = toWhy(state)},
       net::Stream::control, link);
}

void FileShare::stop(const std::uint32_t id, const bool sending, net::Link& link) {
  if (auto* const offered = find(id, sending, FileState::offered)) {
    end(*offered, sending ? FileState::cancelled : FileState::declined, link);
  } else if (auto* const moving = find(id, sending, FileState::moving)) {
    end(*moving, FileState::cancelled, link);
  }
}

void FileShare::failAll() {
  for (const auto& transfer : transfers_) {
    if (!isOver(transfer->file.state)) {
      transfer->end(FileState::failed);
    }
  }
}

void FileShare::receive(Transfer& transfer, const net::ByteView data, net::Link& link) {
  auto& file = transfer.file;
  if (data.size() > file.size - file.moved) {
    return end(transfer, FileState::failed, link);
  }
  transfer.target.write(reinterpret_cast<const char*>(data.data()),
                        static_cast<std::streamsize>(data.size()));
  file.moved += data.size();
  if (file.moved < file.size) {
    if (!transfer.target) {
      end(transfer, FileState::failed, link); // The disk is full, or gone.
    }
    return;
  }
  transfer.target.close();
  std::error_code error;
  if (transfer.target) {
    fs::rename(partOf(file.path), file.path, error);
  }
  if (!transfer.target || error) {
    return end(transfer, FileState::failed, link);
  }
  transfer.end(FileState::done);
  send(FileArrived{.id = file.id}, net::Stream::control, link);
}

bool FileShare::on(const net::ByteView message, net::Link& link) {
  if (const auto part = kapb::decode<FilePart>(message)) {
    // Some may still be on their way after it was stopped.
    if (auto* const transfer = find(part->id, false, FileState::moving)) {
      receive(*transfer, part->data, link);
    }
    return true;
  }
  if (const auto offer = kapb::decode<OfferFile>(message)) {
    auto transfer = std::make_unique<Transfer>();
    transfer->file = {.id = offer->id, .name = safeName(offer->name), .size = offer->size};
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
  if (const auto arrived = kapb::decode<FileArrived>(message)) {
    if (auto* const transfer = find(arrived->id, true, FileState::moving)) {
      transfer->end(FileState::done);
    }
    return true;
  }
  if (const auto stopped = kapb::decode<StopFile>(message)) {
    for (const auto state : {FileState::offered, FileState::moving}) {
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
    return end(transfer, FileState::failed, link); // It is gone, or shorter than it was.
  }
  send(FilePart{.id = file.id, .data = data}, net::Stream::bulk, link);
  file.moved += data.size();
}

net::Time FileShare::update(net::Link& link, const net::Time now) {
  const auto isLeft = [](const auto& transfer) {
    const auto& file = transfer->file;
    return file.sending && file.state == FileState::moving && file.moved < file.size;
  };
  const auto most = link.statistics().bytesPerSecond * kReadAhead.count();
  while (static_cast<double>(link.unsent(net::Stream::bulk)) < most) {
    const auto next = std::ranges::find_if(transfers_, isLeft);
    if (next == transfers_.end()) {
      return net::Time::max();
    }
    sendPart(**next, link);
  }
  return std::ranges::any_of(transfers_, isLeft) ? now + kLookAgainAfter : net::Time::max();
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
