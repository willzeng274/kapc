#include "tunnel.hpp"

#include <windows.h>

#include <winhttp.h>

#include <array>
#include <atomic>
#include <condition_variable>
#include <deque>
#include <mutex>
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

class WindowsTunnel final : public Tunnel {
public:
  WindowsTunnel(const std::string& url, Events events)
      : url_{url.begin(), url.end()}, events_{std::move(events)}, reader_{[this] {
          run();
          events_.onClosed();
        }} {}
  ~WindowsTunnel() override {
    stop();
    session_.close();
    reader_.join();
  }

  void send(Bytes message) override {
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
    socket_.set(WinHttpWebSocketCompleteUpgrade(request_, 0));
    request_.close();
    return socket_ != nullptr;
  }

  void run() {
    if (!connect()) {
      return;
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
        events_.onMessage(std::exchange(message, {}));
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
  const Events events_;
  Handle session_;
  Handle connection_;
  Handle request_;
  Handle socket_;

  std::mutex mutex_; // For the next three.
  std::deque<Bytes> messages_;
  std::size_t waiting_{};
  bool stopping_{};
  std::condition_variable changed_;

  std::thread reader_; // Last, because it uses the others.
};

} // namespace

std::unique_ptr<Tunnel> openTunnel(const std::string& url, Tunnel::Events events) {
  return std::make_unique<WindowsTunnel>(url, std::move(events));
}

} // namespace net
