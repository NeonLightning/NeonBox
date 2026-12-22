const S supplicant = "fi.w1.wpa_supplicant1";
const S supplicantRoot = "/fi/w1/wpa_supplicant1";
const S station = supplicant + ".Interface";

static QDBusMessage wifiRequest(S path, S iface, S method, QVariantList args = {}) {
    auto request = QDBusMessage::createMethodCall(supplicant, path, iface, method);
    request.setAutoStartService(false);
    request.setArguments(args);
    return QDBusConnection::systemBus().call(request, QDBus::Block, 2000);
}

static S wifiPath(S name) {
    QDBusReply<QDBusObjectPath> reply = wifiRequest(supplicantRoot, supplicant, "GetInterface", {name});
    return reply.value().path();
}

static QVariant wifiProperty(S path, S iface, S key) {
    QDBusReply<QDBusVariant> reply = wifiRequest(path, "org.freedesktop.DBus.Properties", "Get", {iface, key});
    return reply.value().variant();
}

static QVariantMap wifiConfig(QByteArray ssid, S key, S password) {
    if (ssid.isEmpty() || ssid.size() > 32 || ssid.contains('\0')) return {};
    QVariantMap values{{"ssid", ssid}, {"key_mgmt", key}, {"scan_ssid", 1}};
    if (key == "WPA-PSK") {
        if (password.toUtf8().size() < 8 || password.toUtf8().size() > 63) return {};
        values["psk"] = password;
    } else if (key == "SAE") {
        if (password.isEmpty()) return {};
        values["sae_password"] = password;
        values["ieee80211w"] = 2;
    } else if (key != "NONE") return {};
    return values;
}

static void wirelessDialog(QWidget *owner, S name) {
    const S path = wifiPath(name);
    if (path.isEmpty() || registered(manager)) {
        QMessageBox::information(owner, "Wi-Fi", "Select an interface managed by standalone wpa_supplicant.");
        return;
    }
    QDialog dialog(owner);
    dialog.setWindowTitle("Wi-Fi · " + name);
    auto form = new QFormLayout(&dialog);
    auto networks = new QComboBox;
    networks->setEditable(true);
    networks->setInsertPolicy(QComboBox::NoInsert);
    auto security = new QComboBox;
    security->addItem("WPA2 Personal", "WPA-PSK");
    security->addItem("WPA3 Personal", "SAE");
    security->addItem("Open", "NONE");
    auto password = new QLineEdit;
    password->setEchoMode(QLineEdit::Password);
    auto state = new QLabel;
    state->setTextFormat(Qt::PlainText);
    state->setWordWrap(true);
    form->addRow("Network name", networks);
    form->addRow("Security", security);
    form->addRow("Password", password);
    form->addRow("State", state);
    auto buttons = new QDialogButtonBox(QDialogButtonBox::Close);
    auto scan = buttons->addButton("Scan", QDialogButtonBox::ActionRole);
    auto join = buttons->addButton("Connect", QDialogButtonBox::ActionRole);
    auto leave = buttons->addButton("Disconnect", QDialogButtonBox::ActionRole);
    auto save = buttons->addButton("Save configuration", QDialogButtonBox::ActionRole);
    form->addRow(buttons);
    auto allowed = [&] {
        if (!registered(manager) && wifiPath(name) == path) return true;
        state->setText("Interface ownership changed. Reopen Wi-Fi.");
        return false;
    };
    auto call = [&](S method, QVariantList args = {}) {
        auto reply = wifiRequest(path, station, method, args);
        if (reply.type() == QDBusMessage::ErrorMessage) {
            state->setText(method + " failed · " + reply.errorName());
            return false;
        }
        return true;
    };
    auto refresh = [&] {
        if (!allowed()) return;
        auto current = networks->currentText();
        auto paths = qdbus_cast<QList<QDBusObjectPath>>(wifiProperty(path, station, "BSSs"));
        networks->clear();
        for (const auto &bss : paths) {
            auto raw = wifiProperty(bss.path(), supplicant + ".BSS", "SSID").toByteArray();
            auto label = S::fromUtf8(raw);
            if (!label.isEmpty() && label.toUtf8() == raw && networks->findText(label) < 0)
                networks->addItem(label);
        }
        if (!current.isEmpty()) networks->setEditText(current);
        state->setText(wifiProperty(path, station, "State").toString());
    };
    QObject::connect(scan, &QPushButton::clicked, &dialog, [&] {
        if (!allowed() || !call("Scan", {QVariantMap{{"Type", "active"}}})) return;
        state->setText("Scanning…");
        scan->setEnabled(false);
        QTimer::singleShot(3500, &dialog, [&] { scan->setEnabled(true); refresh(); });
    });
    QObject::connect(security, &QComboBox::currentIndexChanged, &dialog, [=] {
        password->clear();
        password->setEnabled(security->currentData() != "NONE");
    });
    QObject::connect(networks, &QComboBox::currentTextChanged, password, &QLineEdit::clear);
    QObject::connect(join, &QPushButton::clicked, &dialog, [&] {
        if (!allowed()) return;
        auto values = wifiConfig(networks->currentText().toUtf8(), security->currentData().toString(), password->text());
        if (values.isEmpty()) {
            state->setText("Check network name and password. WPA2 needs 8–63 bytes.");
            return;
        }
        password->clear();
        QDBusReply<QDBusObjectPath> result = wifiRequest(path, station, "AddNetwork", {values});
        if (!result.isValid()) {
            state->setText("Could not add network · " + result.error().name());
            return;
        }
        QVariantList args{QVariant::fromValue(result.value())};
        if (!call("SelectNetwork", args)) {
            wifiRequest(path, station, "RemoveNetwork", args);
            return;
        }
        state->setText("Connecting…");
        QTimer::singleShot(4500, &dialog, refresh);
    });
    QObject::connect(leave, &QPushButton::clicked, &dialog, [&] {
        if (allowed() && call("Disconnect")) refresh();
    });
    QObject::connect(save, &QPushButton::clicked, &dialog, [&] {
        if (QMessageBox::question(&dialog, "Save Wi-Fi configuration",
                "Write all current networks and credentials to the supplicant configuration? This requires update_config support.")
            == QMessageBox::Yes && allowed() && call("SaveConfig"))
            state->setText("Configuration saved.");
    });
    QObject::connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    refresh();
    dialog.exec();
}
