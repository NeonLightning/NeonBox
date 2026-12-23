#include "../devices/bluezagent.h"
#include "../settings/control.h"
#include "../audio/sound.h"
#include "../network/links.h"
#include "../devices/localdrives.h"
#include <signal.h>
#include <sys/prctl.h>
#include <unistd.h>
static const S watcherName = "org.kde.StatusNotifierWatcher", itemName = "org.kde.StatusNotifierItem",
               menuName = "com.canonical.dbusmenu";
static QDBusConnection bus() {
    return QDBusConnection::sessionBus();
}
static QDBusMessage call(S service, S path, S iface, S name, QVariantList args = {}) {
    auto m = QDBusMessage::createMethodCall(service, path, iface, name);
    m.setArguments(args);
    return m;
}
struct Item {
    S service, path, menu, title;
    QIcon icon;
    bool onlyMenu = false;
};
class Watcher : public QObject, protected QDBusContext {
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.kde.StatusNotifierWatcher")
    Q_PROPERTY(QStringList RegisteredStatusNotifierItems READ registered)
    Q_PROPERTY(bool IsStatusNotifierHostRegistered READ host)
    Q_PROPERTY(int ProtocolVersion READ version)
  public:
    QMap<S, Item> items;
    QDBusServiceWatcher services, owners;
    const S watcherPath = "/StatusNotifierWatcher";
    const S hostName = "org.kde.StatusNotifierHost-" + S::number(getpid());
    S upstream;
    int revision = 0;

    void attach() {
        const auto owner = bus().interface()->serviceOwner(watcherName).value();
        if (owner == bus().baseService())
            return;
        if (!upstream.isEmpty()) {
            for (S signal : words("StatusNotifierItemRegistered StatusNotifierItemUnregistered"))
                bus().disconnect(upstream, watcherPath, watcherName, signal, this, SLOT(syncItems()));
            upstream.clear();
            ++revision;
        }
        if (owner.isEmpty() && bus().registerService(watcherName)) {
            Q_EMIT StatusNotifierHostRegistered();
            return;
        }
        // A desktop service such as kded may own the watcher across panel restarts.
        upstream = bus().interface()->serviceOwner(watcherName).value();
        if (upstream.isEmpty())
            return;
        for (S signal : words("StatusNotifierItemRegistered StatusNotifierItemUnregistered"))
            bus().connect(upstream, watcherPath, watcherName, signal, this, SLOT(syncItems()));
        bus().registerService(hostName);
        bus().asyncCall(call(upstream, watcherPath, watcherName, "RegisterStatusNotifierHost", {hostName}));
        syncItems();
    }
    QStringList registered() const { return items.keys(); }
    bool host() const { return true; }
    int version() const { return 0; }
    Watcher() {
        services.setConnection(bus());
        services.setWatchMode(QDBusServiceWatcher::WatchForUnregistration);
        connect(&services, &QDBusServiceWatcher::serviceUnregistered, this, [this](S name) {
            for (auto k : items.keys())
                if (items[k].service == name) {
                    items.remove(k);
                    Q_EMIT StatusNotifierItemUnregistered(k);
                    Q_EMIT changed();
                }
        });
        for (S signal : words("NewIcon NewTitle NewStatus NewAttentionIcon"))
            bus().connect({}, {}, itemName, signal, this, SLOT(refresh()));
        bus().registerObject("/StatusNotifierWatcher", this,
                             QDBusConnection::ExportAllSlots | QDBusConnection::ExportAllProperties |
                                 QDBusConnection::ExportAllSignals);
        owners.setConnection(bus());
        owners.addWatchedService(watcherName);
        connect(&owners, &QDBusServiceWatcher::serviceOwnerChanged, this, [this] { attach(); });
        attach();
    }
  public Q_SLOTS:
    void RegisterStatusNotifierHost(QString) { Q_EMIT StatusNotifierHostRegistered(); }
    void RegisterStatusNotifierItem(QString service) {
        if (!upstream.isEmpty())
            return;
        bool path = service.startsWith('/');
        Item item;
        item.service = path ? message().service() : service;
        item.path = path ? service : "/StatusNotifierItem";
        S key = item.service + item.path;
        if (item.service.isEmpty())
            return;
        services.addWatchedService(item.service);
        items[key] = item;
        Q_EMIT StatusNotifierItemRegistered(key);
        refresh();
    }
  private Q_SLOTS:
    void syncItems() {
        if (upstream.isEmpty())
            return;
        const auto request = call(upstream, watcherPath, "org.freedesktop.DBus.Properties", "Get",
                                  {watcherName, "RegisteredStatusNotifierItems"});
        auto pending = new QDBusPendingCallWatcher(bus().asyncCall(request), this);
        connect(pending, &QDBusPendingCallWatcher::finished, this, [this, pending, serial = ++revision] {
            QDBusPendingReply<QDBusVariant> reply = *pending;
            pending->deleteLater();
            if (serial != revision || reply.isError())
                return;
            QMap<S, Item> snapshot;
            QStringList names;
            for (const auto &key : reply.value().variant().toStringList()) {
                const int slash = key.indexOf('/');
                if (slash <= 0)
                    continue;
                auto entry = items.value(key);
                entry.service = key.left(slash);
                entry.path = key.mid(slash);
                names << entry.service;
                snapshot.insert(key, entry);
            }
            services.setWatchedServices(names);
            items.swap(snapshot);
            Q_EMIT changed();
            refresh();
        });
    }
    void refresh() {
        for (auto [key, item] : items.asKeyValueRange()) {
            auto request =
                call(item.service, item.path, "org.freedesktop.DBus.Properties", "GetAll", {itemName});
            auto w = new QDBusPendingCallWatcher(bus().asyncCall(request, 1500), this);
            connect(w, &QDBusPendingCallWatcher::finished, this, [this, key, w] {
                QDBusPendingReply<QVariantMap> reply = *w;
                w->deleteLater();
                if (reply.isError()) {
                    qWarning() << "StatusNotifierItem properties" << reply.error().message();
                    return;
                }
                if (!items.contains(key))
                    return;
                auto props = reply.value();
                auto &entry = items[key];
                entry.menu = props["Menu"].value<QDBusObjectPath>().path();
                entry.onlyMenu = props["ItemIsMenu"].toBool();
                entry.title = props["Title"].toString();
                S id = props["Status"] == "NeedsAttention" ? "AttentionIcon" : "Icon",
                  name = props[id + "Name"].toString();
                entry.icon = name.startsWith("/")
                                 ? QIcon(name)
                                 : QIcon::fromTheme(name, QIcon::fromTheme(name + "-symbolic"));
                if (entry.icon.isNull() && props.contains(id + "Pixmap")) {
                    const auto arg = props[id + "Pixmap"].value<QDBusArgument>();
                    arg.beginArray();
                    while (!arg.atEnd()) {
                        int width, height;
                        QByteArray bytes;
                        arg.beginStructure();
                        arg >> width >> height >> bytes;
                        arg.endStructure();
                        if (width <= 0 || height <= 0 || width > 1024 || height > 1024 ||
                            bytes.size() != width * height * 4)
                            continue;
                        QImage img(width, height, QImage::Format_ARGB32);
                        for (int i = 0; i < width * height; i++)
                            reinterpret_cast<QRgb *>(img.bits())[i] =
                                qFromBigEndian<quint32>(bytes.constData() + 4 * i);
                        entry.icon.addPixmap(QPixmap::fromImage(img));
                    }
                    arg.endArray();
                }
                if (entry.icon.isNull())
                    entry.icon =
                        QIcon::fromTheme("application-x-executable",
                                         QIcon::fromTheme("application-x-executable-symbolic",
                                                          qApp->style()->standardIcon(QStyle::SP_FileIcon)));
                // KWalletManager advertises Passive even when its tray menu
                // is the user's only way to open the running manager.
                const bool wallet = props["Id"].toString() == "Wallet Manager" ||
                                    name == "wallet-closed" || name == "wallet-open";
                if (props["Status"] == "Passive" && !wallet)
                    entry.icon = {};
                if (entry.title == "NeonBox test item" && !entry.icon.isNull() &&
                    qEnvironmentVariable("WLR_BACKENDS") == "headless")
                    qInfo() << "Test tray icon resolved";
                Q_EMIT changed();
            });
        }
    }
  Q_SIGNALS:
    void StatusNotifierItemRegistered(QString);
    void StatusNotifierItemUnregistered(QString);
    void StatusNotifierHostRegistered();
    void changed();
};
static Watcher *watcher;
void initTray() {
    watcher = new Watcher;
}
static void menuNodes(QMenu *m, const QDBusArgument &node, Item item, int depth = 0) {
    if (depth > 12)
        return;
    int id;
    QVariantMap props;
    node.beginStructure();
    node >> id >> props;
    QMenu *next = m;
    if (depth) {
        if (!props.value("visible", true).toBool())
            next = nullptr;
        else if (props["type"] == "separator")
            m->addSeparator();
        else {
            S label = props["label"].toString().remove('_');
            QAction *a;
            if (props["children-display"] == "submenu") {
                next = m->addMenu(label);
                a = next->menuAction();
            } else
                a = m->addAction(label, m, [=] {
                    bus().send(call(item.service, item.menu, menuName, "Event",
                                    {id, "clicked", QVariant::fromValue(QDBusVariant(0)), uint(0)}));
                });
            a->setEnabled(props.value("enabled", true).toBool());
            if (props.contains("toggle-state")) {
                a->setCheckable(true);
                a->setChecked(props["toggle-state"].toInt() == 1);
            }
            a->setIcon(QIcon::fromTheme(props["icon-name"].toString()));
        }
    }
    node.beginArray();
    while (!node.atEnd()) {
        QDBusVariant v;
        node >> v;
        if (next)
            menuNodes(next, v.variant().value<QDBusArgument>(), item, depth + 1);
    }
    node.endArray();
    node.endStructure();
}
static void itemMenu(QWidget *w, Item item) {
    auto pos = QCursor::pos();
    auto fallback = [=] {
        bus().send(call(item.service, item.path, itemName, "ContextMenu", {pos.x(), pos.y()}));
    };
    if (item.menu.isEmpty() || item.menu == "/NO_DBUSMENU") {
        fallback();
        return;
    }
    bus().send(call(item.service, item.menu, menuName, "AboutToShow", {0}));
    auto reply = bus().call(call(item.service, item.menu, menuName, "GetLayout", {0, -1, QStringList()}),
                            QDBus::Block, 500);
    if (reply.arguments().size() < 2) {
        fallback();
        return;
    }
    auto m = new QMenu(w);
    m->setAttribute(Qt::WA_DeleteOnClose);
    menuNodes(m, reply.arguments()[1].value<QDBusArgument>(), item);
    if (m->isEmpty()) {
        delete m;
        fallback();
    } else
        m->popup(pos);
}
class Icon : public QAbstractButton {
    const Theme *theme;
    int opacity;
    bool systemIcon = false;
    int extent;

  public:
    std::function<void()> left, right;
    std::function<void(int)> wheel;
    Icon(QWidget *parent, const Theme *style, int alpha, int extent = 21, bool vertical = false)
        : QAbstractButton(parent), theme(style), opacity(alpha), extent(extent) {
        setContextMenuPolicy(Qt::PreventContextMenu);
        if (vertical)
            setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
        else
            setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Ignored);
    }
    QSize sizeHint() const override { return {extent, extent}; }
    void mousePressEvent(QMouseEvent *e) override {
        if (e->button() == Qt::RightButton) {
            if (right)
                right();
        } else if (left)
            left();
    }
    void wheelEvent(QWheelEvent *e) override {
        if (wheel)
            wheel(e->angleDelta().y());
    }
    void paintEvent(QPaintEvent *) override {
        QPainter p(this);
        int n = qMin(extent - 3, qMin(width(), height()));
        if (n <= 0)
            return;
        const bool hover = underMouse();
        if (hover) {
            p.setOpacity(opacity / 255.);
            p.drawImage(rect(), theme->texture("menu.hilite", size(), theme->color("toolbar.color")));
            p.setOpacity(1);
        }
        auto pix = icon().pixmap(QSize(n, n), devicePixelRatioF());
        if (pix.isNull())
            return;
        if (systemIcon || icon().isMask() || icon().name().endsWith("-symbolic")) {
            QPainter tint(&pix);
            tint.setCompositionMode(QPainter::CompositionMode_SourceIn);
            tint.fillRect(pix.rect(), theme->foreground(hover ? "menu.hilite" : "toolbar"));
        }
        QRect target(QPoint(), pix.size().scaled(n, n, Qt::KeepAspectRatio));
        target.moveCenter(rect().center());
        p.drawPixmap(target, pix);
    }
    void enterEvent(QEnterEvent *) override { update(); }
    void leaveEvent(QEvent *) override { update(); }
    void updateIcon(S name, S tip) {
        systemIcon = true;
        auto icon = QIcon::fromTheme(name + "-symbolic",
                                     QIcon::fromTheme(name, QIcon::fromTheme("preferences-system")));
        setIcon(icon);
        setToolTip(tip);
    }
};
// QtDBus device snapshots. The desktop also reports links outside NetworkManager.
using Interfaces = QMap<QString, QVariantMap>;
using Objects = QMap<QDBusObjectPath, Interfaces>;
static const S nm = "org.freedesktop.NetworkManager", bt = "org.bluez", ud = "org.freedesktop.UDisks2";
static const S nmPath = "/org/freedesktop/NetworkManager";
static QDBusConnection systemBus() {
    return QDBusConnection::systemBus();
}

// A service has one subscription and at most one snapshot request in flight,
// even if several independent toolbars show the same control.
class DeviceFeed : public QObject {
    Q_OBJECT
    S service;
    QDBusServiceWatcher owners;
    QTimer batch;
    unsigned generation = 0;
    bool busy = false, again = false;
    QProcess events, query;
    QTimer retry;
    unsigned queryGeneration = 0;
    int backoff = 1000;
    bool readingName = false, wire = false;

  public:
    int wireLevel = -1;
    bool wireMuted = false;

  private:
    void complete() {
        busy = false;
        Q_EMIT changed();
        if (std::exchange(again, false))
            schedule();
    }
    void fetch() {
        if (busy) {
            again = true;
            return;
        }
        busy = true;
        if (service == "audio") {
            queryGeneration = generation;
            if (wire) {
                query.start("wpctl", {"get-volume", "@DEFAULT_AUDIO_SINK@"});
                return;
            }
            readingName = true;
            query.start(audioProgram(), {"get-default-sink"});
            return;
        }
        S path = service == nm ? "/org/freedesktop" : service == ud ? "/org/freedesktop/UDisks2" : "/";
        auto req = call(service, path, "org.freedesktop.DBus.ObjectManager", "GetManagedObjects");
        req.setAutoStartService(service == ud);
        auto w = new QDBusPendingCallWatcher(systemBus().asyncCall(req, 2700), this);
        connect(w, &QDBusPendingCallWatcher::finished, this, [this, w, version = generation] {
            QDBusPendingReply<Objects> reply = *w;
            w->deleteLater();
            if (version != generation) {
                again = true;
                return complete();
            }
            ready = reply.isValid();
            if (ready)
                objects = reply.value();
            else {
                objects.clear();
                if (reply.error().type() == QDBusError::NoReply)
                    QTimer::singleShot(3000, this, &DeviceFeed::schedule);
            }
            if (service == ud)
                local = ready ? QList<Removable::LocalVolume>{} : Removable::kernelVolumes();
            complete();
        });
    }
    void resetSound() {
        ++generation;
        sink.clear();
        sinks = {};
        wireLevel = -1;
        wireMuted = false;
        if (query.state() != QProcess::NotRunning)
            query.kill();
        Q_EMIT changed();
    }
    void subscribe() {
        if (events.state() != QProcess::NotRunning)
            return;
        retry.stop();
        wire = wirePlumberOnly();
        if (wire) {
            if (QStandardPaths::findExecutable("pw-dump").isEmpty())
                schedule();
            else
                events.start("pw-dump", {"-m"});
        } else if (QFileInfo(audioProgram()).isExecutable()) {
            events.start(audioProgram(), {"subscribe"});
        }
    }
    void audio() {
        retry.setSingleShot(true);
        connect(&retry, &QTimer::timeout, this, &DeviceFeed::subscribe);
        auto env = QProcessEnvironment::systemEnvironment();
        env.insert("LC_ALL", "C");
        // A compositor exit or SIGKILL can bypass DeviceFeed's destructor.
        // Do not leave a subscription behind while the new panel starts.
        const auto parent = getpid();
        for (auto proc : {&events, &query})
            proc->setChildProcessModifier([parent] {
                if (prctl(PR_SET_PDEATHSIG, SIGKILL) < 0 || getppid() != parent)
                    _exit(1);
            });
        events.setProcessEnvironment(env);
        events.setStandardErrorFile(QProcess::nullDevice());
        connect(&events, &QProcess::readyReadStandardOutput, this, [this] {
            while (events.canReadLine()) {
                const auto line = events.readLine();
                bool changed = wire ? (line.contains("channelVolumes") ||
                                       line.contains("default.audio.sink") || line.contains("\"mute\":"))
                                    : (line.contains(" on sink ") || line.contains(" on server ") ||
                                       line.contains(" on card "));
                if (changed) {
                    backoff = 1000;
                    schedule();
                }
            }
        });
        connect(&events, &QProcess::started, this, &DeviceFeed::schedule);
        auto lost = [this] {
            resetSound();
            retry.start(wire != wirePlumberOnly() ? 100 : backoff);
            backoff = qMin(30000, backoff * 2);
        };
        connect(&events, &QProcess::finished, this, lost);
        connect(&events, &QProcess::errorOccurred, this, [lost](auto error) {
            if (error == QProcess::FailedToStart)
                lost();
        });
        auto deadline = new QTimer(this);
        deadline->setSingleShot(true);
        connect(deadline, &QTimer::timeout, &query, &QProcess::kill);
        connect(&query, &QProcess::started, this, [deadline] { deadline->start(2500); });
        connect(&query, &QProcess::errorOccurred, this, [this](auto error) {
            if (error == QProcess::FailedToStart)
                complete();
        });
        connect(&query, &QProcess::finished, this, [this, deadline](int status, QProcess::ExitStatus) {
            deadline->stop();
            auto data = query.readAllStandardOutput().trimmed();
            query.readAllStandardError();
            if (queryGeneration != generation)
                return complete();
            if (wire) {
                wireLevel = status ? -1 : wireVolume(S::fromUtf8(data));
                wireMuted = data.contains("[MUTED]");
                return complete();
            }
            if (readingName && !status && !data.isEmpty()) {
                sink = S::fromUtf8(data);
                readingName = false;
                query.start(audioProgram(), {"-f", "json", "list", "sinks"});
                return;
            }
            sinks = QJsonDocument::fromJson(data).array();
            if (!sinks.isEmpty())
                backoff = 1000;
            complete();
        });
        bus().connect({}, "/Media", "org.neonlightning.NeonBox.Media", "VolumeChanged", this,
                      SLOT(mediaChanged()));
        const auto runtime = qEnvironmentVariable("XDG_RUNTIME_DIR");
        if (!runtime.isEmpty()) {
            auto watcher = new QFileSystemWatcher({runtime}, this);
            auto pulse = runtime + "/pulse";
            auto sockets = [=] {
                return QPair<bool, bool>{QFile::exists(pulse + "/native"),
                                         QFile::exists(runtime + "/pipewire-0")};
            };
            if (QFileInfo(pulse).isDir())
                watcher->addPath(pulse);
            connect(watcher, &QFileSystemWatcher::directoryChanged, this,
                    [=, previous = sockets()]() mutable {
                if (QFileInfo(pulse).isDir() && !watcher->directories().contains(pulse))
                    watcher->addPath(pulse);
                const auto current = sockets();
                if (std::exchange(previous, current) == current)
                    return;
                backoff = 1000;
                if (events.state() == QProcess::NotRunning) {
                    resetSound();
                    retry.start(100);
                } else if (wire != wirePlumberOnly()) {
                    events.kill();
                } else {
                    schedule();
                }
            });
        }
        subscribe();
    }

  public:
    Objects objects;
    QList<LocalLink> links;
    QList<Removable::LocalVolume> local;
    bool ready = false;
    S sink;
    A sinks;
    explicit DeviceFeed(S name) : service(name) {
        batch.setSingleShot(true);
        connect(&batch, &QTimer::timeout, this, &DeviceFeed::fetch);
        if (name == "audio") {
            audio();
            return;
        }
        owners.setConnection(systemBus());
        owners.addWatchedService(service);
        connect(&owners, &QDBusServiceWatcher::serviceOwnerChanged, this, [this] {
            ++generation;
            ready = false;
            objects.clear();
            if (service == ud)
                local = Removable::kernelVolumes();
            Q_EMIT changed();
            schedule();
        });
        if (service == ud)
            Removable::watchVolumes(this, [this] {
                if (!ready) {
                    local = Removable::kernelVolumes();
                    Q_EMIT changed();
                }
            });
        auto bind = [this](S iface, S signal) {
            systemBus().connect(service, {}, iface, signal, this, SLOT(schedule()));
        };
        systemBus().connect(service, {}, "org.freedesktop.DBus.Properties", "PropertiesChanged", this,
                            SLOT(propertiesChanged(QString, QVariantMap, QStringList)));
        bind("org.freedesktop.DBus.ObjectManager", "InterfacesAdded");
        bind("org.freedesktop.DBus.ObjectManager", "InterfacesRemoved");
        if (service == nm) {
            links = localLinks();
            auto coalesce = new QTimer(this);
            coalesce->setSingleShot(true);
            coalesce->setInterval(130);
            connect(coalesce, &QTimer::timeout, this, [this] {
                links = localLinks();
                Q_EMIT changed();
            });
            watchLinks(this, [coalesce] {
                if (!coalesce->isActive())
                    coalesce->start();
            });
            bind(nm, "DeviceAdded");
            bind(nm, "DeviceRemoved");
        }
        fetch();
    }
    ~DeviceFeed() override {
        for (auto p : {&query, &events}) {
            p->disconnect(this);
            if (p->state() != QProcess::NotRunning) {
                p->kill();
                p->waitForFinished(250);
            }
        }
    }
    static QSharedPointer<DeviceFeed> get(S service) {
        static QMap<S, QWeakPointer<DeviceFeed>> feeds;
        auto feed = feeds[service].toStrongRef();
        if (!feed) {
            feed = QSharedPointer<DeviceFeed>::create(service);
            feeds[service] = feed;
        }
        return feed;
    }
  public Q_SLOTS:
    void mediaChanged() {
        if (wire && events.state() == QProcess::NotRunning)
            schedule();
    }
    void propertiesChanged(QString iface, QVariantMap changes, QStringList invalidated) {
        if (service == nm && (iface == nm + ".Device.Statistics" || iface == nm + ".AccessPoint"))
            return;
        if (service == bt && iface == bt + ".Device1" && invalidated.isEmpty() && changes.size() == 1 &&
            changes.contains("RSSI"))
            return;
        schedule();
    }
    void schedule() {
        if (!batch.isActive())
            batch.start(130);
    }
  Q_SIGNALS:
    void changed();
};
static QVariant pathArg(S s) {
    return QVariant::fromValue(QDBusObjectPath(s));
}
static S objectPath(QVariant v) {
    return v.value<QDBusObjectPath>().path();
}
#include "../devices/bluetooth.inc"
#include "../devices/devices.inc"
QWidget *tray(QWidget *p, const Theme *theme, int opacity) {
    return new Tray(p, theme, opacity);
}
void trayColorCheck() {
    driveChecks();
    Theme theme;
    theme.keys["toolbar.textcolor"] = "#00ed80";
    theme.keys["menu.hilite.color"] = "#e3b829";
    theme.keys["menu.hilite.textcolor"] = "#143260";
    QPixmap glyph(18, 18);
    glyph.fill(Qt::transparent);
    {
        QPainter p(&glyph);
        p.fillRect(4, 4, 10, 10, QColor("#cc3311"));
    }
    Icon device(nullptr, &theme, 255), app(nullptr, &theme, 255);
    device.updateIcon("audio-volume-high", "Volume");
    for (auto b : {&device, &app}) {
        b->resize(21, 18);
        b->setIcon(QIcon(glyph));
    }
    auto sample = [](Icon &button, bool hover, int x = 10) {
        button.setAttribute(Qt::WA_UnderMouse, hover);
        return button.grab().toImage().pixelColor(x, 9);
    };
    if (sample(device, false) != QColor("#00ed80") || sample(device, true) != QColor("#143260") ||
        sample(device, true, 2) != QColor("#e3b829") || sample(app, false) != QColor("#cc3311"))
        qFatal("Tray icon palette or alpha mask mismatch");
    theme.keys["toolbar.textcolor"] = "#5245ab";
    if (sample(device, false) != QColor("#5245ab"))
        qFatal("Tray icon retained old theme");
    qInfo() << "Tray device colors, hover, transparency and application colors passed";
}
// Only used by test-private, on an isolated bus with a disposable runtime directory.
class MockDevices : public QObject {
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.freedesktop.DBus.ObjectManager")
  public Q_SLOTS:
    Objects GetManagedObjects() {
        return {{QDBusObjectPath("/adapter"), {{bt + ".Adapter1", {{"Alias", "Test radio"}}}}},
                {QDBusObjectPath("/drive"), {{ud + ".Drive", {{"ConnectionBus", "usb"}}}}},
                {QDBusObjectPath("/partition"),
                 {{ud + ".Block", {{"Drive", pathArg("/drive")}, {"IdLabel", "Test drive"}}},
                  {ud + ".Filesystem", {}}}}};
    }
};

#include "../checks/devicechecks.inc"
#include "tray.moc"
