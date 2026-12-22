#include "../common/xdgpaths.h"
#include "../common/qtpalette.h"
#include <qpa/qplatformthemeplugin.h>
#include <qpa/qwindowsysteminterface.h>
#if __has_include(<private/qgenericunixthemes_p.h>)
#include <private/qgenericunixthemes_p.h>
#else
#include <private/qgenericunixtheme_p.h>
#endif
#include <QDir>
#include <QFileSystemWatcher>
#include <QIcon>
#include <QFileInfo>
#include <QPalette>
#include <QSettings>
#include <QTimer>
#include <optional>
#include <type_traits>

namespace {
// Earlier Qt 6 versions take a target window. A null target updates the application.
template <typename Handler> void notifyThemeChange(Handler handler) {
    if constexpr (std::is_invocable_v<Handler>)
        handler();
    else
        handler(nullptr);
}

class NeonBoxTheme final : public QGenericUnixTheme {
    const QString file = NeonPaths::config() + "/neonbox/qt.conf";
    std::optional<QFileSystemWatcher> watcher;
    QTimer timer;
    QFont general, fixed;
    bool noBlink = false;
    QString style, icons;
    std::optional<QPalette> colors;

    void load() {
        // QSettings replaces the file atomically. Watch its directory while absent.
        if (watcher) {
            const auto dir = QFileInfo(file).absolutePath();
            if (QFileInfo::exists(file)) {
                if (!watcher->files().contains(file))
                    watcher->addPath(file);
                if (watcher->directories().contains(dir))
                    watcher->removePath(dir);
            } else if (!watcher->directories().contains(dir)) {
                watcher->addPath(dir);
            }
        }
        QSettings settings(file, QSettings::IniFormat);
        settings.sync();
        style = settings.value("Appearance/style", "Fusion").toString();
        icons = settings.value("Appearance/icon_theme", "Adwaita").toString();
        auto readFont = [&](const QString &key, Font role) {
            QFont value = *QGenericUnixTheme::font(role);
            const auto description = settings.value(key).toString();
            if (!description.isEmpty())
                value.fromString(description);
            const double scale = qBound(100, settings.value("Accessibility/scale", 100).toInt(), 200) / 100.;
            if (value.pointSizeF() > 0)
                value.setPointSizeF(value.pointSizeF() * scale);
            else if (value.pixelSize() > 0)
                value.setPixelSize(qRound(value.pixelSize() * scale));
            return value;
        };
        general = readFont("Fonts/general", SystemFont);
        fixed = readFont("Fonts/fixed", FixedFont);
        noBlink = settings.value("Accessibility/noBlink").toBool();
        loadNeonBoxPalette(settings, colors);
    }

  public:
    NeonBoxTheme() {
        load();
        timer.setSingleShot(true);
        timer.setInterval(80);
        // Qt can construct a platform theme before its event dispatcher exists.
        QMetaObject::invokeMethod(&timer, [this] {
            watcher.emplace();
            auto update = [this] { timer.start(); };
            QObject::connect(&*watcher, &QFileSystemWatcher::fileChanged, &timer, update);
            QObject::connect(&*watcher, &QFileSystemWatcher::directoryChanged, &timer, update);
            timer.start();
        }, Qt::QueuedConnection);
        QObject::connect(&timer, &QTimer::timeout, &timer, [this] {
            const auto previous = icons;
            const auto oldPalette = colors;
            const auto oldGeneral = general;
            const auto oldFixed = fixed;
            const auto oldStyle = style;
            const auto oldBlink = noBlink;
            load();
            if (previous == icons && oldPalette == colors && oldGeneral == general &&
                oldFixed == fixed && oldStyle == style && noBlink == oldBlink)
                return;
            if (previous != icons)
                QIcon::setThemeName(icons);
            notifyThemeChange(&QWindowSystemInterface::handleThemeChange);
        });
    }
    const QPalette *palette(Palette role) const override {
        return colors ? &*colors : QGenericUnixTheme::palette(role);
    }
    const QFont *font(Font role) const override {
        return role == FixedFont ? &fixed : &general;
    }
    QVariant themeHint(ThemeHint hint) const override {
        if (hint == CursorFlashTime && noBlink)
            return 0;
        switch (hint) {
        case StyleNames:
            return QStringList{style, "Fusion"};
        case SystemIconThemeName:
            return icons;
        case SystemIconFallbackThemeName:
            return QString("hicolor");
        default:
            return QGenericUnixTheme::themeHint(hint);
        }
    }
#if QT_VERSION >= QT_VERSION_CHECK(6, 5, 0)
    Qt::ColorScheme colorScheme() const override {
        if (!colors)
            return QGenericUnixTheme::colorScheme();
        return colors->window().color().lightness() < colors->windowText().color().lightness()
                   ? Qt::ColorScheme::Dark : Qt::ColorScheme::Light;
    }
#endif
};
} // namespace

class NeonBoxThemePlugin final : public QPlatformThemePlugin {
    Q_OBJECT
    Q_PLUGIN_METADATA(IID QPlatformThemeFactoryInterface_iid FILE "theme.json")
  public:
    QPlatformTheme *create(const QString &key, const QStringList &) override {
        // The generic Unix theme uses private Qt interfaces. Applications with
        // their own Qt build should retain their default integration.
        if (qstrcmp(qVersion(), QT_VERSION_STR) || key.compare("neonbox", Qt::CaseInsensitive))
            return nullptr;
        return new NeonBoxTheme;
    }
};
#include "theme.moc"
