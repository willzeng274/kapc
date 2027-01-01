#include <net/link.hpp>

#include "arrivals.hpp"
#include "rate.hpp"
#include "repair.hpp"
#include "stream.hpp"
#include "trial.hpp"

#include <wire.hpp>

#include <algorithm>
#include <array>
#include <deque>
#include <map>

namespace net {
namespace {

using namespace std::chrono_literals;
using Microseconds = std::chrono::microseconds;

// Each part of a packet has its size in front.
using PartSize = std::uint16_t;
using Number = std::uint64_t;
constexpr std::size_t kSmallestPacket = sizeof(Number) + kTagSize;
constexpr std::size_t kRoom = kLargestPacket - kAddressing - kSmallestPacket;

template <typename Message>
constexpr std::size_t kOverhead = sizeof(PartSize) + kapb::kHeaderSize + Message::kFixedSize;

// Pieces of video are no longer than one repair can give back.
constexpr std::size_t kLongestSpan = kRoom - kOverhead<wire::Repair>;
// How much each packet says about how many are lost. Wi-Fi changes within seconds.
constexpr double kLossMemory = 1.0 / 300;
// What a network loses because too much is sent does not get better with repairs, which are more.
constexpr auto kNoQueue = 20ms;
// And each picture about how much repairs take.
constexpr double kShareMemory = 1.0 / 30;

// A smaller piece costs more in headers than it carries.
constexpr std::size_t kSmallestPiece = 32;

// The round trip and its variation are measured as in RFC 9002, which explains
// these values. Packets often change places on Wi-Fi, so one is only lost when a
// later one arrived and it is later than the variation explains.
constexpr auto kClockPrecision = 1ms;
constexpr auto kFirstRoundTrip = 333ms;

// How long to wait longer after a packet was called lost too early, and for how
// long to look out for such packets.
constexpr auto kPatienceLasts = 10s;
constexpr auto kForgetLost = 1s;

// Input that was not confirmed yet goes along with the next. A move of the mouse takes
// about 30 bytes, and one comes every 8 ms, so this covers a tenth of a second.
constexpr std::size_t kRepeatedInput = 400;

// Reports are held back a little so that one covers several packets. While the mouse moves
// something leaves every 8 ms, and the report goes along with that. More packets of their
// own would only take the Wi-Fi from the mouse, and a repeat is hardly later.
constexpr auto kReportDelay = 10ms;
// From 30 Mbit/s on so many arrive in that time.
constexpr std::size_t kPacketsPerReport = 32;

// Reports are not reported themselves. But one in so many asks for it, so that
// both sides can forget what is settled.
constexpr std::size_t kReportsPerPing = 8;

// A quiet link is checked now and then, so that a lost one is noticed and
// routers do not forget it. UDP is forgotten after 30 s at the earliest (RFC 4787
// recommends more).
constexpr auto kQuiet = 5s;
constexpr auto kSilentTooLong = 15s; // Several questions had no answer.
// While nothing is answered, ask less and less often, but not less than this. It costs next to
// nothing, and everyone waits for the first answer.
constexpr auto kAskAtLeast = 200ms;

// Timers are not exact, so packets may be this much too early.
constexpr auto kBurst = 2ms;

std::uint64_t microseconds(const Time time) {
  return static_cast<std::uint64_t>(
      std::chrono::duration_cast<Microseconds>(time.time_since_epoch()).count());
}

struct SentPiece {
  Stream stream{};
  std::uint64_t offset{};
  std::size_t size{};
};

struct SentPacket {
  Time sent;
  std::size_t size{};
  bool needsReport{};
  bool isTrial{}; // Says nothing about what else is sent.
  std::vector<SentPiece> pieces;
  std::optional<Arrivals::Reported> report;
};

} // namespace

struct Link::State {
  State(const Handshake::Ciphers& keys, const Time now)
      : ciphers{keys}, lastReceived{now}, lastSent{now}, maySend{now}, rate{now} {}

  // ---- sending ----

  template <typename Message> bool add(Bytes& text, const Message& message) {
    static thread_local Bytes part;
    if (!kapb::encode(message, part) || text.size() + sizeof(PartSize) + part.size() > kRoom) {
      return false;
    }
    const auto at = text.size();
    text.resize(at + sizeof(PartSize));
    kapb::store(text.data() + at, static_cast<PartSize>(part.size()));
    text.insert(text.end(), part.begin(), part.end());
    return true;
  }

  void addReport(Bytes& text, SentPacket& packet, const Time now) {
    const auto most =
        std::min((kRoom - text.size() - kOverhead<wire::Report>) / wire::Arrival::kSize,
                 Arrivals::kMostInReport);
    const auto report = arrivals.report(most, now);
    if (report &&
        add(text, wire::Report{.time = microseconds(now),
                               .first = report->first,
                               .arrivals = std::span{report->arrivals}.first(report->count),
                               .repairs = true})) {
      packet.report = Arrivals::Reported{report->first, report->end(), now};
    }
    reportAt.reset();
    unreported = 0;
  }

  void send(const Stream which, const ByteView message) {
    auto& sending = stream(which);
    auto at = sending.end();
    sending.send(message);
    if (which != Stream::video || !knowsRepairs) {
      return;
    }
    if (groups.empty()) {
      sending.keepFrom(at);
    }
    while (at < sending.end()) {
      const auto size = std::min<std::uint64_t>(sending.end() - at, kMostBlocks * kLongestSpan);
      groups.push_back({at, static_cast<std::size_t>(size)});
      at += size;
    }
  }

  // Once all of a group is on its way.
  void makeRepairs() {
    auto& video = stream(Stream::video);
    while (!groups.empty() && groups.front().offset + groups.front().size <= video.sent()) {
      const auto [offset, size] = groups.front();
      groups.pop_front();
      const auto span = std::min(size, kLongestSpan);
      const auto count = repairsFor((size + span - 1) / span, loss);
      for (std::size_t row = 0; row < count; ++row) {
        repairs.push_back(
            makeRepair(offset, video.bytes(offset, size), span, static_cast<std::uint8_t>(row)));
      }
      const auto part = static_cast<double>(count * span);
      repairShare += kShareMemory * (part / (part + static_cast<double>(size)) - repairShare);
      video.keepFrom(groups.empty() ? ~std::uint64_t{0} : groups.front().offset);
    }
  }

  void addPieces(Bytes& text, SentPacket& packet, const Stream stream) {
    auto& sending = streamsOut[static_cast<std::size_t>(stream)];
    while (sending.hasPiece() && text.size() + kOverhead<wire::Piece> + kSmallestPiece <= kRoom) {
      const auto piece =
          sending.takePiece(std::min(kRoom - text.size() - kOverhead<wire::Piece>, kLongestSpan));
      add(text, wire::Piece{.stream = static_cast<std::uint8_t>(stream),
                            .offset = piece.offset,
                            .data = piece.bytes});
      packet.pieces.push_back({stream, piece.offset, piece.bytes.size()});
    }
  }

  [[nodiscard]] bool hasData() const {
    return !datagrams.empty() || !repairs.empty() ||
           std::ranges::any_of(streamsOut, [](const auto& stream) { return stream.hasPiece(); });
  }

  // Input is so little that it never fills a network, so it waits for nothing.
  [[nodiscard]] bool hasInput() const {
    return streamsOut[static_cast<std::size_t>(Stream::input)].hasPiece();
  }

  // Before the next picture, which may be late already when this one is needed.
  bool addRepair(Bytes& text) {
    if (repairs.empty()) {
      return false;
    }
    const auto& [offset, size, row, data] = repairs.front();
    if (add(text, wire::Repair{.stream = static_cast<std::uint8_t>(Stream::video),
                               .row = row,
                               .offset = offset,
                               .size = static_cast<std::uint32_t>(size),
                               .data = data})) {
      repairs.pop_front();
    }
    return true;
  }

  std::optional<Bytes> takePacket(const Time now) {
    if (closed) {
      return std::nullopt;
    }
    if (now - lastReceived >= kSilentTooLong) {
      closed = true;
      return std::nullopt;
    }
    findLost(now);
    if (const auto at = askAgainAt(); at && now >= *at) {
      askAgain();
    }
    if (trial.isDue(rate.bytesPerSecond(), hasRoom() && (rate.isUsed(now) || isShowing(now)),
                    now)) {
      return trialPacket(now);
    }
    const bool heldBack = hasData() && !hasRoom();
    if (heldBack) {
      rate.heldBack(now);
    }
    const bool dataDue = hasData() && now >= maySend && !heldBack;
    const bool reportDue = reportAt && now >= *reportAt;
    const bool pingDue = ping || now - lastSent >= kQuiet;
    if (!dataDue && !hasInput() && !reportDue && !pingDue && !closing) {
      return std::nullopt;
    }

    Bytes text;
    text.reserve(kLargestPacket);
    SentPacket packet{.sent = now, .size = 0, .needsReport = false, .pieces = {}, .report = {}};
    if (closing) {
      add(text, wire::Goodbye{});
      closed = true;
      return seal(text);
    }
    if (hasInput()) {
      // Everything after a lost one would wait for it, so do not wait to find out.
      stream(Stream::input).repeat(kRepeatedInput);
      addPieces(text, packet, Stream::input);
    }
    if (dataDue) {
      addPieces(text, packet, Stream::control);
      while (!datagrams.empty() && add(text, wire::Datagram{.data = datagrams.front()})) {
        datagrams.pop_front();
      }
      if (datagrams.empty() && !addRepair(text)) {
        addPieces(text, packet, Stream::video);
        makeRepairs();
        addPieces(text, packet, Stream::bulk);
      }
    }
    const bool hasVideo = std::ranges::any_of(
        packet.pieces, [](const auto& piece) { return piece.stream == Stream::video; });
    if (hasVideo) {
      lastVideo = now;
    }
    packet.needsReport = !text.empty();
    if (reportAt && text.size() + kOverhead<wire::Report> + wire::Arrival::kSize <= kRoom) {
      addReport(text, packet, now);
    }
    if (!packet.needsReport && (pingDue || ++unconfirmed >= kReportsPerPing)) {
      packet.needsReport = add(text, wire::Ping{});
    }
    if (packet.needsReport) {
      unconfirmed = 0;
    }
    if (text.empty()) {
      return std::nullopt;
    }
    ping = false;
    lastSent = now;
    auto sealed = seal(text);
    packet.size = sealed.size();
    if (packet.needsReport) {
      maySend = std::max(maySend, now - kBurst) +
                std::chrono::duration_cast<Clock::duration>(std::chrono::duration<double>{
                    static_cast<double>(sealed.size()) /
                    (rate.bytesPerSecond() * (hasVideo ? rate.burst() : 1))});
      onTheWay += sealed.size();
      rate.sent(sealed.size(), now);
      lastAsked = now;
    }
    sent.emplace(nextNumber - 1, std::move(packet));
    ++statistics.packetsSent;
    return sealed;
  }

  // Every version answers a ping, and ignores that there are many.
  Bytes trialPacket(const Time now) {
    Bytes text;
    text.reserve(kLargestPacket);
    while (add(text, wire::Ping{})) {
    }
    auto sealed = seal(text);
    trial.sent(sealed.size(), now);
    sent.emplace(
        nextNumber - 1,
        SentPacket{
            .sent = now, .size = sealed.size(), .isTrial = true, .pieces = {}, .report = {}});
    ++statistics.packetsSent;
    lastSent = now;
    return sealed;
  }

  void learn(const std::optional<double> carries, const Time now) {
    if (carries) {
      rate.proven(*carries, now);
    }
  }

  // Someone looks at a picture here. A slow connection makes it small, and then it uses so little
  // that nothing else would find out that the network carries more.
  [[nodiscard]] bool isShowing(const Time now) const {
    constexpr auto kSinceVideo = 5s; // A screen on which nothing changes sends nothing for a while.
    return now - lastVideo <= kSinceVideo;
  }

  [[nodiscard]] bool hasRoom() const { return static_cast<double>(onTheWay) < rate.mostOnTheWay(); }

  Bytes seal(const Bytes& text) {
    Bytes out(sizeof(Number));
    out.reserve(kLargestPacket);
    kapb::store(out.data(), nextNumber);
    const auto header = std::array<std::byte, sizeof(Number)>{out[0], out[1], out[2], out[3],
                                                              out[4], out[5], out[6], out[7]};
    ciphers.send.seal(nextNumber++, header, text, out);
    return out;
  }

  template <typename Message> Bytes alone(const Message& message) {
    Bytes text;
    add(text, message);
    return seal(text);
  }

  // ---- what became of sent packets ----

  // Nearly every packet that arrives is reported within this time.
  [[nodiscard]] Microseconds longestTrip() const {
    const auto smooth = roundTrip.value_or(kFirstRoundTrip);
    return smooth + std::max<Microseconds>(4 * variation.value_or(smooth / 2), kClockPrecision) +
           patience;
  }

  // One that was called lost arrived after all. Wait for longer from now on, but
  // not for more than another round trip. RACK does the same for TCP (RFC 8985).
  void wasOnlyLate(const Microseconds trip, const Time now) {
    --statistics.packetsLost;
    rate.notLost();
    loss = std::max(loss - kLossMemory, 0.0);
    patience = std::min(patience + std::max(trip - longestTrip(), Microseconds{0}),
                        roundTrip.value_or(kFirstRoundTrip));
    patienceUntil = now + kPatienceLasts;
  }

  // When the oldest packet has been missing for so long that we ask about it.
  [[nodiscard]] std::optional<Time> askAgainAt() const {
    if (onTheWay == 0) {
      return std::nullopt;
    }
    const Microseconds answered = longestTrip() + kReportDelay;
    return lastAsked + std::max(answered, std::min<Microseconds>(
                                              answered * (1 << std::min(asked, 6)), kAskAtLeast));
  }

  void askAgain() {
    ++asked;
    ping = true;
    // Repeating the oldest data is as good a question, and may be the answer.
    for (const auto& [number, packet] : sent) {
      if (!packet.pieces.empty()) {
        for (const auto& piece : packet.pieces) {
          stream(piece.stream).lost(piece.offset, piece.size);
        }
        break;
      }
    }
    maySend = std::min(maySend, lastAsked);
  }

  SendStream& stream(const Stream which) { return streamsOut[static_cast<std::size_t>(which)]; }

  void settle(SentPacket& packet, const bool arrived) {
    if (packet.needsReport) {
      onTheWay -= packet.size;
    }
    for (const auto& piece : packet.pieces) {
      arrived ? stream(piece.stream).arrived(piece.offset, piece.size)
              : stream(piece.stream).lost(piece.offset, piece.size);
    }
    if (arrived && packet.report) {
      arrivals.confirmed(*packet.report);
    }
  }

  void findLost(const Time now) {
    lostAt.reset();
    if (now >= patienceUntil) {
      patience = {};
    }
    while (!calledLost.empty() && now - calledLost.begin()->second > kForgetLost) {
      calledLost.erase(calledLost.begin());
    }
    for (auto at = sent.begin(); at != sent.end() && at->first < largestArrived;) {
      const auto deadline = at->second.sent + longestTrip() + kReportDelay;
      if (now < deadline) {
        lostAt = lostAt ? std::min(*lostAt, deadline) : deadline;
        ++at;
        continue;
      }
      if (at->second.isTrial && at->second.sent >= changedWayAt) {
        learn(trial.lost(now), now);
      }
      if (at->second.needsReport) {
        ++statistics.packetsLost;
        rate.lost();
        if (rate.waiting() < kNoQueue) {
          loss += kLossMemory * (1 - loss);
        }
        calledLost.emplace(at->first, at->second.sent);
      }
      settle(at->second, false);
      at = sent.erase(at);
    }
  }

  void measure(const Microseconds sample) {
    if (!roundTrip) {
      roundTrip = sample;
      variation = sample / 2;
      return;
    }
    variation = (3 * *variation + std::chrono::abs(*roundTrip - sample)) / 4;
    roundTrip = (7 * *roundTrip + sample) / 8;
  }

  bool on(const wire::Report& report, const Time now) {
    if (report.first + report.arrivals.size() > nextNumber) {
      return false;
    }
    knowsRepairs = report.repairs.value_or(false);
    std::optional<Microseconds> sample;
    for (std::size_t index = 0; index < report.arrivals.size(); ++index) {
      const auto ago = report.arrivals[index].ago;
      const auto number = report.first + index;
      const auto found = ago == kNotArrived ? sent.end() : sent.find(number);
      if (ago != kNotArrived && ago != kArrivedLongAgo) {
        if (const auto late = calledLost.find(number); late != calledLost.end()) {
          wasOnlyLate(
              std::chrono::duration_cast<Microseconds>(now - late->second - ArrivalStep{ago}), now);
          calledLost.erase(late);
        }
      }
      if (found == sent.end()) {
        continue;
      }
      if (ago != kArrivedLongAgo) {
        const auto trip = now - found->second.sent - ArrivalStep{ago};
        sample = std::max(std::chrono::duration_cast<Microseconds>(trip), 0us);
        // How long one took on another way says nothing about this one.
        if (found->second.isTrial && found->second.sent >= changedWayAt) {
          learn(trial.arrived(Microseconds{report.time} -
                                  std::chrono::duration_cast<Microseconds>(ArrivalStep{ago}),
                              now),
                now);
        }
        if (found->second.needsReport && found->second.sent >= changedWayAt) {
          loss -= kLossMemory * loss;
          rate.arrived(found->second.size, found->second.sent,
                       Microseconds{report.time} -
                           std::chrono::duration_cast<Microseconds>(ArrivalStep{ago}),
                       now);
        }
      }
      largestArrived = std::max(largestArrived, number);
      settle(found->second, true);
      sent.erase(found);
      asked = 0;
    }
    if (sample) {
      measure(*sample);
    }
    findLost(now);
    rate.update(roundTrip.value_or(kFirstRoundTrip), now);
    return true;
  }

  // ---- receiving ----

  bool receive(const ByteView packet, const Time now) {
    if (closed || packet.size() < kSmallestPacket) {
      return false;
    }
    const auto header = packet.first(sizeof(Number));
    const auto number = kapb::load<Number>(header.data());
    const auto text = ciphers.receive.open(number, header, packet.subspan(sizeof(Number)));
    if (!text || !arrivals.add(number, now)) {
      return false;
    }
    lastReceived = now;
    arrival = {.isNewest = !newest || number > *newest};
    newest = std::max(newest.value_or(number), number);
    bool wantsReport = false;
    ByteView rest{*text};
    while (!rest.empty()) {
      if (rest.size() < sizeof(PartSize)) {
        closed = true;
        return true;
      }
      const std::size_t size = kapb::load<PartSize>(rest.data());
      rest = rest.subspan(sizeof(PartSize));
      if (size > rest.size() || !receivePart(rest.first(size), now, wantsReport)) {
        closed = true; // Whoever has the keys does not do this by accident.
        return true;
      }
      rest = rest.subspan(size);
    }
    if (wantsReport) {
      ++unreported;
      const auto due = unreported >= kPacketsPerReport ? now : now + kReportDelay;
      reportAt = reportAt ? std::min(*reportAt, due) : due;
    }
    return true;
  }

  void takeMessages(const Stream stream) {
    while (auto message = streamsIn[static_cast<std::size_t>(stream)].takeMessage()) {
      events.emplace_back(MessageReceived{stream, std::move(*message)});
    }
  }

  bool receivePart(const ByteView part, const Time now, bool& wantsReport) {
    if (const auto report = kapb::decode<wire::Report>(part)) {
      return on(*report, now);
    }
    if (kapb::decode<wire::Goodbye>(part)) {
      closed = true;
      return true;
    }
    if (const auto probe = kapb::decode<wire::Probe>(part)) {
      arrival.question = probe->number;
      return true;
    }
    if (const auto answer = kapb::decode<wire::ProbeAnswer>(part)) {
      arrival.answer = answer->number;
      return true;
    }
    wantsReport = true;
    if (const auto datagram = kapb::decode<wire::Datagram>(part)) {
      events.emplace_back(DatagramReceived{{datagram->data.begin(), datagram->data.end()}});
      return true;
    }
    if (const auto repair = kapb::decode<wire::Repair>(part)) {
      if (repair->stream >= kStreams || !streamsIn[repair->stream].receive(Repair{
                                            .offset = repair->offset,
                                            .size = repair->size,
                                            .row = repair->row,
                                            .data = {repair->data.begin(), repair->data.end()}})) {
        return false;
      }
      takeMessages(static_cast<Stream>(repair->stream));
      return true;
    }
    if (const auto piece = kapb::decode<wire::Piece>(part)) {
      if (piece->stream >= kStreams) {
        return false;
      }
      if (!streamsIn[piece->stream].receive(piece->offset, piece->data)) {
        return false;
      }
      takeMessages(static_cast<Stream>(piece->stream));
      return true;
    }
    return kapb::decode<wire::Ping>(part).has_value();
  }

  [[nodiscard]] Time wakeAt() const {
    if (closed) {
      return Time::max();
    }
    auto at = std::min(lastSent + kQuiet, lastReceived + kSilentTooLong);
    if (hasInput()) {
      return Time::min();
    }
    if (hasData() && hasRoom()) {
      at = std::min(at, maySend);
    }
    at = std::min(at, trial.nextAt());
    for (const auto& other : {reportAt, lostAt, askAgainAt()}) {
      if (other) {
        at = std::min(at, *other);
      }
    }
    return ping || closing ? Time::min() : at;
  }

  Handshake::Ciphers ciphers;
  std::array<SendStream, kStreams> streamsOut;
  std::array<ReceiveStream, kStreams> streamsIn;
  std::deque<Bytes> datagrams;
  std::deque<Event> events;

  struct Group {
    std::uint64_t offset{};
    std::size_t size{};
  };
  std::deque<Group> groups; // Of video, not all sent yet.
  std::deque<Repair> repairs;
  bool knowsRepairs{}; // The other side.
  double loss{};       // Of all packets lately.
  double repairShare{};

  Number nextNumber{};
  std::map<Number, SentPacket> sent;
  Number largestArrived{};
  std::optional<Time> lostAt;
  std::map<Number, Time> calledLost; // And when they were sent.
  Microseconds patience{};
  Time patienceUntil{};
  Time lastReceived;
  Time lastSent;
  Time lastVideo{};
  Time lastAsked{};
  Time maySend;
  std::size_t onTheWay{};
  Rate rate;
  Trial trial;
  Time changedWayAt{};
  int asked{};
  bool ping{};
  bool closing{};
  bool closed{};

  Arrivals arrivals;
  std::optional<Number> newest;
  Arrival arrival;
  std::optional<Time> reportAt;
  std::size_t unreported{};
  std::size_t unconfirmed{};

  std::optional<Microseconds> roundTrip;
  std::optional<Microseconds> variation;
  Statistics statistics;
};

Link::Link(const Handshake::Ciphers& ciphers, const Time now)
    : state_{std::make_unique<State>(ciphers, now)} {}
Link::~Link() = default;
Link::Link(Link&&) noexcept = default;
Link& Link::operator=(Link&&) noexcept = default;

void Link::send(const Stream stream, const ByteView message) {
  state_->send(stream, message);
}
std::size_t Link::unsent(const Stream stream) const {
  return state_->stream(stream).unsent();
}
void Link::sendDatagram(Bytes data) {
  state_->datagrams.push_back(std::move(data));
}
std::size_t Link::largestDatagram() {
  return kRoom - kOverhead<wire::Datagram>;
}
void Link::close() {
  state_->closing = true;
}
bool Link::receive(const ByteView packet, const Time now) {
  return state_->receive(packet, now);
}
const Link::Arrival& Link::arrival() const {
  return state_->arrival;
}
Bytes Link::probe(const std::uint64_t number) {
  return state_->alone(wire::Probe{.number = number});
}
Bytes Link::answerProbe(const std::uint64_t number) {
  return state_->alone(wire::ProbeAnswer{.number = number});
}
void Link::changeWay(const Time now) {
  state_->rate = Rate{now};
  state_->trial.reset();
  state_->changedWayAt = now;
}
void Link::beginToShow(const Time now) {
  if (!state_->isShowing(now) && state_->rate.bytesPerSecond() < Rate{now}.bytesPerSecond()) {
    changeWay(now);
  }
}
void Link::ask() {
  state_->ping = true;
}
bool Link::isWaiting() const {
  return state_->onTheWay > 0;
}
std::optional<Bytes> Link::takePacket(const Time now) {
  return state_->takePacket(now);
}
Time Link::wakeAt() const {
  return state_->wakeAt();
}
std::optional<Event> Link::takeEvent() {
  if (state_->events.empty()) {
    return std::nullopt;
  }
  auto event = std::move(state_->events.front());
  state_->events.pop_front();
  return event;
}
bool Link::isClosed() const {
  return state_->closed;
}
Link::Statistics Link::statistics() const {
  auto result = state_->statistics;
  result.roundTrip = state_->roundTrip.value_or(0us);
  result.bytesPerSecond = state_->rate.bytesPerSecond() * (1 - state_->repairShare);
  result.waiting = state_->rate.waiting();
  result.heardAt = state_->lastReceived;
  return result;
}

} // namespace net
