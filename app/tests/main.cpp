#define DOCTEST_CONFIG_IMPLEMENT
#include <doctest/doctest.h>

#include <QGuiApplication>
#include <QQuickStyle>

int main(int count, char** arguments) {
  if (!qEnvironmentVariableIsSet("QT_QPA_PLATFORM")) {
    qputenv("QT_QPA_PLATFORM", "offscreen"); // Nobody sees any of these windows.
  }
  const QGuiApplication application{count, arguments};
  QQuickStyle::setStyle(QStringLiteral("Basic"));
  // A mistake in QML only gives a warning, and then something does not work.
  static const auto before = qInstallMessageHandler(nullptr);
  qInstallMessageHandler(
      [](const QtMsgType type, const QMessageLogContext& context, const QString& message) {
        if (message.contains(QLatin1String{".qml:"})) {
          FAIL_CHECK(message.toStdString());
        } else {
          before(type, context, message);
        }
      });
  return doctest::Context{count, arguments}.run();
}
