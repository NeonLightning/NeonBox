#include "../common/auth.h"
#include "../common/nb.h"
#include <wayland-client.h>
#include "idle-notify.h"
#include "output-power-management.h"
#include <array>
#include <map>

namespace {
const S powerBus = "org.neonlightning.NeonBox.Power";
const S login = "org.freedesktop.login1", manager = login + ".Manager";
const S loginPath = "/org/freedesktop/login1";
QDBusMessage loginRequest(S method, QVariantList args) {
    auto msg = QDBusMessage::createMethodCall(login, loginPath, manager, method);
    msg.setArguments(args);
    return msg;
}

class Power final : public QObject, protected QDBusContext {
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.neonlightning.NeonBox.Power")

    enum Action { LockIdle, Blank, Suspend, Count };
    struct Alarm {
        Power *owner;
        Action action;
        ext_idle_notification_v1 *notification;
        bool idle = false;
    };
    struct Seat {
        wl_seat *seat = nullptr;
        std::array<Alarm, Count> alarms{};
        ~Seat() {
            for (auto &a : alarms)
                if (a.notification)
                    ext_idle_notification_v1_destroy(a.notification);
            wl_seat_destroy(seat);
        }
    };
    struct Output {
        wl_output *output = nullptr;
        zwlr_output_power_v1 *control = nullptr;
        bool on = false, ours = false;
        ~Output() {
            if (control)
                zwlr_output_power_v1_destroy(control);
            wl_output_destroy(output);
        }
    };
    wl_display *display = nullptr;
    wl_registry *registry = nullptr;
    ext_idle_notifier_v1 *notifier = nullptr;
    zwlr_output_power_manager_v1 *power = nullptr;
    std::map<uint32_t, Seat> seats;
    std::map<uint32_t, Output> outputs;
    std::array<int, Count> delays{};
    std::array<bool, Count> active{};
    QFileSystemWatcher settings;
    QTimer reload, lockTimeout;
    QProcess locker;
    QList<QDBusMessage> replies;
    QDBusUnixFileDescriptor inhibitor;
    bool lockSleep = false, sleeping = false, secured = false, pendingSuspend = false;
    unsigned inhibitGeneration = 0;
    const bool headless = qEnvironmentVariableIsSet("WLR_BACKENDS");
    const bool test = home().startsWith("/tmp/") && QFile::exists(home() + "/.neonbox-test") &&
                      qEnvironmentVariableIsSet("NEONBOX_TEST_IDLE") &&
                      (qEnvironmentVariable("WLR_BACKENDS") == "headless" ||
                       QCoreApplication::arguments().value(1) == "check-power");
    const S program = test ? QStandardPaths::findExecutable("swaylock") : Auth::locker();

    void flush() {
        if (display)
            wl_display_flush(display);
    }
    void powerMode(bool blank) {
        for (auto &[id, out] : outputs) {
            if (!out.control || (blank ? !out.on || out.ours : !out.ours))
                continue;
            out.ours = blank;
            zwlr_output_power_v1_set_mode(out.control, blank ? ZWLR_OUTPUT_POWER_V1_MODE_OFF
                                                              : ZWLR_OUTPUT_POWER_V1_MODE_ON);
        }
        flush();
    }
    void attach(Output &out) {
        if (!power || out.control)
            return;
        static const zwlr_output_power_v1_listener listener{
            [](void *data, auto *, uint32_t mode) {
                auto &out = *static_cast<Output *>(data);
                out.on = mode == ZWLR_OUTPUT_POWER_V1_MODE_ON;
            },
            [](void *data, auto *control) {
                static_cast<Output *>(data)->control = nullptr;
                zwlr_output_power_v1_destroy(control);
            }};
        out.control = zwlr_output_power_manager_v1_get_output_power(power, out.output);
        zwlr_output_power_v1_add_listener(out.control, &listener, &out);
    }
    void idleChanged(Action action) {
        bool idle = !seats.empty();
        for (auto &[id, seat] : seats)
            idle &= seat.alarms[action].idle;
        if (std::exchange(active[action], idle) == idle)
            return;
        if (action == Blank)
            powerMode(idle);
        if (action == LockIdle && idle)
            startLock();
        if (action == Suspend) {
            pendingSuspend = idle && !headless;
            if (pendingSuspend) {
                if (lockSleep && !secured)
                    startLock();
                else
                    suspend();
            }
        }
    }
    void arm(Seat &seat, Action action) {
        static const ext_idle_notification_v1_listener listener{
            [](void *data, auto *) {
                auto &alarm = *static_cast<Alarm *>(data);
                alarm.idle = true;
                alarm.owner->idleChanged(alarm.action);
            },
            [](void *data, auto *) {
                auto &alarm = *static_cast<Alarm *>(data);
                alarm.idle = false;
                alarm.owner->idleChanged(alarm.action);
            }};
        auto &alarm = seat.alarms[action];
        if (alarm.notification)
            ext_idle_notification_v1_destroy(alarm.notification);
        alarm = {this, action, nullptr};
        if (delays[action] && notifier) {
            alarm.notification = ext_idle_notifier_v1_get_idle_notification(
                notifier, delays[action] * (test ? 1000 : 60000), seat.seat);
            ext_idle_notification_v1_add_listener(alarm.notification, &listener, &alarm);
        }
        idleChanged(action);
    }
    void global(wl_registry *r, uint32_t id, const char *type) {
        auto bind = [&](const wl_interface &iface) { return wl_registry_bind(r, id, &iface, 1); };
        if (!strcmp(type, wl_seat_interface.name)) {
            auto &seat = seats[id];
            seat.seat = static_cast<wl_seat *>(bind(wl_seat_interface));
            for (auto a : {LockIdle, Blank, Suspend})
                arm(seat, a);
        } else if (!strcmp(type, ext_idle_notifier_v1_interface.name)) {
            notifier = static_cast<ext_idle_notifier_v1 *>(bind(ext_idle_notifier_v1_interface));
            for (auto &[key, seat] : seats)
                for (auto a : {LockIdle, Blank, Suspend})
                    arm(seat, a);
        } else if (!strcmp(type, wl_output_interface.name)) {
            auto &out = outputs[id];
            out.output = static_cast<wl_output *>(bind(wl_output_interface));
            attach(out);
        } else if (!strcmp(type, zwlr_output_power_manager_v1_interface.name)) {
            power = static_cast<zwlr_output_power_manager_v1 *>(bind(zwlr_output_power_manager_v1_interface));
            for (auto &[key, out] : outputs)
                attach(out);
        }
    }
    void configure() {
        const auto path = root() + "settings.json";
        if (!settings.files().contains(path) && QFile::exists(path))
            settings.addPath(path);
        const auto doc = QJsonDocument::fromJson(readFile(path));
        if (!doc.isObject())
            return;
        auto config = doc.object();
        auto minutes = [&](S key) { return qBound(0, config[key].toInt(), 1440); };
        bool beforeSleep = config["lockSleep"].toBool();
        if (std::exchange(lockSleep, beforeSleep) != beforeSleep)
            inhibit();
        std::array<int, Count> next{program.isEmpty() ? 0 : minutes("lockMinutes"),
                                    minutes("blankMinutes"), headless ? 0 : minutes("suspendMinutes")};
        for (auto a : {LockIdle, Blank, Suspend}) {
            if (delays[a] == next[a])
                continue;
            delays[a] = next[a];
            for (auto &[id, seat] : seats)
                arm(seat, a);
        }
        flush();
    }
    void suspend() {
        if (!pendingSuspend || sleeping || headless)
            return;
        pendingSuspend = false;
        auto request = loginRequest("Suspend", {false});
        auto reply = new QDBusPendingCallWatcher(QDBusConnection::systemBus().asyncCall(request), this);
        connect(reply, &QDBusPendingCallWatcher::finished, this, [reply] {
            if (reply->isError())
                qWarning() << "Idle suspend failed" << reply->error().message();
            reply->deleteLater();
        });
    }
    void inhibit() {
        auto generation = ++inhibitGeneration;
        inhibitor = {};
        if (!lockSleep || headless || program.isEmpty() || sleeping)
            return;
        auto msg = loginRequest("Inhibit", {"sleep", "NeonBox", "Lock the Wayland session", "delay"});
        auto call = new QDBusPendingCallWatcher(QDBusConnection::systemBus().asyncCall(msg), this);
        connect(call, &QDBusPendingCallWatcher::finished, this, [this, call, generation] {
            QDBusPendingReply<QDBusUnixFileDescriptor> result = *call;
            call->deleteLater();
            if (generation != inhibitGeneration)
                return;
            if (result.isValid())
                inhibitor = result.value();
            else
                qWarning() << "Could not delay sleep" << result.error().message();
        });
    }
    void answer(bool ok) {
        for (const auto &request : std::as_const(replies))
            QDBusConnection::sessionBus().send(request.createReply(ok));
        replies.clear();
    }
    void startLock() {
        if (secured)
            return answer(true);
        if (program.isEmpty()) {
            pendingSuspend = false;
            return answer(false);
        }
        if (locker.state() != QProcess::NotRunning) {
            if (!lockTimeout.isActive())
                answer(false);
            return;
        }
        lockTimeout.start(4500);
        locker.start(program, {"--ready-fd", "1"});
    }

  private Q_SLOTS:
    void prepareSleep(bool start) {
        sleeping = start;
        if (!start) {
            pendingSuspend = false;
            powerMode(false);
            inhibit();
        } else if (lockSleep) {
            ++inhibitGeneration;
            if (secured)
                inhibitor = {};
            else
                startLock();
        }
    }
    void sessionLock() { startLock(); }

  public Q_SLOTS:
    bool Lock(QString socket) {
        if (socket != qEnvironmentVariable("WAYLAND_DISPLAY"))
            return false;
        if (secured)
            return true;
        setDelayedReply(true);
        replies.append(message());
        startLock();
        return false;
    }
    QString Status() {
        int controlled = 0, off = 0;
        for (const auto &[id, out] : outputs) {
            controlled += out.control != nullptr;
            off += out.ours && !out.on;
        }
        return QString("seats=%1 outputs=%2 blank=%3 off=%4 locked=%5")
            .arg(seats.size()).arg(controlled).arg(active[Blank]).arg(off).arg(secured);
    }

  public:
    Power() {
        display = wl_display_connect(nullptr);
        if (!display)
            return;
        static const wl_registry_listener listener{
            [](void *data, auto *r, uint32_t id, const char *name, uint32_t) {
                static_cast<Power *>(data)->global(r, id, name);
            },
            [](void *data, auto *, uint32_t id) {
                auto &p = *static_cast<Power *>(data);
                p.outputs.erase(id);
                if (p.seats.erase(id))
                    for (auto a : {LockIdle, Blank, Suspend})
                        p.idleChanged(a);
            }};
        registry = wl_display_get_registry(display);
        wl_registry_add_listener(registry, &listener, this);
        auto socket = new QSocketNotifier(wl_display_get_fd(display), QSocketNotifier::Read, this);
        connect(socket, &QSocketNotifier::activated, this, [this, socket] {
            if (wl_display_dispatch(display) < 0)
                socket->setEnabled(false);
            flush();
        });
        reload.setSingleShot(true);
        reload.setInterval(100);
        connect(&settings, &QFileSystemWatcher::fileChanged, this, [this] { reload.start(); });
        connect(&settings, &QFileSystemWatcher::directoryChanged, this, [this] {
            if (settings.files().isEmpty())
                reload.start();
        });
        connect(&reload, &QTimer::timeout, this, &Power::configure);
        settings.addPath(root());
        locker.setProcessChannelMode(QProcess::ForwardedErrorChannel);
        lockTimeout.setSingleShot(true);
        connect(&lockTimeout, &QTimer::timeout, this, [this] {
            pendingSuspend = false;
            answer(false);
            qWarning() << "Screen locker did not confirm readiness";
        });
        connect(&locker, &QProcess::readyReadStandardOutput, this, [this] {
            if (!locker.readAllStandardOutput().contains('\n'))
                return;
            lockTimeout.stop();
            secured = true;
            if (sleeping)
                inhibitor = {};
            answer(true);
            suspend();
        });
        auto finished = [this] {
            lockTimeout.stop();
            if (!secured)
                qWarning() << "Screen lock failed";
            secured = pendingSuspend = false;
            answer(false);
        };
        connect(&locker, &QProcess::finished, this, finished);
        connect(&locker, &QProcess::errorOccurred, this, [finished](auto error) {
            if (error == QProcess::FailedToStart)
                finished();
        });
        auto bus = QDBusConnection::sessionBus();
        if (bus.registerService(powerBus))
            bus.registerObject("/Power", this, QDBusConnection::ExportAllSlots);
        if (!headless) {
            auto system = QDBusConnection::systemBus();
            system.connect(login, loginPath, manager, "PrepareForSleep", this, SLOT(prepareSleep(bool)));
            auto watcher = new QDBusServiceWatcher(login, system, QDBusServiceWatcher::WatchForOwnerChange, this);
            auto subscribe = [this, system]() mutable {
                const auto id = qEnvironmentVariable("XDG_SESSION_ID");
                auto request = id.isEmpty()
                    ? loginRequest("GetSessionByPID", {uint(QCoreApplication::applicationPid())})
                    : loginRequest("GetSession", {id});
                auto call = new QDBusPendingCallWatcher(system.asyncCall(request), this);
                connect(call, &QDBusPendingCallWatcher::finished, this, [this, call, system]() mutable {
                    QDBusPendingReply<QDBusObjectPath> session = *call;
                    call->deleteLater();
                    if (session.isValid()) {
                        system.disconnect(login, QString(), login + ".Session", "Lock", this, SLOT(sessionLock()));
                        system.connect(login, session.value().path(), login + ".Session", "Lock", this,
                                       SLOT(sessionLock()));
                    }
                });
            };
            connect(watcher, &QDBusServiceWatcher::serviceOwnerChanged, this,
                    [this, subscribe](const S &, const S &, const S &owner) mutable {
                if (!owner.isEmpty()) subscribe();
                inhibit();
            });
            subscribe();
        }
        configure();
        flush();
    }
    ~Power() override {
        powerMode(false);
        outputs.clear();
        seats.clear();
        if (power)
            zwlr_output_power_manager_v1_destroy(power);
        if (notifier)
            ext_idle_notifier_v1_destroy(notifier);
        if (registry)
            wl_registry_destroy(registry);
        if (display)
            wl_display_disconnect(display);
    }
};
} // namespace

QObject *startPowerManager() { return new Power; }

bool lockSession() {
    auto bus = QDBusConnection::sessionBus();
    auto req = QDBusMessage::createMethodCall(powerBus, "/Power", powerBus, "Lock");
    req << qEnvironmentVariable("WAYLAND_DISPLAY");
    QDBusReply<bool> reply = bus.call(req, QDBus::Block, 5500);
    if (reply.isValid())
        return reply.value();
    if (reply.error().type() == QDBusError::ServiceUnknown || !bus.isConnected())
        return !Auth::locker().isEmpty() && QProcess::startDetached(Auth::locker(), {});
    return false;
}

#include "power.moc"
