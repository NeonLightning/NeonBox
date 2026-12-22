// Standalone Qt client for the disposable home created by test-private.
#ifdef PROBE_PUBLIC_QT
#include "themeenv.h"
#endif
#include <QApplication>
#include <QDebug>
#include <QDir>
#include <QElapsedTimer>
#include <QIcon>
#include <QFile>
#include <QTextStream>
#include <QPalette>
#include <QSettings>
#include <QStyle>
#include <QThread>
#include <QWidget>

int main(int argc, char **argv) {
#ifdef PROBE_PUBLIC_QT
    ThemeEnvironment environment;
#endif
    QApplication app(argc, argv);
#ifdef PROBE_PUBLIC_QT
    environment.restore();
#endif
    const QString home = QDir::homePath();
    if (!home.startsWith("/tmp/") || !QFile::exists(home + "/.neonbox-test"))
        return 2;
    QWidget window;
    window.show();
    QSettings prefs(home + "/.config/neonbox/qt.conf", QSettings::IniFormat);
    const auto original = prefs.value("Appearance/color_scheme_path").toString();
    QSettings scheme(original, QSettings::IniFormat);
    const auto colors = scheme.value("ColorScheme/active_colors").toStringList();
    const auto disabled = scheme.value("ColorScheme/disabled_colors").toStringList();
    if (colors.size() <= QPalette::Window || disabled.size() <= QPalette::Text ||
        QColor(colors[QPalette::Window]) != window.palette().color(QPalette::Window) ||
        QColor(disabled[QPalette::Text]) != window.palette().color(QPalette::Disabled, QPalette::Text) ||
        QIcon::themeName() != prefs.value("Appearance/icon_theme").toString() ||
        app.style()->objectName().compare("Fusion", Qt::CaseInsensitive)) {
        qCritical() << "Unexpected platform theme" << qVersion() << app.style()->objectName()
                    << QIcon::themeName() << window.palette().window().color() << original;
        return 1;
    }
#ifdef PROBE_PUBLIC_QT
    QTextStream(stdout) << "Public Qt palette, icons and style passed on Qt " << qVersion() << '\n';
    return 0;
#endif
    const QString alternate = home + "/alternate.conf";
    QSettings change(alternate, QSettings::IniFormat);
    auto row = colors;
    row[QPalette::Window] = "#ff132942";
    change.setValue("ColorScheme/active_colors", row);
    change.sync();
    auto waitFor = [&](const QString &path, QColor color, bool contrastMode = false) {
        prefs.setValue("Appearance/color_scheme_path", path);
        prefs.sync();
        QElapsedTimer timer;
        timer.start();
        while (timer.elapsed() < 2500) {
            app.processEvents();
            if (window.palette().color(QPalette::Window) == color &&
                window.palette().highlight().color() == (contrastMode ? QColor(Qt::yellow) : QColor(row[QPalette::Highlight])))
                return true;
            QThread::msleep(20);
        }
        qCritical() << "Live update failed" << qVersion() << color << window.palette().window().color() << window.palette().highlight().color();
        return false;
    };
    bool updated = waitFor(alternate, QColor(row[QPalette::Window]));
    bool restored = waitFor(original, QColor(colors[QPalette::Window]));
    prefs.setValue("Accessibility/contrast", true);
    prefs.setValue("Accessibility/scale", 150);
    bool contrast = waitFor(original, Qt::black, true);
    prefs.remove("Accessibility");
    bool reset = waitFor(original, QColor(colors[QPalette::Window]));
    if (!updated || !restored || !contrast || !reset)
        return 1;
    QTextStream(stdout) << "Native platform theme and live palette updates passed on Qt " << qVersion() << '\n';
}
