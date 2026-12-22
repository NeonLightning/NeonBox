#pragma once
#include <QPalette>
#include <QSettings>
#include <optional>

inline void loadNeonBoxPalette(QSettings &settings, std::optional<QPalette> &colors) {
    colors.reset();
    if (settings.value("Accessibility/contrast").toBool()) {
        colors.emplace(QColor(Qt::black));
        for (auto role : {QPalette::Base, QPalette::Window, QPalette::Button, QPalette::ToolTipBase})
            colors->setColor(role, Qt::black);
        colors->setColor(QPalette::AlternateBase, QColor("#222222"));
        for (auto role : {QPalette::Text, QPalette::WindowText, QPalette::ButtonText, QPalette::ToolTipText}) {
            colors->setColor(role, Qt::white);
            colors->setColor(QPalette::Disabled, role, QColor("#bdbdbd"));
        }
        colors->setColor(QPalette::Highlight, Qt::yellow);
        colors->setColor(QPalette::HighlightedText, Qt::black);
        colors->setColor(QPalette::Link, Qt::cyan);
        colors->setColor(QPalette::LinkVisited, QColor("#ff99ff"));
        colors->setColor(QPalette::PlaceholderText, QColor("#bbbbbb"));
        return;
    }
    const auto path = settings.value("Appearance/color_scheme_path").toString();
    if (path.isEmpty())
        return;
    QSettings scheme(path, QSettings::IniFormat);
    const auto active = scheme.value("ColorScheme/active_colors").toStringList();
    if (active.size() <= QPalette::Window)
        return;
    colors.emplace(QColor(Qt::lightGray));
    auto apply = [&](QPalette::ColorGroup group, const QString &key) {
        const auto row = scheme.value(key, active).toStringList();
        // A newer SDK may have written roles absent from the system Qt.
        for (int i = 0; i < QPalette::NColorRoles && i < row.size(); ++i) {
            const QColor color(row.at(i).trimmed());
            if (color.isValid())
                colors->setColor(group, QPalette::ColorRole(i), color);
        }
    };
    apply(QPalette::Active, "ColorScheme/active_colors");
    apply(QPalette::Inactive, "ColorScheme/inactive_colors");
    apply(QPalette::Disabled, "ColorScheme/disabled_colors");
}
