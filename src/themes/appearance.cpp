#include "../common/nb.h"
#include <gio/gio.h>
QMap<S, S> palettes() {
    QMap<S, S> result;
    for (S folder : L{assetRoot() + "/palettes", "/usr/share/color-schemes", dataDir() + "color-schemes", "/usr/share/qt6ct/colors",
                      dataDir() + "qt6ct/colors", NeonPaths::config() + "/qt6ct/colors"})
        for (auto f : QDir(folder).entryInfoList({"*.colors", "*.conf"}, QDir::Files))
            result[(f.suffix() == "conf" ? "qt6ct/" : "") + f.completeBaseName()] = f.filePath();
    return result;
}
L gtkThemes() {
    L names = {"Adwaita", "Adwaita-dark"};
    for (S folder : L{"/usr/share/themes", dataDir() + "themes", home() + "/.themes"})
        for (auto f : QDir(folder).entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot))
            if (QFile::exists(f.filePath() + "/gtk-3.0/gtk.css") ||
                QFile::exists(f.filePath() + "/gtk-4.0/gtk.css"))
                names << f.fileName();
    names.removeDuplicates();
    names.sort();
    return names;
}
void initApplicationThemes(J &c) {
    // Capture the old active association before any caller switches desktop styles.
    if (c.contains("globalGtk") && c.contains("globalQt"))
        return;
    const S style = currentStyle(c);
    if (!c.contains("globalGtk"))
        c["globalGtk"] = c["gtkMap"].toObject().value(style).toString(
            style.contains("Dark Girl Flux") ? "Dark Girl GTK" : "Adwaita");
    if (!c.contains("globalQt")) {
        J prefs = c["qtMap"].toObject().value(style).toObject();
        if (c["followFluxbox"].toBool())
            prefs["colors"] = "fluxbox";
        c["globalQt"] = prefs;
    }
}
S gtkName(J c) {
    initApplicationThemes(c);
    S fallback = c["globalGtk"].toString();
    return c["perStyleApps"].toBool() ? c["gtkMap"].toObject().value(currentStyle(c)).toString(fallback)
                                      : fallback;
}
J qtPrefs(J c) {
    initApplicationThemes(c);
    J prefs = c["globalQt"].toObject();
    if (c["perStyleApps"].toBool()) {
        const J overrides = c["qtMap"].toObject().value(currentStyle(c)).toObject();
        for (auto it = overrides.begin(); it != overrides.end(); ++it)
            prefs[it.key()] = it.value();
    }
    return prefs;
}
void saveApplicationThemes(J &c, S gtk, J qt) {
    initApplicationThemes(c);
    if (c["perStyleApps"].toBool()) {
        setMap(c, "gtkMap", currentStyle(c), gtk);
        setMap(c, "qtMap", currentStyle(c), qt);
    } else {
        c["globalGtk"] = gtk;
        c["globalQt"] = qt;
    }
    c["followFluxbox"] = qt["colors"] == "fluxbox";
}
static const QPalette::ColorGroup groups[] = {QPalette::Active, QPalette::Inactive, QPalette::Disabled};
static const L names = words("active inactive disabled");
static const L gtkRoles = words("theme_bg_color theme_fg_color theme_base_color theme_text_color "
                                "theme_selected_bg_color theme_selected_fg_color");
static const QPalette::ColorRole roles[] = {QPalette::Window, QPalette::WindowText, QPalette::Base,
                                            QPalette::Text,   QPalette::Highlight,  QPalette::HighlightedText,
                                            QPalette::Button, QPalette::ButtonText};
static const L sections = words("Window View Selection Button");
static S rgb(QColor c) {
    return S("%1,%2,%3").arg(c.red()).arg(c.green()).arg(c.blue());
}
QByteArray paletteBytes(QPalette p) {
    S result = "[ColorScheme]\n";
    for (int i = 0; i < 3; i++) {
        L row;
        for (int j = 0; j < QPalette::NColorRoles; j++)
            row << p.color(groups[i], QPalette::ColorRole(j)).name(QColor::HexArgb);
        result += names[i] + "_colors=" + row.join(", ") + "\n";
    }
    for (int i = 0; i < 4; i++)
        result += "\n[Colors:" + sections[i] + "]\nBackgroundNormal=" + rgb(p.color(roles[i * 2])) +
                  "\nForegroundNormal=" + rgb(p.color(roles[i * 2 + 1])) +
                  "\nDecorationFocus=" + rgb(p.highlight().color()) +
                  "\nBackgroundAlternate=" + rgb(p.alternateBase().color()) + "\n";
    return result.toUtf8();
}
QPalette scheme(S key, J c) {
    QPalette p = QApplication::style()->standardPalette();
    QList<QColor> colors;
    if (key == "fluxbox") {
        Theme t(currentStyle(c));
        for (auto k : words("menu.frame menu.hilite toolbar.iconbar.unfocused")) {
            auto bg = t.texture(k, {48, 24},
                                k == "menu.hilite"  ? t.color("bordercolor", QColor("#367755"))
                                : k == "menu.frame" ? QColor("#202428")
                                                    : t.color("toolbar.color", colors.value(0)))
                          .scaled(1, 1, Qt::IgnoreAspectRatio, Qt::SmoothTransformation)
                          .pixelColor(0, 0);
            QColor fg = t.color(k + ".textcolor", Qt::white);
            if (abs(qGray(bg.rgb()) - qGray(fg.rgb())) < 48)
                fg = qGray(bg.rgb()) < 128 ? Qt::white : Qt::black;
            colors << bg << fg;
            if (k == "menu.frame")
                colors << bg << fg;
        }
    } else if (key == "gtk") {
        QProcess proc;
        auto env = QProcessEnvironment::systemEnvironment();
        env.insert("GTK_THEME", gtkName(c));
        proc.setProcessEnvironment(env);
        proc.start(exe(), {"gtk-helper", "palette"});
        if (proc.waitForFinished(3000)) {
            auto a = QJsonDocument::fromJson(proc.readAllStandardOutput()).array();
            for (auto v : a)
                colors << QColor(v.toString());
        }
    } else {
        auto file = palettes().value(key);
        if (file.isEmpty())
            return p;
        QSettings settings(file, QSettings::IniFormat);
        if (settings.contains("ColorScheme/active_colors")) {
            for (int i = 0; i < 3; i++) {
                auto row = settings.value("ColorScheme/" + names[i] + "_colors").toStringList();
                if (row.isEmpty())
                    row = settings.value("ColorScheme/active_colors").toStringList();
                for (int j = 0; j < qMin(int(row.size()), int(QPalette::NColorRoles)); j++) {
                    QColor color(row[j].trimmed());
                    if (color.isValid())
                        p.setColor(groups[i], QPalette::ColorRole(j), color);
                }
            }
            return p;
        }
        for (int i = 0; i < 8; i++) {
            auto v =
                settings
                    .value("Colors:" + sections[i / 2] + (i % 2 ? "/ForegroundNormal" : "/BackgroundNormal"))
                    .toStringList();
            colors << (v.size() >= 3 ? QColor(v[0].toInt(), v[1].toInt(), v[2].toInt()) : p.color(roles[i]));
        }
    }
    if (colors.size() < 6)
        return p;
    if (colors.size() == 6)
        colors << QColor(colors[0]) << QColor(colors[1]);
    auto bg = colors[0], fg = colors[1];
    p = QPalette(fg, colors[6], bg.lighter(160), bg.darker(140), bg.lighter(125), colors[3], Qt::white,
                 colors[2], bg);
    for (int i = 0; i < 8; i++) {
        p.setColor(roles[i], colors[i]);
        if (i % 2)
            p.setColor(QPalette::Disabled, roles[i],
                       QColor::fromRgbF((colors[i].redF() + bg.redF()) / 2,
                                        (colors[i].greenF() + bg.greenF()) / 2,
                                        (colors[i].blueF() + bg.blueF()) / 2));
    }
    p.setColor(QPalette::AlternateBase, colors[2].lighter(115));
    p.setColor(QPalette::ToolTipBase, bg);
    p.setColor(QPalette::ToolTipText, fg);
    p.setColor(QPalette::Accent, colors[4]);
    return p;
}
void appearance(J c) {
    S gtk = gtkName(c);
    auto prefs = qtPrefs(c);
    auto style = prefs["style"].toString("Fusion");
    S chosen = c["desktopIcons"].toString();
    if (chosen == "@console")
        chosen = "NeonBox-" + styleName(c).replace(' ', '-');
    if (!chosen.isEmpty()) {
        L paths = QIcon::themeSearchPaths();
        paths << home() + "/.icons";
        for (auto dir : QStandardPaths::standardLocations(QStandardPaths::GenericDataLocation))
            paths << dir + "/icons";
        if (chosen.contains('/') || std::none_of(paths.cbegin(), paths.cend(), [&](const S &dir) {
                return QFileInfo::exists(dir + "/" + chosen + "/index.theme");
            }))
            chosen.clear();
    }
    QSettings restore(root() + "icon-defaults.ini", QSettings::IniFormat);
    for (S v : words("3 4")) {
        QSettings ini(NeonPaths::config() + "/gtk-" + v + ".0/settings.ini", QSettings::IniFormat);
        const S key = "Settings/gtk-icon-theme-name";
        if (!chosen.isEmpty()) {
            if (!restore.contains(v))
                restore.setValue(v, ini.value(key, ""));
            ini.setValue(key, chosen);
        } else if (restore.contains(v)) {
            if (restore.value(v).toString().isEmpty())
                ini.remove(key);
            else
                ini.setValue(key, restore.value(v));
            restore.remove(v);
        }
        ini.setValue("Settings/gtk-theme-name", gtk);
        ini.setValue("Settings/gtk-application-prefer-dark-theme", false);
    }
    S icons = "Adwaita";
    auto schema = g_settings_schema_source_lookup(g_settings_schema_source_get_default(),
                                                  "org.gnome.desktop.interface", true);
    if (schema) {
        auto s = g_settings_new("org.gnome.desktop.interface");
        g_settings_set_string(s, "gtk-theme", gtk.toUtf8());
        g_settings_set_string(s, "color-scheme",
                              gtk.endsWith("-dark") || gtk == "Dark Girl GTK" ? "prefer-dark" : "default");
        if (!chosen.isEmpty()) {
            if (!restore.contains("gnome")) {
                auto old = g_settings_get_user_value(s, "icon-theme");
                restore.setValue("gnome", old ? S::fromUtf8(g_variant_get_string(old, nullptr)) : S());
                if (old)
                    g_variant_unref(old);
            }
            g_settings_set_string(s, "icon-theme", chosen.toUtf8());
        } else if (restore.contains("gnome")) {
            auto previous = restore.value("gnome").toString();
            if (previous.isEmpty())
                g_settings_reset(s, "icon-theme");
            else
                g_settings_set_string(s, "icon-theme", previous.toUtf8());
            restore.remove("gnome");
        }
        auto name = g_settings_get_string(s, "icon-theme");
        if (name && *name)
            icons = name;
        g_free(name);
        g_settings_sync();
        g_object_unref(s);
        g_settings_schema_unref(schema);
    }
    if (style.startsWith("kv:")) {
        QSettings kv(NeonPaths::config() + "/Kvantum/kvantum.kvconfig", QSettings::IniFormat);
        kv.setValue("theme", style.mid(3));
        style = "kvantum";
    }
    auto palette = scheme(prefs["colors"].toString("gtk"), c);
    auto bytes = paletteBytes(palette);
    S file = root() + "palettes/" +
             QCryptographicHash::hash(bytes, QCryptographicHash::Sha256).toHex().left(16) + ".colors";
    if (!QFile::exists(file))
        writeFile(file, bytes);
    QSettings qt(root() + "qt.conf", QSettings::IniFormat);
    QSettings legacy(NeonPaths::config() + "/qt6ct/qt6ct.conf", QSettings::IniFormat);
    if (!qt.contains("Fonts/general"))
        qt.setValue("Fonts/general", legacy.value("Fonts/general", QFont("Sans Serif", 10).toString()));
    if (!qt.contains("Fonts/fixed"))
        qt.setValue("Fonts/fixed", legacy.value("Fonts/fixed", QFont("Monospace", 10).toString()));
    qt.setValue("Appearance/style", style);
    qt.setValue("Appearance/custom_palette", true);
    qt.setValue("Appearance/color_scheme_path", file);
    if (!chosen.isEmpty())
        icons = chosen;
    QIcon::setThemeName(icons);
    qt.setValue("Appearance/icon_theme", icons);
    qt.sync();
    if (!QCoreApplication::arguments().contains("panel")) {
        if (qApp->style()->objectName().compare(style, Qt::CaseInsensitive))
            qApp->setStyle(style);
        qApp->setPalette(palette);
    }
}
// Run the optional GTK preview in a separate process so no GTK objects enter the Qt shell.
int gtkHelper(L args) {
    S version = args.value(1, "3");
    QLibrary lib("libgtk-" + version, 0);
    if (!lib.load())
        return 1;
    using Ptr = void *;
#define FN(name, ret, ...)                                                                                   \
    auto name = reinterpret_cast<ret (*)(__VA_ARGS__)>(lib.resolve(#name));                                  \
    if (!name)                                                                                               \
    return 2
    FN(gtk_window_set_title, void, Ptr, const char *);
    FN(gtk_window_set_default_size, void, Ptr, int, int);
    FN(gtk_widget_get_style_context, Ptr, Ptr);
    FN(gtk_widget_show, void, Ptr);
    FN(gtk_box_new, Ptr, int, int);
    FN(gtk_button_new_with_label, Ptr, const char *);
    FN(gtk_entry_new, Ptr);
    FN(gtk_check_button_new_with_label, Ptr, const char *);
    Ptr win;
    if (version == "3") {
        FN(gtk_init_check, int, int *, char ***);
        if (!gtk_init_check(nullptr, nullptr))
            return 3;
        FN(gtk_window_new, Ptr, int);
        win = gtk_window_new(0);
    } else {
        FN(gtk_init_check, int);
        if (!gtk_init_check())
            return 3;
        FN(gtk_window_new, Ptr);
        win = gtk_window_new();
    }
    if (args.value(0) == "palette") {
        FN(gtk_style_context_lookup_color, int, Ptr, const char *, Ptr);
        A result;
        int i = 0;
        for (auto role : gtkRoles) {
            double rgba[4] = {};
            bool ok = gtk_style_context_lookup_color(gtk_widget_get_style_context(win), role.toUtf8(), rgba);
            result.append(ok ? QColor::fromRgbF(rgba[0], rgba[1], rgba[2]).name()
                             : words("#eeeeee #202020 #ffffff #202020 #3584e4 #ffffff")[i]);
            ++i;
        }
        puts(QJsonDocument(result).toJson(QJsonDocument::Compact).constData());
        return 0;
    }
    gtk_window_set_title(win, ("GTK " + version + " · " + qEnvironmentVariable("GTK_THEME")).toUtf8());
    gtk_window_set_default_size(win, 380, 160);
    auto box = gtk_box_new(1, 10);
    QList<Ptr> widgets = {gtk_entry_new(), gtk_check_button_new_with_label("Example option"),
                          gtk_button_new_with_label("Example button")};
    if (version == "3") {
        FN(gtk_container_add, void, Ptr, Ptr);
        FN(gtk_widget_show_all, void, Ptr);
        gtk_container_add(win, box);
        for (auto w : widgets)
            gtk_container_add(box, w);
        gtk_widget_show_all(win);
    } else {
        FN(gtk_window_set_child, void, Ptr, Ptr);
        FN(gtk_box_append, void, Ptr, Ptr);
        gtk_window_set_child(win, box);
        for (auto w : widgets)
            gtk_box_append(box, w);
        gtk_widget_show(win);
    }
    GMainLoop *loop = g_main_loop_new(nullptr, false);
    g_signal_connect_swapped(win, "destroy", G_CALLBACK(g_main_loop_quit), loop);
    g_main_loop_run(loop);
    return 0;
}
