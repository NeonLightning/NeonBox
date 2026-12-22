struct AudioState {
    int level;
    bool muted;
};
static AudioState audioState(const DeviceFeed &feed) {
    for (auto value : feed.sinks) {
        auto obj = value.toObject();
        if (obj["name"] != feed.sink)
            continue;
        auto volume = obj["volume"].toObject();
        int level =
            volume.isEmpty() ? 0 : qRound((*volume.begin()).toObject()["value"].toInt() * 100. / 65536.);
        return {level, obj["mute"].toBool()};
    }
    return {feed.wireLevel, feed.wireMuted};
}

QWidget *audioControls() {
    auto page = new QGroupBox("Sound");
    auto layout = new QVBoxLayout(page);
    auto feed = DeviceFeed::get("audio");
    auto outputs = combo();
    layout->addWidget(outputs);
    auto row = line(layout);
    auto volume = new QSlider(Qt::Horizontal);
    volume->setRange(0, 100);
    auto label = new QLabel;
    label->setMinimumWidth(54);
    row->addWidget(volume, 1);
    row->addWidget(label);
    auto mute = push(row, "Mute", [] { run(exe(), {"media", "mute"}); });
    auto mic = push(row, "Toggle microphone", [] { run(exe(), {"media", "micmute"}); });
    auto timer = new QTimer(page);
    timer->setSingleShot(true);
    timer->setInterval(130);
    QObject::connect(volume, &QSlider::valueChanged, page, [=](int level) {
        label->setText(S::number(level) + "%");
        timer->start();
    });
    QObject::connect(timer, &QTimer::timeout, page, [=] {
        S value = S::number(volume->value()) + "%";
        if (wirePlumberOnly())
            run("wpctl", {"set-volume", "@DEFAULT_AUDIO_SINK@", value});
        else
            run(audioProgram(), {"set-sink-volume", "@DEFAULT_SINK@", value});
        QTimer::singleShot(300, feed.data(), &DeviceFeed::schedule);
    });
    QObject::connect(outputs, &QComboBox::activated, page, [=](int index) {
        timer->stop();
        run(audioProgram(), {"set-default-sink", outputs->itemData(index).toString()});
        QTimer::singleShot(300, feed.data(), &DeviceFeed::schedule);
    });
    auto refresh = [=] {
        auto state = audioState(*feed);
        bool ready = state.level >= 0;
        volume->setEnabled(ready);
        mute->setEnabled(ready);
        mic->setEnabled(ready);
        mute->setText(state.muted ? "Unmute" : "Mute");
        if (!volume->isSliderDown() && !timer->isActive()) {
            QSignalBlocker block(volume);
            volume->setValue(qMax(0, state.level));
            label->setText(ready ? S::number(state.level) + "%" : "—");
        }
        if (!outputs->view()->isVisible()) {
            outputs->clear();
            for (auto sink : feed->sinks) {
                auto obj = sink.toObject();
                outputs->addItem(obj["description"].toString(), obj["name"].toString());
            }
            if (outputs->count())
                select(outputs, feed->sink);
            else
                outputs->addItem(ready ? "Default PipeWire output" : "No audio output detected");
            outputs->setEnabled(outputs->count() > 1);
        }
    };
    QObject::connect(feed.data(), &DeviceFeed::changed, page, refresh);
    refresh();
    return page;
}

static QList<QDBusObjectPath> paths(QVariant v) {
    return qdbus_cast<QList<QDBusObjectPath>>(v);
}
static S address(S interface) {
    L result;
    for (auto a : QNetworkInterface::interfaceFromName(interface).addressEntries())
        if (a.ip().protocol() == QAbstractSocket::IPv4Protocol)
            result << a.ip().toString();
    return result.join(", ");
}
static S netLabel(QVariantMap device, const Objects &objects) {
    S name = device["Interface"].toString(), ip = address(name);
    bool managed = device["Managed"].toBool();
    auto conn =
        objects.value(device["ActiveConnection"].value<QDBusObjectPath>()).value(nm + ".Connection.Active");
    S label = name;
    if (conn.contains("Id"))
        label += " · " + conn["Id"].toString();
    if (!ip.isEmpty())
        label += " · " + ip;
    if (!managed)
        label += " · externally managed";
    else if (device["State"].toInt() != 100)
        label += " · disconnected";
    return label;
}
static bool networkDevice(QVariantMap d) {
    return QList<int>{1, 2, 5, 8, 20}.contains(d["DeviceType"].toInt());
}
static bool usbDrive(const Interfaces &obj, const Objects &all) {
    auto block = obj.value(ud + ".Block");
    auto drive = all.value(block["Drive"].value<QDBusObjectPath>()).value(ud + ".Drive");
    return obj.contains(ud + ".Filesystem") && !block["HintIgnore"].toBool() &&
           !block["HintSystem"].toBool() &&
           (drive["ConnectionBus"] == "usb" || (drive["Removable"].toBool() && !drive["Optical"].toBool()));
}
static QList<QByteArray> mounts(const Interfaces &obj) {
    return qdbus_cast<QList<QByteArray>>(obj.value(ud + ".Filesystem").value("MountPoints"));
}
#include "drives.inc"
#include "disks.inc"
class Tray : public QWidget {
    const Theme *theme;
    int opacity;
    QBoxLayout *row;
    bool vertical;
    int extent;
    QMap<S, Icon *> extra;
    Icon *audio, *network, *bluetooth, *usb;
    QMap<S, Objects> snapshots;
    QMap<S, QSharedPointer<DeviceFeed>> feeds;
    S sink;
    A sinks;
    bool muted = false;
    int level = 0;
    Icon *add() { return new Icon(this, theme, opacity, extent, vertical); }
    L order;
    void refresh() {
        if (!order.contains("notifiers"))
            return;
        // Keep existing buttons in place during status and icon updates.
        for (const auto &key : extra.keys()) {
            if (!watcher->items.value(key).icon.isNull())
                continue;
            auto b = extra.take(key);
            row->removeWidget(b);
            b->hide();
            b->deleteLater();
        }
        int position = order.indexOf("notifiers");
        for (auto [key, item] : watcher->items.asKeyValueRange()) {
            if (item.icon.isNull())
                continue;
            auto b = extra.value(key);
            if (!b) {
                b = add();
                extra.insert(key, b);
                row->insertWidget(position, b);
                b->show();
            }
            ++position;
            b->setIcon(item.icon);
            b->setToolTip(item.title);
            b->right = [=] { itemMenu(b, item); };
            b->left = [=] {
                if (item.onlyMenu)
                    itemMenu(b, item);
                else {
                    auto p = QCursor::pos();
                    bus().send(call(item.service, item.path, itemName, "Activate", {p.x(), p.y()}));
                }
            };
            b->wheel = [=](int delta) {
                bus().send(call(item.service, item.path, itemName, "Scroll", {delta, "vertical"}));
            };
        }
    }
    QMenu *popup() {
        auto m = new QMenu(this);
        m->setAttribute(Qt::WA_DeleteOnClose);
        return m;
    }
    void operate(QDBusMessage message) {
        auto w = new QDBusPendingCallWatcher(systemBus().asyncCall(message, 30000), this);
        connect(w, &QDBusPendingCallWatcher::finished, this, [this, w, service = message.service()] {
            if (w->isError()) {
                auto m = popup();
                m->addAction(w->error().message())->setEnabled(false);
                m->popup(QCursor::pos());
            }
            w->deleteLater();
            if (auto feed = feeds.value(service))
                feed->schedule();
        });
    }
    void setBoolean(S service, S path, S iface, S name, bool value) {
        operate(call(service, path, "org.freedesktop.DBus.Properties", "Set",
                     {iface, name, QVariant::fromValue(QDBusVariant(value))}));
    }
    QList<LocalLink> extraLinks() const {
        QSet<S> known;
        const auto &objects = snapshots[nm];
        for (const auto &obj : objects) {
            auto device = obj.value(nm + ".Device");
            if (networkDevice(device))
                known.insert(device.value("Interface").toString());
        }
        QList<LocalLink> extra;
        for (const auto &link : feeds[nm]->links)
            if (!known.contains(link.name))
                extra.append(link);
        return extra;
    }
    void updateDevices(S service) {
        auto &objects = snapshots[service];
        L names;
        bool wifi = false, online = false, enabled = false;
        for (auto [key, obj] : objects.asKeyValueRange()) {
            if (service == nm) {
                auto d = obj.value(nm + ".Device");
                if (!networkDevice(d))
                    continue;
                names << netLabel(d, objects);
                if (d["State"].toInt() == 100 || !address(d["Interface"].toString()).isEmpty()) {
                    online = true;
                    wifi |= d["DeviceType"].toInt() == 2;
                }
            }
            if (service == bt && obj.contains(bt + ".Adapter1")) {
                auto a = obj.value(bt + ".Adapter1");
                enabled |= a["Powered"].toBool();
                names << a["Alias"].toString();
            }
        }
        if (service == ud)
            for (auto v : availableVolumes(*feeds[ud]))
                names << v.name;
        if (service == nm) {
            for (const auto &link : extraLinks()) {
                names << link.label();
                online |= link.active;
                wifi |= link.active && link.wireless;
            }
        }
        auto b = service == nm ? network : service == bt ? bluetooth : usb;
        auto icon = service == nm
                        ? (online ? (wifi ? "network-wireless" : "network-wired") : "network-offline")
                    : service == bt ? (enabled ? "bluetooth-active" : "bluetooth-disabled")
                                    : "drive-removable-media";
        b->updateIcon(icon, names.join('\n'));
        b->setVisible(!names.isEmpty());
    }
    void netMenu() {
        auto m = popup();
        const auto &objects = snapshots[nm];
        bool wireless = objects.value(QDBusObjectPath(nmPath)).value(nm).value("WirelessEnabled").toBool();
        for (auto [key, obj] : objects.asKeyValueRange()) {
            auto d = obj.value(nm + ".Device");
            if (!networkDevice(d))
                continue;
            auto label = netLabel(d, objects);
            m->addAction(label)->setEnabled(false);
            if (!d["Managed"].toBool()) {
                m->addAction("NetworkManager has no control over this link.")->setEnabled(false);
                continue;
            }
            if (d["DeviceType"].toInt() == 2)
                m->addAction(wireless ? "Disable Wi-Fi" : "Enable Wi-Fi", this,
                             [=] { setBoolean(nm, nmPath, nm, "WirelessEnabled", !wireless); });
            if (d["State"].toInt() == 100)
                m->addAction("Disconnect", this,
                             [=] { operate(call(nm, key.path(), nm + ".Device", "Disconnect")); });
            for (auto profile : paths(d["AvailableConnections"])) {
                auto a = m->addAction("Connect · " + profile.path(), this, [=] {
                    operate(call(nm, nmPath, nm, "ActivateConnection",
                                 {pathArg(profile.path()), pathArg(key.path()), pathArg("/")}));
                });
                auto w = new QDBusPendingCallWatcher(
                    systemBus().asyncCall(
                        call(nm, profile.path(), nm + ".Settings.Connection", "GetSettings")),
                    m);
                connect(w, &QDBusPendingCallWatcher::finished, m, [w, a] {
                    QDBusPendingReply<Interfaces> r = *w;
                    if (r.isValid())
                        a->setText("Connect · " + r.value().value("connection").value("id").toString());
                    w->deleteLater();
                });
            }
        }
        for (const auto &link : extraLinks())
            m->addAction(link.label())->setEnabled(false);
        m->addSeparator();
        m->addAction("Network interfaces…", [] { run(exe(), {"network", "--links"}); });
        if (!feeds[nm]->ready) {
            m->popup(QCursor::pos());
            return;
        }
        auto connectTool = systemTool("wifi-connect");
        if (!connectTool.isEmpty())
            m->addAction("Choose network…", [connectTool] { run(connectTool.first(), connectTool.mid(1)); });
        if (QFileInfo(QCoreApplication::applicationDirPath() + "/neonbox-network").isExecutable())
            m->addAction("Edit NetworkManager connections…", network->right);
        m->popup(QCursor::pos());
    }
    void bluetoothMenu() {
        auto m = popup();
        auto &objects = snapshots[bt];
        for (auto [key, obj] : objects.asKeyValueRange()) {
            auto adapter = obj.value(bt + ".Adapter1");
            if (adapter.isEmpty())
                continue;
            bool on = adapter["Powered"].toBool();
            m->addAction(adapter["Alias"].toString())->setEnabled(false);
            m->addAction(on ? "Turn Bluetooth off" : "Turn Bluetooth on", this,
                         [=] { setBoolean(bt, key.path(), bt + ".Adapter1", "Powered", !on); });
            if (on)
                for (auto [path, device] : objects.asKeyValueRange()) {
                    auto d = device.value(bt + ".Device1");
                    if (objectPath(d["Adapter"]) != key.path() ||
                        (!d["Paired"].toBool() && !d["Connected"].toBool()))
                        continue;
                    S op = d["Connected"].toBool() ? "Disconnect" : "Connect";
                    m->addAction(op + " · " + d["Alias"].toString(), this,
                                 [=] { operate(call(bt, path.path(), bt + ".Device1", op)); });
                }
        }
        m->addAction("Manage Bluetooth…", bluetooth->right);
        m->popup(QCursor::pos());
    }
    void diskMenu() {
        auto m = popup();
        for (auto v : availableVolumes(*feeds[ud])) {
            m->addAction(v.name)->setEnabled(false);
            for (auto location : v.points)
                m->addAction("Open " + location, [location] { run(exe(), {"open", location}); });
            if (!v.localId.isEmpty())
                m->addAction(v.action(), this, [=] { Removable::changeLocal(this, v.name, v.localId, v.points); });
            if (!v.path.isEmpty())
                m->addAction(v.action(), this, [=] { operate(v.request()); });
            if (!v.remove.isEmpty())
                m->addAction("Safely remove", this, [=] { operate(v.request(true)); });
        }
        m->addSeparator();
        m->addAction("Manage removable drives…", usb->right);
        m->popup(QCursor::pos());
    }
    void updateAudio() {
        sink = feeds["audio"]->sink;
        sinks = feeds["audio"]->sinks;
        auto state = audioState(*feeds["audio"]);
        level = state.level;
        muted = state.muted;
        bool found = level >= 0;
        if (found) {
            audio->updateIcon("audio-volume-" + S(muted        ? "muted"
                                                  : level < 40 ? "low"
                                                  : level < 70 ? "medium"
                                                               : "high"),
                              (muted ? "Muted · " : "") + S::number(level) + "%");
        }
        audio->setVisible(found);
    }
    void audioAction(L args) { run(audioProgram(), args); }
    void audioMenu() {
        auto m = popup();
        m->addAction("Volume · " + S::number(level) + "%")->setEnabled(false);
        m->addAction(muted ? "Unmute" : "Mute", this, [] { run(exe(), {"media", "mute"}); });
        for (auto pair :
             L{"Louder:louder", "Quieter:quieter", "Toggle microphone:micmute", "Previous track:previous",
               "Play / pause:play-pause", "Next track:next", "Stop:stop"})
            m->addAction(pair.section(':', 0, 0), this,
                         [pair] { run(exe(), {"media", pair.section(':', 1)}); });
        m->addSeparator();
        for (auto v : sinks) {
            auto d = v.toObject();
            S key = d["name"].toString();
            auto a = m->addAction(d["description"].toString(), this,
                                  [=] { audioAction({"set-default-sink", key}); });
            a->setCheckable(true);
            a->setChecked(key == sink);
        }
        m->addAction("Volume mixer…", audio->right);
        m->popup(QCursor::pos());
    }

  public:
    Tray(QWidget *parent, const Theme *style, int alpha) : QWidget(parent), theme(style), opacity(alpha) {
        qDBusRegisterMetaType<Interfaces>();
        qDBusRegisterMetaType<Objects>();
        qDBusRegisterMetaType<QList<QByteArray>>();
        vertical = parent->property("vertical").toBool();
        extent = qMax(21, parent->property("trayExtent").toInt());
        // The layout's size hint grows and shrinks with the visible children.
        // Reserve that length before the task list takes the remaining space.
        if (vertical)
            setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
        else
            setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Ignored);
        row = new QBoxLayout(vertical ? QBoxLayout::TopToBottom : QBoxLayout::LeftToRight, this);
        row->setContentsMargins(0, 0, 0, 0);
        row->setSpacing(0);
        audio = add();
        network = add();
        bluetooth = add();
        usb = add();
        for (auto b : {audio, network, bluetooth, usb})
            b->hide();
        order = parent->property("trayOrder").isValid() ? parent->property("trayOrder").toStringList()
                                                        : words("audio network bluetooth usb notifiers");
        QMap<S, Icon *> icons{{"audio", audio}, {"bluetooth", bluetooth}, {"network", network}, {"usb", usb}};
        for (auto b : icons)
            row->removeWidget(b);
        for (auto name : order)
            if (auto b = icons.value(name))
                row->addWidget(b);
        audio->left = [this] { audioMenu(); };
        auto openTool = [](S name) {
            auto args = systemTool(name);
            if (args.isEmpty())
                run(exe(), {"control", "hardware"});
            else
                run(args.first(), args.mid(1));
        };
        audio->right = [openTool] { openTool("mixer"); };
        audio->wheel = [](int d) { run(exe(), {"media", d > 0 ? "louder" : "quieter"}); };
        network->right = [openTool] { openTool("nm-connection-editor"); };
        network->left = [this] { netMenu(); };
        bluetooth->right = [] { run(exe(), {"control", "bluetooth"}); };
        bluetooth->left = [this] { bluetoothMenu(); };
        usb->left = [this] { diskMenu(); };
        usb->right = [] { run(exe(), {"control", "drives"}); };
        connect(watcher, &Watcher::changed, this, &Tray::refresh);
        refresh();
        QMap<S, S> services{{"audio", "audio"}, {"network", nm}, {"bluetooth", bt}, {"usb", ud}};
        for (auto key : order) {
            S service = services.value(key);
            if (service.isEmpty())
                continue;
            auto feed = DeviceFeed::get(service);
            feeds.insert(service, feed);
            auto sync = [this, service] {
                if (service == "audio")
                    updateAudio();
                else {
                    snapshots[service] = feeds[service]->objects;
                    updateDevices(service);
                }
            };
            connect(feed.data(), &DeviceFeed::changed, this, sync);
            sync();
        }
    }
};
