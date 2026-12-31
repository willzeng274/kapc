#include "platform.hpp"
#include "raw.hpp"
#include "tunnel.hpp"

#include <curl/curl.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cctype>
#include <charconv>
#include <chrono>
#include <cstring>
#include <deque>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <thread>
#include <utility>

namespace net {
namespace {

using namespace std::chrono_literals;

constexpr long kPatience = 15; // Seconds
// The other side asks more often whether this one is still there.
constexpr auto kLongestSilence = 90s;
// While something is sent, nobody should wait that long for the end of a connection that is dead.
constexpr auto kAskAfter = 3s;
constexpr auto kAnswerWithin = 5s;

enum class Kind : std::uint8_t { more = 0, text = 1, binary = 2, close = 8, ping = 9, pong = 10 };
// RFC 6455, 5.2.
constexpr unsigned kLast = 0x80;
constexpr unsigned kMasked = 0x80;
constexpr std::size_t kMaskSize = 4;
// Lengths up to 125 fit into the second byte. These say that 2 or 8 more bytes follow.
constexpr std::size_t kLongestShort = 125;
constexpr std::size_t kTwoBytes = 126;
constexpr std::size_t kEightBytes = 127;
constexpr std::size_t kLongestMessage = 65535;

Bytes frame(const Kind kind, const ByteView message) {
  Bytes bytes{std::byte(kLast | static_cast<unsigned>(kind))};
  if (message.size() <= kLongestShort) {
    bytes.push_back(std::byte(kMasked | message.size()));
  } else {
    bytes.insert(bytes.end(), {std::byte(kMasked | kTwoBytes), std::byte(message.size() >> 8),
                               std::byte(message.size() & 0xFF)});
  }
  // Only so that old proxies cannot mistake it for something else (RFC 6455, 10.3).
  std::array<std::byte, kMaskSize> mask;
  fillRandom(mask);
  bytes.insert(bytes.end(), mask.begin(), mask.end());
  for (std::size_t at = 0; at < message.size(); ++at) {
    bytes.push_back(message[at] ^ mask[at % kMaskSize]);
  }
  return bytes;
}

struct Frame {
  Kind kind{};
  bool isLast{};
  Bytes message;
};

// Takes the first one out of the bytes that arrived. Nothing if it is not complete yet, and
// broken if it never will be.
std::optional<Frame> takeFrame(Bytes& bytes, bool& isBroken) {
  const auto at = [&](const std::size_t place) {
    return std::to_integer<std::size_t>(bytes[place]);
  };
  std::size_t start = 2;
  if (bytes.size() < start) {
    return std::nullopt;
  }
  auto size = at(1);
  if (size == kTwoBytes) {
    start += 2;
    if (bytes.size() < start) {
      return std::nullopt;
    }
    size = at(2) << 8 | at(3);
  } else if (size >= kEightBytes) { // Too long, or masked, which only this side does.
    isBroken = true;
    return std::nullopt;
  }
  if (bytes.size() < start + size) {
    return std::nullopt;
  }
  const auto from = bytes.begin() + static_cast<std::ptrdiff_t>(start);
  const auto to = from + static_cast<std::ptrdiff_t>(size);
  constexpr std::size_t kKind = 0x0F;
  Frame result{static_cast<Kind>(at(0) & kKind), (at(0) & kLast) != 0, {from, to}};
  bytes.erase(bytes.begin(), to);
  return result;
}

constexpr std::string_view kNearHeader = "kapc-near";

// Wakes a thread that waits for sockets.
class Bell {
public:
  Bell() {
    works_ = ::pipe(ends_.data()) == 0 && setNonBlocking(ends_[0]) && setNonBlocking(ends_[1]);
  }
  ~Bell() { std::ranges::for_each(ends_, closeDescriptor); }
  Bell(const Bell&) = delete;
  Bell& operator=(const Bell&) = delete;
  void ring() const {
    const char any{};
    static_cast<void>(!works_ || ::write(ends_[1], &any, 1) > 0); // Full is loud enough.
  }
  [[nodiscard]] Descriptor listener() const { return ends_[0]; }
  void calm() const {
    std::array<char, 64> rings;
    while (works_ && ::read(ends_[0], rings.data(), rings.size()) > 0) {
    }
  }

private:
  std::array<Descriptor, 2> ends_{kNoDescriptor, kNoDescriptor};
  bool works_{};
};

class CurlTunnel final : public Tunnel {
public:
  CurlTunnel(std::string url, Events events, std::string near)
      : url_{std::move(url)}, near_{std::move(near)}, events_{std::move(events)}, thread_{[this] {
          run();
          events_.onClosed(end_);
        }} {}
  ~CurlTunnel() override {
    stopping_ = true;
    bell_.ring();
    thread_.join();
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
    bell_.ring();
  }

private:
  struct Free {
    void operator()(CURL* const curl) const { curl_easy_cleanup(curl); }
    void operator()(CURLU* const url) const { curl_url_cleanup(url); }
    void operator()(char* const text) const { curl_free(text); }
  };
  using Curl = std::unique_ptr<CURL, Free>;

  std::string part(CURLU* const url, const CURLUPart which) const {
    char* text = nullptr;
    curl_url_get(url, which, &text, 0);
    const std::unique_ptr<char, Free> owned{text};
    return text == nullptr ? std::string{} : std::string{text};
  }

  void run() {
    const Curl curl{curl_easy_init()};
    const std::unique_ptr<CURLU, Free> url{curl_url()};
    if (!curl || curl_url_set(url.get(), CURLUPART_URL, url_.c_str(), 0) != CURLUE_OK) {
      return;
    }
    curl_ = curl.get();
    curl_easy_setopt(curl_, CURLOPT_URL, near_.empty() ? url_.c_str() : near_.c_str());
    curl_easy_setopt(curl_, CURLOPT_CONNECT_ONLY, 1L); // Also through a proxy, and with TLS.
    curl_easy_setopt(curl_, CURLOPT_HTTP_VERSION, static_cast<long>(CURL_HTTP_VERSION_1_1));
    curl_easy_setopt(curl_, CURLOPT_CONNECTTIMEOUT, kPatience);
    curl_easy_setopt(curl_, CURLOPT_TCP_NODELAY, 1L);
    curl_easy_setopt(curl_, CURLOPT_NOSIGNAL, 1L);
    curl_easy_setopt(curl_, CURLOPT_NOPROGRESS, 0L);
    curl_easy_setopt(curl_, CURLOPT_XFERINFODATA, this);
    curl_easy_setopt(
        curl_, CURLOPT_XFERINFOFUNCTION,
        +[](void* const self, curl_off_t, curl_off_t, curl_off_t, curl_off_t) {
          return static_cast<int>(static_cast<CurlTunnel*>(self)->stopping_.load());
        });
    curl_socket_t socket = CURL_SOCKET_BAD;
    if (curl_easy_perform(curl_) != CURLE_OK ||
        curl_easy_getinfo(curl_, CURLINFO_ACTIVESOCKET, &socket) != CURLE_OK ||
        socket == CURL_SOCKET_BAD) {
      return;
    }
    const auto own = ownAddressOf(socket);
    ask(url.get());
    lastHeard_ = std::chrono::steady_clock::now();
    while (!stopping_ && !isBroken_) {
      if (isOpen_) {
        takeMessages();
      }
      write();
      // What TLS has read already does not show at the socket, so this comes first.
      if (read()) {
        continue;
      }
      constexpr int kLookAtTimeEvery = 1000; // Milliseconds
      std::array<pollfd, 2> both{{{socket, POLLIN, 0}, {bell_.listener(), POLLIN, 0}}};
      if (!leaving_.empty()) {
        both[0].events |= POLLOUT;
      }
      waitFor(both.data(), both.size(), kLookAtTimeEvery);
      bell_.calm();
      isBroken_ = isBroken_ || isDead() || !isStillOurs(own);
    }
  }

  static Address ownAddressOf(const curl_socket_t socket) {
    sockaddr_storage raw{};
    socklen_t size = sizeof(raw);
    ::getsockname(socket, reinterpret_cast<sockaddr*>(&raw), &size);
    return fromRaw(raw);
  }

  // After a move to another network, some systems keep a connection that nothing can arrive on.
  bool isStillOurs(const Address& address) {
    const auto now = std::chrono::steady_clock::now();
    if (now < lookAgainAt_) {
      return true;
    }
    // As in Socket. This is asked for each packet.
    lookAgainAt_ = now + 1s;
    return std::ranges::any_of(ownAddresses(),
                               [&](const auto& raw) { return fromRaw(raw).ip == address.ip; });
  }

  // Asks the relay if it was silent since something was sent.
  bool isDead() {
    const auto silence = std::chrono::steady_clock::now() - lastHeard_;
    if (isOpen_ && hasSent_ && !isAsked_ && silence > kAskAfter) {
      const auto question = frame(Kind::ping, {});
      leaving_.insert(leaving_.end(), question.begin(), question.end());
      isAsked_ = true;
      askedAt_ = std::chrono::steady_clock::now();
    }
    return silence > kLongestSilence ||
           (isAsked_ && std::chrono::steady_clock::now() - askedAt_ > kAnswerWithin);
  }

  void ask(CURLU* const url) {
    constexpr std::string_view kDigits =
        "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    std::array<std::byte, 21> random; // 16 bytes in base 64 are 22 letters.
    fillRandom(random);
    std::string key;
    for (const auto each : random) {
      key += kDigits[std::to_integer<std::size_t>(each) % kDigits.size()];
    }
    const auto port = part(url, CURLUPART_PORT);
    const auto text = "GET " + part(url, CURLUPART_PATH) +
                      " HTTP/1.1\r\nHost: " + part(url, CURLUPART_HOST) +
                      (port.empty() ? "" : ":" + port) +
                      "\r\nUpgrade: websocket\r\nConnection: Upgrade\r\nSec-WebSocket-Version: 13"
                      "\r\nSec-WebSocket-Key: " +
                      key + "A==\r\n\r\n";
    const auto* const bytes = reinterpret_cast<const std::byte*>(text.data());
    leaving_.assign(bytes, bytes + text.size());
  }

  void takeMessages() {
    const std::scoped_lock lock{mutex_};
    // Only as much as goes out soon, so that send knows how much waits.
    while (!messages_.empty() && leaving_.size() < kLongestMessage) {
      const auto bytes = frame(Kind::binary, messages_.front());
      leaving_.insert(leaving_.end(), bytes.begin(), bytes.end());
      waiting_ -= messages_.front().size();
      messages_.pop_front();
      hasSent_ = true;
    }
  }

  void write() {
    while (!leaving_.empty() && !isBroken_) {
      std::size_t sent = 0;
      const auto result = curl_easy_send(curl_, leaving_.data(), leaving_.size(), &sent);
      leaving_.erase(leaving_.begin(), leaving_.begin() + static_cast<std::ptrdiff_t>(sent));
      if (result == CURLE_AGAIN) {
        return;
      }
      isBroken_ = result != CURLE_OK;
    }
  }

  // Whether there was something.
  bool read() {
    std::array<std::byte, 16384> part;
    std::size_t size = 0;
    const auto result = curl_easy_recv(curl_, part.data(), part.size(), &size);
    if (result == CURLE_AGAIN) {
      return false;
    }
    if (result != CURLE_OK || size == 0) {
      isBroken_ = true;
      return false;
    }
    lastHeard_ = std::chrono::steady_clock::now();
    hasSent_ = isAsked_ = false;
    arrived_.insert(arrived_.end(), part.begin(), part.begin() + static_cast<std::ptrdiff_t>(size));
    if (!isOpen_) {
      readAnswer();
    }
    while (isOpen_ && !isBroken_) {
      auto next = takeFrame(arrived_, isBroken_);
      if (!next) {
        break;
      }
      on(std::move(*next));
    }
    return true;
  }

  // The certificate already says who answers, so only whether they agreed matters.
  void readAnswer() {
    constexpr std::string_view kEnd = "\r\n\r\n";
    constexpr std::string_view kAgreed = "HTTP/1.1 101 ";
    const std::string_view text{reinterpret_cast<const char*>(arrived_.data()), arrived_.size()};
    const auto end = text.find(kEnd);
    if (end == std::string_view::npos) {
      isBroken_ = text.size() > kLongestMessage;
      return;
    }
    isOpen_ = text.starts_with(kAgreed);
    isBroken_ = !isOpen_;
    constexpr std::size_t kBeforeStatus = std::string_view{"HTTP/1.1 "}.size();
    int status = 0;
    const auto number = text.substr(std::min(kBeforeStatus, text.size()));
    std::from_chars(number.data(), number.data() + number.size(), status);
    end_ = isOpen_ ? TunnelEnd::lost : toEnd(status);
    if (isOpen_ && events_.onOpen) {
      events_.onOpen();
    }
    if (auto near = valueOf(kNearHeader, text.substr(0, end)); isOpen_ && !near.empty()) {
      if (events_.onNear) {
        events_.onNear(std::move(near));
      }
    }
    arrived_.erase(arrived_.begin(),
                   arrived_.begin() + static_cast<std::ptrdiff_t>(end + kEnd.size()));
  }

  // Of a header, whose name can be written with any letters.
  static std::string valueOf(const std::string_view name, const std::string_view answer) {
    const auto isSame = [](const char one, const char other) {
      return std::tolower(static_cast<unsigned char>(one)) ==
             std::tolower(static_cast<unsigned char>(other));
    };
    const std::string wanted = "\r\n" + std::string{name} + ":";
    const auto found = std::ranges::search(answer, wanted, isSame);
    if (found.empty()) {
      return {};
    }
    std::string_view rest{found.end(), answer.end()};
    rest = rest.substr(0, rest.find("\r\n"));
    rest.remove_prefix(std::min(rest.find_first_not_of(' '), rest.size()));
    return std::string{rest};
  }

  void on(Frame next) {
    switch (next.kind) {
    case Kind::ping: {
      const auto answer = frame(Kind::pong, next.message);
      leaving_.insert(leaving_.end(), answer.begin(), answer.end());
      return;
    }
    case Kind::pong:
      return;
    case Kind::binary:
    case Kind::more:
      message_.insert(message_.end(), next.message.begin(), next.message.end());
      if (message_.size() > kLongestMessage) {
        isBroken_ = true;
      } else if (next.isLast) {
        events_.onMessage(std::exchange(message_, {}));
      }
      return;
    case Kind::text:
    case Kind::close:
      break;
    }
    isBroken_ = true;
  }

  const std::string url_;
  const std::string near_;
  const Events events_;
  const Bell bell_;
  std::atomic<bool> stopping_{};

  std::mutex mutex_; // For the next two.
  std::deque<Bytes> messages_;
  std::size_t waiting_{};

  // Only for the thread.
  CURL* curl_{};
  TunnelEnd end_{TunnelEnd::unreachable};
  bool isOpen_{};
  bool isBroken_{};
  Bytes arrived_;
  Bytes leaving_;
  Bytes message_;
  std::chrono::steady_clock::time_point lastHeard_;
  std::chrono::steady_clock::time_point askedAt_;
  std::chrono::steady_clock::time_point lookAgainAt_;
  bool hasSent_{}; // Since then.
  bool isAsked_{};

  std::thread thread_; // Last, because it uses the others.
};

} // namespace

std::unique_ptr<Tunnel> openTunnel(const std::string& url, Tunnel::Events events,
                                   const std::string& near) {
  static const auto started = curl_global_init(CURL_GLOBAL_DEFAULT);
  static_cast<void>(started);
  return std::make_unique<CurlTunnel>(url, std::move(events), near);
}

} // namespace net
