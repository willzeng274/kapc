#include <clipboard/clipboard.hpp>

#include <doctest/doctest.h>

#include <AppKit/AppKit.h>

#include <algorithm>

using clipboard::Clipboard;
using clipboard::Form;

namespace {

constexpr const char* kName = "kapc-test";

NSPasteboard* board() {
  return [NSPasteboard pasteboardWithName:@(kName)];
}

void copy(NSDictionary<NSPasteboardType, NSData*>* const forms) {
  auto* const item = [[NSPasteboardItem alloc] init];
  for (NSPasteboardType const type in forms) {
    [item setData:forms[type] forType:type];
  }
  [board() clearContents];
  [board() writeObjects:@[ item ]];
}

NSData* text(const char* const value) {
  return [@(value) dataUsingEncoding:NSUTF8StringEncoding];
}

Form form(const std::string& type, const std::string& value) {
  const auto* const start = reinterpret_cast<const std::byte*>(value.data());
  return {type, {start, start + value.size()}};
}

} // namespace

TEST_CASE("what someone copies is a change, once") {
  Clipboard clipboard{kName};
  CHECK(!clipboard.changed());
  copy(@{NSPasteboardTypeString : text("Grüße"), @"com.example.private" : text("x")});
  const auto content = clipboard.changed();
  REQUIRE(content);
  REQUIRE(content->size() == 1);
  CHECK(std::ranges::count(content->front(), form("text/plain", "Grüße")) == 1);
  CHECK(std::ranges::count(content->front(), form("apple:com.example.private", "x")) == 1);
  CHECK(!clipboard.changed());
}

TEST_CASE("what comes from another computer is there, and is not a change") {
  Clipboard clipboard{kName};
  clipboard.write({{form("text/plain", "one"), form("apple:com.example.private", "x")},
                   {form("text/plain", "two"), form("windows:something", "y")}});
  CHECK(!clipboard.changed());
  NSArray<NSPasteboardItem*>* const items = board().pasteboardItems;
  REQUIRE(items.count == 2);
  CHECK([[items[0] stringForType:NSPasteboardTypeString] isEqualToString:@"one"]);
  CHECK([[items[0] stringForType:@"com.example.private"] isEqualToString:@"x"]);
  CHECK([[items[1] stringForType:NSPasteboardTypeString] isEqualToString:@"two"]);
}

TEST_CASE("passwords and files stay here") {
  Clipboard clipboard{kName};
  copy(@{NSPasteboardTypeString : text("secret"), @"org.nspasteboard.ConcealedType" : text("1")});
  CHECK(!clipboard.changed());
  copy(@{NSPasteboardTypeFileURL : text("file:///tmp/a.txt")});
  CHECK(!clipboard.changed());
}

TEST_CASE("a picture can be read by other systems") {
  Clipboard clipboard{kName};
  auto* const bitmap = [[NSBitmapImageRep alloc] initWithBitmapDataPlanes:nullptr
                                                               pixelsWide:4
                                                               pixelsHigh:3
                                                            bitsPerSample:8
                                                          samplesPerPixel:4
                                                                 hasAlpha:YES
                                                                 isPlanar:NO
                                                           colorSpaceName:NSDeviceRGBColorSpace
                                                              bytesPerRow:0
                                                             bitsPerPixel:0];
  copy(@{NSPasteboardTypeTIFF : bitmap.TIFFRepresentation});
  const auto content = clipboard.changed();
  REQUIRE(content);
  const auto png = std::ranges::find(content->front(), "image/png", &Form::type);
  REQUIRE(png != content->front().end());
  REQUIRE(png->bytes.size() > 4);
  CHECK(png->bytes[1] == std::byte{'P'});
}

TEST_CASE("something that means nothing here leaves the clipboard alone") {
  copy(@{NSPasteboardTypeString : text("mine")});
  Clipboard clipboard{kName};
  clipboard.write({});
  clipboard.write({{form("windows:something", "y")}});
  CHECK([[board() stringForType:NSPasteboardTypeString] isEqualToString:@"mine"]);
}
