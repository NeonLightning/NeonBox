static void editLinkProfile(QWidget *owner, S name, bool managed) {
    const S helper = QCoreApplication::applicationDirPath() == "/opt/neonbox/build" ? "/opt/neonbox/build/neonbox-network-profile" : "/usr/local/libexec/neonbox-network-profile";
    S file;
    const S renderer = QCoreApplication::applicationDirPath() + "/neonbox-network-profile";
    QDialog dialog(owner);
    dialog.setWindowTitle("Persistent IP · " + name);
    auto form = new QFormLayout(&dialog);
    auto format = new QComboBox;
    format->addItem("systemd-networkd", "networkd");
    format->addItem("Netplan (networkd)", "netplan");
    format->addItem("ifupdown", "interfaces");
    if (QFileInfo("/etc/netplan").isDir()) format->setCurrentIndex(1);
    else if (!managed && QFileInfo("/etc/network/interfaces").isFile()) format->setCurrentIndex(2);
    form->addRow("Save with", format);
    auto note = new QLabel;
    note->setWordWrap(true);
    form->addRow(note);
    auto mode = new QComboBox;
    mode->addItems({"Automatic (DHCP)", "Manual"});
    auto address = new QLineEdit, gateway = new QLineEdit, dns = new QLineEdit;
    address->setPlaceholderText("192.168.1.20/24");
    gateway->setPlaceholderText("Optional");
    dns->setPlaceholderText("Space-separated IPv4 or IPv6 addresses");
    form->addRow("IPv4", mode);
    form->addRow("Address / prefix", address);
    form->addRow("Gateway", gateway);
    auto address6 = new QLineEdit, gateway6 = new QLineEdit;
    address6->setPlaceholderText("Automatic or 2001:db8::20/64");
    gateway6->setPlaceholderText("Optional, e.g. fe80::1");
    form->addRow("IPv6 / prefix", address6);
    form->addRow("IPv6 gateway", gateway6);
    form->addRow("DNS", dns);
    auto toggle = [=] {
        address->setEnabled(mode->currentIndex());
        gateway->setEnabled(mode->currentIndex());
    };
    QObject::connect(mode, &QComboBox::currentIndexChanged, &dialog, toggle);
    auto actions = new QDialogButtonBox(QDialogButtonBox::Close);
    auto save = actions->addButton("Save for next boot", QDialogButtonBox::ActionRole);
    auto remove = actions->addButton("Remove override", QDialogButtonBox::ActionRole);
    const bool admin = QFileInfo(helper).ownerId() == 0 && QFileInfo(helper).isExecutable()
                       && QFileInfo("/usr/bin/pkexec").isExecutable();
    auto reload = [&] {
        auto kind = format->currentData().toString();
        file = kind == "networkd" ? "/etc/systemd/network/00-neonbox-" + name + ".network" :
               kind == "netplan" ? "/etc/netplan/90-neonbox-" + name + ".yaml" :
               "/etc/network/interfaces.d/neonbox-" + name;
        bool supported = kind == "networkd" ? managed :
            kind == "netplan" ? QFileInfo("/etc/netplan").isDir() :
            QFileInfo("/etc/network/interfaces").isFile() && !name.contains('.');
        bool exists = QFileInfo::exists(file);
        save->setEnabled(admin && supported);
        remove->setEnabled(admin && exists);
        S msg = kind == "networkd" ? "Overrides later matching files." :
                kind == "netplan" ? "Merges with other Netplan files and selects networkd. Existing lists may accumulate." :
                "Requires interfaces.d inclusion and no duplicate interface stanza.";
        if (!save->isEnabled()) msg += " Export only. Direct saves need this backend, pkexec and the installed helper.";
        if (exists && !QFileInfo(file).isReadable())
            msg += " Existing profile is protected. Saving will replace it without loading its values.";
        note->setText(msg);
        if (!exists) return;
        QFile saved(file);
        if (saved.open(QIODevice::ReadOnly)) {
            auto line = saved.readLine(1024);
            const QByteArray prefix = "# NeonBox v1 ";
            if (line.startsWith(prefix)) {
                auto data = QJsonDocument::fromJson(line.mid(prefix.size())).array();
                if (data.size() == 3 || data.size() == 5) {
                    address6->setText(data.at(3).toString());
                    gateway6->setText(data.at(4).toString());
                    address->setText(data.at(0).toString());
                    gateway->setText(data.at(1).toString());
                    dns->setText(data.at(2).toString());
                    mode->setCurrentIndex(!address->text().isEmpty());
                }
            }
        }
        toggle();
    };
    QObject::connect(format, &QComboBox::currentIndexChanged, &dialog, reload);
    reload();
    toggle();
    auto run = [&](S op) {
        bool deleting = op == "remove";
        bool writing = deleting || op == "save";
        bool manual = mode->currentIndex() == 1;
        auto warn = [&](S error) { QMessageBox::warning(&dialog, "Network profile", error); };
        if (!deleting && manual && address->text().trimmed().isEmpty())
            return warn("Enter an IPv4 address with its prefix.");
        L args{op, name};
        if (!deleting)
            args << (manual ? address->text().trimmed() : S())
                 << (manual ? gateway->text().trimmed() : S()) << dns->text().trimmed()
                 << address6->text().trimmed() << gateway6->text().trimmed();
        if (writing) {
            if (QMessageBox::question(&dialog, "Confirm change",
                    (deleting ? "Remove " : "Write ") + file + "? Connectivity may change on reboot or network reload.")
                    != QMessageBox::Yes)
                return;
            if (format->currentData() != "networkd") args[0] += "-" + format->currentData().toString();
            args.prepend(helper);
        }
        QProcess process;
        QEventLoop loop;
        QObject::connect(&process, &QProcess::finished, &loop, &QEventLoop::quit);
        QObject::connect(&process, &QProcess::errorOccurred, &loop, &QEventLoop::quit);
        dialog.setEnabled(false);
        process.start(writing ? "/usr/bin/pkexec" : renderer, args);
        if (process.state() != QProcess::NotRunning)
            loop.exec();
        dialog.setEnabled(true);
        if (process.error() != QProcess::UnknownError)
            return warn(process.errorString());
        if (process.exitCode() != 0) {
            S error = S::fromUtf8(process.readAllStandardError()).trimmed();
            return warn(error.isEmpty() ? "Authorization cancelled or denied." : error);
        }
        if (writing) {
            dialog.accept();
            return;
        }
        S path = QFileDialog::getSaveFileName(&dialog, "Export profile",
                    op == "networkd" ? "00-neonbox-" + name + ".network" : op == "interfaces" ? name + ".interfaces" : "90-neonbox-" + name + ".yaml");
        if (path.isEmpty()) return;
        QSaveFile output(path);
        auto bytes = process.readAllStandardOutput();
        if (!output.open(QIODevice::WriteOnly) ||
            (op == "netplan" && !output.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner)) ||
            output.write(bytes) != bytes.size() || !output.commit())
            warn(output.errorString());
    };
    for (S type : L{"networkd", "netplan", "interfaces"}) {
        auto button = new QPushButton(type == "networkd" ? "Export networkd…" : type == "interfaces" ? "Export ifupdown…" : "Export Netplan…");
        form->addRow(button);
        QObject::connect(button, &QPushButton::clicked, &dialog, [&, type] { run(type); });
    }
    form->addRow(actions);
    QObject::connect(save, &QPushButton::clicked, &dialog, [&] { run("save"); });
    QObject::connect(remove, &QPushButton::clicked, &dialog, [&] { run("remove"); });
    QObject::connect(actions, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    dialog.exec();
}
