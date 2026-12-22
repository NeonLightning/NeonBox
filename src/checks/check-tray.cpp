#include "../common/nb.h"
// A separate process registers an actual D-Bus item on the isolated test bus.
class TestItem : public QObject {
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.kde.StatusNotifierItem")
    Q_PROPERTY(QString Title READ name)
    Q_PROPERTY(QString IconName READ icon)
    Q_PROPERTY(QString Status READ status)
  public:
    S name() const { return "NeonBox test item"; }
    S icon() const { return "preferences-system"; }
    S status() const { return "Active"; }
};
void trayColorCheck();
void trayCheck() {
    trayColorCheck();
    // The headless fixture has one exclusive toolbar on each output. A frameless
    // maximized client should receive the work area without decoration offsets.
    QWidget probe(nullptr, Qt::FramelessWindowHint);
    probe.showMaximized();
    QEventLoop configure;
    QTimer::singleShot(600, &configure, &QEventLoop::quit);
    configure.exec();
    const auto output = probe.screen()->size();
    const int reserved = output.height() - probe.height();
    if (!probe.isMaximized() || probe.width() != output.width() || reserved != 24)
        qFatal("Maximized window reserved %d pixels, expected 24", reserved);
    qInfo() << "Maximized window toolbar clearance passed";
    probe.close();

    TestItem item;
    auto bus = QDBusConnection::sessionBus();
    if (!bus.registerObject("/TestItem", &item, QDBusConnection::ExportAllProperties))
        qFatal("Test item registration failed");
    QDBusInterface watcher("org.kde.StatusNotifierWatcher", "/StatusNotifierWatcher",
                           "org.kde.StatusNotifierWatcher", bus);
    auto result = watcher.call("RegisterStatusNotifierItem", "/TestItem");
    if (result.type() == QDBusMessage::ErrorMessage)
        qFatal("Watcher failure");
    QEventLoop loop;
    QTimer::singleShot(350, &loop, &QEventLoop::quit);
    loop.exec();
    if (!watcher.property("RegisteredStatusNotifierItems")
             .toStringList()
             .contains(bus.baseService() + "/TestItem"))
        qFatal("Watcher lost item");
    qInfo() << "QtDBus tray registration passed";
}
#include "check-tray.moc"
