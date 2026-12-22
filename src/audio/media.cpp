#include "../common/nb.h"
#include "sound.h"
#include <LayerShellQt/Window>

static const S mediaService = "org.neonlightning.NeonBox.Media";
static const L audioActions = words("louder quieter mute micmute");
static const QMap<S, S> playerActions{
    {"play-pause", "Play / pause"}, {"previous", "Previous track"}, {"next", "Next track"}, {"stop", "Stop"}};
class Feedback : public QWidget {
    Theme style;
    S label;
    int percent;

  public:
    Feedback(QScreen *screen, J config, S text, int value)
        : QWidget(nullptr,
                  Qt::FramelessWindowHint | Qt::WindowDoesNotAcceptFocus | Qt::WindowTransparentForInput),
          style(currentStyle(config), config), label(text), percent(value) {
        using Layer = LayerShellQt::Window;
        setScreen(screen);
        setAttribute(Qt::WA_ShowWithoutActivating);
        setFixedSize(320, 76);
        create();
        windowHandle()->setScreen(screen);
        auto layer = Layer::get(windowHandle());
        layer->setLayer(Layer::LayerOverlay);
        layer->setKeyboardInteractivity(Layer::KeyboardInteractivityNone);
        layer->setScreenConfiguration(Layer::ScreenFromQWindow);
        layer->setAnchors(Layer::AnchorBottom);
        layer->setMargins({0, 0, 0, 72});
        layer->setExclusiveZone(0);
        layer->setScope("neonbox-feedback");
        show();
    }
    void paintEvent(QPaintEvent *) override {
        QPainter p(this);
        p.drawImage(rect(), style.texture("menu.frame", size(), style.background("menu.frame")));
        p.setFont(style.font("menu.frame"));
        p.setPen(style.foreground("menu.frame"));
        p.drawText(rect().adjusted(8, 0, -8, percent < 0 ? 0 : -16), Qt::AlignCenter,
                   p.fontMetrics().elidedText(label, Qt::ElideRight, width() - 20));
        if (percent >= 0) {
            QColor color = style.foreground("menu.frame");
            p.fillRect(18, 51, 284, 7, QColor(color.red(), color.green(), color.blue(), 60));
            p.fillRect(18, 51, 284 * qBound(0, percent, 100) / 100, 7, color);
        }
        style.frame(p, rect(), "menu", style.num("menu.borderwidth", 1));
    }
};
class Media : public QObject {
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.neonlightning.NeonBox.Media")
    QPointer<Feedback> display;
    QQueue<S> queue;
    bool busy = false;
    void finish(S label, int value = -1) {
        auto config = cfg();
        if (config["mediaOsd"].toBool(true) && qApp->primaryScreen()) {
            auto output = qApp->primaryScreen();
            for (auto line : windowSnapshot().split('\n')) {
                auto row = line.split(' ');
                if (row.size() == 9 && row[0] == "W" && row[2] == "1")
                    for (auto s : qApp->screens())
                        if (s->name() == S::fromUtf8(row[6]))
                            output = s;
            }
            delete display.data();
            display = new Feedback(output, config, label, value);
            QTimer::singleShot(1150, display, &QObject::deleteLater);
        }
        busy = false;
        QTimer::singleShot(0, this, [this] { next(); });
    }
    void task(S program, L args, std::function<void(S)> done) {
        auto proc = new QProcess(this);
        auto env = QProcessEnvironment::systemEnvironment();
        env.insert("LC_ALL", "C");
        proc->setProcessEnvironment(env);
        connect(proc, &QProcess::finished, this, [=](int status, QProcess::ExitStatus state) {
            proc->deleteLater();
            if (status != 0 || state != QProcess::NormalExit)
                return finish(program == "playerctl" ? "No player available" : "Audio unavailable");
            done(S::fromUtf8(proc->readAllStandardOutput()).trimmed());
        });
        connect(proc, &QProcess::errorOccurred, this, [=](QProcess::ProcessError err) {
            if (err == QProcess::FailedToStart) {
                proc->deleteLater();
                finish("Install " + program);
            }
        });
        QTimer::singleShot(2000, proc, &QProcess::kill);
        proc->start(program, args);
    }
    void playback(S action) {
        // Ask all players concurrently so a stale service cannot stall the queue.
        auto bus = QDBusConnection::sessionBus();
        auto list = QDBusMessage::createMethodCall("org.freedesktop.DBus", "/org/freedesktop/DBus",
                                                   "org.freedesktop.DBus", "ListNames");
        auto names = new QDBusPendingCallWatcher(bus.asyncCall(list, 600), this);
        connect(names, &QDBusPendingCallWatcher::finished, this, [=] {
            QDBusPendingReply<QStringList> reply = *names;
            names->deleteLater();
            L players;
            if (reply.isValid())
                for (auto name : reply.value())
                    if (name.startsWith("org.mpris.MediaPlayer2."))
                        players << name;
            if (players.isEmpty()) {
                if (QStandardPaths::findExecutable("playerctl").isEmpty())
                    return finish("No player available");
                return task("playerctl", {action}, [=](S) { finish(playerActions[action]); });
            }
            struct Selection {
                int pending, priority = 0;
                S service;
            };
            auto choice = QSharedPointer<Selection>::create();
            choice->pending = players.size();
            S path = "/org/mpris/MediaPlayer2", iface = "org.mpris.MediaPlayer2.Player";
            for (auto name : players) {
                auto get =
                    QDBusMessage::createMethodCall(name, path, "org.freedesktop.DBus.Properties", "Get");
                get << iface << "PlaybackStatus";
                auto status = new QDBusPendingCallWatcher(bus.asyncCall(get, 450), this);
                connect(status, &QDBusPendingCallWatcher::finished, this, [=] {
                    QDBusPendingReply<QDBusVariant> result = *status;
                    status->deleteLater();
                    if (result.isValid()) {
                        auto state = result.value().variant().toString();
                        int rank = state == "Playing" ? 3 : state == "Paused" ? 2 : 1;
                        if (rank > choice->priority || (rank == choice->priority && name < choice->service)) {
                            choice->priority = rank;
                            choice->service = name;
                        }
                    }
                    if (--choice->pending)
                        return;
                    if (choice->service.isEmpty())
                        return finish("No player available");
                    static const QMap<S, S> methods{{"play-pause", "PlayPause"},
                                                    {"previous", "Previous"},
                                                    {"next", "Next"},
                                                    {"stop", "Stop"}};
                    auto cmd = QDBusMessage::createMethodCall(choice->service, path, iface, methods[action]);
                    auto sent = new QDBusPendingCallWatcher(bus.asyncCall(cmd, 1000), this);
                    connect(sent, &QDBusPendingCallWatcher::finished, this, [=] {
                        sent->deleteLater();
                        finish(sent->isError() ? "Playback unavailable" : playerActions[action]);
                    });
                });
            }
        });
    }
    void wireAction(S action) {
        bool mic = action == "micmute", toggle = mic || action == "mute";
        S target = mic ? "@DEFAULT_AUDIO_SOURCE@" : "@DEFAULT_AUDIO_SINK@";
        int step = qBound(1, cfg()["volumeStep"].toInt(5), 20);
        L args = toggle ? L{"set-mute", target, "toggle"}
                        : L{"set-volume", "-l", "1.0", target,
                            S::number(step) + (action == "louder" ? "%+" : "%-")};
        task("wpctl", args, [=](S) {
            Q_EMIT VolumeChanged();
            task("wpctl", {"get-volume", target}, [=](S reply) {
                int value = wireVolume(reply);
                if (value < 0)
                    return finish("Volume unavailable");
                if (toggle)
                    return finish(S(mic ? "Microphone" : "Sound") +
                                  (reply.contains("[MUTED]") ? " muted" : " on"));
                finish("Volume   " + S::number(value) + "%", value);
            });
        });
    }
    void next() {
        if (busy || queue.isEmpty())
            return;
        busy = true;
        auto action = queue.dequeue();
        if (playerActions.contains(action))
            return playback(action);
        if (wirePlumberOnly())
            return wireAction(action);
        if (action == "mute" || action == "micmute") {
            bool mic = action == "micmute";
            S target = mic ? "@DEFAULT_SOURCE@" : "@DEFAULT_SINK@", kind = mic ? "source" : "sink";
            task(audioProgram(), {"set-" + kind + "-mute", target, "toggle"}, [=](S) {
                task(audioProgram(), {"get-" + kind + "-mute", target}, [=](S reply) {
                    finish(S(mic ? "Microphone" : "Sound") + (reply.endsWith("yes") ? " muted" : " on"));
                });
            });
            return;
        }
        task(audioProgram(), {"get-sink-volume", "@DEFAULT_SINK@"}, [=](S response) {
            auto match = QRegularExpression("([0-9]+)%").match(response);
            if (!match.hasMatch())
                return finish("Volume unavailable");
            int step = qBound(1, cfg()["volumeStep"].toInt(5), 20);
            int level = qBound(0, match.captured(1).toInt() + (action == "louder" ? step : -step), 100);
            task(audioProgram(), {"set-sink-volume", "@DEFAULT_SINK@", S::number(level) + "%"},
                 [=](S) { finish("Volume   " + S::number(level) + "%", level); });
        });
    }

  public:
    Media(QObject *owner) : QObject(owner) {
        auto bus = QDBusConnection::sessionBus();
        bus.registerObject("/Media", this,
                           QDBusConnection::ExportAllSlots | QDBusConnection::ExportAllSignals);
        bus.registerService(mediaService);
    }
  Q_SIGNALS:
    void VolumeChanged();
  public Q_SLOTS:
    bool control(const QString &action) {
        if (queue.size() >= 24 || (!audioActions.contains(action) && !playerActions.contains(action)))
            return false;
        queue.enqueue(action);
        next();
        return true;
    }
};
#include "media.moc"
void startMedia(QObject *owner) {
    new Media(owner);
}
int mediaControl(S action) {
    QDBusInterface remote(mediaService, "/Media", mediaService);
    QDBusReply<bool> result = remote.call("control", action);
    return result.value() ? 0 : 1;
}
