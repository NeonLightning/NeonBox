const S iwd = "net.connman.iwd";
using IwdProperties = QMap<S, QVariantMap>;
using IwdTree = QMap<QDBusObjectPath, IwdProperties>;

static IwdTree iwdDevices(const S &owner) {
    qDBusRegisterMetaType<IwdProperties>();
    qDBusRegisterMetaType<IwdTree>();
    auto req = QDBusMessage::createMethodCall(owner, "/", "org.freedesktop.DBus.ObjectManager", "GetManagedObjects");
    QDBusReply<IwdTree> reply = QDBusConnection::systemBus().call(req, QDBus::Block, 2000);
    return reply.value();
}
static S iwdStation(const IwdTree &tree, const S &name) {
    for (auto it = tree.cbegin(); it != tree.cend(); ++it)
        if (it->contains(iwd + ".Station") && it->value(iwd + ".Device").value("Name") == name)
            return it.key().path();
    return {};
}
static void iwdDialog(QWidget *parent, const S &name) {
    auto bus = QDBusConnection::systemBus();
    IwdAgent agent;
    agent.owner = bus.interface()->serviceOwner(iwd).value();
    if (agent.owner.isEmpty()) return;
    const S device = iwdStation(iwdDevices(agent.owner), name);
    if (device.isEmpty()) {
        QMessageBox::information(parent, "Wi-Fi", "No iwd station for this interface.");
        return;
    }
    const S agentPath = "/org/neonlightning/NeonBox/Wifi";
    auto request = [&](S path, S iface, S method) {
        return QDBusMessage::createMethodCall(agent.owner, path, iwd + "." + iface, method);
    };
    auto registration = [&](S method) {
        auto msg = request("/net/connman/iwd", "AgentManager", method);
        msg << QDBusObjectPath(agentPath);
        return bus.call(msg, QDBus::Block, 2000).type() == QDBusMessage::ReplyMessage;
    };
    bool exported = bus.registerObject(agentPath, &agent, QDBusConnection::ExportAllSlots);
    bool ready = exported && registration("RegisterAgent");
    QDialog dialog(parent);
    dialog.setWindowTitle("Wi-Fi · iwd · " + name);
    auto form = new QFormLayout(&dialog);
    auto networks = new QComboBox;
    auto password = new QLineEdit;
    password->setEchoMode(QLineEdit::Password);
    password->setPlaceholderText("Leave blank for a saved network");
    auto status = new QLabel;
    status->setTextFormat(Qt::PlainText);
    status->setWordWrap(true);
    form->addRow("Network", networks);
    form->addRow("Password", password);
    form->addRow(status);
    auto buttons = new QDialogButtonBox(QDialogButtonBox::Close);
    auto scan = buttons->addButton("Scan", QDialogButtonBox::ActionRole);
    auto join = buttons->addButton("Connect", QDialogButtonBox::ActionRole);
    auto leave = buttons->addButton("Disconnect", QDialogButtonBox::ActionRole);
    form->addRow(buttons);
    auto select = [=] {
        password->clear();
        auto type = networks->currentData(Qt::UserRole + 1).toString();
        password->setEnabled(ready && type == "psk");
        join->setEnabled(type == "open" || type == "psk" || networks->currentData(Qt::UserRole + 2).toBool());
    };
    QObject::connect(networks, &QComboBox::currentIndexChanged, &dialog, select);
    auto refresh = [&] {
        auto tree = iwdDevices(agent.owner);
        networks->clear();
        for (auto it = tree.cbegin(); it != tree.cend(); ++it) {
            auto net = it->value(iwd + ".Network");
            if (net.value("Device").value<QDBusObjectPath>().path() != device) continue;
            auto type = net.value("Type").toString();
            auto label = net.value("Name").toString() + " · " + type;
            if (net.value("Connected").toBool()) label += " · connected";
            networks->addItem(label, it.key().path());
            int index = networks->count() - 1;
            networks->setItemData(index, type, Qt::UserRole + 1);
            networks->setItemData(index, net.contains("KnownNetwork"), Qt::UserRole + 2);
        }
        select();
        auto state = tree.value(QDBusObjectPath(device)).value(iwd + ".Station").value("State").toString();
        status->setText(state + (ready ? "" : " · password agent unavailable"));
    };
    auto submit = [&](S method) {
        if (registered(manager) || bus.interface()->serviceOwner(iwd).value() != agent.owner) {
            status->setText("Network service changed. Reopen Wi-Fi.");
            return;
        }
        bool connecting = method == "Connect";
        auto path = connecting ? networks->currentData().toString() : device;
        if (path.isEmpty()) return;
        if (connecting && password->isEnabled()) {
            agent.target = path;
            agent.secret = password->text();
            password->clear();
        }
        status->setText(method + "…");
        buttons->setEnabled(false);
        networks->setEnabled(false);
        auto task = new QDBusPendingCallWatcher(bus.asyncCall(
            request(path, connecting ? "Network" : "Station", method), 45000), &dialog);
        QObject::connect(task, &QDBusPendingCallWatcher::finished, &dialog, [&, method, task] {
            task->deleteLater();
            agent.clear();
            networks->setEnabled(true);
            buttons->setEnabled(true);
            if (task->isError()) status->setText(task->error().message());
            else if (method == "Scan") QTimer::singleShot(3000, &dialog, refresh);
            else refresh();
            select();
        });
    };
    QObject::connect(join, &QPushButton::clicked, &dialog, [&] { submit("Connect"); });
    QObject::connect(leave, &QPushButton::clicked, &dialog, [&] { submit("Disconnect"); });
    QObject::connect(scan, &QPushButton::clicked, &dialog, [&] { submit("Scan"); });
    QObject::connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    refresh();
    dialog.exec();
    agent.clear();
    if (ready) registration("UnregisterAgent");
    if (exported) bus.unregisterObject(agentPath);
}
