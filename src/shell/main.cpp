#include "../common/auth.h"
#include "../common/themeenv.h"
#include "../menus/appfolders.h"
#include "../settings/control.h"
#include "../network/links.h"
#include "zones.h"
#include <gio/gdesktopappinfo.h>
#include <sys/syscall.h>
#include <unistd.h>
#include <signal.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>
QByteArray readFile(S f) {
    if (f.isEmpty())
        return {};
    QFile file(f);
    if (!file.open(QIODevice::ReadOnly))
        return {};
    return file.readAll();
}
bool writeFile(S f, QByteArray b) {
    QDir().mkpath(QFileInfo(f).absolutePath());
    QSaveFile file(f);
    if (!file.open(QIODevice::WriteOnly) || file.write(b) != b.size() || !file.commit()) {
        qWarning() << "Cannot write" << f << file.errorString();
        return false;
    }
    return true;
}
void save(S file, QJsonDocument d) {
    writeFile(root() + file, d.toJson());
}
J cfg() {
    auto c = QJsonDocument::fromJson(readFile(root() + "settings.json")).object();
    for (const auto &old : L{home() + "/NeonBox/styles/", base() + "/styles/"}) {
        if (old == assetRoot() + "/styles/")
            continue;
        for (S map : words("qtMap gtkMap opacity")) {
            auto m = c[map].toObject();
            for (auto k : m.keys())
                if (k.startsWith(old)) {
                    S key = assetRoot() + "/styles/" + k.mid(old.size());
                    if (!m.contains(key))
                        m[key] = m.value(k);
                }
            if (!m.isEmpty())
                c[map] = m;
        }
        S path = currentStyle(c);
        if (path.startsWith(old) && QFile::exists(assetRoot() + "/styles/" + path.mid(old.size())))
            c["style"] = assetRoot() + "/styles/" + path.mid(old.size());
    }
    initApplicationThemes(c);
    return c;
}
A profiles() {
    auto p = QJsonDocument::fromJson(readFile(root() + "panels.json"));
    if (p.isArray())
        return p.array();
    auto a = QJsonDocument::fromJson(readFile(assetRoot() + "/panels.json")).array();
    save("panels.json", a);
    return a;
}
void run(S program, L args) {
    QProcess p;
    auto env = QProcessEnvironment::systemEnvironment();
    env.remove("QT_WAYLAND_SHELL_INTEGRATION");
    p.setProcessEnvironment(env);
    p.setWorkingDirectory(home());
    p.setProgram(program);
    p.setArguments(args);
    if (!p.startDetached())
        qWarning() << "Cannot start" << program;
}
bool sendCmd(S action, int id, int n, int fd) {
    sockaddr_un addr{};
    addr.sun_family = AF_UNIX;
    auto path = qgetenv("XDG_RUNTIME_DIR") + "/neonbox-" + qgetenv("WAYLAND_DISPLAY") + ".sock";
    if (path.size() >= sizeof addr.sun_path)
        return false;
    strcpy(addr.sun_path, path.constData());
    int sock = fd < 0 ? socket(AF_UNIX, SOCK_DGRAM | SOCK_CLOEXEC | SOCK_NONBLOCK, 0) : fd;
    auto msg = action.toUtf8() + " " + QByteArray::number(id) + " " + QByteArray::number(n);
    bool sent =
        sendto(sock, msg.data(), msg.size(), MSG_DONTWAIT, (sockaddr *)&addr, sizeof addr) == msg.size();
    if (fd < 0)
        close(sock);
    return sent;
}
static App info(GAppInfo *a) {
    auto icon = g_app_info_get_icon(a);
    auto str = icon ? g_icon_to_string(icon) : nullptr;
    App result{g_app_info_get_id(a), g_app_info_get_display_name(a), str};
    g_free(str);
    return result;
}
static J commands() {
    return QJsonDocument::fromJson(readFile(root() + "commands.json")).object();
}
static GDesktopAppInfo *desktopById(const S &id) {
    if (id.startsWith("file:/") || id.startsWith('/')) {
        auto path = id.startsWith('/') ? id : QUrl(id).toLocalFile();
        if (!path.endsWith(".desktop") || !QFileInfo(path).isFile()) return nullptr;
        return g_desktop_app_info_new_from_filename(QFile::encodeName(path));
    }
    return g_desktop_app_info_new(id.toUtf8());
}
App lookup(S id) {
    if (id == "@file-manager")
        return {id, "Default file manager", "system-file-manager"};
    if (id == "@terminal")
        return {id, "Default terminal", "utilities-terminal"};
    J c = commands()[id].toObject();
    if (!c.isEmpty())
        return {id, c["name"].toString(), c["icon"].toString()};
    auto a = desktopById(id);
    if (!a)
        return {id, id, "application-x-executable"};
    auto result = info(G_APP_INFO(a));
    result.id = id;
    g_object_unref(a);
    return result;
}
S appId(S app) {
    S id = app.endsWith(".desktop") ? app : app + ".desktop";
    if (auto a = desktopById(id)) {
        g_object_unref(a);
        return id;
    }
    auto all = g_app_info_get_all();
    S result;
    for (auto l = all; l; l = l->next) {
        auto a = G_APP_INFO(l->data);
        S key = g_app_info_get_id(a);
        if (key.endsWith("." + id, Qt::CaseInsensitive) || key.compare(id, Qt::CaseInsensitive) == 0 ||
            QFileInfo(g_app_info_get_executable(a)).fileName().compare(app, Qt::CaseInsensitive) == 0) {
            result = key;
            break;
        }
    }
    g_list_free_full(all, g_object_unref);
    return result;
}
void launch(S id) {
    // Resolve roles at click time, just like Super+E and Super+Enter.
    if (id == "@file-manager" || id == "@terminal") {
        run(exe(), {id == "@terminal" ? "terminal" : "open"});
        return;
    }
    J c = commands()[id].toObject();
    if (!c.isEmpty()) {
        run("/bin/sh", {"-c", c["command"].toString()});
        return;
    }
    if (auto a = desktopById(id)) {
        GError *err = nullptr;
        g_app_info_launch(G_APP_INFO(a), nullptr, nullptr, &err);
        if (err) {
            qWarning() << err->message;
            g_error_free(err);
        }
        g_object_unref(a);
    }
}
#include "../menus/xdgmenu.inc"
static A systemApplications() {
    if (auto menu = xdgMenu())
        return *menu;
    Apps apps;
    // Minimal installations may have desktop files but no menu definition.
    auto all = g_app_info_get_all();
    QMap<S, S> groups = {
        {"Development", "Development"}, {"Education", "Education"}, {"Game", "Games"},
        {"Graphics", "Graphics"},       {"Network", "Internet"},    {"AudioVideo", "Multimedia"},
        {"Office", "Office"},           {"Science", "Science"},     {"Settings", "Settings"},
        {"System", "System"},           {"Utility", "Utilities"}};
    QMap<S, QMap<S, S>> subs = {
        {"Development", {{"Translation", "Translation"}, {"WebDevelopment", "Web Development"}}},
        {"Education",
         {{"Languages", "Languages"},
          {"Math", "Mathematics"},
          {"Science", "Science"},
          {"Teaching", "Tools"}}},
        {"Game",
         {{"ArcadeGame", "Arcade"},
          {"BoardGame", "Board Games"},
          {"CardGame", "Card Games"},
          {"KidsGame", "Games for Kids"},
          {"LogicGame", "Logic Games"},
          {"StrategyGame", "Tactics & Strategy"}}},
        {"Network", {{"TerminalEmulator", "Terminal"}}}};
    for (auto l = all; l; l = l->next) {
        auto a = G_APP_INFO(l->data);
        if (!G_IS_DESKTOP_APP_INFO(a) || !g_app_info_should_show(a))
            continue;
        auto item = info(a);
        if (item.id.isEmpty() || item.id.startsWith("org.neonlightning.neonbox.") ||
            words("org.neonlightning.fluxpanel.desktop org.neonlightning.neonbox.thememaker.desktop "
                  "org.neonlightning.neonbox.qteditor.desktop org.neonlightning.neonbox.gtkeditor.desktop "
                  "org.neonlightning.neonbox.settings.desktop systemsettings.desktop "
                  "kdesystemsettings.desktop org.neonlightning.neonbox.desktop")
                .contains(item.id))
            continue;
        auto tags = S(g_desktop_app_info_get_categories(G_DESKTOP_APP_INFO(a))).split(';');
        if (tags.contains("Audio") || tags.contains("Video"))
            tags << "AudioVideo";
        bool found = false;
        for (auto [cat, label] : groups.asKeyValueRange())
            if (tags.contains(cat)) {
                S name = label;
                for (auto [tag, sub] : subs[cat].asKeyValueRange())
                    if (tags.contains(tag)) {
                        name += "/" + sub;
                        break;
                    }
                apps[name] << item;
                found = true;
            }
        if (!found)
            apps["Other"] << item;
    }
    g_list_free_full(all, g_object_unref);
    for (auto &entries : apps)
        std::sort(entries.begin(), entries.end(),
                  [](App a, App b) { return a.name.compare(b.name, Qt::CaseInsensitive) < 0; });
    std::function<A(S)> folder = [&](S path) {
        S prefix = path.isEmpty() ? S() : path + "/";
        QSet<S> seen;
        A result;
        for (auto it = apps.cbegin(); it != apps.cend(); ++it) {
            if (!it.key().startsWith(prefix) || it.key() == path)
                continue;
            S name = it.key().mid(prefix.size()).section('/', 0, 0);
            if (seen.contains(name))
                continue;
            seen.insert(name);
            result.append(J{{"name", name}, {"children", folder(prefix + name)}});
        }
        for (auto a : apps.value(path))
            result.append(J{{"id", a.id}, {"name", a.name}, {"icon", a.icon}});
        return result;
    };
    return folder({});
}
static const QList<QPair<S, S>> tools = {{"settings", "Settings"},  {"control", "Control Center"},
                                         {"menus", "Menu Manager"}, {"autostart", "Autostart"},
                                         {"maker", "Theme Maker"},  {"gtk", "GTK Theme Editor"},
                                         {"qt", "Qt Theme Editor"}, {"pager", "Pager"},
                                         {"clock", "Clock"},        {"run", "Run"}};
static S toolId(const S &mode) {
    return "org.neonlightning.neonbox." + mode + ".desktop";
}
// Store desktop IDs and the user's category tree. Resolve names and icons from
// installed entries at generation time, so updates follow the system menu.
A applicationMenu(QJsonValue layout, QList<App> *utilities, bool includeHidden) {
    if (utilities) {
        utilities->clear();
        for (const auto &tool : tools) {
            auto app = lookup(toolId(tool.first));
            if (!app.id.isEmpty() && app.name != app.id)
                utilities->append(app);
        }
    }
    auto ordered = systemApplications();
    if (!layout.isArray())
        return ordered;
    QMap<S, App> installed;
    std::function<void(A)> index = [&](A nodes) {
        for (QJsonValue node : nodes) {
            auto id = node["id"].toString();
            if (id.isEmpty())
                index(node["children"].toArray());
            else
                installed[id] = {id, node["name"].toString(), node["icon"].toString()};
        }
    };
    index(ordered);
    auto leaf = [](App a) { return J{{"id", a.id}, {"name", a.name}, {"icon", a.icon}}; };
    QSet<S> known;
    std::function<A(A, int)> resolve = [&](A children, int depth) {
        A result;
        if (depth > 48)
            return result;
        bool separator = false;
        for (QJsonValue child : children) {
            if (child["separator"].toBool()) {
                if (includeHidden)
                    result.append(J{{"separator", true}});
                else
                    separator = !result.isEmpty();
                continue;
            }
            S id = child["id"].toString();
            if (!id.isEmpty()) {
                if ((installed.contains(id) || includeHidden) &&
                    (includeHidden || !child["hidden"].toBool())) {
                    auto entry = leaf(installed.contains(id) ? installed.value(id) : lookup(id));
                    if (child["hidden"].toBool())
                        entry["hidden"] = true;
                    if (separator)
                        result.append(J{{"separator", true}});
                    separator = false;
                    result.append(entry);
                }
                known.insert(id);
            } else if (child["children"].isArray() && !child["name"].toString().isEmpty()) {
                auto nested = resolve(child["children"].toArray(), depth + 1);
                if (nested.isEmpty() && !includeHidden)
                    continue;
                if (separator)
                    result.append(J{{"separator", true}});
                separator = false;
                result.append(J{{"name", child["name"]}, {"children", nested}});
            }
        }
        return result;
    };
    auto result = resolve(layout.toArray(), 0);
    A added;
    for (auto a : installed)
        if (!known.contains(a.id))
            added.append(leaf(a));
    if (!added.isEmpty())
        result.append(J{{"name", "New applications"}, {"children", added}});
    return result;
}
static bool containsApps(const A &nodes) {
    for (QJsonValue node : nodes) {
        if (!node["id"].toString().isEmpty() || containsApps(node["children"].toArray()))
            return true;
    }
    return false;
}
void fillApplicationMenu(QMenu *root, QJsonValue layout, std::function<void(App)> choose, S exclude) {
    QList<App> utilities;
    auto nodes = applicationMenu(layout, &utilities);
    auto label = [](S text) { return text.replace("&", "&&"); };
    auto add = [&](QMenu *menu, App app) {
        auto action = menu->addAction(QIcon::fromTheme(app.icon), label(app.name), root,
                                      [choose, app] { choose(app); });
        action->setData(app.id);
    };
    std::function<void(QMenu *, A)> populate = [&](QMenu *menu, A entries) {
        for (QJsonValue entry : entries) {
            auto name = entry["name"].toString();
            if (entry["separator"].toBool())
                menu->addSeparator();
            else if (entry["children"].isArray()) {
                auto children = entry["children"].toArray();
                if (containsApps(children))
                    populate(menu->addMenu(label(name)), children);
            } else
                add(menu, {entry["id"].toString(), name, entry["icon"].toString()});
        }
    };
    populate(root, nodes);
    utilities.removeIf([&](const App &app) { return app.id == exclude; });
    if (!utilities.isEmpty()) {
        if (!root->isEmpty())
            root->addSeparator();
        auto menu = root->addMenu("NeonBox");
        for (auto app : utilities)
            add(menu, app);
    }
}
static void windowMenu(QXmlStreamWriter &x, J c) {
    L order = list(c["windowMenu"], normalWindowMenu);
    if (order == normalWindowMenu || order.isEmpty())
        return;
    const QMap<S, QPair<S, S>> commands = {{"iconify", {"Minimize", "Iconify"}},
                                           {"maximize", {"Maximize", "ToggleMaximize"}},
                                           {"fullscreen", {"Fullscreen", "ToggleFullscreen"}},
                                           {"shade", {"Roll Up/Down", "ToggleShade"}},
                                           {"decorations", {"Decorations", "ToggleDecorations"}},
                                           {"above", {"Always on Top", "ToggleAlwaysOnTop"}},
                                           {"below", {"Always on Bottom", "ToggleAlwaysOnBottom"}},
                                           {"stick", {"All workspaces", "ToggleOmnipresent"}},
                                           {"raise", {"Raise", "Raise"}},
                                           {"lower", {"Lower", "Lower"}},
                                           {"move", {"Move", "Move"}},
                                           {"resize", {"Resize", "Resize"}},
                                           {"close", {"Close", "Close"}},
                                           {"lhalf", {"Left half", "ToggleSnapToEdge"}},
                                           {"rhalf", {"Right half", "ToggleSnapToEdge"}}};
    auto item = [&](S label, S command, J attrs = J()) {
        x.writeStartElement("item");
        x.writeAttribute("label", label);
        x.writeEmptyElement("action");
        x.writeAttribute("name", command);
        for (auto k : attrs.keys())
            x.writeAttribute(k, attrs.value(k).toString());
        x.writeEndElement();
    };
    x.writeStartElement("menu");
    x.writeAttribute("id", "client-menu");
    QSet<S> used;
    for (auto k : order) {
        if (k != "separator" && used.contains(k))
            continue;
        used.insert(k);
        if (k == "separator")
            x.writeEmptyElement("separator");
        else if (k == "monitor" || k == "workspace") {
            x.writeStartElement("menu");
            x.writeAttribute("id", k == "monitor" ? "neonbox-monitors" : "neonbox-workspaces");
            x.writeAttribute("label", k == "monitor" ? "Send to monitor" : "Workspace");
            if (k == "workspace") {
                int i = 0;
                for (auto name :
                     list(c["desktops"], {"Workspace 1", "Workspace 2", "Workspace 3", "Workspace 4"}))
                    item(name, "SendToDesktop", {{"to", S::number(++i)}, {"follow", "no"}});
                item("All workspaces", "ToggleOmnipresent");
            }
            x.writeEndElement();
        } else if (k == "alpha" || k == "layer" || k == "extramenus") {
            x.writeStartElement("menu");
            x.writeAttribute("id", "window-" + k);
            x.writeAttribute("label", k == "alpha" ? "Opacity" : k == "layer" ? "Layer" : "More actions");
            if (k == "alpha") {
                writeFluxMenuAction(x, "Theme default", "SetAlpha");
                for (int percent : {100, 90, 80, 70, 60, 50, 40, 30, 20, 10})
                    writeFluxMenuAction(x, S::number(percent) + "%",
                                        "SetAlpha " + S::number(qRound(2.55 * percent)));
            } else if (k == "layer") {
                for (S layer : words("AboveDock Dock Top Normal Bottom Desktop"))
                    writeFluxMenuAction(x, layer, "SetLayer " + layer);
            } else {
                for (S action :
                     words("NextTab PrevTab DetachClient ToggleDecor MaximizeHorizontal MaximizeVertical"))
                    writeFluxMenuAction(x, titleCase(action), action);
            }
            x.writeEndElement();
        } else if (k == "settitledialog")
            writeFluxMenuAction(x, "Rename window…", "SetTitleDialog");
        else if (k == "kill")
            item("Force quit", "Kill");
        else if (commands.contains(k)) {
            J attrs;
            if (k == "lhalf" || k == "rhalf")
                attrs["direction"] = k == "lhalf" ? "left" : "right";
            item(commands[k].first, commands[k].second, attrs);
        }
    }
    x.writeEndElement();
}
static S quote(S s) {
    return "'" + s.replace("'", "'\\''") + "'";
}
#include "../menus/fluxmenu.inc"
using MenuParts = QList<QPair<S, S>>;
static const MenuParts rootParts = {{"custom", "Custom entries"},   {"apps", "Application folders"},
                                    {"separator", "Separator"},     {"neonbox", "NeonBox"},
                                    {"arrange", "Arrange windows"}, {"run", "Run…"},
                                    {"refresh", "Refresh menu"},    {"logout", "Log out"}};
static MenuParts utilityParts() {
    MenuParts result = tools;
    result.removeIf([](auto entry) { return entry.first == "run"; });
    result += MenuParts{
        {"displays", "Displays"},    {"screenshot", "Screenshot…"}, {"notifications", "Notifications…"},
        {"clipboard", "Clipboard…"}, {"styles", "Styles"},          {"settings session", "Session and power"},
        {"mixer", "Audio mixer"}, {"lock", "Lock screen"}};
    return result;
}
static A orderedParts(const MenuParts &available, QJsonValue saved) {
    A result;
    QSet<S> seen;
    auto add = [&](S id, bool hidden) {
        if (seen.contains(id))
            return;
        for (auto entry : available)
            if (entry.first == id) {
                result.append(J{{"id", id}, {"name", entry.second}, {"hidden", hidden}});
                seen.insert(id);
                break;
            }
    };
    for (QJsonValue e : saved.toArray())
        add(e["id"].toString(), e["hidden"].toBool());
    for (auto e : available)
        add(e.first, false);
    return result;
}
static QList<FluxEntry> desktopEntries() {
    auto file = root() + "menu";
    return QFileInfo(file).size() <= 1048576 ? fluxEntries(file) : QList<FluxEntry>{};
}
static QByteArray menuXml(J config, const QList<FluxEntry> &top) {
    scanMenuShortcuts();
    QByteArray data;
    QXmlStreamWriter x(&data);
    int no = 0;
    auto branch = [&](S name, S caption = {}, S icon = {}) {
        x.writeStartElement("menu");
        x.writeAttribute("id", no ? "apps-" + S::number(no) : "root-menu");
        if (no++)
            x.writeAttribute("label", name);
        if (!icon.isEmpty())
            x.writeAttribute("icon", icon);
        x.writeEmptyElement("separator");
        x.writeAttribute("label", caption.isEmpty() ? name : caption);
    };
    auto command = [&](S name, S args, S icon = {}) {
        x.writeStartElement("item");
        x.writeAttribute("label", name);
        if (!icon.isEmpty())
            x.writeAttribute("icon", icon);
        x.writeEmptyElement("action");
        x.writeAttribute("name", args.isEmpty() ? "Exit" : "Execute");
        if (!args.isEmpty())
            x.writeAttribute("command", quote(exe()) + " " + args);
        x.writeEndElement();
    };
    auto stylesMenu = [&](S label) {
        auto styles = installedStyles();
        if (styles.isEmpty())
            return;
        auto active = currentStyle(cfg());
        std::stable_sort(styles.begin(), styles.end(), [](const S &a, const S &b) {
            return labelFor(a).compare(labelFor(b), Qt::CaseInsensitive) < 0;
        });
        branch(label);
        constexpr int page = 16;
        for (int first = 0; first < styles.size(); first += page) {
            int end = qMin(first + page, int(styles.size()));
            if (styles.size() > page)
                branch(labelFor(styles[first]).left(12) + " … " + labelFor(styles[end - 1]).left(12));
            for (int i = first; i < end; ++i) {
                auto path = styles[i];
                auto key =
                    path.toUtf8().toBase64(QByteArray::Base64UrlEncoding | QByteArray::OmitTrailingEquals);
                command((active == path ? "✓ " : "") + labelFor(path), "apply-style " + S::fromLatin1(key));
            }
            if (styles.size() > page)
                x.writeEndElement();
        }
        x.writeEndElement();
    };
    x.writeStartElement("openbox_menu");
    S rootTitle = "NeonBox";
    if (!top.isEmpty() && top.first().op == "begin" && !top.first().label.isEmpty())
        rootTitle = top.first().label;
    branch(rootTitle);
    int filesRead = 0;
    QSet<S> visited;
    std::function<void(S, int)> custom = [&](S path, int level) {
        auto info = QFileInfo(path);
        S canonical = info.canonicalFilePath();
        if (level > 8 || ++filesRead > 64 || visited.contains(canonical) ||
            (level && (!info.isFile() || info.size() > 1048576)))
            return;
        visited.insert(canonical);
        int depth = 0;
        for (auto [op, label, value, icon] : (level ? fluxEntries(path) : top)) {
            auto resolve = [&](S path) {
                return path.startsWith("~/") ? home() + path.mid(1) : info.dir().absoluteFilePath(path);
            };
            auto styleEntry = [&, icon = icon](S file, S name) {
                if (!QFileInfo(pathFor(file)).isFile())
                    return;
                auto token =
                    file.toUtf8().toBase64(QByteArray::Base64UrlEncoding | QByteArray::OmitTrailingEquals);
                command(name.isEmpty() ? labelFor(file) : name, "apply-menu-style " + S::fromLatin1(token),
                        icon);
            };
            if (op == "submenu") {
                branch(label, value, icon);
                ++depth;
            } else if (op == "end" && depth > 0) {
                x.writeEndElement();
                --depth;
            } else if (op == "nop" && !label.isEmpty()) {
                x.writeEmptyElement("item");
                x.writeAttribute("label", label);
                if (!icon.isEmpty())
                    x.writeAttribute("icon", icon);
                x.writeAttribute("disabled", "yes");
            } else if (op == "separator" || op == "nop") {
                x.writeEmptyElement("separator");
                if (!label.isEmpty())
                    x.writeAttribute("label", label);
            } else if (op == "exec" && !value.isEmpty()) {
                x.writeStartElement("item");
                x.writeAttribute("label", label);
                if (!icon.isEmpty())
                    x.writeAttribute("icon", icon);
                x.writeEmptyElement("action");
                x.writeAttribute("name", "Execute");
                x.writeAttribute("command",
                                 value == "fbrun" ? quote(exe()) + " run" : "/bin/sh -c " + quote(value));
                x.writeEndElement();
            } else if (op == "include") {
                S file = label.startsWith("~/") ? home() + label.mid(1) : info.dir().absoluteFilePath(label);
                if (QFileInfo(file).isDir()) {
                    for (auto child : QDir(file).entryInfoList(QDir::Files, QDir::Name))
                        custom(child.absoluteFilePath(), level + 1);
                } else
                    custom(file, level + 1);
            } else if (op == "style" && !value.isEmpty()) {
                styleEntry(resolve(value), label);
            } else if (op == "stylesdir" || op == "stylesmenu") {
                auto path = value.isEmpty() ? label : value;
                auto dir = QDir(resolve(path));
                if (path.isEmpty() || !dir.exists()) {
                    stylesMenu(label.isEmpty() ? "Styles" : label);
                    continue;
                }
                if (op == "stylesdir")
                    branch(label.isEmpty() ? "Styles" : label, {}, icon);
                for (auto file :
                     dir.entryInfoList(QDir::Files | QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name))
                    styleEntry(file.absoluteFilePath(), file.fileName());
                if (op == "stylesdir")
                    x.writeEndElement();
            } else if (op == "wallpapers" && !label.isEmpty()) {
                auto formats = QImageReader::supportedImageFormats();
                for (auto file : QDir(resolve(label)).entryInfoList(QDir::Files, QDir::Name)) {
                    if (!formats.contains(file.suffix().toLower().toLatin1()))
                        continue;
                    auto name = quote(file.absoluteFilePath());
                    if (value.isEmpty() || value == "fbsetbg")
                        command(file.fileName(), "setbg " + name);
                    else
                        writeFluxMenuAction(x, file.fileName(), "Exec " + value + " " + name);
                }
            } else if (op == "workspaces") {
                branch(label.isEmpty() ? "Workspaces" : label, {}, icon);
                int n = 0;
                for (auto name :
                     list(cfg()["desktops"], {"Workspace 1", "Workspace 2", "Workspace 3", "Workspace 4"}))
                    command(name, "remote workspace " + S::number(++n));
                x.writeEmptyElement("separator");
                command("Windows by workspace", "pager");
                command("Add workspace", "flux addworkspace");
                command("Rename current…", "flux setworkspacenamedialog");
                command("Remove last workspace", "flux removelastworkspace");
                x.writeEndElement();
            } else if (op == "config") {
                branch(label.isEmpty() ? "Settings" : label, {}, icon);
                for (auto pair : MenuParts{{"settings", "All settings"},
                                           {"settings windows", "Windows"},
                                           {"settings input", "Input"},
                                           {"settings themes", "Themes"},
                                           {"settings keys", "Shortcuts"},
                                           {"settings tabs", "Tabs"},
                                           {"menus", "Menus"}})
                    command(pair.second, pair.first);
                x.writeEndElement();
            } else if (op == "restart" && value == "neonbox")
                command(label.isEmpty() ? "Replace NeonBox compositor…" : label, "replace-compositor", icon);
            else if (op == "restart" && value.isEmpty())
                command(label.isEmpty() ? "Restart NeonBox shell" : label, "restart", icon);
            else if (op == "reconfig")
                command(label.isEmpty() ? "Refresh" : label, "refresh", icon);
            else if (op == "exit")
                command(label.isEmpty() ? "Log out" : label, "", icon);
            else if (!op.isEmpty() && op != "begin" && op != "end")
                if (!writeFluxMenuAction(x, label.isEmpty() ? titleCase(op) : label, op + " " + value, icon))
                    qWarning() << "Skipped menu command" << op;
        }
        while (depth-- > 0)
            x.writeEndElement();
        visited.remove(canonical);
    };

    const bool icons = config["menuIcons"].toBool();
    std::function<void(A)> emitFolder = [&](A entries) {
        for (QJsonValue entry : entries) {
            if (entry["separator"].toBool())
                x.writeEmptyElement("separator");
            else if (entry["children"].isArray()) {
                if (!containsApps(entry["children"].toArray()))
                    continue;
                branch(entry["name"].toString(), {}, icons ? "folder" : "");
                emitFolder(entry["children"].toArray());
                x.writeEndElement();
            } else {
                auto icon = entry["icon"].toString();
                if (icon.isEmpty())
                    icon = "application-x-executable";
                command(entry["name"].toString(), "launch " + quote(entry["id"].toString()),
                        icons ? icon : S());
            }
        }
    };
    auto utilities = [&] {
        bool opened = false;
        for (QJsonValue entry : orderedParts(utilityParts(), config["menuTools"])) {
            auto id = entry["id"].toString();
            if (entry["hidden"].toBool() || (id == "lock" && Auth::locker().isEmpty()))
                continue;
            if (id == "styles" && installedStyles().isEmpty())
                continue;
            if (!opened) {
                branch("NeonBox");
                opened = true;
            }
            if (id == "styles")
                stylesMenu("Styles");
            else
                command(entry["name"].toString(), id);
        }
        if (opened)
            x.writeEndElement();
    };
    auto arrange = [&] {
        branch("Arrange windows");
        command("Show / restore desktop", "remote showdesktop");
        command("Restore last minimized", "remote deiconify");
        command("Restore all minimized", "remote restoreall");
        x.writeEmptyElement("separator");
        for (int i = 1; i < arrangementCommands.size(); i++) {
            if (i == 5)
                x.writeEmptyElement("separator");
            command(arrangementLabels[i], "remote " + arrangementCommands[i]);
        }
        x.writeEmptyElement("separator");
        command(arrangementLabels[0], "remote " + arrangementCommands[0]);
        x.writeEndElement();
    };
    for (QJsonValue entry : orderedParts(rootParts, config["menuSections"])) {
        if (entry["hidden"].toBool())
            continue;
        S id = entry["id"].toString();
        if (id == "custom")
            custom(root() + "menu", 0);
        else if (id == "apps")
            emitFolder(applicationMenu(config["menuLayout"]));
        else if (id == "separator")
            x.writeEmptyElement("separator");
        else if (id == "neonbox")
            utilities();
        else if (id == "arrange")
            arrange();
        else
            command(entry["name"].toString(), id == "logout" ? S() : id);
    }
    x.writeEndElement();
    QSet<S> emitted;
    while (emitted.size() < customMenus.size() && emitted.size() < 64) {
        auto ids = customMenus.keys();
        for (auto id : ids) {
            if (emitted.contains(id) || emitted.size() >= 64)
                continue;
            emitted.insert(id);
            auto path = customMenus.value(id);
            x.writeStartElement("menu");
            x.writeAttribute("id", id);
            auto header = QFileInfo(path).size() <= 1048576 ? fluxEntries(path).value(0) : FluxEntry{};
            x.writeEmptyElement("separator");
            x.writeAttribute("label", header.op == "begin" ? header.label : QFileInfo(path).fileName());
            custom(path, 1);
            x.writeEndElement();
        }
    }
    windowMenu(x, config);
    x.writeEndDocument();
    return data;
}
static bool menu() {
    return writeFile(root() + "menu.xml", menuXml(cfg(), desktopEntries()));
}
void generate(J c) {
    Theme t(currentStyle(c), c);
    t.compile(c);
    QByteArray data;
    QXmlStreamWriter x(&data);
    x.setAutoFormatting(true);
    auto start = [&](S name) { x.writeStartElement(name); };
    auto end = [&]() { x.writeEndElement(); };
    auto attr = [&](S k, S v) { x.writeAttribute(k, v); };
    auto el = [&](S k, S v) { x.writeTextElement(k, v); };
    start("labwc_config");
    start("core");
    el("decoration", "server");
    end();
    start("theme");
    el("name", "NeonBox");
    el("icon", QIcon::themeName().isEmpty() ? "Adwaita" : QIcon::themeName());
    el("fallbackAppIcon", "application-x-executable");
    el("cornerRadius", "0");
    QMap<S, S> fonts = {{"ActiveWindow", "window.label.focus"}, {"InactiveWindow", "window.label.unfocus"},
                        {"MenuHeader", "menu.title"},           {"MenuItem", "menu.frame"},
                        {"MenuActive", "menu.hilite"},          {"OnScreenDisplay", "toolbar"}};
    for (auto [place, key] : fonts.asKeyValueRange()) {
        QFont f = t.font(key);
        start("font");
        attr("place", place);
        attr("name", f.family());
        attr("size", S::number(f.pointSize()));
        attr("weight", f.bold() ? "bold" : "normal");
        attr("slant", f.italic() ? "italic" : "normal");
        end();
    }
    L order = list(c["layout"], layoutDefault());
    int i = order.indexOf("title");
    bool title = i >= 0;
    if (!title)
        i = order.size();
    bool strip = c["mode"] == "strip" ||
                 (c["mode"] == "custom" ? c["height"].toInt(21) : t.num("window.title.height", 21)) < 10;
    start("titlebar");
    el("layout", strip ? ":" : order.mid(0, i).join(',') + ":" + order.mid(i + 1).join(','));
    el("showTitle", title && !strip ? "yes" : "no");
    end();
    end();
    S switchMode = c["switchMode"].toString("cards");
    start("windowSwitcher");
    attr("show", switchMode == "none" ? "no" : "yes");
    attr("preview", c["switchRaise"].toBool() ? "yes" : "no");
    attr("outlines", c["switchOutline"].toBool() ? "yes" : "no");
    attr("allWorkspaces", c["switchAll"].toBool() ? "yes" : "no");
    end();
    start("placement");
    el("policy", c["placement"].toString("center"));
    end();
    start("resize");
    el("drawContents", c["outline"].toBool() ? "no" : "yes");
    end();
    writeFile(root() + "behavior",
              (c["tabMode"].toString("embedded") + " " + (c["warp"].toBool() ? "1" : "0") + " " +
               (c["outline"].toBool() ? "1" : "0") + " " + S::number(c["tabLength"].toInt()) + " " +
               S::number(c["tabAlign"].toInt()) + " " + (c["hoverTabs"].toBool() ? "1" : "0") + " " +
               S::number(switchMode == "cards" ? qBound(160, c["switchWidth"].toInt(248), 360) : 0) + " " +
               (c["switchLocal"].toBool() ? "1" : "0") + " " + (c["switchSkip"].toBool() ? "1" : "0"))
                  .toUtf8());
    start("focus");
    bool strict = c["FocusPolicy"] == "StrictMouseFocus";
    bool follow = strict || c["FocusPolicy"] == "FocusUnderMouse";
    el("followMouse", follow ? "yes" : "no");
    el("followMouseRequiresMovement", follow && !strict ? "yes" : "no");
    el("raiseOnFocus", c["AutoRaise"] == "true" ? "yes" : "no");
    end();
    start("snapping");
    el("range", S::number(c.contains("WindowSnapZone") ? c["WindowSnapZone"].toVariant().toInt() : 12));
    el("topMaximize", "yes");
    el("cornerGuard", S::number(qBound(0, c["cornerGuard"].toInt(), 500)));
    start("overlay");
    el("enabled", c["snapPreview"].toBool(true) ? "yes" : "no");
    start("delay");
    el("inner", "0");
    el("outer", "0");
    end();
    end();
    end();
    auto zones = snapZones(c);
    if (!zones.isEmpty()) {
        start("regions");
        int number = 0;
        for (auto area : zones) {
            start("region");
            attr("name", "zone" + S::number(++number));
            attr("x", S::number(area.x()) + "%");
            attr("y", S::number(area.y()) + "%");
            attr("width", S::number(area.width()) + "%");
            attr("height", S::number(area.height()) + "%");
            end();
        }
        end();
    }
    L desks = list(c["desktops"], {"Workspace 1", "Workspace 2", "Workspace 3", "Workspace 4"});
    start("desktops");
    attr("number", S::number(desks.size()));
    start("names");
    for (auto n : desks)
        el("name", n);
    end();
    end();
    auto input = c["input"].toObject();
    if (input["pointer"].toBool()) {
        start("libinput");
        start("device");
        attr("category", "default");
        el("pointerSpeed", S::number(qBound(-100, input["speed"].toInt(), 100) / 100., 'f', 2));
        el("accelProfile", input["flat"].toBool() ? "flat" : "adaptive");
        el("naturalScroll", input["natural"].toBool() ? "yes" : "no");
        el("leftHanded", input["left"].toBool() ? "yes" : "no");
        end();
        end();
    }
    start("mouse");
    x.writeEmptyElement("default");
    for (S side : words("Left Right")) {
        start("context");
        attr("name", side.left(1) + "Half");
        start("mousebind");
        attr("button", "Left");
        attr("action", "Click");
        start("action");
        attr("name", "ToggleSnapToEdge");
        attr("direction", side.toLower());
        end();
        end();
        end();
    }
    writeShortcuts(x, true);
    end();
    start("keyboard");
    el("repeatRate", S::number(qBound(0, input["rate"].toInt(25), 100)));
    el("repeatDelay", S::number(qBound(100, input["delay"].toInt(600), 2000)));
    S primary = input["layout"].toString(), secondary = input["secondary"].toString();
    if (!primary.isEmpty()) {
        bool two = !secondary.isEmpty() && primary != secondary;
        el("nbLayout", two ? primary + "," + secondary : primary);
        if (two)
            el("nbOptions", input["switch"].toString("grp:alt_shift_toggle"));
    }
    x.writeEmptyElement("default");
    auto bind = [&](S key, S cmd, bool super = true) {
        start("keybind");
        attr("key", super ? "W-" + key : key);
        start("action");
        attr("name", "Execute");
        attr("command", cmd);
        end();
        end();
    };
    if (!Auth::locker().isEmpty())
        bind("l", quote(exe()) + " lock");
    bind("A-m", quote(exe()) + " magnify");
    bind("Print", quote(exe()) + " screenshot", false);
    bind("Print", quote(exe()) + " screenshot");
    bind("S-s", quote(exe()) + " screenshot");
    if (c["clipShortcut"].toBool(true))
        bind("v", quote(exe()) + " clipboard");
    bind("space", quote(exe()) + " settings");
    for (auto k : words("g:mark j:join n:next p:previous u:detach"))
        bind("A-" + k.left(1), quote(exe()) + " " + k.mid(2));
    bind("Return", quote(exe()) + " terminal");
    bind("e", quote(exe()) + " open");
    start("keybind");
    attr("key", "A-F2");
    start("action");
    attr("name", "Execute");
    attr("command", quote(exe()) + " run");
    end();
    end();
    if (c["zoneKeys"].toBool(true))
        for (int i = 1; i <= zones.size(); ++i) {
            start("keybind");
            attr("key", "W-C-" + S::number(i));
            start("action");
            attr("name", "SnapToRegion");
            attr("region", "zone" + S::number(i));
            end();
            end();
        }
    if (c["mediaKeys"].toBool(true))
        for (auto binding : words("RaiseVolume:louder LowerVolume:quieter Mute:mute MicMute:micmute "
                                  "Play:play-pause Pause:play-pause Prev:previous Next:next Stop:stop")) {
            start("keybind");
            attr("key", "XF86Audio" + binding.section(':', 0, 0));
            start("action");
            attr("name", "Execute");
            attr("command", quote(exe()) + " media " + binding.section(':', 1));
            end();
            end();
        }
    writeShortcuts(x);
    end(); // keyboard
    start("windowRules");
    start("windowRule");
    attr("identifier", "org.neonlightning.neonbox.clock");
    attr("skipTaskbar", "yes");
    end();
    start("windowRule");
    attr("identifier", "org.neonlightning.neonbox.pager");
    start("action");
    attr("name", "ToggleOmnipresent");
    end();
    end();
    end();
    x.writeEndDocument();
    writeFile(root() + "rc.xml", data);
    menu();
}
static void reloadCompositor() {
    // A reconnecting client can retain the previous compositor's LABWC_PID.
    if (qEnvironmentVariableIsSet("NEONBOX_DISPLAY")) {
        sendCmd("reload-config");
        return;
    }
    int pid = qEnvironmentVariableIntValue("LABWC_PID");
    if (pid > 1)
        kill(pid, SIGHUP);
}
static void reload() {
    reloadCompositor();
    writeFile(root() + "refresh", uid().toUtf8());
}
#include "fluxcommands.inc"
#include "../menus/manager.inc"
void apply(J c, A p) {
    save("settings.json", c);
    save("panels.json", p);
    refreshDesktopStyle(c);
}
void refreshDesktopStyle(J c) {
    generate(c);
    appearance(c);
    reload();
}
void editorChecks();
void monitorChecks();
void trayCheck();
int deviceChecks();
void loginDiscoveryCheck();
void settingsCheck();
// Run outside the GUI process so a failure in a plugin, renderer or tray
// cannot take the supervisor down. Only the first start runs login hooks.
QObject *startPowerManager();
bool lockSession();
static int supervisePanel(QCoreApplication &app) {
    const int pid = qEnvironmentVariableIntValue("LABWC_PID");
    if (pid <= 1)
        return 2;
    QScopedPointer<QObject> power(startPowerManager());
    QProcess panel;
    panel.setProcessChannelMode(QProcess::ForwardedChannels);
    QTimer restart, fallback;
    restart.setSingleShot(true);
    QElapsedTimer uptime;
    bool login = true;
    int delay = 250;
    const int fd = syscall(SYS_pidfd_open, pid, 0);
    if (fd >= 0) {
        auto watcher = new QSocketNotifier(fd, QSocketNotifier::Read, &app);
        QObject::connect(watcher, &QSocketNotifier::activated, &app, &QCoreApplication::quit);
    } else {
        QObject::connect(&fallback, &QTimer::timeout, [pid] {
            if (kill(pid, 0) < 0)
                QCoreApplication::quit();
        });
        fallback.start(2000);
    }
    auto failed = [&] {
        if (uptime.elapsed() > 30000)
            delay = 250;
        qWarning() << "Panel stopped. Restarting in" << delay << "ms";
        restart.start(delay);
        delay = qMin(delay * 2, 30000);
    };
    QObject::connect(&panel, &QProcess::finished, &app, [&](int code, QProcess::ExitStatus status) {
        if (status == QProcess::NormalExit && code == 75) {
            delay = 250;
            restart.start(0);
        } else
            failed();
    });
    QObject::connect(&panel, &QProcess::errorOccurred, &app, [&](QProcess::ProcessError e) {
        if (e == QProcess::FailedToStart)
            failed();
    });
    QObject::connect(&panel, &QProcess::started, &app, [&] { login = false; });
    QObject::connect(&restart, &QTimer::timeout, &app, [&] {
        if (kill(pid, 0) < 0) {
            app.quit();
            return;
        }
        uptime.start();
        L args{"panel"};
        if (login)
            args << "--login";
        panel.start(app.applicationFilePath(), args);
    });
    restart.start(0);
    int status = app.exec();
    restart.stop();
    panel.disconnect(&app);
    if (panel.state() != QProcess::NotRunning) {
        panel.terminate();
        if (!panel.waitForFinished(800)) {
            panel.kill();
            panel.waitForFinished(500);
        }
    }
    if (fd >= 0)
        close(fd);
    return status;
}
#include "../session/compositor.inc"
int main(int argc, char **argv) {
    if (argc > 2 && !strcmp(argv[1], "supervise-compositor"))
        return superviseCompositor(argv + 2);
    if (argc > 1 && !strcmp(argv[1], "panel"))
        qunsetenv("QT_WAYLAND_RECONNECT");
    S mode = argc > 1 ? argv[1] : "settings";
    if (mode == "diagnostics") {
        QCoreApplication app(argc, argv);
        extern int printDiagnostics();
        return printDiagnostics();
    }
    if (mode == "dump-menu") {
        QCoreApplication app(argc, argv);
        auto layout = argc > 2 ? QJsonDocument::fromJson(readFile(argv[2])).array() : QJsonValue();
        QTextStream(stdout) << QJsonDocument(applicationMenu(layout)).toJson();
        return 0;
    }
    if (mode == "mixer") {
        QCoreApplication app(argc, argv);
        return QProcess::startDetached(app.applicationDirPath() + "/neonbox-mixer", {}) ? 0 : 1;
    }
    if (mode == "media" && argc > 2) {
        QCoreApplication app(argc, argv);
        return mediaControl(argv[2]);
    }
    if (mode == "check-power") {
        QCoreApplication app(argc, argv);
        if (!home().startsWith("/tmp/") || !QFile::exists(home() + "/.neonbox-test") ||
            qEnvironmentVariableIsEmpty("DBUS_SESSION_BUS_ADDRESS") ||
            qgetenv("DBUS_SESSION_BUS_ADDRESS") != qgetenv("DBUS_SYSTEM_BUS_ADDRESS"))
            return 2;
        QScopedPointer<QObject> power(startPowerManager());
        return app.exec();
    }
    if (mode == "supervise-panel") {
        QCoreApplication app(argc, argv);
        return supervisePanel(app);
    }
    if (mode == "gtk-helper") {
        L args;
        for (int i = 2; i < argc; i++)
            args << argv[i];
        return gtkHelper(args);
    }
    if (mode == "tab" && argc > 2) {
        int n = S(argv[2]).toInt();
        if (n)
            sendCmd("tab", 0, n);
        return n ? 0 : 2;
    }
    if (mode == "launch" && argc > 2) {
        QCoreApplication app(argc, argv);
        launch(argv[2]);
        return 0;
    }
    if (words("mark join next previous detach menu").contains(mode)) {
        sendCmd(mode);
        return 0;
    }
    if (mode == "outputs") {
        QCoreApplication app(argc, argv);
        return outputReport(app.arguments().contains("--verify-headless"));
    }
    if (mode == "restore-displays") {
        QCoreApplication app(argc, argv);
        return restoreDisplays();
    }
    if (words("remote setbg setroot").contains(mode)) {
        QCoreApplication app(argc, argv);
        return utility(mode, app.arguments().mid(2));
    }
    ThemeEnvironment environment;
    QApplication app(argc, argv);
    if (mode == "panel" && qEnvironmentVariableIsSet("NEONBOX_DISPLAY"))
        qputenv("QT_WAYLAND_RECONNECT", "1");
    environment.restore();
    if (mode == "check-resources") {
        if (!QImageReader::supportedImageFormats().contains("svg")) {
            qWarning() << "Missing Qt SVG image format plugin";
            return 1;
        }
        QIcon::setThemeName("neonbox-missing-theme");
        QIcon::setThemeSearchPaths({QCoreApplication::applicationDirPath()});
        QIcon::setFallbackThemeName("neonbox-missing-fallback");
        for (auto name : {"network-wireless", "bluetooth-active", "drive-removable-media", "audio-volume-high"})
            if (QIcon::fromTheme(name).pixmap(24, 24).isNull())
                return 1;
        return QFontDatabase::families().contains("DejaVu Sans") ? 0 : 1;
    }
    app.setApplicationName("NeonBox");
    app.setDesktopFileName("org.neonlightning.neonbox." + mode);
    QIcon::setFallbackThemeName("Adwaita");
    if (QIcon::themeName().isEmpty())
        QIcon::setThemeName("Adwaita");
    L args = app.arguments().mid(2);
    if (mode == "open")
        return openLocation(args.value(0, home()));
    if (mode == "terminal")
        return openTerminal();
    if (mode == "flux")
        return fluxCommand(args);
    if (mode == "rename-window" && args.value(0).toInt() > 0) {
        bool ok = false;
        auto title = QInputDialog::getText(nullptr, "Rename window", "Title (blank restores original)",
                                           QLineEdit::Normal, {}, &ok);
        if (ok) {
            if (title.toUtf8().size() > 500)
                return QMessageBox::warning(nullptr, "Rename window", "Title is too long."), 1;
            sendCmd("title:" + S::fromLatin1(title.toUtf8().toBase64()), args[0].toInt());
        }
        return 0;
    }
    if (mode == "menus")
        return manageMenu();
    if (mode == "network")
        return networkWindow(args.contains("--links"), args.contains("--check"));
    if (mode == "control")
        return controlCenter(args.value(0));
    if (words("run pager clock autostart update-configs").contains(mode))
        return utility(mode, args);
    if (mode == "apply-style" || mode == "apply-menu-style") {
        S path = S::fromUtf8(QByteArray::fromBase64(args.value(0).toLatin1(), QByteArray::Base64UrlEncoding));
        if ((mode == "apply-style" && !installedStyles().contains(path)) ||
            !QFileInfo(pathFor(path)).isFile())
            return 2;
        auto config = cfg();
        config["style"] = path;
        if (!writeFile(root() + "settings.json", QJsonDocument(config).toJson()))
            return 1;
        refreshDesktopStyle(config);
        return 0;
    }
    if (mode == "magnify") {
        extern int magnifyDesktop();
        return magnifyDesktop();
    }
    if (mode == "capture")
        return captureCommand(args);
    if (mode == "screenshot")
        return screenshot();
    if (mode == "clipboard")
        return clipboardDialog();
    if (mode == "access-portal")
        return accessPortal();
    if (mode == "notify-server")
        return notificationServer();
    if (mode == "notifications")
        return notificationCenter();
    if (mode == "displays")
        return displayLayout();
    if (mode == "lock") {
        if (!lockSession()) {
            QMessageBox::warning(nullptr, "NeonBox", "The screen locker did not confirm that the session is locked.");
            return 1;
        }
        return 0;
    }
    if (mode == "check-extensions" && home().startsWith("/tmp/") &&
        qEnvironmentVariable("XDG_DATA_HOME") == home() + "/.local/share" &&
        qEnvironmentVariable("XDG_CONFIG_HOME") == home() + "/.config" &&
        QFile::exists(home() + "/.neonbox-test")) {
        extern int extensionChecks();
        return extensionChecks();
    }
    if (mode == "check-devices" && home().startsWith("/tmp/") &&
        QFile::exists(home() + "/.neonbox-test") && qEnvironmentVariable("WLR_BACKENDS") == "headless")
        return deviceChecks();
    if (mode == "check-editors" || mode == "check-menu") {
        if (!home().startsWith("/tmp/") || qEnvironmentVariable("GSETTINGS_BACKEND") != "memory" ||
            !QFile::exists(home() + "/.neonbox-test"))
            return 2;
        if (mode == "check-menu") {
            managerChecks();
            return 0;
        }
        trayCheck();
        loginDiscoveryCheck();
        monitorChecks();
        integrationChecks();
        managerChecks();
        editorChecks();
        settingsCheck();
        return 0;
    }
    if (mode == "generate") {
        generate(cfg());
        profiles();
        return 0;
    }
    if (mode == "replace-compositor" && args.isEmpty()) {
        if (qgetenv("NEONBOX_DISPLAY").isEmpty() || qgetenv("NEONBOX_DISPLAY") != qgetenv("WAYLAND_DISPLAY")) {
            QMessageBox::warning(nullptr, "NeonBox", "This session has no persistent Wayland listener.");
            return 1;
        }
        if (QMessageBox::warning(nullptr, "Replace NeonBox compositor?",
                "Save your work first. Applications without Wayland reconnect support will close, "
                "including XWayland clients. Window positions and groups may change. Continue?",
                QMessageBox::Yes | QMessageBox::Cancel, QMessageBox::Cancel) != QMessageBox::Yes)
            return 0;
        generate(cfg());
        return sendCmd("replace-compositor") ? 0 : 1;
    }
    if (mode == "restart") {
        if (!args.isEmpty())
            return 2;
        const auto pid = readFile(root() + "panel.pid").trimmed().toLongLong();
        if (pid <= 1)
            return 1;
        generate(cfg());
        reloadCompositor();
        return writeFile(root() + "refresh", "restart:" + QByteArray::number(pid) + ":" + uid().toUtf8()) ? 0 : 1;
    }
    if (mode == "refresh") {
        menu();
        reload();
        return 0;
    }
    if (mode == "panel") {
        app.setQuitOnLastWindowClosed(false);
        if (args.contains("--login")) {
            QFile::remove(root() + "display-live.json");
            restoreDisplays(true);
        }
        panel();
        if (args.contains("--login") && !qEnvironmentVariableIsSet("NEONBOX_REPLACED"))
            run(exe(), {"autostart", "--login"});
    } else if (mode == "settings")
        settings(args);
    else if (mode == "test") {
        for (auto k : installedStyles()) {
            Theme t(k);
            if (t.preview(cfg()).isNull())
                return 2;
        }
        qInfo() << "Rendered" << installedStyles().size() << "styles";
        return 0;
    } else
        editor(app.arguments().mid(1));
    return app.exec();
}
