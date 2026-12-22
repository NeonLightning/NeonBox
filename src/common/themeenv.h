#pragma once
#include "xdgpaths.h"
#include <QFileInfo>
#include <QByteArray>
#include <QApplication>
#include <QDir>
#include <QIcon>
#include <QFont>
#include <QFontDatabase>
#include "qtpalette.h"

// Only the compatibility build ships a separate Qt runtime. Let its qt.conf
// choose plugins during startup, then restore the session path for child apps.
class ThemeEnvironment {
    const QByteArray paths = qgetenv("QT_PLUGIN_PATH");
    const QByteArray theme = qgetenv("QT_QPA_PLATFORMTHEME");
    const bool bundled = QFileInfo::exists(QFileInfo("/proc/self/exe").canonicalPath() + "/qt.conf");

    const bool plugin = QFileInfo::exists(QFileInfo("/proc/self/exe").canonicalPath()
        + "/../plugins/platformthemes/libneonbox.so") ||
        QFileInfo::exists(QFileInfo("/proc/self/exe").canonicalPath() + "/plugins/platformthemes/libneonbox.so");

    static void applyPreferences() {
        QSettings settings(NeonPaths::config() + "/neonbox/qt.conf", QSettings::IniFormat);
        QApplication::setStyle(settings.value("Appearance/style", "Fusion").toString());
        QIcon::setThemeName(settings.value("Appearance/icon_theme", "Adwaita").toString());
        QFont font = QApplication::font();
        auto description = settings.value("Fonts/general").toString();
        if (!description.isEmpty())
            font.fromString(description);
        auto scale = qBound(100, settings.value("Accessibility/scale", 100).toInt(), 200) / 100.;
        if (font.pointSizeF() > 0)
            font.setPointSizeF(font.pointSizeF() * scale);
        else if (font.pixelSize() > 0)
            font.setPixelSize(qRound(font.pixelSize() * scale));
        QApplication::setFont(font);
        if (settings.value("Accessibility/noBlink").toBool())
            QApplication::setCursorFlashTime(0);
        std::optional<QPalette> palette;
        loadNeonBoxPalette(settings, palette);
        if (palette)
            QApplication::setPalette(*palette);
    }

  public:
    ThemeEnvironment() {
        if (qEnvironmentVariableIsSet("NEONBOX_RECOVERY")) {
            qputenv("QT_QPA_PLATFORMTHEME", "");
            return;
        }
        if (bundled) {
            qunsetenv("QT_PLUGIN_PATH");
            if (plugin && theme.isNull())
                qputenv("QT_QPA_PLATFORMTHEME", "neonbox");
        }
    }
    void restore() {
        const QString resources = QCoreApplication::applicationDirPath() + "/../share/neonbox";
        if (QDir(resources + "/icons").exists()) {
            QIcon::setFallbackSearchPaths(QIcon::fallbackSearchPaths() + QStringList{resources + "/icons"});
            if (!QFontDatabase::hasFamily("DejaVu Sans")) {
                QFontDatabase::addApplicationFont(resources + "/fonts/DejaVuSans.ttf");
                QFontDatabase::addApplicationFont(resources + "/fonts/DejaVuSans-Bold.ttf");
            }
        }
        if (qEnvironmentVariableIsSet("NEONBOX_RECOVERY")) return;
        if (!plugin && qEnvironmentVariableIsSet("NEONBOX"))
            applyPreferences();
        if (bundled) {
            if (!paths.isNull())
                qputenv("QT_PLUGIN_PATH", paths);
            if (theme.isNull())
                qunsetenv("QT_QPA_PLATFORMTHEME");
        }
    }
};
