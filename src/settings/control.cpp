#include "../common/auth.h"
#include "control.h"

// Resolve installed tools at launch time. Keep commands and arguments separate.
L systemTool(S role) {
    if (role == "mixer")
        return {QCoreApplication::applicationDirPath() + "/neonbox-mixer"};
    if (role == "nm-connection-editor")
        return {exe(), "network"};
    if (role == "wifi-connect" && !QDBusConnection::systemBus().isConnected())
        return {};
    auto find = [](S name) { return QStandardPaths::findExecutable(name); };
    static const QMap<S, L> choices{
        {"system-config-printer",
         {"system-config-printer", "kcmshell6 kcm_printer_manager", "gnome-control-center printers"}},
        {"gnome-disks", {"gnome-disks", "partitionmanager"}}};
    for (auto option : choices.value(role)) {
        auto args = words(option);
        S program = find(args.first());
        if (program.isEmpty())
            continue;
        if (args.first() == "kcmshell6") {
            bool installed = false;
            for (auto dir : QCoreApplication::libraryPaths())
                for (auto group : {"systemsettings", "systemsettings_qwidgets"})
                    installed |= QFileInfo::exists(dir + "/plasma/kcms/" + group + "/" + args.last() + ".so");
            if (!installed)
                continue;
        }
        args.first() = program;
        return args;
    }
    L tools;
    if (role == "wifi-connect")
        tools = {"nmtui-connect", "nmtui"};
    for (auto tool : tools) {
        if (find(tool).isEmpty())
            continue;
        for (auto term : words("xdg-terminal-exec x-terminal-emulator foot konsole kitty alacritty "
                               "gnome-terminal xfce4-terminal xterm")) {
            auto path = find(term);
            if (path.isEmpty())
                continue;
            if (term == "xdg-terminal-exec" || term == "kitty")
                return {path, find(tool)};
            return {path, term == "gnome-terminal" ? "--" : "-e", find(tool)};
        }
    }
    if (role == "gnome-disks")
        return {exe(), "control", "storage"};
    if (role == "system-config-printer" && QFile::exists("/run/cups/cups.sock")) {
        if (auto cmd = find("gio"); !cmd.isEmpty())
            return {cmd, "open", "http://localhost:631/printers/"};
        if (auto cmd = find("xdg-open"); !cmd.isEmpty())
            return {cmd, "http://localhost:631/printers/"};
    }
    return {};
}
QIcon controlIcon(S name) {
    static const QMap<S, S> fallbacks{
        {"preferences-desktop-default-applications", "preferences-desktop-apps"},
        {"preferences-desktop-filetype", "text-x-generic"},
        {"preferences-system-network", "network-wired"},
        {"preferences-desktop", "user-desktop"},
        {"preferences-system-windows", "focus-windows"},
        {"preferences-desktop-theme", "applications-graphics"},
        {"system-file-manager", "folder"},
        {"internet-mail", "mail-unread"},
        {"accessories-text-editor", "text-editor"},
        {"application-pdf", "x-office-document"}};
    auto icon = QIcon::fromTheme(fallbacks.value(name, name) + "-symbolic");
    if (icon.isNull())
        return QIcon::fromTheme(name, QIcon::fromTheme("applications-utilities-symbolic"));
    auto pixmap = icon.pixmap(32, 32);
    if (pixmap.isNull())
        return icon;
    QPainter painter(&pixmap);
    painter.setCompositionMode(QPainter::CompositionMode_SourceIn);
    painter.fillRect(pixmap.rect(), qApp->palette().color(QPalette::WindowText));
    painter.end();
    QIcon result(pixmap);
    QPainter selected(&pixmap);
    selected.setCompositionMode(QPainter::CompositionMode_SourceIn);
    selected.fillRect(pixmap.rect(), qApp->palette().color(QPalette::HighlightedText));
    selected.end();
    result.addPixmap(pixmap, QIcon::Selected);
    return result;
}
namespace {
QWidget *overview() {
    auto page = new QWidget;
    auto box = new QVBoxLayout(page);
    box->setContentsMargins(0, 0, 0, 0);
    box->addWidget(sectionLabel("This computer"));
    auto info = form(box);
    info->addRow("Operating system", new QLabel(QSysInfo::prettyProductName()));
    info->addRow("Kernel",
                 new QLabel(QSysInfo::kernelVersion() + "  ·  " + QSysInfo::currentCpuArchitecture()));
    info->addRow("Session", new QLabel(QGuiApplication::platformName() + "  ·  Qt " + qVersion()));
    auto disk = QStorageInfo(home());
    if (disk.isValid() && disk.isReady())
        info->addRow("Home volume", new QLabel(QLocale().formattedDataSize(disk.bytesAvailable()) +
                                               " free of " + QLocale().formattedDataSize(disk.bytesTotal())));
    box->addSpacing(14);
    box->addWidget(sectionLabel("System settings"));
    auto fields = form(box);
    auto host = new QLineEdit(QSysInfo::machineHostName());
    host->setMaxLength(64);
    auto zone = combo();
    for (auto id : QTimeZone::availableTimeZoneIds())
        zone->addItem(S::fromUtf8(id), S::fromUtf8(id));
    auto ntp = new QCheckBox("Synchronize with a network time server");
    auto field = [=](S name, QWidget *widget, S service, S method, std::function<QVariant()> value) {
        auto row = new QHBoxLayout;
        row->addWidget(widget, 1);
        auto iface = "org.freedesktop." + service;
        auto path = "/org/freedesktop/" + service;
        auto apply = push(row, "Apply", [=] {
            auto selected = value();
            if (!selected.isValid())
                return;
            if (!confirm(page,
                         "Change " + name.toLower() + " to “" + selected.toString() + "” for all users?"))
                return;
            auto request = QDBusMessage::createMethodCall(iface, path, iface, method);
            request.setArguments({selected, true});
            request.setInteractiveAuthorizationAllowed(true);
            page->setEnabled(false);
            auto w =
                new QDBusPendingCallWatcher(QDBusConnection::systemBus().asyncCall(request, 120000), page);
            QObject::connect(w, &QDBusPendingCallWatcher::finished, page, [=] {
                page->setEnabled(true);
                w->deleteLater();
                if (w->isError())
                    warn(page, w->error().message());
                else
                    QMessageBox::information(page, "NeonBox", name + " updated.");
            });
        });
        widget->setEnabled(false);
        apply->setEnabled(false);
        fields->addRow(name, row);
        return [=](bool ok) {
            widget->setEnabled(ok);
            apply->setEnabled(ok);
        };
    };
    auto hostReady = field("Host name", host, "hostname1", "SetStaticHostname", [=]() -> QVariant {
        auto value = host->text().trimmed();
        if (!QRegularExpression("^[a-zA-Z0-9](?:[a-zA-Z0-9.-]*[a-zA-Z0-9])?$").match(value).hasMatch()) {
            warn(page, "Enter a valid host name.");
            return {};
        }
        return value;
    });
    auto zoneReady =
        field("Time zone", zone, "timedate1", "SetTimezone", [=] { return zone->currentData(); });
    auto ntpReady = field("Network time", ntp, "timedate1", "SetNTP", [=] { return ntp->isChecked(); });
    auto status = new QLabel("Changes here affect all users and may require authentication.");
    status->setWordWrap(true);
    box->addWidget(status);
    auto read = [=](S service, std::function<void(QVariantMap)> ready) {
        auto iface = "org.freedesktop." + service;
        auto request = QDBusMessage::createMethodCall(iface, "/org/freedesktop/" + service,
                                                      "org.freedesktop.DBus.Properties", "GetAll");
        request.setArguments({iface});
        auto w = new QDBusPendingCallWatcher(QDBusConnection::systemBus().asyncCall(request, 4500), page);
        QObject::connect(w, &QDBusPendingCallWatcher::finished, page, [=] {
            QDBusPendingReply<QVariantMap> reply = *w;
            w->deleteLater();
            if (reply.isValid())
                ready(reply.value());
            else
                status->setText(status->text() + "\n" + service + " unavailable. " + reply.error().message());
        });
    };
    read("hostname1", [=](QVariantMap state) {
        auto name = state["StaticHostname"].toString();
        if (!name.isEmpty())
            host->setText(name);
        hostReady(true);
    });
    read("timedate1", [=](QVariantMap state) {
        auto id = state["Timezone"].toString();
        if (id.isEmpty())
            id = S::fromUtf8(QTimeZone::systemTimeZoneId());
        if (zone->findData(id) < 0)
            zone->addItem(id, id);
        select(zone, id);
        zoneReady(true);
        ntp->setChecked(state["NTP"].toBool());
        ntpReady(state["CanNTP"].toBool());
        if (!ntp->isEnabled())
            ntp->setToolTip("No supported time synchronization service is installed.");
    });
    box->addStretch();
    return page;
}
#include "accessibility.inc"
QWidget *storagePage() {
    auto page = new QWidget;
    auto layout = new QVBoxLayout(page);
    layout->setContentsMargins(0, 0, 0, 0);
    auto table = new QTreeWidget;
    table->setRootIsDecorated(false);
    table->setHeaderLabels({"Location", "Format", "Free", "Total", "Used"});
    table->header()->setStretchLastSection(false);
    table->header()->setSectionResizeMode(QHeaderView::ResizeToContents);
    table->header()->setSectionResizeMode(0, QHeaderView::Stretch);
    layout->addWidget(table);
    auto row = line(layout);
    auto open = push(row, "Open folder", [table] {
        if (auto item = table->currentItem())
            run(exe(), {"open", item->text(0)});
    });
    auto refresh = [table, open] {
        S selected = table->currentItem() ? table->currentItem()->text(0) : "/";
        table->clear();
        for (auto disk : QStorageInfo::mountedVolumes()) {
            if (!disk.isReady() || disk.bytesTotal() <= 0)
                continue;
            S location = disk.rootPath();
            auto type = disk.fileSystemType();
            if (!disk.isRoot() && (type == "tmpfs" || type == "ramfs" || type == "devtmpfs" ||
                                  location.startsWith("/run/credentials/")))
                continue;
            auto item = new QTreeWidgetItem(table, {location, S::fromUtf8(disk.fileSystemType()),
                                                    QLocale().formattedDataSize(disk.bytesAvailable()),
                                                    QLocale().formattedDataSize(disk.bytesTotal())});
            auto usage = new QProgressBar;
            usage->setMinimumWidth(100);
            usage->setRange(0, 100);
            usage->setValue(qBound(0, qRound(100. * (1. - double(disk.bytesFree()) / disk.bytesTotal())), 100));
            table->setItemWidget(item, 4, usage);
            item->setSizeHint(0, {0, 30});
            if (location == selected)
                table->setCurrentItem(item);
            item->setToolTip(0, location.toHtmlEscaped());
            item->setIcon(0, controlIcon(disk.isReadOnly() ? "object-locked" : "drive-harddisk"));
        }
        table->sortItems(0, Qt::AscendingOrder);
        if (!table->currentItem())
            table->setCurrentItem(table->topLevelItem(0));
        open->setEnabled(table->currentItem());
    };
    QObject::connect(table, &QTreeWidget::itemActivated, open, &QPushButton::click);
    row->addStretch();
    push(row, "Refresh", refresh);
    refresh();
    return page;
}
struct Tool {
    S label, icon, action;
};
QWidget *toolsPage(QList<Tool> tools, bool hardware) {
    auto page = new QWidget;
    auto box = new QVBoxLayout(page);
    box->setContentsMargins(0, 0, 0, 0);
    auto grid = new QGridLayout;
    box->addLayout(grid);
    int index = 0;
    for (auto tool : tools) {
        auto args = words(tool.action);
        if (args.first().startsWith("@"))
            args = systemTool(args.first().mid(1));
        else
            args.prepend(exe());
        S cmd = args.isEmpty() ? S() : args.takeFirst();
        auto button = new QPushButton(controlIcon(tool.icon), tool.label);
        button->setIconSize({24, 24});
        button->setMinimumHeight(48);
        button->setStyleSheet("QPushButton { text-align:left; padding-left:12px; }");
        grid->addWidget(button, index / 2, index % 2);
        ++index;
        if (tool.action == "lock" && Auth::locker().isEmpty()) {
            button->setEnabled(false);
            button->setToolTip("Screen locking needs swaylock and a system PAM policy.");
        } else if (cmd.isEmpty()) {
            button->setEnabled(false);
            button->setToolTip("Install " + tool.action.mid(1) + " to enable this tool.");
        } else {
            if (tool.action.startsWith("@")) {
                if (tool.action == "@nm-connection-editor")
                    button->setToolTip("Network profiles and live interface status");
                else if (cmd == exe())
                    button->setToolTip("Open mounted volumes in NeonBox");
                else
                    button->setToolTip(QFileInfo(cmd).fileName() + " " + args.join(" "));
            }
            QObject::connect(button, &QPushButton::clicked, page, [=] {
                if (!QProcess::startDetached(cmd, args))
                    warn(page, "Could not launch " + tool.label);
            });
        }
    }
    if (hardware)
        box->addWidget(audioControls());
    box->addStretch();
    return page;
}
struct Section {
    S id, name, icon, help, keywords;
    std::function<QWidget *()> create;
};
} // namespace
#include "diagnostics.inc"
int controlCenter(S section) {
    QList<Section> sections{
        {"system", "System", "computer",
         "View this computer and manage its name, time zone and network time.",
         "hostname date clock storage kernel ntp", overview},
        {"diagnostics", "Diagnostics", "utilities-system-monitor", "Check optional features and shared libraries. Activatable services can start on demand.",
         "dependencies libraries services fallback troubleshooting", diagnosticsPage},
        {"defaults", "Default applications", "preferences-desktop-default-applications",
         "Select a role to choose its application. Super+E opens Home and Super+Enter opens your terminal.",
         "browser email terminal text music photos video pdf file manager", defaultAppsPage},
        {"files", "File associations", "preferences-desktop-filetype",
         "Choose an application for a specific file type. Identify a file to find its type without opening "
         "it.",
         "mime extensions open with", fileTypesPage},
        {"bluetooth", "Bluetooth", "bluetooth",
         "Choose an adapter to scan, pair and manage Bluetooth devices.", "bluez wireless headphones pairing",
         bluetoothPage},
        {"accessibility", "Accessibility", "preferences-desktop-accessibility",
         "Adjust readability in apps using the NeonBox Qt theme.", "zoom magnifier contrast text cursor", accessibilityPage},
        {"disks", "Disks", "drive-harddisk", "Inspect disks and partitions. Mount or unmount non-system filesystems.",
         "uuid model device removable read only storage", diskPage},
        {"storage", "Storage", "drive-harddisk", "Check free space and open mounted volumes.",
         "disks filesystem usage partitions", storagePage},
        {"drives", "Removable drives", "drive-removable-media",
         "Mount and open USB drives and removable storage in your preferred file manager.",
         "usb disk mount eject sd card", drivesPage}};
    auto group = [&](S id, S name, S icon, S help, S keywords, QList<Tool> tools) {
        for (auto t : tools)
            keywords += " " + t.label + " " + t.action;
        sections.append({id, name, icon, help, keywords, [=] { return toolsPage(tools, id == "hardware"); }});
    };
    group("hardware", "Hardware & network", "preferences-system-network",
          "Configure connected devices and network profiles. Hover over a disabled tool for its required "
          "program.",
          "wifi monitor pointer mouse touchpad sound",
          {{"Displays", "video-display", "displays"},
           {"Keyboard and mouse", "input-keyboard", "settings input"},
           {"Network connections", "network-wired", "@nm-connection-editor"},
           {"Audio mixer", "audio-volume-high", "@mixer"},
           {"Media controls", "multimedia-player", "settings media"},
           {"Printers", "printer", "@system-config-printer"},
           {"Disks", "drive-harddisk", "control disks"}});
    group("desktop", "Desktop", "preferences-desktop",
          "Customize the NeonBox desktop, launchers and input shortcuts.", "panels time background",
          {{"Toolbars", "preferences-desktop", "settings"},
           {"Tray and clock", "preferences-system-time", "settings tray"},
           {"Quicklinks", "emblem-favorite", "settings quick"},
           {"Tasks", "view-list-details", "settings tasks"},
           {"Menu Manager", "start-here", "menus"},
           {"Shortcuts", "input-keyboard", "settings keys"},
           {"Wallpaper", "preferences-desktop-wallpaper", "settings wallpaper"},
           {"Clipboard", "edit-paste", "settings clipboard"}});
    group("windows", "Windows", "preferences-system-windows",
          "Configure window behavior, grouping and placement.", "alt tab tiling focus",
          {{"Focus and snapping", "preferences-system-windows", "settings windows"},
           {"Snap zones", "view-grid", "settings zones"},
           {"Window rules", "document-properties", "settings rules"},
           {"Task menu", "view-list-details", "settings windowmenu"},
           {"Grouped tabs", "tab-new", "settings tabs"},
           {"Window switcher", "preferences-desktop", "settings switcher"}});
    group("appearance", "Appearance", "preferences-desktop-theme",
          "Choose installed themes or open a theme editor.", "color fonts style",
          {{"Themes", "preferences-desktop-theme", "settings themes"},
           {"Opacity", "preferences-desktop-effects", "settings opacity"},
           {"Theme Maker", "applications-graphics", "maker"},
           {"GTK Theme Editor", "applications-graphics", "gtk"},
           {"Qt Theme Editor", "applications-graphics", "qt"}});
    group("session", "Session & power", "system-shutdown",
          "Manage login, power saving, notifications and backups.", "restore startup lock sleep logout",
          {{"Power and backup", "battery", "settings session"},
           {"Autostart", "system-run", "autostart"},
           {"Notifications", "preferences-desktop-notification", "notifications"},
           {"Lock screen", "system-lock-screen", "lock"}});
    QDialog dialog;
    dialog.setWindowTitle("NeonBox Control Center");
    dialog.setWindowIcon(QIcon::fromTheme("preferences-system"));
    dialog.resize(910, 590);
    auto layout = new QHBoxLayout(&dialog);
    layout->setSpacing(18);
    auto left = new QVBoxLayout;
    layout->addLayout(left);
    auto search = new QLineEdit;
    search->setPlaceholderText("Search settings");
    search->setClearButtonEnabled(true);
    left->addWidget(search);
    auto nav = new QListWidget;
    nav->setFixedWidth(222);
    nav->setIconSize({22, 22});
    nav->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    left->addWidget(nav, 1);
    auto right = new QVBoxLayout;
    layout->addLayout(right, 1);
    auto heading = sectionLabel("");
    auto font = heading->font();
    font.setPointSizeF(qMax(16., font.pointSizeF() + 5));
    heading->setFont(font);
    right->addWidget(heading);
    auto help = new QLabel;
    help->setWordWrap(true);
    right->addWidget(help);
    right->addSpacing(10);
    auto scroll = new QScrollArea;
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);
    right->addWidget(scroll, 1);
    int initial = 0;
    for (auto s : sections) {
        if (s.id == section)
            initial = nav->count();
        auto item = new QListWidgetItem(controlIcon(s.icon), s.name, nav);
        item->setSizeHint({0, 40});
    }
    QObject::connect(nav, &QListWidget::currentRowChanged, &dialog, [=](int index) {
        delete scroll->takeWidget();
        if (index < 0) {
            heading->setText("No matching settings");
            help->setText("Try another search.");
            return;
        }
        auto s = sections[index];
        heading->setText(s.name);
        help->setText(s.help);
        auto page = s.create();
        scroll->setWidget(page);
        for (auto button : page->findChildren<QPushButton *>())
            button->setAutoDefault(false);
    });
    QObject::connect(search, &QLineEdit::textChanged, &dialog, [=](S query) {
        int first = -1;
        for (int i = 0; i < sections.size(); ++i) {
            auto s = sections[i];
            bool show =
                (s.name + " " + s.help + " " + s.keywords).contains(query.trimmed(), Qt::CaseInsensitive);
            nav->item(i)->setHidden(!show);
            if (show && first < 0)
                first = i;
        }
        if (nav->currentRow() < 0 || nav->currentItem()->isHidden())
            nav->setCurrentRow(first);
    });
    nav->setCurrentRow(initial);
    dialog.exec();
    return 0;
}
