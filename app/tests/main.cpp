#define DOCTEST_CONFIG_IMPLEMENT
#include <doctest/doctest.h>

#include <QGuiApplication>

int main(int count, char** arguments) {
  qputenv("QT_QPA_PLATFORM", "offscreen"); // Nobody sees any of these windows.
  const QGuiApplication application{count, arguments};
  return doctest::Context{count, arguments}.run();
}
