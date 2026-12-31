#include "tunnel.hpp"

#include <windows.h>

#include <winhttp.h>

#include <array>
#include <atomic>
#include <condition_variable>
#include <deque>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <utility>

namespace net {
namespace {

// Closes itself.
class Handle {
public:
  explicit Handle(const HINTERNET handle = nullptr) : handle_{handle} {}
  ~Handle() { close(); }
  Handle(const Handle&) = delete;
  Handle& operator=(const Handle&) = delete;
  void set(const HINTERNET handle) { handle_ = handle; }
  // Also ends what another thread waits for.
  void close() {
    if (const auto handle = handle_.exchange(nullptr); handle != nullptr) {
      WinHttpCloseHandle(handle);
    }
  }
  operator HINTERNET() const { return handle_; } // For the functions of Windows.

private:
  std::atomic<HINTERNET> handle_;
};

// Closing can wait for the other side, and once it never came back. So this lives on until its
// threads are done, and nobody waits for them.
class Connection : public std::enable_shared_from_this<Connection> {
public:
  Connection(const std::string& url, Tunnel::Events events)
      : url_{url.begin(), url.end()}, events_{std::move(events)} {}

  void start() {
    std::thread{[self = shared_from_this()] {
      self->run();
      const std::scoped_lock lock{self->eventsMutex_};
      if (self->events_) {
        self->events_->onClosed(self->end_);
      }
    }}.detach();
  }
  // No event comes after this.
  void leave() {
    {
      const std::scoped_lock lock{eventsMutex_};
      events_.reset();
    }
    std::thread{[self = shared_from_this()] {
      self->stop();
      self->session_.close();
    }}.detach();
  }

  void send(Bytes message) {
    {
      const std::scoped_lock lock{mutex_};
      if (waiting_ + message.size() > kMostInTunnel) {
        return;
      }
      waiting_ += message.size();
      messages_.push_back(std::move(message));
    }
    changed_.notify_one();
  }

private:
  void stop() {
    {
      const std::scoped_lock lock{mutex_};
      stopping_ = true;
    }
    changed_.notify_one();
    if (socket_ != nullptr) { // The answer ends the thread that reads, if closing does not.
      WinHttpWebSocketShutdown(socket_, WINHTTP_WEB_SOCKET_SUCCESS_CLOSE_STATUS, nullptr, 0);
    }
    socket_.close();
    request_.close();
    connection_.close();
  }

  bool connect() {
    std::array<wchar_t, 256> host{};
    std::array<wchar_t, 1024> path{};
    URL_COMPONENTS parts{};
    parts.dwStructSize = sizeof(parts);
    parts.lpszHostName = host.data();
    parts.dwHostNameLength = static_cast<DWORD>(host.size());
    parts.lpszUrlPath = path.data();
    parts.dwUrlPathLength = static_cast<DWORD>(path.size());
    if (WinHttpCrackUrl(url_.c_str(), 0, 0, &parts) == FALSE) {
      return false;
    }
    session_.set(WinHttpOpen(L"kapc", WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, WINHTTP_NO_PROXY_NAME,
                             WINHTTP_NO_PROXY_BYPASS, 0));
    connection_.set(WinHttpConnect(session_, host.data(), parts.nPort, 0));
    request_.set(WinHttpOpenRequest(
        connection_, L"GET", path.data(), nullptr, WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES,
        parts.nScheme == INTERNET_SCHEME_HTTPS ? WINHTTP_FLAG_SECURE : 0));
    if (request_ == nullptr ||
        WinHttpSetOption(request_, WINHTTP_OPTION_UPGRADE_TO_WEB_SOCKET, nullptr, 0) == FALSE ||
        WinHttpSendRequest(request_, WINHTTP_NO_ADDITIONAL_HEADERS, 0, WINHTTP_NO_REQUEST_DATA, 0,
                           0, 0) == FALSE ||
        WinHttpReceiveResponse(request_, nullptr) == FALSE) {
      return false;
    }
    // The socket takes this over. It asks by itself whether the other side is still there, and
    // silence alone should not end it.
    DWORD forever = 0;
    WinHttpSetOption(request_, WINHTTP_OPTION_RECEIVE_TIMEOUT, &forever, sizeof(forever));
    DWORD status = 0;
    DWORD size = sizeof(status);
    WinHttpQueryHeaders(request_, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                        WINHTTP_HEADER_NAME_BY_INDEX, &status, &size, WINHTTP_NO_HEADER_INDEX);
    if (status != HTTP_STATUS_SWITCH_PROTOCOLS) {
      end_ = toEnd(static_cast<int>(status));
      return false;
    }
    socket_.set(WinHttpWebSocketCompleteUpgrade(request_, 0));
    request_.close();
    end_ = TunnelEnd::lost;
    return socket_ != nullptr;
  }

  void run() {
    if (!connect()) {
      return;
    }
    const bool isLate = [&] {
      const std::scoped_lock lock{mutex_};
      return stopping_;
    }();
    if (isLate) { // Nobody wants it any more, and what closed the others came before it.
      return stop();
    }
    std::thread writer{[this] { write(); }};
    std::array<std::byte, 16384> part;
    Bytes message;
    for (;;) {
      DWORD size = 0;
      WINHTTP_WEB_SOCKET_BUFFER_TYPE kind{};
      // Answers the questions whether it is still there by itself.
      if (WinHttpWebSocketReceive(socket_, part.data(), static_cast<DWORD>(part.size()), &size,
                                  &kind) != NO_ERROR ||
          kind == WINHTTP_WEB_SOCKET_CLOSE_BUFFER_TYPE) {
        break;
      }
      message.insert(message.end(), part.begin(), part.begin() + size);
      if (kind == WINHTTP_WEB_SOCKET_BINARY_MESSAGE_BUFFER_TYPE) {
        const std::scoped_lock lock{eventsMutex_};
        if (events_) {
          events_->onMessage(std::exchange(message, {}));
        }
      }
    }
    stop();
    writer.join();
  }

  void write() {
    std::unique_lock lock{mutex_};
    for (;;) {
      changed_.wait(lock, [&] { return stopping_ || !messages_.empty(); });
      if (stopping_) {
        return;
      }
      auto message = std::move(messages_.front());
      messages_.pop_front();
      waiting_ -= message.size();
      lock.unlock();
      const auto result =
          WinHttpWebSocketSend(socket_, WINHTTP_WEB_SOCKET_BINARY_MESSAGE_BUFFER_TYPE,
                               message.data(), static_cast<DWORD>(message.size()));
      if (result != NO_ERROR) {
        return stop();
      }
      lock.lock();
    }
  }

  const std::wstring url_;
  std::mutex eventsMutex_; // For the next one.
  std::optional<Tunnel::Events> events_;
  TunnelEnd end_{TunnelEnd::unreachable}; // Only for the thread that reads.
  Handle session_;
  Handle connection_;
  Handle request_;
  Handle socket_;

  std::mutex mutex_; // For the next three.
  std::deque<Bytes> messages_;
  std::size_t waiting_{};
  bool stopping_{};
  std::condition_variable changed_;
};

class WindowsTunnel final : public Tunnel {
public:
  WindowsTunnel(const std::string& url, Events events)
      : connection_{std::make_shared<Connection>(url, std::move(events))} {
    connection_->start();
  }
  ~WindowsTunnel() override { connection_->leave(); }
  void send(Bytes message) override { connection_->send(std::move(message)); }

private:
  const std::shared_ptr<Connection> connection_;
};

} // namespace

std::unique_ptr<Tunnel> openTunnel(const std::string& url, Tunnel::Events events,
                                   const std::string& /*near*/) { // Nobody is told of one here.
  return std::make_unique<WindowsTunnel>(url, std::move(events));
}

} // namespace net
