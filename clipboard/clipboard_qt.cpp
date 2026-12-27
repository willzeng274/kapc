#include <clipboard/clipboard.hpp>

#include <QBuffer>
#include <QClipboard>
#include <QGuiApplication>
#include <QImage>
#include <QMimeData>
#include <QObject>
#include <QUrl>

#include <algorithm>
#include <ranges>

namespace clipboard {
namespace {

constexpr const char* kText = "text/plain";
constexpr const char* kPicture = "image/png";
// What others use too. Everything else only makes sense inside one program.
constexpr const char* kAsItIs[]{"text/html", "text/rtf"};
// Set by password managers on Linux.
constexpr const char* kSecret = "x-kde-passwordManagerHint";

std::vector<std::byte> toBytes(const QByteArray& bytes) {
  const auto view = std::as_bytes(std::span{bytes});
  return {view.begin(), view.end()};
}

QByteArray toArray(const std::vector<std::byte>& bytes) {
  return {reinterpret_cast<const char*>(bytes.data()), static_cast<qsizetype>(bytes.size())};
}

bool hasFiles(const QMimeData& content) {
  return std::ranges::any_of(content.urls(), [](const auto& url) { return url.isLocalFile(); });
}

} // namespace

struct Clipboard::State {
  bool changed{};
  QMetaObject::Connection connection;
};

Clipboard::Clipboard(const std::string&) : state_{std::make_unique<State>()} {
  auto* const clipboard = QGuiApplication::clipboard();
  state_->connection = QObject::connect(
      clipboard, &QClipboard::dataChanged, clipboard,
      [&state = *state_, clipboard] { state.changed |= !clipboard->ownsClipboard(); });
}
Clipboard::~Clipboard() {
  QObject::disconnect(state_->connection);
}

std::optional<Content> Clipboard::changed() {
  if (!std::exchange(state_->changed, false)) {
    return std::nullopt;
  }
  const auto* const content = QGuiApplication::clipboard()->mimeData();
  if (content == nullptr || content->hasFormat(kSecret) || hasFiles(*content)) {
    return std::nullopt;
  }
  Item item;
  std::size_t size = 0;
  const auto add = [&](const char* const type, const QByteArray& bytes) {
    size += static_cast<std::size_t>(bytes.size());
    if (!bytes.isEmpty()) {
      item.push_back({type, toBytes(bytes)});
    }
  };
  add(kText, content->text().toUtf8());
  for (const char* const type : kAsItIs) {
    add(type, content->data(type));
  }
  if (content->hasImage()) {
    QBuffer png;
    png.open(QIODevice::WriteOnly);
    content->imageData().value<QImage>().save(&png, "PNG");
    add(kPicture, png.data());
  }
  return item.empty() || size > kMostBytes ? std::nullopt : std::optional{Content{std::move(item)}};
}

void Clipboard::write(const Content& content) {
  if (content.empty()) {
    return;
  }
  // Only macOS has several items at once.
  auto held = std::make_unique<QMimeData>();
  for (const auto& form : content.front()) {
    const auto bytes = toArray(form.bytes);
    if (form.type == kText) {
      held->setText(QString::fromUtf8(bytes));
    } else if (form.type == kPicture) {
      held->setImageData(QImage::fromData(bytes));
    } else if (std::ranges::find(kAsItIs, form.type) != std::end(kAsItIs)) {
      held->setData(QString::fromStdString(form.type), bytes);
    }
  }
  if (!held->formats().isEmpty()) {
    QGuiApplication::clipboard()->setMimeData(held.release());
  }
}

} // namespace clipboard
