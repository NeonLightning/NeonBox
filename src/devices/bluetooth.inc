// Reuse the tray's ObjectManager connection. Discovery is scoped to this page.
class BluetoothPage final : public QWidget {
    const S adapterIface = bt + ".Adapter1", deviceIface = bt + ".Device1";
    const S agentPath = "/NeonBox/Pairing", manager = bt + ".AgentManager1";
    QSharedPointer<DeviceFeed> feed;
    QComboBox *adapters = combo();
    QTreeWidget *devices = new QTreeWidget;
    QLabel *status = new QLabel;
    QPushButton *power, *scan, *pair, *link, *trust, *forget;
    QTimer timeout;
    BluezAgent agent{this, status};
    S scanning;
    bool busy = false, exported = false;
    unsigned generation = 0;
    S adapter() const { return adapters->currentData().toString(); }
    S selection() const {
        auto row = devices->currentItem();
        return row ? row->data(0, Qt::UserRole).toString() : S();
    }
    QVariantMap properties(S path, S iface) const {
        return path.isEmpty() ? QVariantMap() : feed->objects.value(QDBusObjectPath(path)).value(iface);
    }
    bool powered() const { return properties(adapter(), adapterIface).value("Powered").toBool(); }
    bool flag(S name) const { return properties(selection(), deviceIface).value(name).toBool(); }
    void controls() {
        bool active = !busy && powered(), selected = active && !selection().isEmpty();
        adapters->setEnabled(!busy && adapters->count() > 0);
        power->setEnabled(!busy && !adapter().isEmpty());
        power->setText(powered() ? "Turn off" : "Turn on");
        scan->setEnabled(active);
        scan->setText(scanning.isEmpty() ? "Scan for devices" : "Stop scanning");
        pair->setEnabled((selected && !flag("Paired")) || !agent.device.isEmpty());
        pair->setText(agent.device.isEmpty() ? "Pair" : "Cancel pairing");
        link->setEnabled(selected);
        link->setText(flag("Connected") ? "Disconnect" : "Connect");
        trust->setEnabled(selected);
        trust->setText(flag("Trusted") ? "Untrust" : "Trust");
        forget->setEnabled(selected);
    }
    void stopScan() {
        if (scanning.isEmpty())
            return;
        timeout.stop();
        systemBus().asyncCall(call(bt, scanning, adapterIface, "StopDiscovery"));
        scanning.clear();
        status->clear();
        controls();
    }
    void refresh() {
        QSignalBlocker block(adapters), rows(devices);
        auto previous = adapter(), selected = selection();
        adapters->clear();
        for (auto it = feed->objects.cbegin(); feed->ready && it != feed->objects.cend(); ++it) {
            auto info = it.value().value(adapterIface);
            if (!info.isEmpty())
                adapters->addItem(info.value("Alias").toString() + " · " + info.value("Address").toString(),
                                  it.key().path());
        }
        if (adapters->findData(previous) >= 0)
            adapters->setCurrentIndex(adapters->findData(previous));
        if (scanning != adapter() || !powered())
            stopScan();
        int scroll = devices->verticalScrollBar()->value();
        devices->clear();
        for (auto it = feed->objects.cbegin(); !adapter().isEmpty() && it != feed->objects.cend(); ++it) {
            auto info = it.value().value(deviceIface);
            if (info.isEmpty() || objectPath(info.value("Adapter")) != adapter())
                continue;
            S name = info.value("Alias").toString(), address = info.value("Address").toString();
            auto row = new QTreeWidgetItem(devices, {name.isEmpty() ? address : name, address,
                                                     info.value("Connected").toBool() ? "Connected"
                                                     : info.value("Paired").toBool()  ? "Paired"
                                                                                      : "Available",
                                                     info.value("Trusted").toBool() ? "Yes" : "No"});
            row->setData(0, Qt::UserRole, it.key().path());
            row->setIcon(0, QIcon::fromTheme(info.value("Icon", "bluetooth").toString()));
            if (it.key().path() == selected)
                devices->setCurrentItem(row);
        }
        devices->verticalScrollBar()->setValue(scroll);
        if (!feed->ready)
            status->setText("BlueZ is unavailable. Check that the Bluetooth service is running.");
        else if (adapter().isEmpty())
            status->setText("No Bluetooth adapter detected.");
        else if (previous != adapter())
            status->clear();
        controls();
    }
    void request(QDBusMessage message, S progress, Fn success = {}, int limit = 30000) {
        busy = true;
        status->setText(progress);
        controls();
        auto w = new QDBusPendingCallWatcher(systemBus().asyncCall(message, limit), this);
        connect(w, &QDBusPendingCallWatcher::finished, this, [this, w, message, success, version = generation] {
            w->deleteLater();
            if (version != generation)
                return;
            busy = false;
            if (message.member() == "Pair")
                agent.clear();
            if (w->isError()) {
                if (message.member() == "StartDiscovery")
                    stopScan();
                status->setText(w->error().message());
            } else {
                status->clear();
                if (success)
                    success();
            }
            controls();
            feed->schedule();
        });
    }
    void setFlag(S path, S iface, S name, bool value) {
        request(call(bt, path, "org.freedesktop.DBus.Properties", "Set",
                     {iface, name, QVariant::fromValue(QDBusVariant(value))}),
                "Updating Bluetooth…");
    }
    void pairSelected() {
        if (!agent.device.isEmpty()) {
            systemBus().asyncCall(call(bt, agent.device, deviceIface, "CancelPairing"));
            agent.clear();
            controls();
            return;
        }
        auto path = selection();
        S label = devices->currentItem()->text(0) + " (" + devices->currentItem()->text(1) + ")";
        stopScan();
        if (!exported)
            exported = systemBus().registerObject(agentPath, &agent, QDBusConnection::ExportAllSlots);
        if (!exported)
            return status->setText("Could not start the Bluetooth pairing agent.");
        auto begin = [this, path, label] {
            agent.device = path;
            agent.label = label;
            request(call(agent.owner, path, deviceIface, "Pair"), "Pairing with " + label + "…", {}, 120000);
        };
        if (!agent.owner.isEmpty())
            return begin();
        auto daemon = systemBus().interface();
        auto owner = daemon ? daemon->serviceOwner(bt).value() : S();
        if (owner.isEmpty())
            return status->setText("BlueZ disconnected during pairing.");
        request(call(owner, "/org/bluez", manager, "RegisterAgent", {pathArg(agentPath), "KeyboardDisplay"}),
                "Preparing to pair…", [this, begin, owner] {
                    agent.owner = owner;
                    begin();
                });
    }

  public:
    BluetoothPage() {
        qDBusRegisterMetaType<Interfaces>();
        qDBusRegisterMetaType<Objects>();
        feed = DeviceFeed::get(bt);
        auto layout = new QVBoxLayout(this);
        layout->setContentsMargins(0, 0, 0, 0);
        auto top = line(layout);
        top->addWidget(adapters, 1);
        power = push(top, "Turn on", [this] {
            stopScan();
            setFlag(adapter(), adapterIface, "Powered", !powered());
        });
        scan = push(top, "Scan for devices", [this] {
            if (!scanning.isEmpty())
                return stopScan();
            scanning = adapter();
            request(call(bt, scanning, adapterIface, "StartDiscovery"), "Starting scan…", [this] {
                if (scanning.isEmpty())
                    return;
                status->setText("Scanning for 45 seconds. Put your device in pairing mode.");
                timeout.start(45000);
            });
        });
        timeout.setSingleShot(true);
        connect(&timeout, &QTimer::timeout, this, &BluetoothPage::stopScan);
        devices->setHeaderLabels({"Device", "Address", "Status", "Trusted"});
        devices->setRootIsDecorated(false);
        devices->setAlternatingRowColors(true);
        devices->header()->setStretchLastSection(false);
        devices->header()->setSectionResizeMode(QHeaderView::ResizeToContents);
        devices->header()->setSectionResizeMode(0, QHeaderView::Stretch);
        layout->addWidget(devices, 1);
        auto actions = line(layout);
        pair = push(actions, "Pair", [this] { pairSelected(); });
        link = push(actions, "Connect", [this] {
            bool connected = flag("Connected");
            request(call(bt, selection(), deviceIface, connected ? "Disconnect" : "Connect"),
                    connected ? "Disconnecting…" : "Connecting…");
        });
        trust = push(actions, "Trust",
                     [this] { setFlag(selection(), deviceIface, "Trusted", !flag("Trusted")); });
        actions->addStretch();
        forget = push(actions, "Forget…", [this] {
            S path = selection(), controller = adapter();
            if (confirm(this, "Forget device " + devices->currentItem()->text(1).toHtmlEscaped() +
                                  " and remove its pairing information?"))
                request(call(bt, controller, adapterIface, "RemoveDevice", {pathArg(path)}),
                        "Removing device…");
        });
        status->setWordWrap(true);
        status->setTextFormat(Qt::PlainText);
        status->setMinimumHeight(42);
        layout->addWidget(status);
        connect(devices, &QTreeWidget::itemSelectionChanged, this, &BluetoothPage::controls);
        connect(adapters, &QComboBox::currentIndexChanged, this, [this] {
            status->clear();
            refresh();
        });
        connect(feed.data(), &DeviceFeed::changed, this, &BluetoothPage::refresh);
        auto watcher =
            new QDBusServiceWatcher(bt, systemBus(), QDBusServiceWatcher::WatchForOwnerChange, this);
        connect(watcher, &QDBusServiceWatcher::serviceOwnerChanged, this, [this] {
            agent.clear();
            ++generation;
            busy = false;
            agent.owner.clear();
            scanning.clear();
            timeout.stop();
            refresh();
        });
        refresh();
    }
    ~BluetoothPage() override {
        stopScan();
        if (!agent.device.isEmpty())
            systemBus().asyncCall(call(bt, agent.device, deviceIface, "CancelPairing"));
        agent.clear();
        if (exported) {
            systemBus().asyncCall(call(bt, "/org/bluez", manager, "UnregisterAgent", {pathArg(agentPath)}));
            systemBus().unregisterObject(agentPath);
        }
    }
};
QWidget *bluetoothPage() {
    return new BluetoothPage;
}
