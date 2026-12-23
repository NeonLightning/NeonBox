#include "../common/ui.h"
#include <gio/gdesktopappinfo.h>
#include <unistd.h>

namespace {
using Desktop = std::unique_ptr<GDesktopAppInfo, decltype(&g_object_unref)>;
Desktop desktop(S id) {
    if (id.startsWith("file:/")) id = QUrl(id).toLocalFile();
    return Desktop(id.isEmpty()         ? nullptr
                   : id.startsWith('/') ? g_desktop_app_info_new_from_filename(id.toUtf8())
                                        : g_desktop_app_info_new(id.toUtf8()),
                   g_object_unref);
}
S expandHome(S s) {
    if (s == "~")
        return home();
    return s.startsWith("~/") ? home() + s.mid(1) : s;
}
bool arguments(S text, L &result) {
    if (text.trimmed().isEmpty())
        return true;
    char **argv = nullptr;
    if (!g_shell_parse_argv(text.toUtf8(), nullptr, &argv, nullptr))
        return false;
    for (int i = 0; argv[i]; i++)
        result << S::fromUtf8(argv[i]);
    g_strfreev(argv);
    return true;
}
struct Entry {
    S id, name, command, switches, folder;
    bool enabled = true;
    bool discovered = false;
    explicit Entry(QJsonValue v = {}) {
        auto o = v.toObject();
        id = o["id"].toString(v.toString());
        name = o["name"].toString();
        command = o["command"].toString();
        switches = o["switches"].toString();
        folder = o["folder"].toString();
        enabled = o["enabled"].toBool(true);
        if (auto app = desktop(id)) {
            if (name.isEmpty())
                name = g_app_info_get_display_name(G_APP_INFO(app.get()));
            command = g_app_info_get_commandline(G_APP_INFO(app.get()));
        }
        if (name.isEmpty())
            name = QFileInfo(id.isEmpty() ? command : id).fileName();
    }
    J json() const {
        return {{"id", id},
                {"name", name},
                {"command", id.isEmpty() ? command : S()},
                {"switches", switches},
                {"folder", folder},
                {"enabled", enabled}};
    }
    S validate() const {
        L args;
        if (!arguments(switches, args))
            return "Check quotation marks in Switches.";
        if (!folder.isEmpty() &&
            (!QDir::isAbsolutePath(expandHome(folder)) || !QDir(expandHome(folder)).exists()))
            return "Choose an existing starting folder.";
        if (id.isEmpty() &&
            (command.isEmpty() || QStandardPaths::findExecutable(expandHome(command)).isEmpty()))
            return "Enter an executable name or path. Put its arguments in Switches.";
        return {};
    }
    bool start() const {
        L args;
        if (!validate().isEmpty() || !arguments(switches, args))
            return false;
        if (id.isEmpty()) {
            QProcess process;
            process.setProgram(expandHome(command));
            process.setArguments(args);
            process.setWorkingDirectory(folder.isEmpty() ? home() : expandHome(folder));
            return process.startDetached();
        }
        auto app = desktop(id);
        if (!app)
            return false;
        if (!args.isEmpty() || !folder.isEmpty()) {
            // Keep field codes, terminal and startup behavior from the desktop entry.
            // Apply overrides in memory without changing the installed launcher.
            std::unique_ptr<GKeyFile, decltype(&g_key_file_unref)> file(g_key_file_new(), g_key_file_unref);
            if (!g_key_file_load_from_file(file.get(), g_desktop_app_info_get_filename(app.get()),
                                           G_KEY_FILE_NONE, nullptr) ||
                command.isEmpty())
                return false;
            S exec = command;
            for (auto arg : args) {
                auto escaped = g_shell_quote(arg.replace("%", "%%").toUtf8());
                exec += " " + S::fromUtf8(escaped);
                g_free(escaped);
            }
            g_key_file_set_string(file.get(), "Desktop Entry", "Exec", exec.toUtf8());
            if (!folder.isEmpty())
                g_key_file_set_string(file.get(), "Desktop Entry", "Path", expandHome(folder).toUtf8());
            g_key_file_set_boolean(file.get(), "Desktop Entry", "DBusActivatable", false);
            app.reset(g_desktop_app_info_new_from_keyfile(file.get()));
            if (!app)
                return false;
        }
        return g_app_info_launch(G_APP_INFO(app.get()), nullptr, nullptr, nullptr);
    }
};
struct Source {
    S name, path, state;
    bool eligible = false;
};
QList<Source> scanDesktopFiles() {
    QList<Source> result;
    QSet<S> seen;
    QSet<S> managed;
    for (auto command : sessionPrograms())
        managed.insert(QStandardPaths::findExecutable(command.first()));
    for (S folder : QStandardPaths::standardLocations(QStandardPaths::GenericConfigLocation)) {
        QDir dir(folder + "/autostart");
        for (S id : dir.entryList({"*.desktop"}, QDir::Files)) {
            S path = dir.filePath(id);
            auto info = desktop(path);
            Source src{info ? S(g_app_info_get_display_name(G_APP_INFO(info.get()))) : id, path, {}};
            if (seen.contains(id))
                src.state = "Overridden";
            else if (!info)
                src.state = "Unavailable";
            else if (g_desktop_app_info_get_is_hidden(info.get()))
                src.state = "Hidden";
            else if (g_desktop_app_info_has_key(info.get(), "X-GNOME-Autostart-enabled") &&
                     !g_desktop_app_info_get_boolean(info.get(), "X-GNOME-Autostart-enabled"))
                src.state = "Disabled";
            else if (!g_desktop_app_info_get_show_in(info.get(), nullptr))
                src.state = "Other desktop";
            else {
                auto program =
                    QStandardPaths::findExecutable(g_app_info_get_executable(G_APP_INFO(info.get())));
                if (!program.isEmpty() && managed.contains(program))
                    src.state = "Session";
                else
                    src.eligible = true;
            }
            seen.insert(id);
            result << src;
        }
    }
    return result;
}
// Explicit entries, including disabled overrides, take precedence over discovery.
QList<Entry> loginEntries() {
    QList<Entry> entries;
    const auto sources = scanDesktopFiles();
    QSet<S> paths, ids, eligible;
    for (const auto &src : sources)
        if (src.eligible)
            eligible.insert(src.path);
    for (auto value : QJsonDocument::fromJson(readFile(root() + "autostart.json")).array()) {
        Entry entry(value);
        if (entry.id.startsWith('/')) {
            if (!eligible.contains(entry.id))
                continue;
            paths.insert(entry.id);
        } else if (!entry.id.isEmpty())
            ids.insert(entry.id);
        entries << entry;
    }
    for (const auto &src : sources) {
        if (!src.eligible || paths.contains(src.path) || ids.contains(QFileInfo(src.path).fileName()))
            continue;
        // Isolated nested desktops must not launch the host's system startup services.
        if (qEnvironmentVariableIsSet("WLR_BACKENDS") &&
            qEnvironmentVariableIsEmpty("XDG_CONFIG_DIRS") &&
            !src.path.startsWith(NeonPaths::config() + "/autostart/"))
            continue;
        entries << Entry(QJsonValue(src.path));
    }
    return entries;
}
L systemctl(L args, bool &ok) {
    QProcess process;
    auto env = QProcessEnvironment::systemEnvironment();
    env.insert("LC_ALL", "C");
    env.insert("SYSTEMD_COLORS", "0");
    process.setProcessEnvironment(env);
    process.start("systemctl", L{"--user", "--plain", "--no-pager", "--no-legend"} + args);
    if (!process.waitForFinished(1500) || process.exitCode() != 0) {
        ok = false;
        if (process.state() != QProcess::NotRunning) {
            process.kill();
            process.waitForFinished();
        }
        return {};
    }
    return S::fromUtf8(process.readAllStandardOutput()).split('\n', Qt::SkipEmptyParts);
}
bool editEntry(QWidget *parent, Entry &item) {
    QDialog dlg(parent);
    dlg.setWindowTitle("Login application");
    dlg.resize(580, 190);
    QFormLayout form(&dlg);
    QLineEdit name(item.name), command(item.command), switches(item.switches), folder(item.folder);
    command.setPlaceholderText("Executable name or path");
    command.setReadOnly(!item.id.isEmpty());
    switches.setPlaceholderText("--option \"value with spaces\"");
    folder.setPlaceholderText(item.id.isEmpty() ? home() : "Use the application default");
    form.addRow("Name", &name);
    auto execRow = new QHBoxLayout;
    execRow->addWidget(&command, 1);
    if (item.id.isEmpty())
        push(execRow, "Browse…", [&] {
            S path = QFileDialog::getOpenFileName(&dlg, "Choose executable");
            if (!path.isEmpty())
                command.setText(path);
        });
    form.addRow("Command", execRow);
    form.addRow("Switches", &switches);
    auto dirRow = new QHBoxLayout;
    dirRow->addWidget(&folder, 1);
    push(dirRow, "Browse…", [&] {
        S path = QFileDialog::getExistingDirectory(&dlg, "Starting folder", expandHome(folder.text()));
        if (!path.isEmpty())
            folder.setText(path);
    });
    form.addRow("Starting folder", dirRow);
    QDialogButtonBox buttons(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    form.addRow(&buttons);
    QObject::connect(&buttons, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
    QObject::connect(&buttons, &QDialogButtonBox::accepted, &dlg, [&] {
        auto next = item;
        next.command = command.text().trimmed();
        next.name = name.text().trimmed();
        if (next.name.isEmpty())
            next.name = QFileInfo(next.command).fileName();
        next.switches = switches.text().trimmed();
        next.folder = folder.text().trimmed();
        S error = next.validate();
        if (!error.isEmpty())
            return warn(&dlg, error);
        item = next;
        dlg.accept();
    });
    if (item.id.isEmpty())
        command.setFocus();
    else
        switches.setFocus();
    return dlg.exec() == QDialog::Accepted;
}
class LoginWindow : public QDialog {
    S path = root() + "autostart.json";
    QByteArray original = readFile(path);
    QList<Entry> entries;
    QTreeWidget *tree = new QTreeWidget;
    QLineEdit *search = new QLineEdit;
    QLabel *status = new QLabel;
    QPushButton *edit, *remove, *toggle;
    bool dirty = false;
    QTreeWidgetItem *section(S label, bool expanded = true) {
        auto item = new QTreeWidgetItem(tree, {label});
        item->setFirstColumnSpanned(true);
        auto f = item->font(0);
        f.setBold(true);
        item->setFont(0, f);
        item->setExpanded(expanded);
        return item;
    }
    QTreeWidgetItem *row(QTreeWidgetItem *group, S name, S state, S detail, int index = -1) {
        auto item = new QTreeWidgetItem(group, {name, state, detail});
        item->setData(0, Qt::UserRole, index);
        item->setToolTip(0, Qt::convertFromPlainText(name + "\n" + detail));
        item->setToolTip(2, Qt::convertFromPlainText(detail));
        if (index >= 0)
            item->setCheckState(0, entries[index].enabled ? Qt::Checked : Qt::Unchecked);
        return item;
    }
    int current() {
        auto item = tree->currentItem();
        return item && item->parent() ? item->data(0, Qt::UserRole).toInt() : -1;
    }
    void selection() {
        int i = current();
        edit->setEnabled(i >= 0);
        remove->setEnabled(i >= 0 &&
                           (!entries[i].id.startsWith('/') || tree->currentItem()->text(1) == "Unavailable"));
        toggle->setEnabled(i >= 0 && tree->currentItem()->flags().testFlag(Qt::ItemIsUserCheckable));
        toggle->setText(i >= 0 && entries[i].enabled ? "Disable" : "Enable");
    }
    void filter() {
        S term = search->text().trimmed();
        for (int i = 0; i < tree->topLevelItemCount(); ++i) {
            auto group = tree->topLevelItem(i);
            int shown = 0;
            for (int j = 0; j < group->childCount(); ++j) {
                auto item = group->child(j);
                bool match = (item->text(0) + " " + item->text(1) + " " + item->text(2))
                                 .contains(term, Qt::CaseInsensitive);
                item->setHidden(!match);
                if (match)
                    ++shown;
            }
            group->setHidden(!shown);
            if (!term.isEmpty() && shown)
                group->setExpanded(true);
        }
    }
    void services() {
        auto bus = QDBusConnection::sessionBus().interface();
        if (!bus || !bus->isServiceRegistered("org.freedesktop.systemd1").value() ||
            QStandardPaths::findExecutable("systemctl").isEmpty()) {
            if (!bus) return;
            auto names = bus->registeredServiceNames().value();
            QDBusReply<L> available = bus->call("ListActivatableNames");
            names += available.value();
            names.removeDuplicates();
            names.sort(Qt::CaseInsensitive);
            auto group = section("Session services · D-Bus (may start on demand)", false);
            auto running = bus->registeredServiceNames().value();
            for (const auto &name : names)
                if (!name.startsWith(':'))
                    row(group, name, running.contains(name) ? "Running" : "On demand", "Session bus");
            return;
        }
        bool ok = true;
        auto deps = systemctl({"list-dependencies", "--all", "default.target"}, ok);
        if (!ok) {
            row(section("User services"), "User service manager unavailable", "Unknown", "systemctl --user");
            return;
        }
        auto targets = systemctl({"list-units", "--type=target", "--state=active"}, ok);
        for (auto target : targets) {
            auto unit = target.simplified().section(' ', 0, 0);
            if (unit.contains("session") || unit.contains("autostart"))
                deps += systemctl({"list-dependencies", "--all", unit}, ok);
        }
        const S types = "--type=service,socket,timer,path";
        auto units = systemctl({"list-units", "--all", types}, ok);
        auto enabled = systemctl({"list-unit-files", "--state=enabled,enabled-runtime", types}, ok);
        QMap<S, S> state, description;
        QSet<S> startup, other;
        for (S unit : deps) {
            unit = unit.trimmed();
            if (words("service timer socket path").contains(unit.section('.', -1)))
                startup.insert(unit);
        }
        for (S info : units) {
            auto f = info.simplified().split(' ');
            if (f.size() < 4)
                continue;
            state[f[0]] = f[1] == "not-found" ? "Missing" : f[2];
            description[f[0]] = f.mid(4).join(' ');
            if (f[2] == "active" || f[2] == "failed")
                other.insert(f[0]);
        }
        for (S line : enabled)
            other.insert(line.simplified().section(' ', 0, 0));
        other.subtract(startup);
        auto add = [&](S label, QSet<S> names, bool expand) {
            auto group = section(label, expand);
            auto sorted = names.values();
            sorted.sort(Qt::CaseInsensitive);
            for (S id : sorted)
                row(group, id, state.value(id, "Enabled"), description.value(id, id));
        };
        add("User login dependencies · systemd", startup, true);
        add("Other active or enabled user units · startup depends on their target", other, false);
        if (!ok)
            status->setText("Some user service details were unavailable.");
    }
    void refresh(int selected = -1) {
        QSignalBlocker block(tree);
        tree->clear();
        // Re-scan unselected XDG entries so deleted or replaced files do not linger.
        for (int i = entries.size() - 1; i >= 0; --i) {
            const auto &item = entries[i];
            if (item.discovered) {
                entries.removeAt(i);
                if (selected > i)
                    --selected;
                else if (selected == i)
                    selected = -1;
            }
        }
        status->setText("Check applications to start at sign-in. Session and service rows are read-only.");
        auto sources = scanDesktopFiles();
        QSet<S> available;
        auto personal = section("Your login applications");
        auto desktopGroup = section("Desktop startup files · XDG");
        auto inactive = section("Other desktops and unavailable startup files", false);
        auto session = section("Session programs and scripts");
        for (auto src : sources) {
            if (!src.eligible) {
                if (src.state != "Session")
                    row(inactive, src.name, src.state, src.path);
                continue;
            }
            available.insert(src.path);
            bool found = false;
            for (auto &item : entries)
                if (item.id == src.path || item.id == QFileInfo(src.path).fileName())
                    found = true;
            if (!found) {
                Entry e{QJsonValue(src.path)};
                e.enabled = true;
                e.discovered = true;
                entries << e;
            }
        }
        for (int i = 0; i < entries.size(); ++i) {
            auto &entry = entries[i];
            bool xdg = entry.id.startsWith('/');
            bool missing = xdg ? !available.contains(entry.id) : (!entry.id.isEmpty() && !desktop(entry.id));
            S detail = (entry.command + " " + entry.switches).trimmed();
            if (!entry.folder.isEmpty())
                detail += "   ·   " + entry.folder;
            if (xdg)
                detail += "   ·   " + entry.id;
            auto item = row(xdg && !missing ? desktopGroup : personal, entry.name,
                            missing         ? "Unavailable"
                            : entry.enabled ? "Enabled"
                                            : "Off",
                            detail, i);
            if (missing)
                item->setFlags(item->flags() & ~Qt::ItemIsUserCheckable);
            if (selected == i)
                tree->setCurrentItem(item);
        }
        for (const auto &cmd : sessionPrograms())
            row(session, QFileInfo(cmd.first()).fileName(), "At login", cmd.join(' '));
        for (auto pid : {qgetenv("LABWC_PID"), readFile(root() + "panel.pid").trimmed()}) {
            if (pid.toInt() <= 1)
                continue;
            S file = QFileInfo("/proc/" + pid + "/exe").symLinkTarget();
            if (file.endsWith(" (deleted)"))
                file.chop(10);
            if (!file.isEmpty())
                row(session, QFileInfo(file).fileName(), "Running", file);
        }
        if (QFileInfo(base() + "/native/session").isFile())
            row(session, "Session launcher", "At login", base() + "/native/session");
        if (QFileInfo(root() + "autostart").isFile())
            row(session, "Session script", "Login", root() + "autostart");
        services();
        filter();
        selection();
    }
    void change(int index, Entry entry) {
        if (!editEntry(this, entry))
            return;
        entry.discovered = false;
        if (index < 0) {
            index = entries.size();
            entries << entry;
        } else
            entries[index] = entry;
        dirty = true;
        search->clear();
        refresh(index);
    }
    void menu() {
        QMenu menu(this);
        fillApplicationMenu(
            &menu, cfg()["menuLayout"], [this](App app) { change(-1, Entry(QJsonValue(app.id))); },
            "org.neonlightning.neonbox.autostart.desktop");
        menu.exec(QCursor::pos());
    }
    void saveChanges() {
        if (original != readFile(path) &&
            !confirm(this, "Login applications changed elsewhere. Replace those changes?"))
            return;
        A chosen;
        for (auto &item : entries) {
            if (item.discovered)
                continue;
            chosen << item.json();
        }
        if (!writeFile(path, QJsonDocument(chosen).toJson()))
            return warn(this, "Unable to save login applications.");
        accept();
    }
    void reject() override {
        if (!dirty || confirm(this, "Discard unsaved login changes?"))
            QDialog::reject();
    }

  public:
    LoginWindow() {
        for (auto v : QJsonDocument::fromJson(original).array())
            entries << Entry(v);
        setWindowTitle("NeonBox Autostart");
        resize(880, 590);
        auto p = new QVBoxLayout(this);
        auto r = line(p);
        push(r, "Add from menu…", [this] { menu(); });
        push(r, "Add command…", [this] { change(-1, Entry()); });
        toggle = push(r, "Enable", [this] {
            if (current() < 0)
                return;
            auto item = tree->currentItem();
            item->setCheckState(0, item->checkState(0) == Qt::Checked ? Qt::Unchecked : Qt::Checked);
        });
        edit = push(r, "Edit…", [this] {
            if (current() >= 0)
                change(current(), entries[current()]);
        });
        remove = push(r, "Remove", [this] {
            int i = current();
            if (i < 0)
                return;
            entries.removeAt(i);
            dirty = true;
            refresh();
        });
        search->setPlaceholderText("Find a startup item");
        search->setClearButtonEnabled(true);
        r->addWidget(search, 1);
        push(r, "Refresh", [this] {
            if (!dirty) {
                original = readFile(path);
                entries.clear();
                for (auto v : QJsonDocument::fromJson(original).array())
                    entries << Entry(v);
            }
            refresh();
        });
        tree->setHeaderLabels({"Application or unit", "State", "Command or source"});
        tree->setColumnWidth(0, 310);
        tree->setColumnWidth(1, 135);
        tree->setAlternatingRowColors(true);
        p->addWidget(tree, 1);
        connect(search, &QLineEdit::textChanged, this, [this] { filter(); });
        connect(tree, &QTreeWidget::itemSelectionChanged, this, [this] { selection(); });
        connect(tree, &QTreeWidget::itemDoubleClicked, this, [this](auto *item, int) {
            if (item->parent() && current() >= 0)
                edit->click();
        });
        connect(tree, &QTreeWidget::itemChanged, this, [this](QTreeWidgetItem *item, int col) {
            if (col != 0 || !item->parent())
                return;
            int i = item->data(0, Qt::UserRole).toInt();
            if (i < 0)
                return;
            entries[i].discovered = false;
            entries[i].enabled = item->checkState(0) == Qt::Checked;
            item->setText(1, entries[i].enabled ? "Enabled" : "Off");
            selection();
            dirty = true;
        });
        r = line(p);
        r->addWidget(status, 1);
        push(r, "Cancel", [this] { reject(); });
        push(r, "Save", [this] { saveChanges(); })->setDefault(true);
        refresh();
    }
};
} // namespace
// Save only installed application IDs. Never replay a window title, argv,
// shell command or user-supplied desktop file path from a previous session.
static S sessionPath(bool manual) {
    return NeonPaths::state() + "/neonbox/" + (manual ? "saved.json" : "previous.json");
}
static bool restorable(S id) {
    return id.endsWith(".desktop") && !id.contains('/') && !id.startsWith("org.neonlightning.neonbox.");
}
namespace {
struct SessionWindow {
    int id, group, rank;
    S app;
    bool active;
    J placement;
};
QList<SessionWindow> sessionWindows(const QByteArray &snapshot) {
    static QHash<S, S> ids;
    QList<SessionWindow> windows;
    QMap<int, int> ranks;
    QMap<int, J> placement;
    QSet<int> children;
    for (const auto &row : snapshot.split('\n')) {
        auto f = row.split(' ');
        if (f.size() == 2 && f[0] == "C")
            children.insert(f[1].toInt());
        if (f.size() == 10 && f[0] == "S")
            placement[f[1].toInt()] = {{"workspace", f[2].toInt()},
                                       {"output", S::fromUtf8(f[3])},
                                       {"identity", double(f[4].toUInt())},
                                       {"x", f[5].toInt()},
                                       {"y", f[6].toInt()},
                                       {"width", f[7].toInt()},
                                       {"height", f[8].toInt()},
                                       {"state", f[9].toInt()}};
        if (f.size() == 3 && f[0] == "T")
            ranks.insert(f[1].toInt(), f[2].toInt());
        if (f.size() != 9 || (f[0] != "W" && f[0] != "O"))
            continue;
        S name = S::fromUtf8(QByteArray::fromBase64(f[7]));
        if (name.isEmpty() || name.contains('/') || name.startsWith("org.neonlightning.neonbox."))
            continue;
        if (!ids.contains(name)) {
            if (ids.size() > 1024)
                ids.clear();
            ids.insert(name, appId(name));
        }
        auto app = ids.value(name);
        if (restorable(app))
            windows.append({f[1].toInt(), f[5].toInt(), 0, app, f[2] == "1", {}});
    }
    windows.removeIf([&](const SessionWindow &w) { return children.contains(w.id); });
    for (auto &w : windows) {
        w.rank = ranks.value(w.id, w.id);
        w.placement = placement.value(w.id);
        w.placement["app"] = w.app;
    }
    return windows;
}
} // namespace
J sessionState(const QByteArray &snapshot) {
    QSet<S> seen;
    QMap<int, QMap<int, SessionWindow>> groups;
    QMap<int, int> selected;
    auto windows = sessionWindows(snapshot);
    for (auto w : windows) {
        seen.insert(w.app);
        if (!w.group)
            continue;
        // The compositor reports windows from front to back. The front
        // member is still selected when focus belongs to a different app.
        if (w.active || !selected.contains(w.group))
            selected[w.group] = w.id;
        groups[w.group][w.rank] = w;
    }
    L apps = seen.values();
    apps.sort();
    A saved, placements;
    QSet<int> grouped;
    for (auto group : groups) {
        if (group.size() < 2)
            continue;
        A tabs;
        int active = 0;
        for (auto w : group) {
            if (w.id == selected[w.group])
                active = tabs.size();
            tabs.append(w.app);
            grouped.insert(w.id);
            placements.append(w.placement);
        }
        saved.append(J{{"tabs", tabs}, {"selected", active}});
    }
    // Group members consume instances first, in the same order as "tabs".
    std::sort(windows.begin(), windows.end(),
              [](const SessionWindow &a, const SessionWindow &b) { return a.id < b.id; });
    for (const auto &w : windows)
        if (!grouped.contains(w.id))
            placements.append(w.placement);
    return {{"apps", A::fromStringList(apps)}, {"groups", saved}, {"windows", placements}};
}
static S recoveryPath() {
    return NeonPaths::state() + "/neonbox/recovery.json";
}
bool saveSession(const J &state, bool manual) {
    auto path = sessionPath(manual);
    auto bytes = QJsonDocument(state).toJson();
    const auto previous = readFile(path);
    if (previous == bytes)
        return true;
    // A compositor shutdown can deliver an empty inventory before it exits.
    // Keep the last useful state separate from voluntary saves.
    if (!manual && state["apps"].toArray().isEmpty() &&
        !QJsonDocument::fromJson(previous).object()["apps"].toArray().isEmpty() &&
        !writeFile(recoveryPath(), previous))
        return false;
    return writeFile(path, bytes);
}
J savedSession(bool manual) {
    auto doc = QJsonDocument::fromJson(readFile(sessionPath(manual)));
    return doc.isArray() ? J{{"apps", doc.array()}} : doc.object();
}
J restoreSession(bool manual, const QByteArray &raw) {
    if (!raw.startsWith("D "))
        return {};
    J state = savedSession(manual);
    bool recovered = false;
    if (!manual && qEnvironmentVariableIntValue("NEONBOX_INTERRUPTED") == 1 &&
        state["apps"].toArray().isEmpty()) {
        auto snapshot = QJsonDocument::fromJson(readFile(recoveryPath())).object();
        if (!snapshot["apps"].toArray().isEmpty()) {
            state = snapshot;
            recovered = true;
            qInfo() << "Restoring last nonempty session after interrupted login";
        }
    }
    auto pending = NeonPaths::state() + "/neonbox/restore-once.json";
    if (!manual && QFile::exists(pending)) {
        auto doc = QJsonDocument::fromJson(readFile(pending));
        if (doc.isArray() || doc.isObject()) {
            state = doc.isArray() ? J{{"apps", doc.array()}} : doc.object();
            recovered = true;
        } else {
            QFile::remove(pending);
        }
    }
    // A second crash can happen while clients are still starting. Commit the
    // complete target before consuming either one-shot recovery file.
    if (recovered) {
        if (writeFile(sessionPath(false), QJsonDocument(state).toJson())) {
            QFile::remove(pending);
            QFile::remove(recoveryPath());
        } else {
            qWarning() << "Cannot checkpoint restored session. Retaining recovery data.";
        }
    }
    auto live = sessionState(raw);
    L skip = list(live["apps"]);
    QMap<S, int> existing;
    for (QJsonValue w : live["windows"].toArray())
        ++existing[w["app"].toString()];
    L apps = list(state["apps"]);
    apps.removeDuplicates();
    for (const Entry &entry : loginEntries()) {
        if (!entry.enabled)
            continue;
        // Prefer the exact launcher. A shared executable (e.g. a browser,
        // interpreter or flatpak) can otherwise suppress an unrelated app.
        S launcher = QFileInfo(entry.id).fileName();
        if (apps.contains(launcher)) {
            skip << launcher;
            continue;
        }
        if (!entry.command.isEmpty()) {
            L args;
            if (arguments(entry.command, args) && !args.isEmpty())
                skip << appId(QFileInfo(args.first()).fileName());
        }
    }
    QMap<S, int> counts;
    for (auto g : state["groups"].toArray())
        for (auto id : list(g.toObject()["tabs"]))
            ++counts[id];
    if (!state["windows"].toArray().isEmpty()) {
        counts.clear();
        for (QJsonValue value : state["windows"].toArray())
            ++counts[value["app"].toString()];
    }
    qInfo() << "Session restore:" << (manual ? "saved" : "previous") << apps.size() << "applications";
    for (auto id : apps) {
        if (!restorable(id))
            continue;
        auto app = desktop(id);
        if (!app || g_desktop_app_info_get_is_hidden(app.get())) {
            qWarning() << "Session launcher unavailable or hidden:" << id;
            continue;
        }
        int count = qBound(1, counts.value(id), 64);
        for (int i = qMax(existing.value(id), skip.contains(id) ? 1 : 0); i < count; i++) {
            if (i && g_strv_contains(g_desktop_app_info_list_actions(app.get()), "new-window"))
                g_desktop_app_info_launch_action(app.get(), "new-window", nullptr);
            else {
                GError *error = nullptr;
                if (!g_app_info_launch(G_APP_INFO(app.get()), nullptr, nullptr, &error))
                    qWarning() << "Cannot reopen" << id << (error ? error->message : "launch failed");
                g_clear_error(&error);
            }
        }
    }
    return apps.isEmpty() ? J{} : state;
}
// Resolve new window IDs only in memory. An application gets a bounded
// startup interval before incomplete groups are reduced to available tabs.
bool regroupSession(const J &state, const QByteArray &snapshot, bool final) {
    QMap<S, QList<int>> available;
    for (auto w : sessionWindows(snapshot))
        available[w.app].append(w.id);
    if (!final)
        for (auto id : list(state["apps"]))
            if (available.value(id).isEmpty())
                return false;
    for (auto &ids : available)
        std::sort(ids.begin(), ids.end());
    struct Action {
        S name;
        int id, arg = 0;
    };
    QList<Action> commands, states;
    auto instances = available;
    for (QJsonValue item : state["windows"].toArray()) {
        auto &ids = instances[item["app"].toString()];
        if (ids.isEmpty()) {
            if (!final)
                return false;
            continue;
        }
        auto id = ids.takeFirst();
        S output = item["output"].toString();
        if (!QRegularExpression("^[A-Za-z0-9_.-]{1,127}$").match(output).hasMatch())
            continue;
        L args{S::number(qBound(0, item["workspace"].toInt(), 4095)),
               S::number(item["identity"].toVariant().toUInt())};
        for (auto key : words("x y width height"))
            args << S::number(qBound(-100000, item[key].toInt(), 100000));
        args << output;
        commands.append({"place:" + args.join(','), id});
        if (int flags = item["state"].toInt() & 31)
            states.append({"windowstate", id, flags});
    }
    for (auto value : state["groups"].toArray()) {
        auto group = value.toObject();
        int index = 0, selected = 0;
        L ids;
        for (auto app : list(group["tabs"])) {
            if (available[app].isEmpty()) {
                if (!final)
                    return false;
            } else {
                if (index == group["selected"].toInt())
                    selected = ids.size();
                ids << S::number(available[app].takeFirst());
            }
            ++index;
        }
        if (ids.size() >= 2)
            commands.append({"regroup:" + ids.join(','), selected});
    }
    commands.append(states);
    // Pace large sessions to avoid filling the compositor datagram queue.
    int delay = 0;
    for (const auto &cmd : commands) {
        QTimer::singleShot(delay, qApp, [cmd] { sendCmd(cmd.name, cmd.id, cmd.arg); });
        delay += 6;
    }
    return true;
}
// Run only the installed, enabled PAM handoff before restored clients. This
// never opens a wallet or requests credentials. Other providers remain lazy.
bool prepareLoginWallet() {
    if (qEnvironmentVariableIsEmpty("PAM_KWALLET5_LOGIN"))
        return false;
    for (const auto &entry : loginEntries()) {
        if (!entry.enabled || QFileInfo(entry.id).fileName() != "pam_kwallet_init.desktop")
            continue;
        L args;
        if (!arguments(entry.command, args) || args.size() != 1 ||
            QFileInfo(args.first()).fileName() != "pam_kwallet_init" ||
            !entry.switches.isEmpty() || !entry.folder.isEmpty())
            continue;
        QProcess helper;
        helper.start(args.first(), {});
        if (helper.waitForFinished(2500) && helper.exitStatus() == QProcess::NormalExit &&
            helper.exitCode() == 0)
            return true;
        qWarning() << "PAM wallet initialization did not finish before login applications";
        return false;
    }
    return false;
}

int autostart(bool login) {
    if (!login) {
        LoginWindow dlg;
        dlg.exec();
        return 0;
    }
    int failed = 0;
    for (const Entry &entry : loginEntries()) {
        if (!entry.enabled)
            continue;
        if (QCoreApplication::arguments().contains("--wallet-ready") &&
            QFileInfo(entry.id).fileName() == "pam_kwallet_init.desktop")
            continue;
        if (!entry.start()) {
            qWarning() << "Could not start" << entry.name;
            ++failed;
        }
    }
    return failed ? 1 : 0;
}

// Only called from check-editors in the isolated test home.
void loginDiscoveryCheck() {
    LoginWindow window;
    auto tree = window.findChild<QTreeWidget *>();
    auto refresh = [&] {
        for (auto button : window.findChildren<QPushButton *>())
            if (button->text() == "Refresh") {
                button->click();
                return;
            }
        qFatal("No autostart refresh action");
    };
    const S id = uid();
    S path = NeonPaths::config() + "/autostart/" + id + ".desktop";
    if (!writeFile(path, ("[Desktop Entry]\nType=Application\nName=" + id + "\nExec=/bin/true\n").toUtf8()))
        qFatal("Cannot create XDG test entry");
    refresh();
    auto matches = [&] { return tree->findItems(id, Qt::MatchExactly | Qt::MatchRecursive); };
    if (matches().size() != 1 || matches().first()->checkState(0) != Qt::Checked)
        qFatal("Autostart did not detect new XDG file");
    QFile::remove(path);
    refresh();
    if (!matches().isEmpty())
        qFatal("Autostart retained a removed XDG file");
    qInfo() << "Automatic startup discovery and refresh passed";
}
