// Query bus ownership and activation metadata. Do not start optional services.
struct BusInventory {
    L running, installed;
    bool connected;
    explicit BusInventory(const QDBusConnection &bus) : connected(bus.isConnected()) {
        if (!connected || !bus.interface())
            return;
        running = bus.interface()->registeredServiceNames().value();
        QDBusReply<QStringList> names = bus.interface()->call("ListActivatableNames");
        installed = names.value();
    }
    S state(S name) const {
        if (!connected) return "Bus unavailable";
        if (running.contains(name)) return "Running";
        return installed.contains(name) ? "Activatable" : "Unavailable";
    }
};

static A systemReport() {
    A result;
    auto row = [&](S feature, S state, S detail) {
        result.append(J{{"feature", feature}, {"status", state}, {"detail", detail}});
    };
    const BusInventory system(QDBusConnection::systemBus()), session(QDBusConnection::sessionBus());
    auto binary = [&](S feature, S file, S fallback) {
        S path = file.contains('/') ? file : QStandardPaths::findExecutable(file);
        bool present = QFileInfo(path).isFile() && QFileInfo(path).isExecutable();
        row(feature, present ? "Installed" : "Unavailable", present ? path : fallback);
    };
    auto app = QCoreApplication::applicationDirPath() + "/";
    if (qEnvironmentVariableIsSet("NEONBOX_RECOVERY"))
        row("Recovery session", "Minimal", "Super+R opens repair tools. Super+Shift+Esc logs out. Automatic locking is disabled.");
    auto failure = S::fromUtf8(readFile(NeonPaths::state() + "/neonbox/last-failure")).trimmed();
    if (!failure.isEmpty()) row("Last startup or compositor failure", "History", failure);
    row("Configuration", "Directory", root());
    row("Application data", "Directory", dataDir());
    row("Session state", "Directory", NeonPaths::state() + "/neonbox");
    row("Cache", "Directory", NeonPaths::cache());
    row("Qt runtime", qVersion(), "Built with Qt " QT_VERSION_STR);
#ifdef NB_PRIVATE_PORTAL
    row("Qt portal integration", "Enabled", "Wayland foreign parent and activation support compiled in.");
#else
    row("Qt portal integration", "Basic", "Dialogs open without foreign parent and activation tokens.");
#endif
    row("Session bus", session.connected ? "Connected" : "Unavailable", "Notifications, clipboard and portals");
    row("System bus", system.connected ? "Connected" : "Unavailable", "Hardware and system authorization");
    row("NetworkManager", system.state("org.freedesktop.NetworkManager"), "Connection profiles require the NetworkManager editor.");
    row("iwd", system.state("net.connman.iwd"), "Standalone wireless stations when NetworkManager is absent.");
    row("wpa_supplicant", system.state("fi.w1.wpa_supplicant1"), "Standalone Wi-Fi when NetworkManager is absent.");
    row("systemd-networkd", system.state("org.freedesktop.network1"), "Linux interface and address discovery works without a manager.");
    binary("NetworkManager editor", app + "neonbox-network", "Use Network interfaces for link status.");
    binary("Network profile helper", QCoreApplication::applicationDirPath() == "/opt/neonbox/build" ? "/opt/neonbox/build/neonbox-network-profile" : "/usr/local/libexec/neonbox-network-profile", "Export a networkd or Netplan file instead.");
    binary("Administrator prompts", "/usr/bin/pkexec", "Direct profile saves require pkexec.");
    row("Disks", system.state("org.freedesktop.UDisks2"), "Manual USB mounts can use fstab permissions or pmount.");
    row("Bluetooth", system.state("org.bluez"), "BlueZ provides discovery and pairing.");
    row("Session services", session.running.contains("org.freedesktop.systemd1") ? "systemd" : "D-Bus",
        "Login applications also use XDG autostart.");
    row("Seat selection", qEnvironmentVariable("LIBSEAT_BACKEND", "Automatic"),
        "libseat selects an available backend such as seatd or logind.");
    row("Suspend", system.state("org.freedesktop.login1"), "Requires login1 (elogind or systemd-logind) and permission to suspend.");
    row("Polkit authority", system.state("org.freedesktop.PolicyKit1"), "Authorizes privileged actions.");
    const auto agent = Auth::agent();
    row("Authentication agent", session.running.contains("org.neonlightning.NeonBox.Authentication")
        ? "Registered" : agent.isEmpty() ? "Not detected" : "Installed",
        agent.isEmpty() ? "No known agent executable. Other session agents may be active." : agent);
    const auto policy = Auth::pamPolicy();
    row("Locker PAM policy", policy.isEmpty() ? "Missing" : "Present",
        policy.isEmpty() ? "Install the distribution swaylock PAM policy." : policy);
    row("Screen locker", Auth::locker().isEmpty() ? "Unavailable" : "Detected",
        Auth::locker().isEmpty() ? "Requires swaylock and a readable PAM authentication rule." : Auth::locker());
    binary("Bundled screen sharing", base() + "/libexec/xdg-desktop-portal-wlr",
           "Use a system portal or rebuild with NEONBOX_SCREENCAST=ON.");
    row("Desktop portal", session.state("org.freedesktop.portal.Desktop"), "File dialogs and screen sharing for portal clients.");
    row("NeonBox choosers", session.state("org.freedesktop.impl.portal.desktop.neonbox"), "A system portal may handle dialogs instead.");
    row("Notifications", session.state("org.freedesktop.Notifications"), "Enable notifications in Session settings.");
    row("Renderer", qEnvironmentVariable("NEONBOX_RENDERER", "Unknown"),
        "Requested mode " + qEnvironmentVariable("WLR_RENDERER", "auto") +
        " · Render nodes " + QString::number(QDir("/dev/dri").entryList({"renderD*"}, QDir::System).size()));
    const auto runtime = qEnvironmentVariable("XDG_RUNTIME_DIR");
    auto socket = [&](S label, S path, S detail) {
        row(label, !runtime.isEmpty() && QFile::exists(runtime + "/" + path) ? "Socket present" : "Not detected", detail);
    };
    socket("PipeWire", "pipewire-0", "Default local endpoint for audio and screen sharing.");
    socket("PulseAudio", "pulse/native", "Default local endpoint for PulseAudio or pipewire-pulse.");
    binary("Audio mixer", app + "neonbox-mixer", "Use the volume tray controls.");
    binary("MIME database", "update-mime-database", "Install shared-mime-info to add extensions.");
    binary("Printer settings", "system-config-printer", "A desktop printer tool or local CUPS web interface can also be used.");
    return result;
}
int printDiagnostics() {
    QTextStream(stdout) << QJsonDocument(systemReport()).toJson();
    return 0;
}
static QWidget *diagnosticsPage() {
    auto page = new QWidget;
    auto box = new QVBoxLayout(page);
    box->setContentsMargins(0, 0, 0, 0);
    auto table = new QTreeWidget;
    table->setRootIsDecorated(false);
    table->setHeaderLabels({"Component", "Status", "Details and alternatives"});
    table->setWordWrap(true);
    table->header()->setSectionResizeMode(0, QHeaderView::ResizeToContents);
    table->header()->setSectionResizeMode(1, QHeaderView::ResizeToContents);
    box->addWidget(table, 1);
    auto row = line(box);
    auto refresh = [=] {
        table->clear();
        for (QJsonValue entry : systemReport()) {
            auto item = new QTreeWidgetItem(table, {entry["feature"].toString(), entry["status"].toString(),
                                                    entry["detail"].toString()});
            item->setToolTip(2, item->text(2).toHtmlEscaped());
        }
    };
    push(row, "Refresh", refresh);
    auto scan = push(row, "Check libraries", [] {});
    auto check = new QProcess(page);
    QObject::connect(scan, &QPushButton::clicked, page, [=] {
        auto script = base() + "/native/check-libraries";
        if (!QFileInfo(script).isExecutable())
            return warn(page, "Library checker missing from this installation.");
        scan->setEnabled(false);
        check->start(script, L{});
    });
    QObject::connect(check, &QProcess::errorOccurred, page, [=] {
        scan->setEnabled(true);
        warn(page, check->errorString());
    });
    QObject::connect(check, &QProcess::finished, page, [=](int code) {
        scan->setEnabled(true);
        auto text = S::fromLocal8Bit(check->readAllStandardOutput()).trimmed();
        auto item = new QTreeWidgetItem(table, {"Runtime libraries", code ? "Check needed" : "Resolved", text});
        table->scrollToItem(item);
    });
    auto guide = push(row, "Recovery guide…", [] {});
    auto doctor = new QProcess(page);
    doctor->setProcessChannelMode(QProcess::MergedChannels);
    QObject::connect(guide, &QPushButton::clicked, page, [=] {
        auto path = base() + "/native/doctor";
        if (!QFileInfo(path).isFile())
            return warn(page, "Restore native/doctor from the NeonBox source tree.");
        guide->setEnabled(false);
        doctor->start("/bin/sh", {path});
    });
    QObject::connect(doctor, &QProcess::errorOccurred, page, [=] {
        guide->setEnabled(true);
        warn(page, doctor->errorString());
    });
    QObject::connect(doctor, &QProcess::finished, page, [=](int code) {
        guide->setEnabled(true);
        auto dialog = new QDialog(page);
        dialog->setAttribute(Qt::WA_DeleteOnClose);
        dialog->setWindowTitle("NeonBox · Dependency recovery");
        auto layout = new QVBoxLayout(dialog);
        layout->addWidget(new QLabel(code ? "Review startup requirements" : "Runtime checks and optional features"));
        auto output = new QPlainTextEdit(dialog);
        output->setReadOnly(true);
        output->setPlainText(S::fromUtf8(doctor->readAllStandardOutput()));
        layout->addWidget(output);
        auto buttons = line(layout);
        push(buttons, "Copy guide", [=] { qApp->clipboard()->setText(output->toPlainText()); });
        buttons->addStretch();
        push(buttons, "Close", [=] { dialog->close(); });
        dialog->resize(680, 440);
        dialog->show();
    });
    push(row, "Copy report", [=] {
        L lines;
        for (int i = 0; i < table->topLevelItemCount(); ++i) {
            auto item = table->topLevelItem(i);
            lines << item->text(0) + " — " + item->text(1) + " — " + item->text(2);
        }
        qApp->clipboard()->setText(lines.join('\n'));
    });
    refresh();
    return page;
}
