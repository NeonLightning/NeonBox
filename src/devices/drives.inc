// UDisks is shared by the panel, tray menus and the standalone control center.
namespace Removable {
struct Volume {
    S path, drive, name, type, size, remove, identity;
    L points;
    S localId;
    S action() const { return points.isEmpty() ? "Mount" : "Unmount"; }
    QDBusMessage request(bool eject = false, bool automatic = false) const {
        QVariantMap options;
        if (automatic)
            options["auth.no_user_interaction"] = true;
        return call(ud, eject ? drive : path, ud + (eject ? ".Drive" : ".Filesystem"),
                    eject ? remove : action(), {options});
    }
};
QList<Volume> volumes(const Objects &objects) {
    QSet<S> busy;
    for (const auto &obj : objects)
        if (obj.contains(ud + ".Filesystem") && !mounts(obj).isEmpty())
            busy << objectPath(obj.value(ud + ".Block").value("Drive"));
    QList<Volume> result;
    for (auto [key, obj] : objects.asKeyValueRange()) {
        if (!usbDrive(obj, objects))
            continue;
        auto block = obj.value(ud + ".Block");
        Volume v;
        v.path = key.path();
        v.drive = objectPath(block["Drive"]);
        auto drive = objects.value(QDBusObjectPath(v.drive)).value(ud + ".Drive");
        v.name = block["IdLabel"].toString();
        if (v.name.isEmpty())
            v.name = v.path.section('/', -1);
        v.type = block["IdType"].toString();
        v.size = QLocale().formattedDataSize(block["Size"].toLongLong());
        v.identity = v.path + "|" + block["IdUUID"].toString();
        for (auto path : mounts(obj))
            v.points << QFile::decodeName(path.constData());
        if (!busy.contains(v.drive)) {
            if (drive["Ejectable"].toBool())
                v.remove = "Eject";
            else if (drive["CanPowerOff"].toBool())
                v.remove = "PowerOff";
        }
        result << v;
    }
    return result;
}
QList<Volume> availableVolumes(const DeviceFeed &feed) {
    if (feed.ready)
        return volumes(feed.objects);
    QList<Volume> result;
    for (const auto &local : feed.local) {
        Volume v;
        v.name = local.node;
        if (!localCommand(local).isEmpty()) v.localId = local.id;
        v.identity = "kernel:" + local.id + "/" + local.node;
        v.size = local.size;
        v.type = local.format;
        v.points = local.points;
        result.append(v);
    }
    return result;
}
QSharedPointer<DeviceFeed> driveFeed() {
    qDBusRegisterMetaType<Interfaces>();
    qDBusRegisterMetaType<Objects>();
    qDBusRegisterMetaType<QList<QByteArray>>();
    return DeviceFeed::get(ud);
}
J drivePolicy() {
    return QJsonDocument::fromJson(readFile(root() + "drives.json")).object();
}
class DriveMonitor : public QObject {
    QSharedPointer<DeviceFeed> feed = driveFeed();
    QSet<S> seen;
    bool initialized = false;
    void update() {
        if (!feed->ready) {
            initialized = false;
            return;
        }
        QSet<S> attached;
        for (auto v : volumes(feed->objects)) {
            attached << v.identity;
            if (!initialized || seen.contains(v.identity) || !v.points.isEmpty())
                continue;
            auto watcher =
                new QDBusPendingCallWatcher(systemBus().asyncCall(v.request(false, true), 60000), this);
            connect(watcher, &QDBusPendingCallWatcher::finished, this, [watcher] {
                QDBusPendingReply<QString> result = *watcher;
                watcher->deleteLater();
                if (result.isError()) {
                    qWarning() << "Could not mount removable drive" << result.error().message();
                    return;
                }
                auto prefs = drivePolicy();
                if (prefs["mount"].toBool() && prefs["open"].toBool() && QFileInfo(result.value()).isDir())
                    run(exe(), {"open", result.value()});
            });
        }
        seen = attached;
        initialized = true;
    }

  public:
    DriveMonitor(QObject *parent) : QObject(parent) {
        connect(feed.data(), &DeviceFeed::changed, this, [this] { update(); });
        update();
    }
};
void driveChecks() {
    S disk = "/disk";
    Interfaces obj{{ud + ".Block", {{"Drive", pathArg(disk)}, {"IdLabel", "TEST"}}},
                   {ud + ".Filesystem", {}}};
    Objects devices{
        {QDBusObjectPath(disk), {{ud + ".Drive", {{"ConnectionBus", "usb"}, {"CanPowerOff", true}}}}},
        {QDBusObjectPath("/partition"), obj}};
    auto items = volumes(devices);
    if (items.size() != 1 || items.first().action() != "Mount" || items.first().remove != "PowerOff")
        qFatal("USB detection");
    obj[ud + ".Block"]["HintSystem"] = true;
    obj[ud + ".Filesystem"]["MountPoints"] = QVariant::fromValue(QList<QByteArray>{"/media/test"});
    devices.insert(QDBusObjectPath("/sibling"), obj);
    items = volumes(devices);
    if (items.size() != 1 || !items.first().remove.isEmpty())
        qFatal("Protected USB sibling");
    devices[QDBusObjectPath(disk)][ud + ".Drive"]["ConnectionBus"] = "ata";
    if (!volumes(devices).isEmpty())
        qFatal("Internal drive offered");
}
} // namespace Removable
using namespace Removable;
void configureDrives(QObject *owner) {
    static QPointer<DriveMonitor> monitor;
    if (!drivePolicy()["mount"].toBool())
        delete monitor.data();
    else if (!monitor)
        monitor = new DriveMonitor(owner);
}
QWidget *drivesPage() {
    auto page = new QWidget;
    auto box = new QVBoxLayout(page);
    box->setContentsMargins(0, 0, 0, 0);
    auto feed = driveFeed();
    auto table = new QTreeWidget;
    table->setRootIsDecorated(false);
    table->setHeaderLabels({"Volume", "Size", "Format", "Mounted at"});
    table->header()->resizeSection(0, 165);
    table->header()->resizeSection(1, 90);
    table->header()->resizeSection(2, 85);
    box->addWidget(table, 1);
    auto message = new QLabel;
    message->setWordWrap(true);
    message->setTextFormat(Qt::PlainText);
    box->addWidget(message);
    auto row = line(box);
    auto current = [=] {
        if (auto item = table->currentItem()) {
            for (auto v : availableVolumes(*feed))
                if (v.identity == item->data(0, Qt::UserRole))
                    return v;
        }
        return Volume{};
    };
    auto open = push(row, "Open", [=] {
        auto v = current();
        if (!v.points.isEmpty())
            run(exe(), {"open", v.points.first()});
    });
    auto operate = [=](bool eject) {
        auto v = current();
        if (!eject && !v.localId.isEmpty())
            return Removable::changeLocal(page, v.name, v.localId, v.points);
        if (v.path.isEmpty() || (eject && v.remove.isEmpty()))
            return;
        page->setEnabled(false);
        auto request = v.request(eject);
        request.setInteractiveAuthorizationAllowed(true);
        auto w = new QDBusPendingCallWatcher(systemBus().asyncCall(request, 120000), page);
        QObject::connect(w, &QDBusPendingCallWatcher::finished, page, [=] {
            w->deleteLater();
            page->setEnabled(true);
            feed->schedule();
            if (w->isError())
                warn(page, w->error().message());
        });
    };
    auto mount = push(row, "Mount", [=] { operate(false); });
    auto remove = push(row, "Safely remove", [=] { operate(true); });
    row->addStretch();
    push(row, "Refresh", [=] { feed->schedule(); });
    auto selected = [=] {
        auto v = current();
        open->setEnabled(!v.points.isEmpty());
        mount->setText(v.action());
        mount->setEnabled(!v.path.isEmpty() || !v.localId.isEmpty());
        remove->setEnabled(!v.remove.isEmpty());
        remove->setToolTip("Unmount all volumes first. The drive must support eject or power off.");
    };
    auto refresh = [=] {
        auto id = current().identity;
        QSignalBlocker guard(table);
        table->clear();
        for (auto v : availableVolumes(*feed)) {
            auto item = new QTreeWidgetItem(
                table, {v.name, v.size, v.type, v.points.isEmpty() ? "Unmounted" : v.points.join(", ")});
            item->setData(0, Qt::UserRole, v.identity);
            item->setToolTip(0, v.path.isEmpty() ? "/dev/" + v.name : v.path);
            if (v.identity == id)
                table->setCurrentItem(item);
        }
        if (!table->currentItem())
            table->setCurrentItem(table->topLevelItem(0));
        selected();
        message->setText(!feed->ready ? "Manual mounts use user-authorized fstab entries or pmount. Safe removal needs UDisks2."
                         : table->topLevelItemCount() ? "Unmount every volume before safely removing a drive."
                                                      : "No removable filesystems connected.");
    };
    QObject::connect(table, &QTreeWidget::currentItemChanged, page, selected);
    QObject::connect(table, &QTreeWidget::itemActivated, page, [=] { open->click(); });
    QObject::connect(feed.data(), &DeviceFeed::changed, page, refresh);
    refresh();
    box->addSpacing(12);
    box->addWidget(sectionLabel("When a drive is connected"));
    auto automatic = new QCheckBox("Mount new removable volumes automatically");
    auto browse = new QCheckBox("Open the folder after automatic mounting");
    box->addWidget(automatic);
    box->addWidget(browse);
    auto load = [=] {
        auto policy = drivePolicy();
        automatic->setChecked(policy["mount"].toBool());
        browse->setChecked(policy["open"].toBool());
        automatic->setEnabled(feed->ready);
        browse->setEnabled(feed->ready && automatic->isChecked());
    };
    QObject::connect(feed.data(), &DeviceFeed::changed, page, load);
    load();
    for (auto button : {automatic, browse})
        QObject::connect(button, &QCheckBox::clicked, page, [=] {
            J policy{{"mount", automatic->isChecked()}, {"open", browse->isChecked()}};
            if (!writeFile(root() + "drives.json", QJsonDocument(policy).toJson()) ||
                !writeFile(root() + "refresh", uid().toUtf8()))
                warn(page, "Could not save and activate the drive preferences.");
            load();
        });
    return page;
}
