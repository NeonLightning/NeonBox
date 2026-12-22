#include "../common/nb.h"
#include <LayerShellQt/Window>
class Notices : public QObject {
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.freedesktop.Notifications")
    struct Notice {
        uint id;
        S app, icon, title, body;
        L actions;
        bool transient, critical;
        int timeout;
    };
    uint counter = 0;
    bool quiet = false;
    QList<Notice> active, history;
    QPointer<QWidget> popup;
    uint showing = 0;
    QTimer expiry;
    S text(const Notice &n) const { return n.app + "  ·  " + n.title + "\n" + n.body; }
    void archive(Notice n) {
        if (n.transient)
            return;
        n.actions.clear();
        history.prepend(n);
        if (history.size() > 100)
            history.removeLast();
    }
    void hide() {
        expiry.stop();
        showing = 0;
        if (popup) {
            popup->hide();
            popup->deleteLater();
            popup = nullptr;
        }
    }
    void dismiss(uint id, uint reason) {
        for (int i = 0; i < active.size(); ++i)
            if (active[i].id == id) {
                archive(active.takeAt(i));
                if (id == showing)
                    hide();
                Q_EMIT NotificationClosed(id, reason);
                showNext();
                return;
            }
    }
    void showNext() {
        if (popup || active.isEmpty() || quiet)
            return;
        auto n = active.first();
        showing = n.id;
        auto w = new QWidget(nullptr, Qt::FramelessWindowHint | Qt::WindowDoesNotAcceptFocus);
        popup = w;
        w->setAttribute(Qt::WA_ShowWithoutActivating);
        w->setFixedWidth(370);
        auto layout = new QVBoxLayout(w);
        auto top = new QHBoxLayout;
        layout->addLayout(top);
        auto icon = new QLabel;
        icon->setPixmap(QIcon::fromTheme(n.icon, QIcon::fromTheme("dialog-information")).pixmap(22));
        top->addWidget(icon);
        auto title = new QLabel;
        title->setTextFormat(Qt::PlainText);
        title->setText(title->fontMetrics().elidedText(n.app, Qt::ElideRight, 260));
        top->addWidget(title, 1);
        auto close = new QToolButton;
        close->setText("×");
        top->addWidget(close);
        connect(close, &QToolButton::clicked, w, [this, n] { dismiss(n.id, 2); });
        for (auto t : {n.title, n.body}) {
            if (t.isEmpty())
                continue;
            auto l = new QLabel;
            l->setTextFormat(Qt::PlainText);
            l->setWordWrap(true);
            l->setText(t.left(750));
            l->setMaximumHeight(154);
            auto font = l->font();
            font.setBold(t == n.title);
            l->setFont(font);
            layout->addWidget(l);
        }
        if (n.actions.size() >= 2) {
            auto row = new QHBoxLayout;
            layout->addLayout(row);
            for (int i = 0; i + 1 < n.actions.size() && i < 8; i += 2) {
                auto key = n.actions[i];
                auto button = new QPushButton(key == "default" ? "Open" : n.actions[i + 1].left(20));
                button->setMinimumWidth(0);
                row->addWidget(button);
                connect(button, &QPushButton::clicked, w, [this, n, key] {
                    Q_EMIT ActionInvoked(n.id, key);
                    dismiss(n.id, 2);
                });
            }
        }
        using Layer = LayerShellQt::Window;
        // Re-read on each popup. A profile change or reconnect can replace
        // both the connector and its QScreen while this service stays alive.
        const auto primary = QJsonDocument::fromJson(readFile(root() + "display-live.json"))
                                 .object().value("primary").toString();
        QScreen *target = qApp->primaryScreen();
        for (auto screen : qApp->screens()) {
            if (screen->name() == primary) {
                target = screen;
                break;
            }
        }
        w->setScreen(target);
        w->winId();
        w->windowHandle()->setScreen(target);
        auto layer = Layer::get(w->windowHandle());
        layer->setScreenConfiguration(Layer::ScreenFromQWindow);
        layer->setLayer(Layer::LayerOverlay);
        layer->setAnchors(Layer::Anchors(Layer::AnchorTop) | Layer::AnchorRight);
        layer->setKeyboardInteractivity(Layer::KeyboardInteractivityNone);
        layer->setExclusiveZone(0);
        layer->setMargins({0, 12, 12, 0});
        layer->setScope("neonbox-notifications");
        w->show();
        if (n.timeout > 0)
            expiry.start(n.timeout);
    }

  public:
    Notices() {
        expiry.setSingleShot(true);
        connect(&expiry, &QTimer::timeout, this, [this] { dismiss(showing, 1); });
    }
  Q_SIGNALS:
    void NotificationClosed(uint id, uint reason);
    void ActionInvoked(uint id, const QString &action);
  public Q_SLOTS:
    QStringList GetCapabilities() { return {"body", "actions"}; }
    QString GetServerInformation(QString &vendor, QString &version, QString &spec) {
        vendor = "NeonBox";
        version = "1.0";
        spec = "1.2";
        return "NeonBox";
    }
    uint Notify(const QString &app, uint replaces, const QString &icon, const QString &summary,
                const QString &body, const QStringList &actions, const QVariantMap &hints, int timeout) {
        int index = -1;
        if (replaces)
            for (int i = 0; i < active.size(); i++)
                if (active[i].id == replaces)
                    index = i;
        bool critical = hints.value("urgency").toInt() == 2;
        Notice n{index < 0 ? ++counter : replaces,
                 app.left(128),
                 icon.left(256),
                 summary.left(512),
                 body.left(4096),
                 actions.mid(0, 8),
                 hints.value("transient").toBool(),
                 critical,
                 timeout < 0 ? (critical ? 0 : 6000) : timeout};
        if (index >= 0) {
            active[index] = n;
            if (showing == n.id)
                hide();
        } else if (quiet) {
            archive(n);
            QTimer::singleShot(0, this, [this, n] { Q_EMIT NotificationClosed(n.id, 1); });
        } else {
            if (active.size() >= 50)
                dismiss(active.first().id, 1);
            active.append(n);
        }
        if (!quiet && showing && showing != n.id && index < 0) {
            if (active.first().timeout == 0) {
                hide();
                active.prepend(active.takeLast());
            }
        }
        showNext();
        return n.id;
    }
    void CloseNotification(uint id) { dismiss(id, 3); }
    QString Control(const QString &command) {
        if (command == "quiet") {
            quiet = true;
            hide();
        }
        if (command == "resume") {
            quiet = false;
            showNext();
        }
        if (command == "mode")
            return quiet ? "do-not-disturb" : "normal";
        if (command == "dismiss") {
            bool old = quiet;
            quiet = true;
            while (!active.isEmpty())
                dismiss(active.first().id, 2);
            quiet = old;
        }
        if (command == "restore" && !history.isEmpty()) {
            auto n = history.takeFirst();
            n.id = ++counter;
            hide();
            active.prepend(n);
            showNext();
        }
        L result;
        for (auto &n : command == "history" ? history : active)
            result << text(n);
        return result.join("\n\n");
    }
};
int notificationServer() {
    qApp->setQuitOnLastWindowClosed(false);
    Notices notices;
    auto bus = QDBusConnection::sessionBus();
    if (!bus.registerObject("/org/freedesktop/Notifications", &notices,
                            QDBusConnection::ExportAllSlots | QDBusConnection::ExportAllSignals) ||
        !bus.registerService("org.freedesktop.Notifications"))
        return 1;
    return qApp->exec();
}
#include "notifications.moc"
