#include "../common/ui.h"
#include <poll.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>

void drawDial(QPainter &p, QRect area, QTime time, QColor color, bool seconds) {
    p.save();
    p.setRenderHint(QPainter::Antialiasing);
    int side = qMin(area.width(), area.height());
    p.translate(QRectF(area).center());
    p.scale(side / 100., side / 100.);
    bool small = side < 46;
    auto stroke = [&](double width) { return QPen(color, width, Qt::SolidLine, Qt::RoundCap); };
    p.setPen(stroke(small ? 6 : 2));
    p.setBrush(Qt::NoBrush);
    p.drawEllipse(QPointF(), 46, 46);
    for (int i = 0; i < 60; i++) {
        if (!small || i % 15 == 0) {
            p.setPen(stroke(small ? 5 : i % 5 == 0 ? 2.8 : 1));
            p.drawLine(0, -42, 0, i % 5 == 0 ? -36 : -40);
        }
        p.rotate(6);
    }
    auto hand = [&](double degrees, double length, double width) {
        p.save();
        p.rotate(degrees);
        p.setPen(stroke(width));
        p.drawLine(QPointF(0, 2), QPointF(0, -length));
        p.restore();
    };
    hand((time.hour() % 12) * 30 + time.minute() * .5, 23, small ? 9 : 5);
    hand(time.minute() * 6 + time.second() * .1, 33, small ? 6 : 3);
    if (seconds && !small)
        hand(time.second() * 6, 39, 1);
    p.setPen(Qt::NoPen);
    p.setBrush(color);
    p.drawEllipse(QPointF(), 3, 3);
    p.restore();
}
namespace {
int invalid(S message) {
    qWarning().noquote() << message;
    return 2;
}
int runner() {
    QDialog dlg;
    dlg.setWindowTitle("NeonBox Run");
    dlg.setMinimumWidth(460);
    auto p = new QVBoxLayout(&dlg);
    p->addWidget(sectionLabel("Run a command"));
    auto input = new QLineEdit;
    input->setPlaceholderText("Application or shell command");
    p->addWidget(input);
    QSet<S> programs;
    for (S dir : qEnvironmentVariable("PATH").split(':', Qt::SkipEmptyParts))
        for (S entry : QDir(dir).entryList(QDir::Files | QDir::Executable))
            programs.insert(entry);
    auto items = programs.values();
    items.sort(Qt::CaseInsensitive);
    auto complete = new QCompleter(items, input);
    complete->setCaseSensitivity(Qt::CaseInsensitive);
    input->setCompleter(complete);
    auto r = line(p);
    push(r, "Applications…", [=] {
        auto menu = new QMenu(input);
        menu->setAttribute(Qt::WA_DeleteOnClose);
        fillApplicationMenu(menu, cfg()["menuLayout"], [input](App app) {
            launch(app.id);
            input->window()->close();
        });
        menu->popup(QCursor::pos());
    })->setAutoDefault(false);
    r->addStretch();
    push(r, "Cancel", [&] { dlg.reject(); })->setAutoDefault(false);
    auto go = push(r, "Run", [&] {
        S cmd = input->text().trimmed();
        if (!cmd.isEmpty()) {
            run("/bin/sh", {"-c", cmd});
            dlg.accept();
        }
    });
    go->setDefault(true);
    dlg.exec();
    return 0;
}
int backdrop(S mode, L args) {
    J bg;
    if (mode == "setbg") {
        if (args.isEmpty() || args.size() > 2 ||
            !words("fill fit stretch center original").contains(args.value(1, "fill")))
            return invalid("setbg IMAGE [fill|fit|stretch|original]");
        S path = QFileInfo(args[0]).canonicalFilePath();
        if (path.isEmpty() || !QImageReader(path).canRead())
            return invalid("Cannot load image");
        S fit = args.value(1, "fill");
        bg = {{"kind", "image"}, {"path", path}, {"mode", fit == "original" ? "center" : fit}};
    } else {
        if (args.size() == 1 && QColor(args[0]).isValid())
            bg = {{"kind", "solid"}, {"first", args[0]}};
        else if (args.size() == 3 && QColor(args[0]).isValid() && QColor(args[1]).isValid() &&
                 words("vertical horizontal diagonal").contains(args[2]))
            bg = {{"kind", "gradient"}, {"first", args[0]}, {"last", args[1]}, {"direction", args[2]}};
        else
            return invalid("setroot COLOR [COLOR vertical|horizontal|diagonal]");
    }
    auto c = cfg();
    c["background"] = bg;
    if (!writeFile(root() + "settings.json", QJsonDocument(c).toJson()) ||
        !writeFile(root() + "refresh", uid().toUtf8()))
        return invalid("Could not save wallpaper");
    return 0;
}
int openSnapshot() {
    int fd = socket(AF_UNIX, SOCK_DGRAM | SOCK_NONBLOCK | SOCK_CLOEXEC, 0);
    sockaddr_un local{};
    local.sun_family = AF_UNIX;
    if (fd >= 0 && ::bind(fd, (sockaddr *)&local, sizeof(sa_family_t)) == 0)
        return fd;
    if (fd >= 0)
        ::close(fd);
    return -1;
}
QByteArray receive(int fd) {
    QByteArray data(110000, 0);
    auto n = recv(fd, data.data(), data.size(), 0);
    return n > 0 ? data.left(n) : QByteArray();
}
S field(QByteArray value) {
    return S::fromUtf8(QByteArray::fromBase64(value));
}
int remote(L args) {
    S op = args.value(0).toLower();
    if (args.size() == 1) {
        if (desktopCommands.contains(op, Qt::CaseInsensitive))
            return sendCmd(op) ? 0 : 1;
        for (int i = 0; i < arrangementCommands.size(); ++i)
            if (op == arrangementCommands[i].toLower())
                return sendCmd("arrange", 0, i) ? 0 : 1;
    }
    if ((op == "list" || op == "inspect") && args.size() == 1) {
        QByteArray raw = windowSnapshot();
        if (raw.isEmpty())
            return invalid("No compositor response");
        QTextStream out(stdout);
        for (auto line : raw.split('\n')) {
            auto f = line.split(' ');
            if (op == "inspect") {
                if (f.size() == 8 && f[0] == "G")
                    out << line << '\n';
                continue;
            }
            if (f.size() == 3 && f[0] == "D")
                out << "Workspace " << (f[1] == "1" ? "* " : "  ") << field(f[2]) << '\n';
            if (f.size() == 9 && f[0] == "W")
                out << f[1] << " " << (f[2] == "1" ? "* " : "  ") << f[6] << " " << field(f[7]) << " "
                    << field(f[8]) << '\n';
        }
        return 0;
    }
    if (op == "layer" && args.size() >= 2 && args.size() <= 3 && words("2 4 6 8 10 12").contains(args[1])) {
        if (args.size() == 3 && args[2].toInt() <= 0)
            return invalid("Expected a window ID");
        return sendCmd("layer", args.value(2).toInt(), args[1].toInt()) ? 0 : 1;
    }
    if (op == "output" && (args.size() == 2 || args.size() == 3)) {
        if (!QRegularExpression("^[A-Za-z0-9_.-]{1,88}$").match(args[1]).hasMatch() ||
            (args.size() == 3 && args[2].toInt() <= 0))
            return invalid("Expected output CONNECTOR [WINDOW_ID]");
        return sendCmd("output:" + args[1], args.value(2).toInt()) ? 0 : 1;
    }
    bool ws = op == "workspace";
    if (!words("menu controls activate min max shade close full stick above below left right move resize "
               "remember mark join next previous groupapp movetableft movetabright detach workspace "
               "sendtonexthead sendtoprevhead")
             .contains(op) ||
        args.size() > (ws ? 3 : 2) || (ws && args.size() < 2) || (args.size() > 1 && args[1].toInt() < 1) ||
        (args.size() == 3 && args[2].toInt() < 1))
        return invalid("remote list | workspace NUMBER [WINDOW_ID] | ACTION [WINDOW_ID]");
    int id = args.value(ws ? 2 : 1).toInt();
    if (op == "controls" && !id)
        return invalid("controls requires a window ID");
    if (!sendCmd(op, id, ws ? args[1].toInt() - 1 : 0))
        return invalid("Cannot contact NeonBox");
    return 0;
}
int pager() {
    int fd = openSnapshot();
    if (fd < 0)
        return invalid("Cannot connect to workspace service");
    QDialog dlg;
    dlg.setWindowTitle("NeonBox Pager");
    QVBoxLayout p(&dlg);
    auto row = line(&p);
    auto windows = new QListWidget;
    windows->setMinimumWidth(360);
    p.addWidget(windows);
    auto hint = new QLabel("Click to focus a window · Right-click to move it");
    p.addWidget(hint);
    L names;
    QList<QPushButton *> buttons;
    QSocketNotifier watch(fd, QSocketNotifier::Read);
    QByteArray previous;
    QObject::connect(&watch, &QSocketNotifier::activated, &dlg, [&] {
        auto raw = receive(fd);
        if (raw.isEmpty() || raw == previous)
            return;
        previous = raw;
        L next;
        int active = 0;
        windows->clear();
        for (auto entry : raw.split('\n')) {
            auto f = entry.split(' ');
            if (f.size() == 3 && f[0] == "D") {
                if (f[1] == "1")
                    active = next.size();
                next << field(f[2]);
            }
            if (f.size() == 9 && f[0] == "W") {
                if (field(f[7]) == QGuiApplication::desktopFileName())
                    continue;
                S title = field(f[8]);
                auto item = new QListWidgetItem((f[3] == "1" ? "↓ " : "") + title, windows);
                item->setData(Qt::UserRole, f[1].toInt());
                item->setData(Qt::UserRole + 1, f[6]);
                item->setToolTip(field(f[7]) + " · " + f[6]);
            }
        }
        if (next != names) {
            qDeleteAll(buttons);
            buttons.clear();
            names = next;
            for (int i = 0; i < names.size(); ++i) {
                auto b = push(row, names[i], [i] { sendCmd("workspace", 0, i); });
                b->setCheckable(true);
                b->setAutoDefault(false);
                buttons << b;
            }
        }
        for (int i = 0; i < buttons.size(); ++i) {
            buttons[i]->setChecked(i == active);
            buttons[i]->setText((i == active ? "● " : "") + names[i]);
        }
        hint->setText(windows->count() ? "Click to focus a window · Right-click to move it"
                                       : "No other windows on this workspace");
    });
    QObject::connect(windows, &QListWidget::itemClicked, &dlg,
                     [](QListWidgetItem *item) { sendCmd("activate", item->data(Qt::UserRole).toInt()); });
    windows->setContextMenuPolicy(Qt::CustomContextMenu);
    QObject::connect(windows, &QWidget::customContextMenuRequested, &dlg, [&](QPoint pos) {
        auto item = windows->itemAt(pos);
        if (!item)
            return;
        int id = item->data(Qt::UserRole).toInt();
        QMenu menu;
        for (int i = 0; i < names.size(); ++i)
            menu.addAction("Move to " + names[i], &dlg, [=] { sendCmd("workspace", id, i); });
        monitorMenu(&menu, id, item->data(Qt::UserRole + 1).toString());
        menu.exec(windows->mapToGlobal(pos));
    });
    // Recover after a compositor handover or a dropped datagram.
    QTimer resync;
    auto subscribe = [fd] { sendCmd("watch-tasks", 0, 0, fd); };
    QObject::connect(&resync, &QTimer::timeout, &dlg, subscribe);
    resync.start(30000);
    subscribe();
    dlg.exec();
    sendCmd("unwatch-tasks", 0, 0, fd);
    ::close(fd);
    return 0;
}
class ClockFace : public QWidget {
    QSettings prefs{root() + "clock.ini", QSettings::IniFormat};
    Theme style{currentStyle(cfg()), cfg()};
    QTimer timer;
    bool date = false, pressed = false;
    QPoint start;
    QTimeZone zone;
    S pattern, display;
    void refresh() {
        auto now = QDateTime::currentDateTime().toTimeZone(zone);
        S label = date ? now.toString("ddd d MMM") : now.toString(pattern);
        if (label != display) {
            display = label;
            update();
        }
        setToolTip(now.toString("dddd, d MMMM yyyy · t") +
                   "\nClick for date · Right-click for options · Drag to move");
    }
    void configure() {
        bool twelve = prefs.value("twelve", false).toBool();
        pattern = twelve ? "h:mm" : "HH:mm";
        if (prefs.value("seconds", true).toBool())
            pattern += ":ss";
        if (twelve)
            pattern += " AP";
        zone = QTimeZone(prefs.value("zone").toByteArray());
        if (!zone.isValid())
            zone = QTimeZone::systemTimeZone();
        auto f = style.font("toolbar.clock");
        f.setPointSize(qMax(10, f.pointSize() + 1));
        setFont(f);
        auto fm = fontMetrics();
        int w = fm.horizontalAdvance(QTime(12, 58, 58).toString(pattern));
        for (int d = 1; d <= 366; d++)
            w = qMax(w, fm.horizontalAdvance(QDate(2024, 1, 1).addDays(d - 1).toString("ddd d MMM")));
        if (prefs.value("analog", false).toBool())
            resize(148, 148);
        else
            resize(w + 26, qMax(fm.height() + 10, style.num("toolbar.height", 24, 80)));
        prefs.sync();
        refresh();
    }
    void options() {
        QMenu menu(this);
        auto pal = menu.palette();
        for (auto role : {QPalette::Window, QPalette::Base, QPalette::Button})
            pal.setColor(role, style.background("menu.frame"));
        for (auto role : {QPalette::Text, QPalette::WindowText, QPalette::ButtonText})
            pal.setColor(role, style.foreground("menu.frame"));
        pal.setColor(QPalette::Highlight, style.background("menu.hilite"));
        pal.setColor(QPalette::HighlightedText, style.foreground("menu.hilite"));
        menu.setPalette(pal);
        menu.setFont(style.font("menu.frame"));
        auto now = QDateTime::currentDateTime();
        menu.addSection(now.toTimeZone(zone).toString("dddd, d MMMM yyyy"));
        auto choose = [&](S name, QByteArray id) {
            auto time = id.isEmpty() ? now : now.toTimeZone(QTimeZone(id));
            auto action = menu.addAction(name + "\t" + time.toString(pattern), this, [this, id] {
                prefs.setValue("zone", id);
                date = false;
                configure();
            });
            action->setCheckable(true);
            action->setChecked(id == prefs.value("zone").toByteArray());
        };
        choose("Local time", {});
        L zones = prefs.value("zones", L{"UTC"}).toStringList();
        for (auto id : zones)
            if (QTimeZone::isTimeZoneIdAvailable(id.toUtf8()))
                choose(id, id.toUtf8());
        menu.addAction("Add time zone…", this, [this, zones]() mutable {
            L names;
            for (auto id : QTimeZone::availableTimeZoneIds())
                names << S::fromUtf8(id);
            bool ok = false;
            S id = QInputDialog::getItem(this, "World clocks", "Time zone", names, 0, true, &ok);
            if (!ok || !names.contains(id))
                return;
            if (!zones.contains(id))
                zones << id;
            prefs.setValue("zones", zones);
            prefs.setValue("zone", id);
            date = false;
            configure();
        });
        if (!zones.isEmpty()) {
            auto remove = menu.addMenu("Remove time zone");
            for (auto id : zones)
                remove->addAction(id, this, [this, zones, id]() mutable {
                    zones.removeAll(id);
                    prefs.setValue("zones", zones);
                    if (prefs.value("zone").toString() == id)
                        prefs.remove("zone");
                    configure();
                });
        }
        menu.addSeparator();
        auto option = [&](S name, S key, bool def) {
            auto action = menu.addAction(name);
            action->setCheckable(true);
            action->setChecked(prefs.value(key, def).toBool());
            connect(action, &QAction::triggered, this, [this, key](bool on) {
                prefs.setValue(key, on);
                configure();
            });
        };
        option("Analog clock", "analog", false);
        auto layers = menu.addMenu("Layer");
        QActionGroup group(layers);
        for (auto pair : QList<QPair<int, S>>{{6, "Stay on top"}, {8, "Normal"}, {10, "Stay on bottom"}}) {
            auto a = layers->addAction(pair.second, this, [this, pair] {
                prefs.setValue("layer", pair.first);
                prefs.sync();
                sendCmd("clocklayer", QCoreApplication::applicationPid(), pair.first);
            });
            group.addAction(a);
            a->setCheckable(true);
            a->setChecked(pair.first == prefs.value("layer", 8).toInt());
        }
        option("Show seconds", "seconds", true);
        option("12-hour time", "twelve", false);
        menu.addSeparator();
        menu.addAction("Close clock", this, &QWidget::close);
        menu.exec(QCursor::pos());
    }
    void paintEvent(QPaintEvent *) override {
        QPainter p(this);
        p.drawImage(rect(), style.texture("toolbar", size(), style.background("toolbar")));
        if (style.get("toolbar.clock").compare("ParentRelative", Qt::CaseInsensitive) != 0)
            p.drawImage(rect(), style.texture("toolbar.clock", size(), style.background("toolbar")));
        style.frame(p, rect(), "toolbar", qMax(1, style.num("toolbar.borderwidth", 1, 8)));
        if (!date && prefs.value("analog", false).toBool()) {
            drawDial(p, rect().adjusted(3, 3, -3, -3), QDateTime::currentDateTime().toTimeZone(zone).time(),
                     style.foreground("toolbar.clock"), prefs.value("seconds", true).toBool());
            return;
        }
        p.setPen(style.foreground("toolbar.clock"));
        p.drawText(rect(), Qt::AlignCenter, display);
    }
    void mousePressEvent(QMouseEvent *e) override {
        if (e->button() == Qt::RightButton) {
            options();
            return;
        }
        if (e->button() == Qt::LeftButton) {
            pressed = true;
            start = e->pos();
        }
    }
    void mouseMoveEvent(QMouseEvent *e) override {
        if (pressed && (e->buttons() & Qt::LeftButton) &&
            (start - e->pos()).manhattanLength() >= QApplication::startDragDistance()) {
            pressed = false;
            windowHandle()->startSystemMove();
        }
    }
    void mouseReleaseEvent(QMouseEvent *e) override {
        if (pressed && e->button() == Qt::LeftButton) {
            pressed = false;
            date = !date;
            refresh();
        }
    }

  public:
    ClockFace(bool framed) {
        if (!framed)
            setWindowFlag(Qt::FramelessWindowHint);
        setWindowTitle("NeonBox Clock");
        configure();
        if (prefs.contains("layer"))
            QTimer::singleShot(250, this, [this] {
                sendCmd("clocklayer", QCoreApplication::applicationPid(), prefs.value("layer", 8).toInt());
            });
        connect(&timer, &QTimer::timeout, this, [this] { refresh(); });
        timer.start(1000);
    }
};
int clockWindow(bool framed) {
    ClockFace face(framed);
    face.show();
    return qApp->exec();
}
int updateConfigs() {
    S path = root() + "settings.json";
    if (QFile::exists(path)) {
        if (!QJsonDocument::fromJson(readFile(path)).isObject())
            return invalid("Invalid settings file");
        if (!QFile::copy(path, path + "." + uid() + ".bak"))
            return invalid("Could not back up settings");
    }
    auto settings = cfg();
    if (!writeFile(path, QJsonDocument(settings).toJson()))
        return invalid("Unable to update settings");
    generate(settings);
    return 0;
}
} // namespace
QByteArray windowSnapshot(bool pick) {
    int fd = openSnapshot();
    if (fd < 0)
        return {};
    sendCmd(pick ? "pick" : "list", 0, 0, fd);
    pollfd event{fd, POLLIN, 0};
    auto raw = poll(&event, 1, 800) > 0 ? receive(fd) : QByteArray();
    ::close(fd);
    return raw;
}
int utility(S mode, L args) {
    if (mode == "run")
        return runner();
    if (mode == "clock")
        return clockWindow(args.contains("--windowed"));
    if (mode == "pager")
        return pager();
    if (mode == "remote")
        return remote(args);
    if (mode == "autostart")
        return autostart(args.value(0) == "--login");
    if (mode == "update-configs")
        return updateConfigs();
    return backdrop(mode, args);
}

int screenshot() {
    QDialog dlg;
    dlg.setWindowTitle("NeonBox Screenshot");
    auto layout = new QVBoxLayout(&dlg);
    auto target = new QComboBox;
    target->addItem("Full desktop", "all");
    for (auto screen : qApp->screens())
        target->addItem("Screen · " + screen->name(), screen->name());
    target->addItem("Select a window…", "window");
    target->addItem("Select an area…", "region");
    layout->addWidget(target);
    auto delay = spin(0, 60, 0, " seconds");
    auto f = form(layout);
    f->addRow("Delay", delay);
    auto buttons = new QDialogButtonBox(QDialogButtonBox::Cancel);
    auto capture = buttons->addButton("Capture", QDialogButtonBox::AcceptRole);
    QObject::connect(capture, &QPushButton::clicked, &dlg, &QDialog::accept);
    QObject::connect(buttons, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
    layout->addWidget(buttons);
    if (!dlg.exec())
        return 0;
    QEventLoop wait;
    QTimer::singleShot(250 + 1000 * delay->value(), &wait, &QEventLoop::quit);
    wait.exec();
    S mode = target->currentData().toString();
    QByteArray png;
    QBuffer buffer(&png);
    buffer.open(QIODevice::WriteOnly);
    try {
        auto frame = desktopImage(mode);
        if (frame.isNull())
            return 0;
        if (!frame.save(&buffer, "PNG"))
            throw S("Cannot encode the captured image.");
    } catch (const S &why) {
        QMessageBox::warning(nullptr, "Screenshot", why);
        return 1;
    }
    S folder = QStandardPaths::writableLocation(QStandardPaths::PicturesLocation);
    S file = QFileDialog::getSaveFileName(
        nullptr, "Save screenshot",
        folder + "/NeonBox-" + QDateTime::currentDateTime().toString("yyyyMMdd-HHmmss") + ".png",
        "PNG (*.png)");
    if (!file.isEmpty() && !writeFile(file, png)) {
        QMessageBox::warning(nullptr, "Screenshot", "Cannot save the image.");
        return 1;
    }
    return 0;
}

int notificationCenter() {
    QDialog dlg;
    dlg.resize(580, 430);
    dlg.setWindowTitle("NeonBox Notifications");
    auto layout = new QVBoxLayout(&dlg);
    auto quiet = new QCheckBox("Do not disturb");
    layout->addWidget(quiet);
    auto entries = new QPlainTextEdit;
    entries->setReadOnly(true);
    layout->addWidget(entries);
    auto call = [](L args) {
        QDBusInterface service("org.freedesktop.Notifications", "/org/freedesktop/Notifications",
                               "org.freedesktop.Notifications");
        QDBusReply<QString> reply = service.call("Control", args.first());
        return reply.isValid() ? reply.value() : S("Notification service unavailable");
    };
    auto update = [=] {
        QSignalBlocker block(quiet);
        auto modes = call({"mode"});
        quiet->setChecked(modes.contains("do-not-disturb"));
        if (modes == "Notification service unavailable") {
            entries->setPlainText(modes);
            quiet->setEnabled(false);
            return;
        }
        quiet->setEnabled(true);
        entries->setPlainText("Active\n" + call({"list"}) + "\n\nHistory\n" + call({"history"}));
    };
    QObject::connect(quiet, &QCheckBox::toggled, &dlg, [=](bool on) {
        call({on ? "quiet" : "resume"});
        update();
    });
    auto row = line(layout);
    push(row, "Refresh", update);
    push(row, "Restore latest", [=] {
        call({"restore"});
        update();
    });
    push(row, "Dismiss all", [=] {
        call({"dismiss", "-a"});
        update();
    });
    update();
    dlg.exec();
    return 0;
}
