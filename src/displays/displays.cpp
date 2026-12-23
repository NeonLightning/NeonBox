#include "../common/wayclient.h"
#include "output-management.h"
#include <QScopeGuard>
#include "../common/ui.h"
#include <LayerShellQt/Window>

namespace {
const L transforms = words("normal 90 180 270 flipped flipped-90 flipped-180 flipped-270");
#include "display-capabilities.inc"
struct Mode {
    QSize size;
    int refresh = 0; // millihertz
    bool operator==(const Mode &o) const { return size == o.size && refresh == o.refresh; }
    S rate() const { return S::number(refresh / 1000., 'f', 3); }
    S argument() const {
        return S("%1x%2").arg(size.width()).arg(size.height()) + (refresh ? "@" + rate() + "Hz" : S());
    }
};
struct Output {
    S name;
    QRect box;
    S transform;
    double scale = 1;
    bool adaptiveControl = false;
    S hdr;
    Mode mode;
    QList<Mode> modes;
    QSize preferred;
    J monitor;
    bool enabled = true, primary = false, adaptive = false;
    S mirror;
    bool operator==(const Output &o) const {
        return name == o.name && monitor == o.monitor && enabled == o.enabled &&
               (!enabled || (box == o.box && mode == o.mode && transform == o.transform && scale == o.scale &&
                             mirror == o.mirror && primary == o.primary && adaptive == o.adaptive));
    }
    QSize logicalSize() const {
        // Virtual heads may report no modes until turned on.
        auto size = mode.size.isEmpty() ? QSize(1280, 720) : mode.size;
        if (transform.endsWith("90") || transform.endsWith("270"))
            size.transpose();
        return {int(size.width() / scale), int(size.height() / scale)};
    }
};
using Outputs = QList<Output>;
int activeCount(const Outputs &outputs) {
    return std::count_if(outputs.cbegin(), outputs.cend(), [](const Output &o) { return o.enabled; });
}

#include "output.inc"
Outputs parseHeads(const A &heads) {
    Outputs result;
    auto routing = QJsonDocument::fromJson(readFile(root() + "display-live.json")).object();
    for (auto entry : heads) {
        auto head = entry.toObject();
        auto pos = head["position"].toObject();
        Output o;
        o.enabled = head["enabled"].toBool();
        o.name = head["name"].toString();
        o.primary = o.enabled && routing["primary"] == o.name;
        o.adaptiveControl = head["adaptive_control"].toBool();
        o.hdr = head["hdr_monitor"].toString();
        o.adaptive = head["adaptive_sync"].toBool();
        o.transform = head["transform"].toString("normal");
        o.scale = head["scale"].toDouble(1);
        for (const S &key : words("make model serial"))
            if (!head[key].toString().isEmpty())
                o.monitor[key] = head.value(key);
        for (QJsonValue m : head["modes"].toArray()) {
            Mode mode{{m["width"].toInt(), m["height"].toInt()}, qRound(m["refresh"].toDouble() * 1000)};
            if (mode.size.isEmpty() || mode.refresh < 0)
                continue;
            if (!o.modes.contains(mode))
                o.modes.append(mode);
            if (m["preferred"].toBool()) {
                o.preferred = mode.size;
                if (!o.enabled)
                    o.mode = mode;
            }
            if (m["current"].toBool())
                o.mode = mode;
        }
        if (!o.enabled && o.mode.size.isEmpty() && !o.modes.isEmpty())
            o.mode = o.modes.first();
        if ((o.enabled && o.mode.size.isEmpty()) || o.name.isEmpty() || !transforms.contains(o.transform) ||
            o.scale < .1 || o.scale > 16)
            throw S("Cannot determine the active display mode.");
        o.box = QRect(QPoint(pos["x"].toInt(), pos["y"].toInt()), o.logicalSize());
        result.append(o);
    }
    for (auto &o : result) {
        auto source = routing["mirrors"].toObject().value(o.name).toString();
        for (const auto &other : std::as_const(result))
            if (o.enabled && other.enabled && other.name == source && other.box == o.box)
                o.mirror = source;
    }
    if (!activeCount(result))
        throw S("No active displays reported by Wayland.");
    std::sort(result.begin(), result.end(), [](const Output &a, const Output &b) { return a.name < b.name; });
    return result;
}
Outputs query() {
    return parseHeads(DisplayConnection().read());
}
J history();
void writeHistory(const J &data);
bool recognizable(J monitor) {
    auto serial = monitor["serial"].toString().trimmed().toLower();
    auto model = monitor["model"].toString().trimmed().toLower();
    return (!serial.isEmpty() && serial != "unknown" && serial != "0") ||
           (!model.isEmpty() && model != "unknown" && !monitor["make"].toString().isEmpty());
}
// Assign bars and wallpaper to a stable monitor slot. Mirroring and native
// commands always use current connector names, even after a two-port swap.
J monitorSlots(const Outputs &outputs, J &data) {
    J slotsByName = data["monitorSlots"].toObject(), result;
    QSet<S> used;
    for (auto &o : outputs) {
        int count = std::count_if(outputs.begin(), outputs.end(),
                                  [&](const Output &other) { return other.monitor == o.monitor; });
        if (!recognizable(o.monitor) || count != 1) {
            result[o.name] = o.name;
            used.insert(o.name);
            continue;
        }
        L matches;
        for (auto id : slotsByName.keys())
            if (slotsByName.value(id) == o.monitor)
                matches << id;
        if (matches.size() == 1)
            result[o.name] = matches.first();
    }
    for (auto &o : outputs) {
        auto id = result.value(o.name).toString();
        if (id.isEmpty())
            continue;
        if (id != o.name && used.contains(id))
            result.remove(o.name);
        else
            used.insert(id);
    }
    for (auto &o : outputs) {
        if (result.contains(o.name))
            continue;
        S id = o.name;
        int suffix = 2;
        while (used.contains(id) || (slotsByName.contains(id) && slotsByName.value(id) != o.monitor))
            id = o.name + " #" + S::number(suffix++);
        result[o.name] = id;
        used.insert(id);
        slotsByName[id] = o.monitor;
    }
    if (!slotsByName.isEmpty())
        data["monitorSlots"] = slotsByName;
    return result;
}
void route(const Outputs &outputs) {
    S primary;
    J mirrors;
    for (auto &o : outputs)
        if (o.enabled) {
            if (o.primary)
                primary = o.name;
            if (!o.mirror.isEmpty())
                mirrors[o.name] = o.mirror;
        }
    auto catalog = history(), before = catalog;
    auto assignments = monitorSlots(outputs, catalog);
    if (catalog != before)
        writeHistory(catalog);
    auto data =
        QJsonDocument(J{{"primary", primary}, {"mirrors", mirrors}, {"assignments", assignments}}).toJson();
    auto file = root() + "display-live.json";
    if (readFile(file) != data) {
        if (!writeFile(file, data))
            throw S("Cannot update the preferred display.");
        writeFile(root() + "refresh", uid().toUtf8());
    }
    sendCmd("preferred:" + primary);
}
#include "apply-output.inc"
// A failed mode switch may have committed only some heads. Read them
// back before each retry so disconnected screens cannot block recovery.
void restoreLayout(const Outputs &saved) {
    S reason;
    for (int delay : {0, 150, 400, 900}) {
        if (delay)
            QThread::msleep(delay);
        try {
            auto before = query(), target = before;
            for (auto &head : target)
                for (const auto &original : saved)
                    if (head.name == original.name && head.monitor == original.monitor) {
                        head = original;
                        break;
                    }
            if (before == target) {
                route(target);
                return;
            }
            configureOutputs(target, before);
            route(target);
            if (query() == target)
                return;
            reason = "The compositor reported a different layout.";
        } catch (const S &error) {
            reason = error;
        }
    }
    throw S("Could not restore previous display settings. ") + reason;
}
// Some backends apply a subset of outputs before reporting an error.
bool overlaps(const Outputs &outputs);
void changeLayout(const Outputs &from, const Outputs &to) {
    configureOutputs(to, from, true);
    try {
        configureOutputs(to, from);
        route(to);
        auto accepted = query(), expected = to;
        if (accepted.size() == expected.size())
            for (int i = 0; i < expected.size(); ++i)
                if (expected[i].enabled && expected[i].mode.size.isEmpty()) {
                    expected[i].mode = accepted[i].mode;
                    expected[i].box.setSize(expected[i].logicalSize());
                }
        if (accepted.size() == expected.size())
            for (int i = 0; i < expected.size(); ++i)
                if (expected[i].enabled && accepted[i].adaptive != expected[i].adaptive)
                    throw S("Adaptive sync was rejected by ") + expected[i].name + ".";
        if (accepted != expected || overlaps(accepted))
            throw S("The displays did not accept all the requested changes.");
    } catch (const S &error) {
        try {
            restoreLayout(from);
        } catch (const S &restoreError) {
            throw error + "\n" + restoreError;
        }
        throw;
    }
}
S profilePath() {
    return root() + "display-profiles.json";
}
J displayProfile(const Outputs &outputs, bool login) {
    J positions, settings;
    for (const auto &o : outputs) {
        if (!o.enabled) {
            positions[o.name] = A{};
            settings[o.name] = J{{"monitor", o.monitor}, {"enabled", false}};
            continue;
        }
        positions[o.name] = A{o.box.x(), o.box.y(), o.box.width(), o.box.height()};
        settings[o.name] = J{{"monitor", o.monitor}, {"enabled", true},         {"primary", o.primary},
                             {"mirror", o.mirror},   {"adaptive", o.adaptive},  {"mode", o.mode.argument()},
                             {"scale", o.scale},     {"transform", o.transform}};
    }
    return {{"positions", positions}, {"settings", settings}, {"login", login}};
}
bool overlaps(const Outputs &outputs) {
    int preferred = 0;
    for (int i = 0; i < outputs.size(); ++i) {
        const auto &o = outputs.at(i);
        if (!o.enabled)
            continue;
        if (o.primary && (++preferred > 1 || !o.mirror.isEmpty()))
            return true;
        if (!o.mirror.isEmpty() && std::none_of(outputs.cbegin(), outputs.cend(), [&](const Output &source) {
                return source.enabled && source.mirror.isEmpty() && source.name == o.mirror &&
                       source.box == o.box;
            }))
            return true;
        for (int j = 0; j < i; ++j) {
            auto &other = outputs.at(j);
            if (other.enabled && o.box.intersects(other.box) &&
                (o.mirror.isEmpty() ? o.name : o.mirror) !=
                    (other.mirror.isEmpty() ? other.name : other.mirror))
                return true;
        }
    }
    return false;
}
Outputs matchingLayout(J profile, Outputs current) {
    auto layout = profile["positions"].toObject();
    if (layout.size() != current.size())
        return {};
    auto settings = profile.value("settings").toObject();
    bool detailed = profile.contains("settings");
    if (detailed && settings.size() != current.size())
        return {};
    if (detailed) {
        QMap<S, S> connectors;
        for (const auto &o : current) {
            auto id = settings.value(o.name).toObject();
            if (id.contains("monitor") && id.value("monitor") == o.monitor) {
                connectors[o.name] = o.name;
                continue;
            }
            if (!recognizable(o.monitor) || std::count_if(current.cbegin(), current.cend(), [&](auto &h) {
                                                return h.monitor == o.monitor;
                                            }) != 1)
                return {};
            L candidates;
            for (auto old : settings.keys())
                if (settings.value(old).toObject().value("monitor") == o.monitor)
                    candidates << old;
            if (candidates.size() != 1)
                return {};
            connectors[candidates.first()] = o.name;
        }
        J moved, positions;
        for (auto [old, name] : connectors.asKeyValueRange()) {
            if (!layout.contains(old))
                return {};
            auto item = settings.value(old).toObject();
            auto mirror = item["mirror"].toString();
            if (!mirror.isEmpty()) {
                if (!connectors.contains(mirror))
                    return {};
                item["mirror"] = connectors.value(mirror);
            }
            moved[name] = item;
            positions[name] = layout.value(old);
        }
        layout = positions;
        settings = moved;
    }
    for (auto &o : current) {
        if (detailed) {
            auto pref = settings.value(o.name).toObject();
            if (pref["monitor"] != o.monitor || (pref.contains("enabled") && !pref["enabled"].isBool()))
                return {};
            o.primary = pref["primary"].toBool();
            o.mirror = pref["mirror"].toString();
            o.adaptive = pref["adaptive"].toBool(o.adaptive);
            bool wasOff = !o.enabled;
            o.enabled = pref["enabled"].toBool(true);
            if (!o.enabled) {
                if (!layout.value(o.name).isArray() || !layout.value(o.name).toArray().isEmpty())
                    return {};
                continue;
            }
            auto mode = std::find_if(o.modes.cbegin(), o.modes.cend(),
                                     [&](const Mode &m) { return m.argument() == pref["mode"].toString(); });
            o.scale = pref["scale"].toDouble();
            o.transform = pref["transform"].toString();
            if (!transforms.contains(o.transform) || o.scale < .1 || o.scale > 16)
                return {};
            if (mode != o.modes.cend())
                o.mode = *mode;
            else if (wasOff && o.modes.isEmpty()) {
                auto match = QRegularExpression("^([1-9][0-9]{0,4})x([1-9][0-9]{0,4})$")
                                 .match(pref["mode"].toString());
                if (!match.hasMatch())
                    return {};
                o.mode = {{match.captured(1).toInt(), match.captured(2).toInt()}, 0};
            } else
                return {};
            o.box.setSize(o.logicalSize());
        }
        if (!detailed && !o.enabled)
            return {};
        // Position-only profiles still require the original logical dimensions.
        A rect = layout[o.name].toArray();
        if (rect.size() != 4 || o.box.size() != QSize(rect[2].toInt(), rect[3].toInt()))
            return {};
        int x = rect[0].toInt(INT_MAX), y = rect[1].toInt(INT_MAX);
        if (x < -100000 || x > 100000 || y < -100000 || y > 100000)
            return {};
        o.box.moveTo(x, y);
    }
    return !activeCount(current) || overlaps(current) ? Outputs{} : current;
}
// Login profiles take precedence over the reconnect cache. Keep the confirmed
// primary and explicitly moved virtual output without changing physical modes.
J withLoginOverrides(J profiles, const Outputs &confirmed, const S &movedVirtual = {}) {
    for (auto key : profiles.keys()) {
        auto profile = profiles.value(key).toObject();
        if (!profile["login"].toBool())
            continue;
        auto layout = matchingLayout(profile, confirmed);
        if (layout.isEmpty())
            continue;
        bool valid = true;
        for (int i = 0; i < layout.size(); ++i) {
            layout[i].primary = confirmed[i].primary;
            if (layout[i].name == movedVirtual && confirmed[i].enabled && layout[i].enabled)
                layout[i].box.moveTopLeft(confirmed[i].box.topLeft());
            if (layout[i].primary && (!layout[i].enabled || !layout[i].mirror.isEmpty()))
                valid = false;
        }
        if (valid && !overlaps(layout))
            profiles[key] = displayProfile(layout, true);
    }
    return profiles;
}
// Move the adjoining row or column as a unit when a monitor changes size.
void resizeOutput(Outputs &items, int index) {
    auto &o = items[index];
    auto old = o.box;
    o.box.setSize(o.logicalSize());
    for (auto &other : items) {
        if (!other.enabled)
            continue;
        if (other.box.left() > old.right())
            other.box.translate(o.box.width() - old.width(), 0);
        if (other.box.top() > old.bottom())
            other.box.translate(0, o.box.height() - old.height());
    }
}
class Canvas : public QWidget {
    QPointF origin, down;
    QPoint initial;
    double factor = 1;
    bool dragging = false;
    QRectF preview(int index) const {
        auto r = items[index].box;
        return QRectF(origin + QPointF(r.topLeft()) * factor, QSizeF(r.size()) * factor);
    }
    void fit() {
        QRect bounds;
        for (auto &o : items)
            if (o.enabled)
                bounds |= o.box;
        if (bounds.isEmpty())
            return;
        factor = qMax(.001, qMin((width() - 64.) / bounds.width(), (height() - 64.) / bounds.height()));
        origin = QRectF(rect()).center() - QRectF(bounds).center() * factor;
    }
    void paintEvent(QPaintEvent *) override {
        if (!dragging)
            fit();
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        QColor accent = palette().color(QPalette::Highlight), bg = palette().color(QPalette::Base),
               ink = palette().color(QPalette::Text);
        if (qAbs(accent.lightness() - bg.lightness()) < 45)
            accent = ink;
        p.fillRect(rect(), bg);
        QColor grid = ink;
        grid.setAlpha(36);
        p.setPen(grid);
        for (int x = 12; x < width(); x += 24)
            for (int y = 12; y < height(); y += 24)
                p.drawPoint(x, y);
        for (int pass = 0; pass < 2; ++pass)
            for (int i = 0; i < items.size(); ++i) {
                bool active = i == selected;
                if (!items[i].enabled || active != bool(pass))
                    continue;
                auto r = preview(i).adjusted(2, 2, -2, -2);
                auto &item = items[i];
                p.save();
                p.setClipRect(r);
                p.fillRect(r, bg);
                QColor fill = active ? accent : ink;
                fill.setAlpha(active ? 45 : 14);
                p.fillRect(r, fill);
                p.setPen(QPen(active ? accent : ink, active ? 3 : 1));
                p.drawRoundedRect(r.adjusted(1.5, 1.5, -1.5, -1.5), 6, 6);
                auto f = font();
                f.setBold(true);
                f.setPixelSize(qBound(14, int(qMin(r.width() / 5, r.height() / 4)), 58));
                p.setFont(f);
                auto label = r;
                bool details = r.height() > 112 && r.width() > 100;
                if (details)
                    label.translate(0, -24);
                p.drawText(label, Qt::AlignCenter, S::number(i + 1));
                if (details) {
                    f.setPixelSize(16);
                    p.setFont(f);
                    p.setPen(ink);
                    p.drawText(r.translated(0, 23), Qt::AlignCenter, item.name);
                    f.setBold(false);
                    f.setPixelSize(14);
                    p.setFont(f);
                    p.drawText(r.translated(0, 46), Qt::AlignCenter,
                               S("%1 × %2").arg(item.box.width()).arg(item.box.height()));
                }
                p.restore();
            }
    }
    void mousePressEvent(QMouseEvent *e) override {
        if (e->button() != Qt::LeftButton)
            return;
        for (int i = 0; i < items.size(); i++)
            if (items[i].enabled && items[i].mirror.isEmpty() && preview(i).contains(e->position())) {
                selected = i;
                down = e->position();
                initial = items[i].box.topLeft();
                dragging = true;
                setCursor(Qt::ClosedHandCursor);
                changed();
                update();
                return;
            }
    }
    void mouseMoveEvent(QMouseEvent *e) override {
        if (!dragging)
            return;
        auto &r = items[selected].box;
        r.moveTopLeft(initial + ((e->position() - down) / factor).toPoint());
        if (!(e->modifiers() & Qt::ShiftModifier)) {
            int dx = 0, dy = 0;
            double ax = 15 / factor, ay = ax;
            for (int i = 0; i < items.size(); ++i)
                if (i != selected && items[i].enabled) {
                    auto b = items[i].box;
                    for (int x : {b.x(), b.x() + b.width()})
                        for (int a : {r.x(), r.x() + r.width()})
                            if (qAbs(x - a) < ax) {
                                dx = x - a;
                                ax = qAbs(dx);
                            }
                    for (int y : {b.y(), b.y() + b.height()})
                        for (int a : {r.y(), r.y() + r.height()})
                            if (qAbs(y - a) < ay) {
                                dy = y - a;
                                ay = qAbs(dy);
                            }
                }
            r.translate(dx, dy);
        }
        changed();
        update();
    }
    void mouseReleaseEvent(QMouseEvent *) override {
        dragging = false;
        setCursor(Qt::OpenHandCursor);
        update();
    }

  public:
    Outputs items;
    int selected = 0;
    std::function<void()> changed;
};
void showOverlay(QWidget *widget, QScreen *screen, S scope) {
    widget->setScreen(screen);
    widget->winId();
    widget->windowHandle()->setScreen(screen);
    using Layer = LayerShellQt::Window;
    auto layer = Layer::get(widget->windowHandle());
    layer->setScope(scope);
    layer->setLayer(Layer::LayerOverlay);
    layer->setScreenConfiguration(Layer::ScreenFromQWindow);
    layer->setAnchors({});
    layer->setExclusiveZone(-1);
    layer->setKeyboardInteractivity(Layer::KeyboardInteractivityNone);
    widget->show();
}
void identify(const Outputs &items, QWidget *parent) {
    for (auto screen : qApp->screens()) {
        for (int i = 0; i < items.size(); ++i) {
            const auto &o = items[i];
            if (screen->name() != o.name)
                continue;
            auto label =
                new QWidget(parent, Qt::Window | Qt::FramelessWindowHint | Qt::WindowTransparentForInput |
                                        Qt::WindowDoesNotAcceptFocus);
            label->setAttribute(Qt::WA_ShowWithoutActivating);
            auto layout = new QVBoxLayout(label);
            layout->setContentsMargins(30, 16, 30, 20);
            auto number = sectionLabel(S::number(i + 1));
            auto font = number->font();
            font.setPixelSize(70);
            number->setFont(font);
            layout->addWidget(number, 0, Qt::AlignCenter);
            layout->addWidget(sectionLabel(o.name), 0, Qt::AlignCenter);
            layout->addWidget(new QLabel(S("%1 × %2").arg(o.mode.size.width()).arg(o.mode.size.height())), 0,
                              Qt::AlignCenter);
            label->setFixedSize(label->sizeHint().expandedTo({220, 160}));
            showOverlay(label, screen, "neonbox-identify");
            QTimer::singleShot(3500, label, &QObject::deleteLater);
        }
    }
}
S historyPath() {
    return root() + "display-history.json";
}
J history() {
    auto data = readFile(historyPath());
    if (data.isEmpty())
        return {};
    auto doc = QJsonDocument::fromJson(data);
    if (!doc.isObject())
        throw S("Cannot read saved monitor arrangements.");
    return doc.object();
}
S monitorSet(const Outputs &items) {
    J monitors;
    for (auto &o : items)
        monitors[o.name] = o.monitor;
    return S::fromUtf8(QJsonDocument(monitors).toJson(QJsonDocument::Compact));
}
void writeHistory(const J &data) {
    if (!writeFile(historyPath(), QJsonDocument(data).toJson()))
        throw S("Cannot save monitor arrangements.");
}
// Keep unplugged layouts intact, even when the entire dock vanishes in stages.
void rememberLayout(const Outputs &current, bool overwrite) {
    auto data = history();
    if (!data.value("enabled").toBool(true) || overlaps(current))
        return;
    auto key = monitorSet(current);
    if (!overwrite && data.contains(key))
        return;
    data["enabled"] = true;
    auto layout = displayProfile(current, false);
    auto prior = data.value(key).toObject();
    prior.remove("confirmedAt");
    if (prior == layout)
        return;
    layout["confirmedAt"] = QDateTime::currentMSecsSinceEpoch();
    data[key] = layout;
    writeHistory(data);
}
void watchOutputs(QObject *owner, int delay, std::function<void()> fn) {
    auto path = qEnvironmentVariable("XDG_RUNTIME_DIR") + "/neonbox-" +
                qEnvironmentVariable("WAYLAND_DISPLAY") + ".sock.outputs";
    auto watcher = new QFileSystemWatcher(owner);
    auto timer = new QTimer(owner);
    timer->setSingleShot(true);
    timer->setInterval(delay);
    QObject::connect(timer, &QTimer::timeout, owner, std::move(fn));
    auto schedule = [timer] { timer->start(); };
    QObject::connect(watcher, &QFileSystemWatcher::fileChanged, owner, schedule);
    watcher->addPath(path);
}
int restoreMonitors(bool hotplug, bool automatic) {
    try {
        auto profiles = QJsonDocument::fromJson(readFile(profilePath())).object();
        auto data = automatic ? history() : J{};
        bool remember = automatic && data.value("enabled").toBool(true);
        if (!remember && (hotplug || profiles.isEmpty()))
            return 0;
        auto current = query();
        Outputs target;
        if (remember) {
            target = matchingLayout(data.value(monitorSet(current)).toObject(), current);
            if (target.isEmpty()) {
                qint64 newest = -1;
                for (auto key : data.keys()) {
                    if (!key.startsWith('{'))
                        continue;
                    auto candidate = data.value(key).toObject();
                    auto when = candidate["confirmedAt"].toInteger();
                    if (when <= newest)
                        continue;
                    auto recovered = matchingLayout(candidate, current);
                    if (!recovered.isEmpty()) {
                        target = recovered;
                        newest = when;
                    }
                }
            }
        }
        if (!hotplug || target.isEmpty()) {
            for (const auto &entry : std::as_const(profiles)) {
                auto profile = entry.toObject();
                if (!profile["login"].toBool())
                    continue;
                auto layout = matchingLayout(profile, current);
                if (!layout.isEmpty()) {
                    target = layout;
                    break;
                }
            }
        }
        if (!target.isEmpty() && target != current) {
            changeLayout(current, target);
            current = query();
        }
        if (automatic)
            route(current);
        if (remember)
            rememberLayout(current, !hotplug && !target.isEmpty());
    } catch (const S &error) {
        qWarning() << "Cannot restore display layout" << error;
        return 1;
    }
    return 0;
}
} // namespace
void monitorChecks() {
    Output tv;
    tv.name = "DP-2";
    tv.monitor = J{{"make", "Sony"}, {"model", "TV"}, {"serial", "42"}};
    tv.mode = Mode{{1280, 720}, 0};
    tv.modes = {tv.mode};
    tv.scale = 1;
    tv.transform = "normal";
    tv.box = QRect(0, 0, 1280, 720);
    tv.primary = true;
    auto other = tv;
    other.name = "HDMI-1";
    other.monitor["serial"] = "43";
    other.primary = false;
    other.mirror = "DP-2";
    auto different = other;
    different.mirror.clear();
    different.scale = wireScale(1.30);
    different.adaptive = true;
    different.mode.refresh = 143980;
    different.modes = {different.mode};
    different.box = QRect(QPoint(1280, 0), different.logicalSize());
    auto mixed = displayProfile({tv, different}, true);
    auto original = different;
    different.scale = 1;
    different.adaptive = false;
    if (matchingLayout(mixed, {tv, different}) != Outputs{tv, original})
        qFatal("Mixed display timing or scale lost on reconnect");
    auto tablet = tv;
    tablet.name = "Virtual-Tablet";
    tablet.monitor = {};
    tablet.primary = false;
    tablet.box.moveLeft(1280);
    auto startup = displayProfile({tv, tablet}, true);
    tablet.box.moveTopLeft({0, 720});
    auto moved = withLoginOverrides({{"login", startup}}, {tv, tablet}, tablet.name);
    if (matchingLayout(moved["login"].toObject(), {tv, tablet}) != Outputs{tv, tablet})
        qFatal("Virtual output position lost at login");
    QByteArray sample(256, 0);
    sample.replace(0, 8, QByteArray::fromHex("00ffffffffffff00"));
    sample[126] = 1;
    sample.replace(128, 8, QByteArray::fromHex("02030800e3060c01"));
    for (int start : {0, 128}) {
        int sum = 0;
        for (int j = 0; j < 127; ++j) sum += sample[start+j];
        sample[start+127] = char(-sum);
    }
    if (hdrFormats(sample) != "PQ / HLG" || !hdrFormats(sample.left(255)).isEmpty())
        qFatal("HDR metadata parsing failed");
    auto layout = displayProfile({tv, other}, true);
    J known;
    monitorSlots({tv, other}, known);
    tv.name = "HDMI-1";
    other.name = "DP-2";
    other.mirror.clear();
    tv.primary = false;
    auto swapped = matchingLayout(layout, {tv, other});
    auto ports = monitorSlots({tv, other}, known);
    if (swapped.size() != 2 || !swapped.at(0).primary || swapped.at(1).mirror != "HDMI-1" ||
        ports["DP-2"] != "HDMI-1" || ports["HDMI-1"] != "DP-2")
        qFatal("Swapped display identities or mirror source lost");
    auto changed = swapped;
    changed[0].primary = false;
    auto updated = withLoginOverrides(J{{"login", layout}}, changed);
    if (matchingLayout(updated["login"].toObject(), changed) != changed)
        qFatal("Login profile restored an obsolete primary display");
    tv.name = "DP-6";
    tv.monitor["serial"] = "44";
    if (!matchingLayout(layout, {tv, other}).isEmpty())
        qFatal("Replaced TV stole the old layout");
    tv.monitor = other.monitor;
    auto twins = monitorSlots({tv, other}, known);
    if (twins["DP-6"] != "DP-6" || twins["DP-2"] != "DP-2" || !matchingLayout(layout, {tv, other}).isEmpty())
        qFatal("Ambiguous monitor identities accepted");
    qInfo() << "Display port swap, mirror reassignment and ambiguous monitor protection passed";
}
int restoreDisplays(bool automatic) {
    return restoreMonitors(false, automatic);
}
void watchDisplays(QObject *owner) {
    watchOutputs(owner, 450, [] { restoreMonitors(true, true); });
}
int displayLayout() {
    QDialog dlg;
    dlg.setWindowTitle("NeonBox Displays");
    auto size = dlg.screen()->availableGeometry().size();
    dlg.resize(qMin(1280, int(size.width() * .90)), qMin(860, int(size.height() * .84)));
    QVBoxLayout outer(&dlg);
    outer.setContentsMargins(18, 16, 18, 16);
    auto scroll = new QScrollArea;
    scroll->setFrameShape(QFrame::NoFrame);
    scroll->setWidgetResizable(true);
    auto content = new QWidget;
    auto layout = new QVBoxLayout(content);
    layout->setContentsMargins(0, 0, 0, 0);
    scroll->setWidget(content);
    outer.addWidget(scroll, 1);
    auto top = line(layout);
    top->addWidget(sectionLabel("Display arrangement"));
    top->addStretch();
    Outputs saved;
    auto model = new QLabel;
    model->setTextFormat(Qt::PlainText);
    top->addWidget(model);
    top->addStretch();
    auto reconnect = new QCheckBox("Remember layouts on reconnect");
    reconnect->setToolTip("Keep the last confirmed arrangement for each set of connected monitors. Restore "
                          "it on reconnect and at login unless a login profile takes priority.");
    top->addWidget(reconnect);
    try {
        reconnect->setChecked(history().value("enabled").toBool(true));
    } catch (const S &error) {
        reconnect->setEnabled(false);
        reconnect->setToolTip(error);
    }
    QObject::connect(reconnect, &QCheckBox::clicked, &dlg, [&](bool checked) {
        try {
            auto data = history();
            data["enabled"] = checked;
            if (checked && !saved.isEmpty())
                data[monitorSet(saved)] = displayProfile(saved, false);
            writeHistory(data);
        } catch (const S &error) {
            reconnect->setChecked(!checked);
            warn(&dlg, error);
        }
    });
    push(top, "Identify displays", [&] { identify(saved, &dlg); });
    auto profileControls = line(layout);
    auto selector = line(profileControls);
    profileControls->setStretch(0, 1);
    auto profileRow = line(profileControls);
    selector->addWidget(new QLabel("Profile"));
    auto names = combo();
    names->setPlaceholderText("No profiles saved");
    selector->addWidget(names, 1);
    auto login = new QCheckBox("Restore at login");
    QByteArray source = readFile(profilePath());
    J profiles = QJsonDocument::fromJson(source).object();
    auto instructions = new QLabel("Drag displays to arrange them. Hold Shift to move without snapping.");
    instructions->setWordWrap(true);
    layout->addWidget(instructions);
    auto canvas = new Canvas;
    canvas->setMinimumSize(300, 180);
    canvas->setCursor(Qt::OpenHandCursor);
    layout->addWidget(canvas, 1);
    auto row = line(layout);
    auto list = new QComboBox;
    row->addWidget(list);
    auto enabled = new QCheckBox("Enabled");
    row->addWidget(enabled);
    auto x = spin(-100000, 100000, 0, " px"), y = spin(-100000, 100000, 0, " px");
    row->addWidget(new QLabel("X"));
    row->addWidget(x);
    row->addWidget(new QLabel("Y"));
    row->addWidget(y);
    row->addStretch();
    auto advanced = line(layout);
    auto primary = new QCheckBox("Primary display");
    primary->setToolTip("Show notifications and open new windows here unless an application or rule chooses another. "
                        "Uncheck to let new windows follow the pointer.");
    auto signalInfo = new QLabel;
    signalInfo->setWordWrap(true);
    layout->addWidget(signalInfo);
    auto adaptive = new QCheckBox("Adaptive sync (VRR)");
    adaptive->setToolTip("Requires support from the monitor, driver and compositor.");
    auto mirror = combo();
    advanced->addWidget(primary);
    advanced->addWidget(adaptive);
    advanced->addStretch();
    advanced->addWidget(new QLabel("Mirror"));
    advanced->addWidget(mirror);
    auto options = line(layout);
    auto modes = line(options), transformsRow = line(options);
    auto choice = [](QBoxLayout *row, S label, int chars) {
        auto column = new QVBoxLayout;
        row->addLayout(column, chars);
        auto box = combo();
        box->setMinimumContentsLength(chars);
        column->addWidget(new QLabel(label));
        column->addWidget(box);
        return box;
    };
    auto resolution = choice(modes, "Resolution", 18);
    auto rate = choice(modes, "Refresh rate", 11);
    auto scale = choice(transformsRow, "Scale", 7);
    auto rotation = choice(transformsRow, "Rotation", 14);
    L labels{"Normal", "90°", "180°", "270°", "Flipped", "Flipped 90°", "Flipped 180°", "Flipped 270°"};
    for (int i = 0; i < transforms.size(); ++i)
        rotation->addItem(labels[i], transforms[i]);
    auto bottom = line(&outer);
    auto state = new QLabel;
    bottom->addWidget(state, 1);
    auto preview = push(profileRow, "Preview", [&] {
        auto items = matchingLayout(profiles.value(names->currentText()).toObject(), saved);
        if (items.isEmpty())
            return warn(&dlg, "This profile needs matching connected monitors and supported display modes.");
        canvas->items = items;
        canvas->changed();
        canvas->update();
    });
    auto store = [&](J next) {
        if (source != readFile(profilePath()) ||
            (!source.isEmpty() && !QJsonDocument::fromJson(source).isObject())) {
            warn(&dlg, "Display profiles changed or could not be read. Reopen Displays.");
            return false;
        }
        auto data = QJsonDocument(next).toJson();
        if (!writeFile(profilePath(), data)) {
            warn(&dlg, "Could not save display profiles.");
            return false;
        }
        source = data;
        profiles = next;
        return true;
    };
    auto saveProfile = push(profileRow, "Save current…", [&] {
        S name = QInputDialog::getText(&dlg, "Save display profile", "Profile name", QLineEdit::Normal,
                                       names->currentText())
                     .trimmed();
        if (name.isEmpty() || (profiles.contains(name) && !confirm(&dlg, "Replace profile “" + name + "”?")))
            return;
        try {
            if (saved != query() || saved != canvas->items)
                throw S("Apply or refresh the layout before saving.");
        } catch (const S &error) {
            return warn(&dlg, error);
        }
        J next = profiles;
        bool same = !matchingLayout(next.value(name).toObject(), saved).isEmpty();
        next[name] = displayProfile(saved, same && next.value(name)["login"].toBool());
        if (store(next)) {
            names->clear();
            names->addItems(profiles.keys());
            names->setCurrentText(name);
            canvas->changed();
        }
    });
    saveProfile->setToolTip("Apply and confirm changes before saving the active layout.");
    auto remove = push(profileRow, "Delete", [&] {
        S name = names->currentText();
        if (!confirm(&dlg, "Delete display profile “" + name + "”?"))
            return;
        J next = profiles;
        next.remove(name);
        if (store(next)) {
            names->removeItem(names->currentIndex());
            canvas->changed();
        }
    });
    profileRow->addWidget(login);
    names->addItems(profiles.keys());
    QObject::connect(login, &QCheckBox::clicked, &dlg, [&](bool enabled) {
        J next = profiles;
        if (enabled)
            for (auto key : profiles.keys())
                if (!matchingLayout(profiles.value(key).toObject(), saved).isEmpty())
                    setMap(next, key, "login", false);
        setMap(next, names->currentText(), "login", enabled);
        store(next);
        canvas->changed();
    });
    auto load = [&](bool preserve = false) {
        auto previous = saved, edits = canvas->items;
        try {
            saved = query();
        } catch (const S &error) {
            warn(&dlg, error);
            return false;
        }
        const auto connector = list->currentData().toString();
        canvas->items = saved;
        if (preserve) {
            for (auto &o : canvas->items) {
                for (int i = 0; i < previous.size(); ++i) {
                    auto &old = previous.at(i);
                    auto &pending = edits.at(i);
                    if (old.name != o.name || old.monitor != o.monitor || old == pending)
                        continue;
                    if (pending.enabled != old.enabled)
                        o.enabled = pending.enabled;
                    if (pending.mirror != old.mirror)
                        o.mirror = pending.mirror;
                    if (pending.primary != old.primary)
                        o.primary = pending.primary;
                    if (pending.adaptive != old.adaptive)
                        o.adaptive = pending.adaptive;
                    if (pending.transform != old.transform)
                        o.transform = pending.transform;
                    if (pending.scale != old.scale)
                        o.scale = pending.scale;
                    if (!(pending.mode == old.mode) && o.modes.contains(pending.mode))
                        o.mode = pending.mode;
                    if (pending.box.topLeft() != old.box.topLeft())
                        o.box.moveTo(pending.box.topLeft());
                    o.box.setSize(o.logicalSize());
                }
            }
            if (!activeCount(canvas->items))
                canvas->items = saved;
        }
        QSignalBlocker block(list);
        list->clear();
        for (int i = 0; i < saved.size(); i++)
            list->addItem(S("%1   %2").arg(i + 1).arg(saved[i].name), saved[i].name);
        canvas->selected = qMax(0, list->findData(connector));
        canvas->changed();
        canvas->update();
        return true;
    };
    push(row, "Reset / refresh", [&] { load(); });
    push(bottom, "Close", [&] { dlg.close(); });
    auto apply = push(bottom, "Apply changes", [&] {
        try {
            if (query() != saved)
                throw S("The displays changed. Refresh the layout first.");
            auto primaryName = [](const Outputs &items) -> S {
                for (const auto &o : items)
                    if (o.enabled && o.primary)
                        return o.name;
                return {};
            };
            const bool changedPrimary = primaryName(saved) != primaryName(canvas->items);
            const S virtualName = S::fromUtf8(readFile(root() + "virtual-output")).trimmed();
            S movedVirtual;
            for (const auto &before : saved)
                for (const auto &after : canvas->items)
                    if (before.name == virtualName && after.name == virtualName &&
                        before.box.topLeft() != after.box.topLeft())
                        movedVirtual = virtualName;
            changeLayout(saved, canvas->items);
            // An output swap can put a normal modal dialog on an unseen
            // monitor. Each connector gets the same independent confirmation.
            dlg.setEnabled(false);
            QGuiApplication::sync();
            QCoreApplication::processEvents(QEventLoop::ExcludeUserInputEvents);
            QEventLoop loop;
            QList<QWidget *> prompts;
            QList<QLabel *> messages;
            bool keep = false;
            for (auto screen : qApp->screens()) {
                if (std::none_of(canvas->items.cbegin(), canvas->items.cend(), [&](const Output &o) {
                        return o.enabled && o.mirror.isEmpty() && o.name == screen->name();
                    }))
                    continue;
                auto prompt = new QWidget(nullptr, Qt::FramelessWindowHint);
                prompts << prompt;
                prompt->setScreen(screen);
                auto col = new QVBoxLayout(prompt);
                col->setContentsMargins(22, 18, 22, 18);
                col->addWidget(sectionLabel("Keep these display settings?"));
                auto message = new QLabel;
                messages << message;
                col->addWidget(message);
                auto buttons = line(col);
                push(buttons, "Restore", [&] { loop.quit(); });
                push(buttons, "Keep changes", [&] {
                    keep = true;
                    loop.quit();
                });
                prompt->setFixedSize(qMin(400, screen->size().width()), 146);
                showOverlay(prompt, screen, "neonbox-confirm-layout");
            }
            int seconds = 15;
            QTimer timer;
            auto tick = [&] {
                for (auto label : messages)
                    label->setText(S("Restoring display settings in %1 seconds.").arg(seconds));
            };
            tick();
            QObject::connect(&timer, &QTimer::timeout, &loop, [&] {
                if (--seconds <= 0)
                    loop.quit();
                else
                    tick();
            });
            QObject::connect(qApp, &QGuiApplication::screenRemoved, &loop, &QEventLoop::quit);
            timer.start(1000);
            if (!prompts.isEmpty())
                loop.exec();
            timer.stop();
            qDeleteAll(prompts);
            dlg.setEnabled(true);
            if (!keep)
                restoreLayout(saved);
            if (load() && keep) {
                rememberLayout(saved, true);
                if (changedPrimary || !movedVirtual.isEmpty()) {
                    auto next = withLoginOverrides(profiles, saved, movedVirtual);
                    if (next != profiles && store(next))
                        canvas->changed();
                }
            }
        } catch (const S &error) {
            warn(&dlg, error);
        }
    });
    apply->setAutoDefault(false);
    auto showOptions = [&] {
        QSignalBlocker br(resolution), bh(rate), bs(scale), bt(rotation);
        const auto &o = canvas->items.at(canvas->selected);
        resolution->clear();
        rate->clear();
        for (const auto &m : o.modes) {
            if (resolution->findData(m.size) < 0) {
                S name = S("%1 × %2").arg(m.size.width()).arg(m.size.height());
                if (m.size == o.preferred)
                    name += "  ★";
                resolution->addItem(name, m.size);
            }
            if (m.size == o.mode.size)
                rate->addItem(m.refresh ? S::number(m.refresh / 1000., 'g', 6) + " Hz" : "Default",
                              m.refresh);
        }
        resolution->setToolTip("The star marks the monitor’s preferred resolution.");
        resolution->setCurrentIndex(resolution->findData(o.mode.size));
        rate->setCurrentIndex(rate->findData(o.mode.refresh));
        scale->clear();
        QList<double> scales{.5, .75, 1, 1.25, 1.5, 1.75, 2, 2.25, 2.5, 2.75, 3, 3.5, 4};
        for (int percent = 80; percent < 200; percent += 5) {
            auto value = wireScale(percent / 100.);
            if (!scales.contains(value)) scales << value;
        }
        std::sort(scales.begin(), scales.end());
        if (!scales.contains(o.scale)) {
            scales << o.scale;
            std::sort(scales.begin(), scales.end());
        }
        for (double value : scales)
            scale->addItem(S::number(qRound(value * 100)) + "%", value);
        scale->setCurrentIndex(scale->findData(o.scale));
        select(rotation, o.transform);
    };

    Output displayed{};
    canvas->changed = [&] {
        QSignalBlocker bx(x), by(y), bl(list), bm(mirror);
        mirror->clear();
        mirror->addItem("Independent", S());
        for (auto &head : canvas->items)
            if (head.enabled && !head.mirror.isEmpty()) {
                auto source = std::find_if(canvas->items.cbegin(), canvas->items.cend(),
                                           [&](auto &v) { return v.enabled && v.name == head.mirror; });
                if (source == canvas->items.cend())
                    head.mirror.clear();
                else
                    head.box.moveTo(source->box.topLeft());
            }
        bool hasCopies = false;
        for (int i = 0; i < canvas->items.size(); ++i) {
            auto &item = canvas->items.at(i);
            list->setItemText(i, S("%1   %2").arg(i + 1).arg(item.name) + (!item.enabled  ? " (off)"
                                                                           : item.primary ? " ★"
                                                                           : item.mirror.isEmpty()
                                                                               ? S()
                                                                               : " → " + item.mirror));
            if (i != canvas->selected && item.enabled && item.mirror.isEmpty())
                mirror->addItem(item.name, item.name);
            if (item.enabled && item.mirror == canvas->items.at(canvas->selected).name)
                hasCopies = true;
        }
        list->setCurrentIndex(canvas->selected);
        const auto &o = canvas->items.at(canvas->selected);
        if (displayed.name != o.name || !(displayed.mode == o.mode) || displayed.modes != o.modes ||
            displayed.scale != o.scale || displayed.transform != o.transform) {
            showOptions();
            displayed = o;
        }
        enabled->setChecked(o.enabled);
        enabled->setEnabled(!o.enabled || activeCount(canvas->items) > 1);
        enabled->setToolTip(enabled->isEnabled() ? S() : "Keep at least one display enabled.");
        primary->setChecked(o.primary);
        primary->setEnabled(o.enabled && o.mirror.isEmpty());
        adaptive->setChecked(o.adaptive);
        adaptive->setEnabled(o.enabled && o.adaptiveControl);
        signalInfo->setText(S("Logical size %1 × %2  ·  HDR monitor: %3  ·  Output: SDR  ·  VRR: %4")
            .arg(o.box.width()).arg(o.box.height()).arg(o.hdr.isEmpty() ? "Unknown" : o.hdr,
                !o.adaptiveControl ? "Control unavailable" : o.adaptive ? "Requested" : "Off"));
        select(mirror, o.mirror);
        mirror->setEnabled(o.enabled && !hasCopies && mirror->count() > 1);
        x->setEnabled(o.enabled && o.mirror.isEmpty());
        y->setEnabled(o.enabled && o.mirror.isEmpty());
        for (auto box : {resolution, rate, scale, rotation})
            box->setEnabled(o.enabled && !o.modes.isEmpty());
        auto r = o.box;
        model->setText(o.monitor["model"].toString().left(32) +
                       S("   %1 × %2 logical pixels").arg(r.width()).arg(r.height()));
        if (!o.enabled)
            model->setText(o.name + " is off");
        else if (o.mode.size.isEmpty())
            model->setText("Automatic resolution on enable");
        x->setValue(r.x());
        y->setValue(r.y());
        bool overlap = overlaps(canvas->items);
        bool dirty = canvas->items != saved;
        auto profile = profiles.value(names->currentText()).toObject();
        names->setPlaceholderText(profiles.isEmpty() ? "No profiles saved" : "Choose a profile");
        preview->setEnabled(!profile.isEmpty());
        remove->setEnabled(!profile.isEmpty());
        saveProfile->setEnabled(!dirty && !overlap);
        login->setChecked(profile["login"].toBool());
        login->setEnabled(login->isChecked() || matchingLayout(profile, saved) == saved);
        login->setToolTip(
            "Apply this profile first. Only one profile per display combination restores at login.");
        state->setText(overlap ? "Check overlap and mirror sizes" : dirty ? "Changes pending" : "");
        apply->setEnabled(dirty && !overlap);
    };
    for (auto box : {resolution, rate, scale, rotation})
        QObject::connect(box, &QComboBox::activated, &dlg, [&](int) {
            auto &o = canvas->items[canvas->selected];
            o.transform = val(rotation);
            o.scale = scale->currentData().toDouble();
            QSize size = resolution->currentData().toSize();
            int refresh = rate->currentData().toInt();
            // Prefer the existing refresh rate at a new resolution, falling
            // back to the first advertised rate for that resolution.
            auto supports = [&](const Mode &m) { return m.size == size; };
            Mode desired{size, refresh};
            auto first = std::find_if(o.modes.cbegin(), o.modes.cend(), supports);
            if (first == o.modes.cend())
                return;
            o.mode = desired;
            if (!o.modes.contains(desired)) {
                for (auto it = first; it != o.modes.cend(); ++it)
                    if (supports(*it) && qAbs(it->refresh - refresh) < qAbs(first->refresh - refresh))
                        first = it;
                o.mode = *first;
            }
            resizeOutput(canvas->items, canvas->selected);
            canvas->changed();
            canvas->update();
        });
    QObject::connect(primary, &QCheckBox::clicked, &dlg, [&](bool on) {
        for (auto &o : canvas->items)
            o.primary = false;
        canvas->items[canvas->selected].primary = on;
        canvas->changed();
    });
    QObject::connect(adaptive, &QCheckBox::clicked, &dlg, [&](bool on) {
        canvas->items[canvas->selected].adaptive = on;
        canvas->changed();
    });
    QObject::connect(mirror, &QComboBox::activated, &dlg, [&](int) {
        auto &o = canvas->items[canvas->selected];
        auto target = val(mirror);
        if (target.isEmpty()) {
            QRect bounds;
            for (auto &other : std::as_const(canvas->items))
                if (other.enabled && other.name != o.name)
                    bounds |= other.box;
            o.box.moveTo(bounds.right() + 1, bounds.top());
        } else {
            for (auto &other : std::as_const(canvas->items))
                if (other.name == target) {
                    auto candidate = o;
                    if (candidate.logicalSize() != other.box.size()) {
                        for (auto mode : o.modes) {
                            candidate.mode = mode;
                            auto size = mode.size;
                            if (o.transform.endsWith("90") || o.transform.endsWith("270"))
                                size.transpose();
                            candidate.scale = wireScale(double(size.width()) / other.box.width());
                            if (candidate.scale >= .5 && candidate.scale <= 4 &&
                                candidate.logicalSize() == other.box.size())
                                break;
                        }
                        if (candidate.logicalSize() != other.box.size() || candidate.scale < .5 ||
                            candidate.scale > 4) {
                            select(mirror, o.mirror);
                            return warn(&dlg, "The two displays need matching logical sizes. Choose "
                                              "compatible resolutions or rotation first.");
                        }
                        o.mode = candidate.mode;
                        o.scale = candidate.scale;
                        o.box.setSize(o.logicalSize());
                    }
                    o.primary = false;
                    break;
                }
        }
        o.mirror = target;
        canvas->changed();
        canvas->update();
    });
    QObject::connect(enabled, &QCheckBox::clicked, &dlg, [&](bool on) {
        auto &o = canvas->items[canvas->selected];
        if (on && !saved.at(canvas->selected).enabled) {
            QRect bounds;
            for (const auto &other : std::as_const(canvas->items))
                if (other.enabled)
                    bounds |= other.box;
            o.box.moveTo(bounds.right() + 1, bounds.top());
        }
        o.enabled = on;
        if (!on) {
            o.primary = false;
            o.mirror.clear();
        }
        canvas->changed();
        canvas->update();
    });
    QObject::connect(list, &QComboBox::currentIndexChanged, &dlg, [&](int i) {
        if (i >= 0) {
            canvas->selected = i;
            canvas->changed();
            canvas->update();
        }
    });
    for (auto box : {x, y})
        QObject::connect(box, &QSpinBox::valueChanged, &dlg, [&] {
            canvas->items[canvas->selected].box.moveTo(x->value(), y->value());
            canvas->changed();
            canvas->update();
        });
    QObject::connect(names, &QComboBox::currentTextChanged, &dlg, [&](const S &) { canvas->changed(); });
    if (!load())
        return 1;
    auto refreshDisplays = [&] {
        if (!dlg.isEnabled())
            return;
        load(true);
    };
    auto refreshTimer = new QTimer(&dlg);
    refreshTimer->setSingleShot(true);
    QObject::connect(refreshTimer, &QTimer::timeout, &dlg, refreshDisplays);
    auto changed = [refreshTimer] { refreshTimer->start(850); };
    watchOutputs(&dlg, 100, changed);
    QObject::connect(qApp, &QGuiApplication::screenAdded, &dlg, changed);
    QObject::connect(qApp, &QGuiApplication::screenRemoved, &dlg, changed);
    for (auto key : profiles.keys())
        if (matchingLayout(profiles.value(key).toObject(), saved) == saved) {
            names->setCurrentText(key);
            if (profiles.value(key)["login"].toBool())
                break;
        }
    auto arrange = [&](int width) {
        bool narrow = width < 800;
        model->setVisible(!narrow);
        auto direction = narrow ? QBoxLayout::TopToBottom : QBoxLayout::LeftToRight;
        profileControls->setDirection(direction);
        options->setDirection(direction);
    };
    arrange(dlg.width());
    dlg.show();
    QObject::connect(dlg.windowHandle(), &QWindow::widthChanged, &dlg, arrange);
    auto fitScreen = [&] {
        if (!dlg.screen())
            return;
        auto available = dlg.screen()->availableGeometry().size();
        if (!available.isEmpty() && !dlg.isMaximized())
            dlg.resize(dlg.size().boundedTo(
                {qMax(280, available.width() - 16), qMax(140, available.height() - 64)}));
    };
    for (auto screen : qApp->screens())
        QObject::connect(screen, &QScreen::geometryChanged, &dlg, fitScreen);
    QObject::connect(dlg.windowHandle(), &QWindow::screenChanged, &dlg, fitScreen);
    fitScreen();
    return qApp->exec();
}

int outputReport(bool verify) {
    try {
        auto heads = DisplayConnection().read();
        puts(QJsonDocument(heads).toJson().constData());
        auto current = parseHeads(heads);
        if (verify && qEnvironmentVariable("WLR_BACKENDS") == "headless" &&
            qEnvironmentVariable("WAYLAND_DISPLAY") == "wayland-0" && home().startsWith("/tmp/") &&
            current.size() == 2 && current[0].name.startsWith("HEADLESS-") &&
            current[1].name.startsWith("HEADLESS-")) {
            auto moved = current;
            moved[1].scale = wireScale(1.30);
            moved[1].box.setSize(moved[1].logicalSize());
            moved[1].box.moveTopLeft({0, moved[0].box.bottom() + 1});
            configureOutputs(moved, current, true);
            configureOutputs(moved, current);
            auto actual = query();
            configureOutputs(current, actual);
            return actual != moved || query() != current;
        }
        return verify;
    } catch (const S &why) { qWarning() << why; return 1; }
}
