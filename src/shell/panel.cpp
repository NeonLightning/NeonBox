#include "../common/auth.h"
#include "../settings/control.h"
#include <LayerShellQt/Window>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>
using Layer = LayerShellQt::Window;
class Surface : public QWidget {
    QPointer<QScreen> target;

  public:
    Surface(QScreen *s) : QWidget(nullptr, Qt::FramelessWindowHint | Qt::WindowDoesNotAcceptFocus) {
        target = s;
        setAttribute(Qt::WA_TranslucentBackground);
        setAttribute(Qt::WA_ShowWithoutActivating);
        setScreen(s);
    }
    S outputName() const { return target ? target->name() : S(); }
    void showLayer(bool bg, bool top = false, int left = 0, int right = 0, bool overlay = false,
                   bool vertical = false, bool below = false, bool fullArea = false) {
        create();
        windowHandle()->setScreen(target);
        auto l = Layer::get(windowHandle());
        l->setScope(bg ? "neonbox-background" : "neonbox-toolbar");
        l->setScreenConfiguration(Layer::ScreenFromQWindow);
        l->setLayer(bg ? Layer::LayerBackground : below ? Layer::LayerBottom : Layer::LayerTop);
        l->setKeyboardInteractivity(Layer::KeyboardInteractivityNone);
        auto edge = vertical ? (top ? Layer::AnchorLeft : Layer::AnchorRight)
                             : (top ? Layer::AnchorTop : Layer::AnchorBottom);
        auto anchors = vertical ? Layer::Anchors(Layer::AnchorTop) | Layer::AnchorBottom | edge
                                : Layer::Anchors(Layer::AnchorLeft) | Layer::AnchorRight | edge;
        if (bg)
            anchors |= Layer::AnchorTop;
        l->setAnchors(anchors);
        l->setMargins(vertical ? QMargins(0, left, 0, right) : QMargins(left, 0, right, 0));
        l->setExclusiveZone(bg || fullArea ? -1 : overlay ? 0 : vertical ? width() : height());
        if (!bg && !overlay)
            l->setExclusiveEdge(edge);
        show();
    }
};
// One transparent, input-free layer surface reserves an edge without
// drawing a panel or intercepting clicks on the exposed wallpaper.
class EdgeGap : public Surface {
  public:
    EdgeGap(QScreen *screen, S side, int pixels) : Surface(screen), amount(pixels) {
        setWindowFlag(Qt::WindowTransparentForInput);
        setAttribute(Qt::WA_TransparentForMouseEvents);
        setFixedSize(1, 1);
        create();
        windowHandle()->setScreen(screen);
        auto layer = Layer::get(windowHandle());
        auto edge = side == "top" ? Layer::AnchorTop : side == "bottom" ? Layer::AnchorBottom
                  : side == "left" ? Layer::AnchorLeft : Layer::AnchorRight;
        layer->setScope("neonbox-edge-gap");
        layer->setScreenConfiguration(Layer::ScreenFromQWindow);
        layer->setLayer(Layer::LayerBottom);
        layer->setKeyboardInteractivity(Layer::KeyboardInteractivityNone);
        layer->setAnchors(edge);
        layer->setExclusiveEdge(edge);
        layer->setExclusiveZone(pixels);
        show();
    }
    const int amount;
};
class Backdrop : public Surface {
    QImage bg;
    J options;
    qint64 modified = 0;
    static qint64 revision(const J &wall) {
        return wall["kind"] == "image" ? QFileInfo(wall["path"].toString()).lastModified().toMSecsSinceEpoch()
                                       : 0;
    }
    QTimer rotation;
    S previous;
    void shuffle() {
        pickWallpaper(this, options, size(), previous, [this](WallpaperPick pick) {
            if (!pick.image.isNull()) {
                previous = pick.path;
                bg = pick.image;
                update();
            }
            int minutes = qBound(0, options["minutes"].toInt(), 1440);
            if (minutes)
                rotation.start(minutes * 60000);
        });
    }

  public:
    bool matches(QScreen *s, const J &opts) const {
        return screen() == s && outputName() == s->name() && size() == s->size() && options == opts &&
               modified == revision(opts);
    }
    Backdrop(QScreen *s, J opts)
        : Surface(s), bg(wallpaper(opts, s->size())), options(opts), modified(revision(opts)) {
        setWindowFlag(Qt::WindowTransparentForInput);
        resize(s->size());
        showLayer(true);
        if (options["kind"] == "random") {
            rotation.setSingleShot(true);
            connect(&rotation, &QTimer::timeout, this, [this] { shuffle(); });
            shuffle();
        }
    }
    void paintEvent(QPaintEvent *) override {
        QPainter p(this);
        p.drawImage(rect(), bg);
    }
};
struct Window {
    int id;
    bool active, minimized;
    S group, output, app, title;
    bool operator==(const Window &other) const {
        return id == other.id && active == other.active && minimized == other.minimized &&
               group == other.group && output == other.output && app == other.app && title == other.title;
    }
};
// A toolbar's theme is immutable. Replacing the bar also drops all rendered
// textures, including images from the old style's pixmaps directory.
struct BarTheme : Theme {
    using Theme::Theme;
    QCache<S, QImage> textures{2 * 1024 * 1024};
    QImage backgroundImage(const S &key, QSize size, QColor fallback = Qt::black) {
        const S id = key + '/' + S::number(size.width()) + '/' + S::number(size.height()) +
                     '/' + S::number(fallback.rgba());
        if (auto image = textures.object(id))
            return *image;
        auto image = texture(key, size, fallback);
        if (!image.isNull() && image.sizeInBytes() <= textures.maxCost())
            textures.insert(id, new QImage(image), image.sizeInBytes());
        return image;
    }
};
class Tile : public QAbstractButton {
  public:
    BarTheme *t;
    S key;
    int alpha;
    bool vertical = false;
    std::function<void()> right;
    std::function<void(bool)> hover;
    std::function<void()> dismiss;
    QList<Window> members;
    QList<int> taskIds;
    std::function<void(QPoint)> reorder;
    QPoint pressedAt;
    bool held = false, dragging = false;
    Tile(BarTheme *theme, S key, S text, int opacity, QWidget *parent)
        : QAbstractButton(parent), t(theme), key(key), alpha(opacity) {
        setContextMenuPolicy(Qt::PreventContextMenu);
        setText(text);
        setFont(t->font(key));
        setFocusPolicy(Qt::NoFocus);
        setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Ignored);
        setMinimumWidth(12);
    }
    QSize sizeHint() const override {
        int length = fontMetrics().horizontalAdvance(text()) + 8 + (icon().isNull() ? 0 : 18);
        return vertical ? QSize(14, length) : QSize(length, 14);
    }
    void mousePressEvent(QMouseEvent *e) override {
        if (dismiss)
            dismiss();
        if (e->button() == Qt::RightButton && right) {
            right();
            return;
        }
        if (reorder && e->button() == Qt::LeftButton) {
            held = true;
            pressedAt = e->globalPosition().toPoint();
        }
        QAbstractButton::mousePressEvent(e);
    }
    void mouseMoveEvent(QMouseEvent *e) override {
        if (held && (e->buttons() & Qt::LeftButton)) {
            QPoint pos = e->globalPosition().toPoint();
            if (dragging || (pos - pressedAt).manhattanLength() >= QApplication::startDragDistance()) {
                dragging = true;
                setCursor(Qt::ClosedHandCursor);
                reorder(pos);
                return;
            }
        }
        QAbstractButton::mouseMoveEvent(e);
    }
    void mouseReleaseEvent(QMouseEvent *e) override {
        if (e->button() == Qt::LeftButton) {
            held = false;
            if (dragging) {
                dragging = false;
                unsetCursor();
                setDown(false);
                return;
            }
        }
        QAbstractButton::mouseReleaseEvent(e);
    }
    void enterEvent(QEnterEvent *) override {
        if (hover)
            hover(true);
        update();
    }
    void leaveEvent(QEvent *) override {
        if (hover)
            hover(false);
        update();
    }
    void paintEvent(QPaintEvent *) override {
        QPainter p(this);
        bool isTask = key.contains("iconbar");
        bool pressed = isDown() && key == "toolbar.button" &&
                       (!t->get("toolbar.button.pressed").isEmpty() ||
                        !t->get("toolbar.button.pressed.color").isEmpty() ||
                        !t->get("toolbar.button.pressed.pixmap").isEmpty());
        S k = pressed ? "toolbar.button.pressed" : underMouse() ? "menu.hilite" : key;
        if (isTask || underMouse() || !t->get(k + ".pixmap").isEmpty() || !t->get(k + ".color").isEmpty()) {
            p.setOpacity(alpha / 255.);
            p.drawImage(rect(), t->backgroundImage(k, size(), t->color("toolbar.color")));
            p.setOpacity(1);
        }
        int edge = key == "toolbar" ? 0 : t->partBorder(key);
        if (edge)
            t->frame(p, rect(), key, edge);
        p.setPen(t->foreground(k));
        QRect area = rect();
        if (vertical && !text().isEmpty()) {
            p.translate(width(), 0);
            p.rotate(90);
            area = QRect(0, 0, height(), width());
        }
        QRect r = area.adjusted(2 + edge, 0, -2 - edge, 0);
        if (!icon().isNull()) {
            int n = qMin(16, qMin(area.width(), area.height()));
            icon().paint(
                &p, {text().isEmpty() ? (area.width() - n) / 2 : r.left(), (area.height() - n) / 2, n, n});
            r.setLeft(r.left() + n + 2);
        }
        S alignment = t->get(key + ".justify", t->get(isTask ? "toolbar.iconbar.justify" : "toolbar.justify"))
                          .toLower();
        auto flag = alignment == "left"    ? Qt::AlignLeft
                    : alignment == "right" ? Qt::AlignRight
                                           : Qt::AlignHCenter;
        p.drawText(r, flag | Qt::AlignVCenter, fontMetrics().elidedText(text(), Qt::ElideRight, r.width()));
    }
};
static S decode(QByteArray b) {
    return S::fromUtf8(QByteArray::fromBase64(b));
}
static QIcon appIcon(S name) {
    return name.startsWith('/')
               ? QIcon(name)
               : QIcon::fromTheme(
                     name,
                     QIcon::fromTheme(name + "-symbolic",
                                      QIcon::fromTheme("application-x-executable-symbolic",
                                                       qApp->style()->standardIcon(QStyle::SP_FileIcon))));
}
// One non-focusing overlay for the currently hovered button. Keep the
// compositor socket alive only while the pointer is inspecting a task.
class TaskPreview : public Surface {
    int fd = -1;
    QList<Window> items;
    QHash<int, QImage> frames;
    QHash<int, QIcon> icons;
    QTimer refresh, dwell;
    int peeking = 0;
    void finishPeek(bool keep = false) {
        dwell.stop();
        if (peeking)
            sendCmd(keep ? "keepfocus" : "unpeek", std::exchange(peeking, 0));
    }
    void highlight(int index) {
        if (hot == index)
            return;
        finishPeek();
        hot = index;
        if (hot >= 0)
            dwell.start();
        update();
    }
    int first = 0, count = 1, next = 0, hot = -1;
    bool vertical;
    QSize cell;
    int caption;
    int indexAt(QPoint pos) const {
        if (!rect().contains(pos))
            return -1;
        int n = vertical ? pos.y() / cell.height() : pos.x() / cell.width();
        return n < count ? first + n : -1;
    }
    void request() {
        if (fd < 0 || !isVisible())
            return;
        int id = items[first + next].id;
        sendCmd("preview", id, 0, fd);
        next = (next + 1) % count;
        refresh.start(next ? 110 : 400);
    }
    void readFrame() {
        QByteArray packet(202000, Qt::Uninitialized);
        auto n = recv(fd, packet.data(), packet.size(), MSG_DONTWAIT);
        if (n < 16)
            return;
        quint32 header[4];
        memcpy(header, packet.constData(), 16);
        int id = header[0], w = header[2], h = header[3];
        if (w < 1 || h < 1 || w > 300 || h > 168 || n != 16 + 4 * w * h || !icons.contains(id))
            return;
        QImage view(reinterpret_cast<const uchar *>(packet.constData() + 16), w, h, w * 4,
                    QImage::Format_RGB32);
        for (int i = 0; i < count; ++i) {
            if (items[first + i].id != id)
                continue;
            if (frames.value(id) != view) {
                frames[id] = view.copy();
                update(QRect(vertical ? 0 : i * cell.width(), vertical ? i * cell.height() : 0,
                             cell.width(), cell.height()));
            }
            break;
        }
    }
    void enterEvent(QEnterEvent *e) override {
        inside(true);
        highlight(indexAt(e->position().toPoint()));
    }
    void hideEvent(QHideEvent *) override { finishPeek(); }
    void leaveEvent(QEvent *) override {
        highlight(-1);
        inside(false);
    }
    void mouseMoveEvent(QMouseEvent *e) override {
        highlight(indexAt(e->position().toPoint()));
        update();
    }
    void mouseReleaseEvent(QMouseEvent *e) override {
        int i = indexAt(e->position().toPoint());
        if (i < 0)
            return;
        if (e->button() == Qt::LeftButton || e->button() == Qt::RightButton) {
            finishPeek(e->button() == Qt::LeftButton && items[i].id == peeking);
            choose(items.at(i), e->button() == Qt::RightButton);
        }
    }
    void wheelEvent(QWheelEvent *e) override {
        if (items.size() <= count)
            return;
        first = qBound(0, first + (e->angleDelta().y() > 0 ? -1 : 1), int(items.size()) - count);
        QSet<int> visible;
        for (int i = 0; i < count; ++i)
            visible.insert(items[first + i].id);
        frames.removeIf([&](auto it) { return !visible.contains(it.key()); });
        next = 0;
        highlight(indexAt(e->position().toPoint()));
        request();
        update();
    }
    void paintEvent(QPaintEvent *event) override {
        QPainter p(this);
        p.setRenderHint(QPainter::SmoothPixmapTransform);
        auto pal = palette();
        p.fillRect(rect(), pal.window());
        for (int j = 0; j < count; ++j) {
            int i = first + j;
            const auto &w = items[i];
            QRect tile(vertical ? 0 : j * cell.width(), vertical ? j * cell.height() : 0, cell.width(),
                       cell.height());
            if (!event->region().intersects(tile))
                continue;
            bool hover = hot == i;
            p.fillRect(tile, hover ? pal.highlight() : pal.window());
            p.setPen(pal.highlight().color());
            p.drawRect(tile.adjusted(0, 0, -1, -1));
            auto header = tile.adjusted(8, 0, -8, 0);
            header.setHeight(caption);
            icons[w.id].paint(&p, header.left(), header.center().y() - 8, 16, 16);
            header.adjust(23, 0, 0, 0);
            p.setPen(hover ? pal.highlightedText().color() : pal.windowText().color());
            S label = (w.minimized ? S("↓ ") : S()) + (w.title.isEmpty() ? w.app : w.title);
            if (items.size() > count)
                label = S("%1/%2  ").arg(i + 1).arg(items.size()) + label;
            p.drawText(header, Qt::AlignLeft | Qt::AlignVCenter,
                       fontMetrics().elidedText(label, Qt::ElideRight, header.width()));
            auto body = tile.adjusted(6, caption, -6, -6);
            p.fillRect(body, pal.base());
            auto image = frames.value(w.id);
            if (image.isNull())
                icons[w.id].paint(&p, QRect(body.center() - QPoint(24, 24), QSize(48, 48)));
            else {
                QRect dest(QPoint(), image.size().scaled(body.size(), Qt::KeepAspectRatio));
                dest.moveCenter(body.center());
                p.drawImage(dest, image);
            }
            if (w.active)
                p.fillRect(tile.left() + 2, tile.bottom() - 3, tile.width() - 4, 3, pal.highlight());
        }
    }

  public:
    std::function<void(bool)> inside;
    std::function<void(Window, bool)> choose;
    TaskPreview(QScreen *screen, QList<Window> members, bool side, bool start, int center, int inset,
                int width)
        : Surface(screen), items(members), vertical(side) {
        dwell.setSingleShot(true);
        dwell.setInterval(1000);
        dwell.setTimerType(Qt::PreciseTimer);
        connect(&dwell, &QTimer::timeout, this, [this] {
            if (hot >= 0 && underMouse() && isVisible() && !QApplication::mouseButtons()) {
                int id = items[hot].id;
                if (sendCmd("peek", id))
                    peeking = id;
            }
        });
        setMouseTracking(true);
        setCursor(Qt::PointingHandCursor);
        setFont(qApp->font("QMenu"));
        caption = qMax(26, fontMetrics().height() + 8);
        auto size = screen->size();
        int cw = qMin(width, size.width() - (side ? inset : 0));
        cell =
            QSize(qMax(1, cw), qMax(1, qMin(cw * 9 / 16 + caption + 6, size.height() - (side ? 0 : inset))));
        count =
            qBound(1, side ? size.height() / cell.height() : size.width() / cell.width(), int(items.size()));
        setFixedSize(cell.width() * (side ? 1 : count), cell.height() * (side ? count : 1));
        int x = side ? (start ? inset : size.width() - inset - this->width())
                     : qBound(0, center - this->width() / 2, size.width() - this->width());
        int y = side ? qBound(0, center - height() / 2, size.height() - height())
                     : (start ? inset : size.height() - inset - height());
        create();
        windowHandle()->setScreen(screen);
        auto layer = Layer::get(windowHandle());
        layer->setScope("neonbox-task-preview");
        layer->setScreenConfiguration(Layer::ScreenFromQWindow);
        layer->setLayer(Layer::LayerOverlay);
        layer->setKeyboardInteractivity(Layer::KeyboardInteractivityNone);
        layer->setAnchors(Layer::Anchors(Layer::AnchorTop) | Layer::AnchorLeft);
        layer->setExclusiveZone(-1);
        layer->setMargins({x, y, 0, 0});
        for (auto w : items)
            icons[w.id] = appIcon(lookup(appId(w.app)).icon);
        fd = socket(AF_UNIX, SOCK_DGRAM | SOCK_NONBLOCK | SOCK_CLOEXEC, 0);
        sockaddr_un local{};
        local.sun_family = AF_UNIX;
        if (fd >= 0 && ::bind(fd, (sockaddr *)&local, sizeof(sa_family_t)) == 0) {
            auto watch = new QSocketNotifier(fd, QSocketNotifier::Read, this);
            connect(watch, &QSocketNotifier::activated, this, [this] { readFrame(); });
            refresh.setSingleShot(true);
            connect(&refresh, &QTimer::timeout, this, [this] { request(); });
            refresh.start(1);
        }
    }
    int temporaryFocus() const { return peeking; }
    ~TaskPreview() override {
        finishPeek();
        if (fd >= 0)
            ::close(fd);
    }
    void sync(const QList<Window> &set) {
        items = set;
        update();
    }
};
// Parse the compositor inventory once, independently of the number of bars.
// Placement-only changes still reach session saving but do not invalidate tasks.
struct TaskState {
    L desktops;
    int current = 0;
    QList<Window> entries;
    QSet<int> hidden, live, save, others;
    explicit TaskState(const QByteArray &raw) {
        for (const auto &line : raw.split('\n')) {
            if (line.isEmpty() || !QByteArrayLiteral("DWHO").contains(line[0]))
                continue;
            auto f = line.split(' ');
            if (f.size() == 3 && f[0] == "D") {
                if (f[1] == "1")
                    current = desktops.size();
                desktops << decode(f[2]);
            } else if (f.size() == 6 && f[0] == "H") {
                if (f[2] == "1")
                    hidden.insert(f[1].toInt());
                if (f[4] == "1")
                    save.insert(f[1].toInt());
            } else if (f.size() == 9 && (f[0] == "W" || f[0] == "O")) {
                int id = f[1].toInt();
                live.insert(id);
                if (f[0] == "O")
                    others.insert(id);
                entries << Window{id, f[2] == "1", f[3] == "1", f[5], f[6], decode(f[7]), decode(f[8])};
            }
        }
    }
};
class Bar : public Surface {
    BarTheme theme;
    J profile;
    int index, alpha, desk = 0;
    L desks;
    QList<Window> windows;
    QList<int> &taskOrder;
    QSet<int> saveOnClose;
    void moveTask(Tile *button, QPoint pos) {
        int from = tasks->indexOf(button), to = from;
        for (int i = 0; i < tasks->count(); ++i) {
            auto other = tasks->itemAt(i)->widget();
            if (!other || i == from)
                continue;
            QPoint delta = other->mapFromGlobal(pos) - other->rect().center();
            int offset = vertical ? delta.y() : delta.x();
            if ((i < from && offset <= 0) || (i > from && offset >= 0)) {
                to = i;
                if (i < from)
                    break;
            }
        }
        if (to == from)
            return;
        int stretch = tasks->stretch(from);
        tasks->removeWidget(button);
        tasks->insertWidget(to, button, stretch);
        QList<int> order;
        for (int i = 0; i < tasks->count(); ++i)
            if (auto tile = static_cast<Tile *>(tasks->itemAt(i)->widget()))
                order += tile->taskIds;
        int j = 0;
        for (int &id : taskOrder)
            if (order.contains(id))
                id = order[j++];
        previous.clear();
    }
    QBoxLayout *row, *tasks = nullptr;
    Tile *clock = nullptr, *workspace = nullptr;
    QSharedPointer<TaskState> previous;
    QCache<S, QIcon> cachedIcons{128};
    S clockText() const {
        S format = profile["clockFormat"].toString();
        return QDateTime::currentDateTime().toString(format.isEmpty() ? S("dd MMM, ddd HH:mm:ss") : format);
    }
    QImage bg;
    QWidget *content = new QWidget(this);
    QVariantAnimation slide;
    QTimer hideDelay, hoverDelay, dismissDelay;
    QPointer<TaskPreview> popup;
    QPointer<Tile> pointed;
    int along = 0;
    void dismissPreview() {
        hoverDelay.stop();
        dismissDelay.stop();
        pointed = nullptr;
        if (popup) {
            auto old = popup.data();
            popup = nullptr;
            old->hide();
            old->deleteLater();
        }
    }
    void watchPreview(Tile *b, bool entered) {
        if (!entered) {
            if (pointed == b) {
                hoverDelay.stop();
                dismissDelay.start();
            }
            return;
        }
        if (pointed == b && popup) {
            dismissDelay.stop();
            return;
        }
        dismissPreview();
        if (QApplication::mouseButtons() || QApplication::activePopupWidget())
            return;
        pointed = b;
        hoverDelay.start();
    }
    void showPreview() {
        if (!pointed || !pointed->isVisible() || !pointed->underMouse() || QApplication::mouseButtons() ||
            QApplication::activePopupWidget() || pointed->members.isEmpty())
            return;
        auto pos = pointed->mapTo(this, pointed->rect().center());
        popup =
            new TaskPreview(screen(), pointed->members, vertical, top, along + (vertical ? pos.y() : pos.x()),
                            offset + thickness(), qBound(160, profile["previewWidth"].toInt(280), 420));
        popup->inside = [this](bool in) {
            if (in)
                dismissDelay.stop();
            else
                dismissDelay.start();
        };
        popup->choose = [this](Window w, bool context) {
            dismissPreview();
            if (context)
                taskMenu(w);
            else
                sendCmd("activate", w.id);
        };
        popup->show();
    }
    bool autoHide = false, top = false;
    bool vertical = false;
    int thickness() const { return vertical ? width() : height(); }
    int shift() const { return qAbs(vertical ? content->x() : content->y()); }
    int offset = 0;
    QPointer<Bar> following;
    static constexpr int grip = 2;
    static constexpr int trigger = 4;
    bool pointerInside = false, expanded = true;

    void positionFollowing() {
        if (!following)
            return;
        following->offset = offset + thickness() - shift();
        auto layer = Layer::get(following->windowHandle());
        auto margins = layer->margins();
        if (vertical) {
            margins.setLeft(top ? following->offset : 0);
            margins.setRight(top ? 0 : following->offset);
        } else {
            margins.setTop(top ? following->offset : 0);
            margins.setBottom(top ? 0 : following->offset);
        }
        layer->setMargins(margins);
        following->update();
        following->positionFollowing();
    }
    bool stackBusy() const { return pointerInside || popup || (following && following->stackBusy()); }
    void moveContent(int hidden) {
        // Clip within the output, even when another monitor touches this edge.
        // Restrict the Wayland input region so the window underneath stays clickable.
        int delta = top ? -hidden : hidden;
        content->move(vertical ? delta : 0, vertical ? 0 : delta);
        content->setAttribute(Qt::WA_TransparentForMouseEvents, hidden == thickness() - grip);

        positionFollowing();
        update();
    }
    void reveal(bool visible) {
        if (expanded == visible)
            return;
        expanded = visible;
        // Accept the whole bar immediately, even if the pointer moves faster than the animation.
        // Only shrink the input region after the hide animation has finished.
        if (visible)
            windowHandle()->setMask(rect());
        const int from = shift(), to = visible ? 0 : thickness() - grip;
        slide.stop();
        {
            QSignalBlocker block(&slide);
            slide.setStartValue(from);
            slide.setEndValue(to);
            slide.setDuration(qMax(1, (visible ? 60 : 75) * qAbs(to - from) / (thickness() - grip)));
            slide.setCurrentTime(0);
        }
        slide.start();
    }
    bool eventFilter(QObject *watched, QEvent *event) override {
        // Track the Wayland surface, independent of child buttons being moved or rebuilt.
        if (autoHide && watched == windowHandle()) {
            if (event->type() == QEvent::Enter || event->type() == QEvent::MouseMove) {
                pointerInside = true;
                hideDelay.stop();
                reveal(true);
            } else if (event->type() == QEvent::Leave) {
                pointerInside = false;
                hideDelay.start();
            }
        }
        return Surface::eventFilter(watched, event);
    }
    Tile *tile(S k, S text, std::function<void()> fn) {
        auto b = new Tile(&theme, k, text, alpha, this);
        b->vertical = vertical;
        if (vertical) {
            b->setMinimumHeight(12);
            b->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
        }
        row->addWidget(b);
        connect(b, &QAbstractButton::clicked, this, fn);
        return b;
    }
    void open(S tab) { run(exe(), {"settings", tab, S::number(index)}); }
    void step(int d) {
        if (desks.size())
            sendCmd("workspace", 0, (desk + d + desks.size()) % desks.size());
    }
    void cycle(int d) {
        int i = 0;
        if (windows.isEmpty())
            return;
        while (i < windows.size() && !windows[i].active)
            i++;
        sendCmd("activate", windows[(i + d + windows.size()) % windows.size()].id);
    }
    void pin(S app) {
        S key = appId(app);
        if (key.isEmpty()) {
            open("quick");
            return;
        }
        auto p = profiles();
        J bar = p.at(index).toObject();
        auto ids = list(bar["launch"]);
        if (!ids.contains(key))
            ids << key;
        bar["launch"] = A::fromStringList(ids);
        bar["order"] = A::fromStringList(withQuicklinks(list(bar["order"], parts())));
        if (index < p.size()) {
            p[index] = bar;
            save("panels.json", p);
            writeFile(root() + "refresh", uid().toUtf8());
        }
    }
    void taskMenu(Window w) {
        auto m = new QMenu(this);
        m->setAttribute(Qt::WA_DeleteOnClose);
        static QMap<S, S> labels = {{"pin", "Pin to Quicklinks"},
                                    {"rule", "Create window rule…"},
                                    {"groupapp", "Group windows of this app"},
                                    {"movetableft", "Move tab earlier"},
                                    {"movetabright", "Move tab later"},
                                    {"min", "Minimize / Restore"},
                                    {"max", "Maximize / Restore"},
                                    {"left", "Left half"},
                                    {"right", "Right half"},
                                    {"stick", "All workspaces"},
                                    {"above", "Keep above"},
                                    {"below", "Keep below"},
                                    {"full", "Fullscreen"},
                                    {"controls", "Window controls…"}};
        for (auto k : list(profile["taskMenu"], ::actions())) {
            if (!::actions().contains(k))
                continue;
            if (k == "monitor") {
                monitorMenu(m, w.id, w.output);
            } else if (k == "remember") {
                auto sub = m->addMenu("Remember");
                auto mask = std::make_shared<unsigned>(127);
                unsigned bit = 1;
                for (S name :
                     L{"Workspace", "Size", "Position", "Layer", "All workspaces", "Maximized", "Monitor"}) {
                    auto box = new QCheckBox(name, sub);
                    box->setChecked(true);
                    auto action = new QWidgetAction(sub);
                    action->setDefaultWidget(box);
                    sub->addAction(action);
                    connect(box, &QCheckBox::toggled, sub, [mask, bit](bool enabled) {
                        if (enabled)
                            *mask |= bit;
                        else
                            *mask &= ~bit;
                    });
                    bit <<= 1;
                }
                sub->addSeparator();
                auto automatic = new QCheckBox("Update on close", sub);
                automatic->setChecked(saveOnClose.contains(w.id));
                auto option = new QWidgetAction(sub);
                option->setDefaultWidget(automatic);
                sub->addAction(option);
                sub->addAction("Save selected properties", this, [=] {
                    if (*mask)
                        sendCmd("remember", w.id, *mask | (automatic->isChecked() ? 256 : 0));
                });
                sub->addAction("Forget saved properties", this, [=] { sendCmd("remember", w.id, 128); });
            } else if (k == "layer") {
                auto sub = m->addMenu("Layer");
                for (auto choice :
                     L{"2 Above dock", "4 Dock", "6 Top", "8 Normal", "10 Bottom", "12 Desktop"})
                    sub->addAction(choice.section(' ', 1), this,
                                   [=] { sendCmd("layer", w.id, choice.section(' ', 0, 0).toInt()); });
            } else if (k == "workspace") {
                auto sub = m->addMenu("Send to workspace");
                for (int i = 0; i < desks.size(); i++)
                    sub->addAction(desks[i], this, [=] { sendCmd("workspace", w.id, i); });
            } else
                m->addAction(labels.value(k, titleCase(k)), this, [=] {
                    if (k == "pin")
                        pin(w.app);
                    else if (k == "rule")
                        run(exe(), {"settings", "rules", S::number(w.id)});
                    else
                        sendCmd(k, w.id);
                });
        }
        if (m->isEmpty())
            m->deleteLater();
        else
            m->popup(QCursor::pos());
    }

  public:
    QSize outputSize;
    J signature;
    bool hasClock() const { return clock != nullptr; }
    bool showSeconds() const {
        auto format = profile["clockFormat"].toString();
        return clock && (format.isEmpty() || format.contains('s') || format.contains('z'));
    }
    ~Bar() override { delete popup.data(); }
    Bar(QScreen *s, J c, J profile, int index, QList<int> &savedOrder)
        : Surface(s), theme(currentStyle(c), c), profile(profile), index(index), taskOrder(savedOrder) {
        outputSize = s->size();
        retry.setSingleShot(true);
        connect(&retry, &QTimer::timeout, this, [this] { tick(pendingSnapshot); });
        vertical = profile["edge"] == "left" || profile["edge"] == "right";
        setProperty("vertical", vertical);
        setProperty("trayOrder", list(profile["trayOrder"], words("audio network bluetooth usb notifiers")));
        auto direction = vertical ? QBoxLayout::TopToBottom : QBoxLayout::LeftToRight;
        int full = vertical ? s->size().height() : s->size().width(), width = profile["width"].toInt(100);
        if (profile["unit"] != "px")
            width = qRound(full * width / 100.);
        width = qBound(1, width, full);
        int space = full - width, left = profile["align"] == "left"    ? 0
                                         : profile["align"] == "right" ? space
                                                                       : space / 2;
        along = left;
        hoverDelay.setSingleShot(true);
        hoverDelay.setInterval(qBound(0, profile["previewDelay"].toInt(550), 2000));
        dismissDelay.setSingleShot(true);
        dismissDelay.setInterval(200);
        connect(&hoverDelay, &QTimer::timeout, this, [this] { showPreview(); });
        connect(&dismissDelay, &QTimer::timeout, this, [this] { dismissPreview(); });
        alpha = profile["opacity"].toInt();
        if (alpha)
            alpha = qRound(alpha * 2.55);
        else
            alpha = theme.alpha["toolbar"].toInt();
        int h = profile["height"].toInt();
        if (!h)
            h = theme.num("toolbar.height", 24, 70);
        int inset = qMax(1, theme.num("toolbar.borderwidth", 1, 12) + theme.num("toolbar.bevelwidth", 0, 12));
        auto order = list(profile["order"], parts());
        int minimum = 16;
        for (S k : words(
                 "toolbar toolbar.workspace toolbar.clock toolbar.iconbar.focused toolbar.iconbar.unfocused"))
            minimum = qMax(minimum, QFontMetrics(theme.font(k)).height());
        h = qMax(h, minimum + 2 * inset);
        setProperty("trayExtent", qMax(21, h - 2 * inset));
        setFixedSize(vertical ? h : width, vertical ? width : h);
        bg = theme.texture("toolbar", size());
        content->setGeometry(rect());
        row = new QBoxLayout(direction, content);
        row->setContentsMargins(inset, inset, inset, inset);
        row->setSpacing(theme.num("toolbar.bevelwidth", 1, 12));
        for (auto part : order) {
            if (part == "menu")
                tile("toolbar", "☰", [] { sendCmd("menu"); });
            if (part == "quick")
                for (S id : list(profile["launch"])) {
                    auto item = lookup(id);
                    auto b = tile("toolbar", "", [id] { launch(id); });
                    b->setIcon(appIcon(item.icon));
                    b->setToolTip(item.name);
                    b->right = [this] { open("quick"); };
                }
            if (part == "tasks") {
                if (profile["taskArrows"].toBool(true))
                    for (int d : {-1, 1})
                        tile("toolbar.button", d < 0 ? "◀" : "▶", [=] {
                            cycle(d);
                        })->setFont(QFont("Sans", 7));
                tasks = new QBoxLayout(direction);
                tasks->setSpacing(1);
                tasks->addStretch();
                row->addLayout(tasks, 1);
            }
            if (part == "workspace") {
                auto arrow = [this](int d) {
                    tile("toolbar.button", d < 0 ? "◀" : "▶", [=] { step(d); })->setFont(QFont("Sans", 7));
                };
                if (profile["workspaceArrows"].toBool(true))
                    arrow(-1);
                workspace = tile("toolbar.workspace", "Workspace 1", [this] { step(1); });
                if (profile["workspaceArrows"].toBool(true))
                    arrow(1);
            }
            if (part == "tray")
                row->addWidget(tray(this, &theme, alpha));
            if (part == "load" || part == "memory" || part == "uptime") {
                auto indicator = tile("toolbar.clock", "", [this] { open("toolbar"); });
                indicator->right = [this] { open("toolbar"); };
                indicator->setToolTip("Configure widgets and panel size");
                auto timer = new QTimer(indicator);
                auto poll = [=] {
                    if (part == "load")
                        indicator->setText("Load " +
                                           S::fromLatin1(readFile("/proc/loadavg")).section(' ', 0, 0));
                    if (part == "memory") {
                        auto lines = readFile("/proc/meminfo").split('\n');
                        qint64 total = 0, available = 0;
                        for (auto v : lines) {
                            if (v.startsWith("MemTotal:"))
                                total = v.simplified().split(' ').value(1).toLongLong();
                            if (v.startsWith("MemAvailable:"))
                                available = v.simplified().split(' ').value(1).toLongLong();
                        }
                        if (total)
                            indicator->setText("RAM " + S::number((total - available) * 100 / total) + "%");
                    }
                    if (part == "uptime") {
                        int minutes = int(readFile("/proc/uptime").split(' ').value(0).toDouble() / 60);
                        indicator->setText(S("Up %1h %2m").arg(minutes / 60).arg(minutes % 60));
                    }
                };
                connect(timer, &QTimer::timeout, indicator, poll);
                timer->start(part == "uptime" ? 60000 : 3000);
                poll();
            }
            if (part == "clock") {
                clock = tile("toolbar.clock", clockText(), [] {});
                clock->right = [this] { open("tray"); };
                clock->setToolTip("Right-click for Tray and clock");
            }
        }
        if (!tasks)
            row->addStretch();
        setContextMenuPolicy(Qt::CustomContextMenu);
        connect(this, &QWidget::customContextMenuRequested, this, [this] { open("toolbar"); });
        top = profile["edge"] == "top" || profile["edge"] == "left";
        autoHide = profile["autoHide"].toBool();
        if (autoHide) {
            connect(&slide, &QVariantAnimation::finished, this, [this] {
                if (!expanded)
                    windowHandle()->setMask(
                        vertical ? QRect(top ? 0 : this->width() - trigger, 0, trigger, height())
                                 : QRect(0, top ? 0 : height() - trigger, this->width(), trigger));
            });
            slide.setEasingCurve(QEasingCurve::OutCubic);
            connect(&slide, &QVariantAnimation::valueChanged, this,
                    [this](QVariant value) { moveContent(value.toInt()); });
            hideDelay.setSingleShot(true);
            hideDelay.setInterval(110);
            connect(&hideDelay, &QTimer::timeout, this, [this] {
                if (QApplication::activePopupWidget() || QWidget::mouseGrabber() || stackBusy())
                    hideDelay.start();
                else
                    reveal(false);
            });
            hideDelay.start();
        }
        const bool below = !autoHide && profile["windowMode"] == "below";
        const bool overlay = autoHide || below || profile["windowMode"] == "above";
        showLayer(false, top, left, space - left, overlay, vertical, below,
                  overlay && profile["hasEdgeGaps"].toBool());
        if (autoHide)
            windowHandle()->installEventFilter(this);
    }
    void stackAfter(Bar *previous) {
        // Non-exclusive surfaces don't stack automatically. Keep each reveal strip accessible.
        previous->following = this;
        previous->positionFollowing();
    }
    void paintEvent(QPaintEvent *) override {
        QPainter p(this);
        p.setOpacity(alpha / 255.);
        p.drawImage(content->geometry(), bg);
        if (tasks && (!theme.get("toolbar.iconbar.empty.color").isEmpty() ||
                      !theme.get("toolbar.iconbar.empty.pixmap").isEmpty())) {
            QRect area = tasks->geometry().translated(content->pos());
            if (!area.isEmpty())
                p.drawImage(area, theme.backgroundImage("toolbar.iconbar.empty", area.size()));
        }
        theme.frame(p, content->geometry(), "toolbar", theme.num("toolbar.borderwidth", 1, 12));
    }
    void updateClock() {
        if (clock) {
            auto value = clockText();
            if (clock->text() != value)
                clock->setText(value);
        }
    }
    QSharedPointer<TaskState> pendingSnapshot;
    QTimer retry;
    void tick(QSharedPointer<TaskState> state) {
        retry.stop();
        pendingSnapshot.clear();
        if (!state || state == previous)
            return;
        if (tasks && (QApplication::mouseButtons() & Qt::LeftButton))
            for (int i = 0; i < tasks->count(); ++i)
                if (auto tile = static_cast<Tile *>(tasks->itemAt(i)->widget()); tile && tile->held) {
                    pendingSnapshot = state;
                    retry.start(100);
                    return;
                }
        // A temporary restore can remove a task from a minimized-only bar.
        // Keep its click target in place until the preview ends.
        if (popup && popup->temporaryFocus()) {
            if (state->live.contains(popup->temporaryFocus()))
                return;
            dismissPreview();
        }
        const bool initialized = !previous.isNull();
        previous = state;
        saveOnClose = state->save;
        desks = state->desktops;
        desk = state->current;
        if (workspace && workspace->text() != desks.value(desk))
            workspace->setText(desks.value(desk));
        if (!tasks)
            return;
        const auto &live = state->live;
        const auto output = outputName();
        const auto mirrors = profile.value("mirrors").toObject();
        const auto filter = profile.value("taskFilter").toString();
        const bool allDesktops = profile.value("allDesktops").toBool();
        const bool allScreens = profile.value("tasks") == "all";
        QList<Window> filtered;
        for (const auto &w : std::as_const(state->entries)) {
            if (state->hidden.contains(w.id) || w.app == "org.neonlightning.neonbox.clock" ||
                (!allDesktops && state->others.contains(w.id)) ||
                (filter == "minimized" && !w.minimized) || (filter == "visible" && w.minimized))
                continue;
            if (!allScreens && w.output != output && mirrors.value(w.output).toString() != output)
                continue;
            filtered << w;
        }
        auto alignment = profile["taskAlign"].toString("fill");
        taskOrder.removeIf([&](int id) { return !live.contains(id); });
        auto ids = live.values();
        std::sort(ids.begin(), ids.end());
        QHash<int, int> rank;
        for (int id : taskOrder)
            rank.insert(id, rank.size());
        for (int id : ids)
            if (!rank.contains(id)) {
                rank.insert(id, rank.size());
                taskOrder << id;
            }
        std::sort(filtered.begin(), filtered.end(),
                  [&](const Window &a, const Window &b) { return rank.value(a.id) < rank.value(b.id); });
        if (initialized && filtered == windows)
            return;
        windows = std::move(filtered);
        QList<QList<Window>> sets;
        QMap<S, int> byKey;
        for (auto w : windows) {
            S key;
            if (profile["taskGroup"] == "application")
                key = w.app;
            if (profile["taskGroup"] == "tabs" && w.group != "0")
                key = w.group;
            if (key.isEmpty() || !byKey.contains(key)) {
                byKey[key] = sets.size();
                sets.append(QList<Window>{w});
            } else
                sets[byKey.value(key)].append(w);
        }
        QList<Tile *> tiles;
        for (int i = 0; i < tasks->count(); ++i)
            if (auto tile = static_cast<Tile *>(tasks->itemAt(i)->widget()))
                tiles << tile;
        bool same = tiles.size() == sets.size();
        for (int i = 0; same && i < sets.size(); ++i) {
            if (tiles[i]->members.size() != sets[i].size())
                same = false;
            for (int j = 0; same && j < sets[i].size(); ++j)
                same = tiles[i]->members[j].id == sets[i][j].id;
        }
        // Match each group by its first member. Keep existing widgets and
        // connections even when another task is inserted or removed.
        if (!same) {
            dismissPreview();
            QHash<int, Tile *> remaining;
            for (auto tile : std::as_const(tiles))
                remaining.insert(tile->members.first().id, tile);
            tiles.clear();
            for (const auto &set : std::as_const(sets))
                tiles << remaining.take(set.first().id);
            for (auto tile : std::as_const(remaining)) {
                tasks->removeWidget(tile);
                tile->hide();
                tile->deleteLater();
            }
            for (int i = tasks->count() - 1; i >= 0; --i)
                if (!tasks->itemAt(i)->widget())
                    delete tasks->takeAt(i);
            if (windows.isEmpty() || alignment == "end" || alignment == "center")
                tasks->insertStretch(0);
        }
        for (int i = 0; i < sets.size(); ++i) {
            const auto &set = sets.at(i);
            auto b = tiles.at(i);
            const int slot = i + (alignment == "end" || alignment == "center");
            const int stretch = alignment == "fill" ? 1 : 1000;
            if (b && !same && tasks->itemAt(slot)->widget() != b) {
                tasks->removeWidget(b);
                tasks->insertWidget(slot, b, stretch);
            }
            if (b && b->members == set)
                continue;
            auto w = set.first();
            for (auto candidate : set)
                if (candidate.active)
                    w = candidate;
            S label = w.title.isEmpty() ? w.app : w.title;
            if (w.minimized)
                label = "[" + label + "]";
            if (w.group != "0")
                label = "◆ " + label;
            S style = w.active ? "toolbar.iconbar.focused" : "toolbar.iconbar.unfocused";
            const bool fresh = !b;
            if (fresh)
                b = new Tile(&theme, style, label, alpha, this);
            else {
                if (b->key != style) {
                    b->key = style;
                    b->setFont(theme.font(style));
                }
                b->update();
                if (pointed == b && popup)
                    popup->sync(set);
            }
            b->vertical = vertical;
            b->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Ignored);
            if (alignment != "fill") {
                int length = profile["taskSize"].toInt(150);
                if (vertical)
                    b->setMaximumHeight(length);
                else
                    b->setMaximumWidth(length);
            }
            if (set.size() > 1)
                label = QString("(%1) %2").arg(set.size()).arg(label);
            b->members = set;
            if (profile["taskPreviews"].toBool(true)) {
                b->hover = [this, b](bool in) { watchPreview(b, in); };
                b->dismiss = [this] { dismissPreview(); };
            } else
                b->setToolTip(label);
            b->setText(profile["taskDisplay"] == "icons" ? S() : label);
            if (profile["taskDisplay"] == "icons" || profile["taskDisplay"] == "both") {
                auto icon = cachedIcons.object(w.app);
                if (!icon) {
                    icon = new QIcon(appIcon(lookup(appId(w.app)).icon));
                    cachedIcons.insert(w.app, icon);
                }
                if (b->icon().cacheKey() != icon->cacheKey())
                    b->setIcon(*icon);
            }
            b->right = [=] { taskMenu(w); };
            b->taskIds.clear();
            for (const auto &member : set)
                b->taskIds << member.id;
            if (!fresh)
                continue;
            connect(b, &QAbstractButton::clicked, this, [this, b] {
                auto set = b->members;
                auto w = set.first();
                if (set.size() == 1) {
                    sendCmd(w.active ? "min" : "activate", w.id);
                    return;
                }
                auto menu = new QMenu(this);
                menu->setAttribute(Qt::WA_DeleteOnClose);
                for (auto member : set) {
                    auto action = menu->addAction(member.title.isEmpty() ? member.app : member.title, this,
                                                  [member] { sendCmd("activate", member.id); });
                    action->setCheckable(true);
                    action->setChecked(member.active);
                }
                menu->popup(QCursor::pos());
            });
            b->reorder = [this, b](QPoint pos) { moveTask(b, pos); };
            tasks->insertWidget(slot, b, stretch);
        }
        if (!same && (alignment == "start" || alignment == "center"))
            tasks->addStretch();
    }
};
class Shell : public QObject {
    QList<Bar *> bars;
    QMap<int, QList<int>> taskOrders;
    QList<Backdrop *> walls;
    QMap<QPair<QScreen *, S>, EdgeGap *> reservations;
    QByteArray stamp;
    int fd;
    QTimer clockTimer, sessionWrite;
    void updateClocks() {
        bool any = false, seconds = false;
        for (auto bar : bars) {
            bar->updateClock();
            any |= bar->hasClock();
            seconds |= bar->showSeconds();
        }
        if (any) {
            const int period = seconds ? 1000 : 60000;
            clockTimer.start(period - QDateTime::currentMSecsSinceEpoch() % period + 5);
        } else
            clockTimer.stop();
    }
    bool rememberSession = false, sessionInitialized = false;
    J lastSession, restoring;
    QTimer restoreDeadline, inventoryRetry;
    S loginRestore;
    bool protectPrevious = false;
    void beginRestore(const QByteArray &inventory) {
        inventoryRetry.stop();
        if (loginRestore.isEmpty())
            return;
        const bool manual = std::exchange(loginRestore, S()) == "saved";
        restoring = restoreSession(manual, inventory);
        if (restoring.isEmpty())
            return;
        protectPrevious = !manual;
        restoreDeadline.setSingleShot(true);
        connect(&restoreDeadline, &QTimer::timeout, this, [this] {
            auto raw = windowSnapshot();
            if (raw.startsWith("D "))
                regroupSession(restoring, raw, true);
            restoring = {};
            sendCmd("subscribe", 0, 0, fd);
        });
        restoreDeadline.start(15000);
    }
    void rebuild() {
        auto previousBars = std::exchange(bars, {});
        auto oldGaps = std::exchange(reservations, {});
        int reused = 0;
        auto stale = std::exchange(walls, {});
        auto c = cfg();
        configureClipboard(this, c);
        configureDrives(this);
        rememberSession = c["sessionRestore"] == "previous";
        if (!rememberSession)
            sessionWrite.stop();
        auto p = profiles();
        auto screens = qApp->screens();
        // Bind legacy numeric assignments once. Keep offline outputs intact.
        bool migrated = false;
        for (int j = 0; j < p.size(); ++j) {
            J b = p.at(j).toObject();
            auto screen = screens.value(b["screen"].toInt());
            if (b["output"].toString().isEmpty() && screen && !screen->name().isEmpty()) {
                b["output"] = screen->name();
                p[j] = b;
                migrated = true;
            }
        }
        if (migrated)
            save("panels.json", p);
        auto opts = c["background"].toObject();
        if (opts.isEmpty() && c.contains("wallpaper"))
            opts = {{"kind", "image"}, {"path", c["wallpaper"]}};
        Theme t(currentStyle(c), c);
        J appearance{{"path", t.path},
                     {"alpha", t.alpha},
                     {"mtime", QFileInfo(t.path).lastModified().toMSecsSinceEpoch()}};
        for (auto [key, value] : t.keys.asKeyValueRange()) {
            appearance[key] = value;
            if (key.endsWith(".pixmap") && !value.isEmpty())
                for (S part : L{"/pixmaps/", "/"}) {
                    QFileInfo file(t.dir + part + QFileInfo(value).fileName());
                    if (file.exists()) {
                        appearance["mtime:" + key] = file.lastModified().toMSecsSinceEpoch();
                        break;
                    }
                }
        }
        const auto commands = QJsonDocument::fromJson(readFile(root() + "commands.json")).object();
        sendCmd("opacity", t.alpha["active"].toInt(), t.alpha["inactive"].toInt());
        QPalette pal = qApp->palette();
        const auto menuBackground = t.surfaceColor("menu.frame");
        for (auto role : {QPalette::Window, QPalette::Base, QPalette::Button})
            pal.setColor(role, menuBackground);
        for (auto role : {QPalette::WindowText, QPalette::Text, QPalette::ButtonText})
            pal.setColor(role, t.foreground("menu.frame"));
        pal.setColor(QPalette::Highlight, t.surfaceColor("menu.hilite"));
        pal.setColor(QPalette::HighlightedText, t.foreground("menu.hilite"));
        qApp->setPalette(pal);
        qApp->setFont(t.font("menu.frame"), "QMenu");
        const auto routing = QJsonDocument::fromJson(readFile(root() + "display-live.json")).object();
        auto mirrors = routing.value("mirrors").toObject();
        auto assignments = routing.value("assignments").toObject();
        for (int i = 0; i < screens.size(); ++i) {
            auto s = screens[i];
            if (std::any_of(screens.cbegin(), screens.cend(), [&](auto src) {
                    return mirrors.value(s->name()).toString() == src->name() && src != s &&
                           src->geometry() == s->geometry();
                }))
                continue;
            auto slot = assignments.value(s->name()).toString(s->name());
            auto gap = c["edgeGaps"].toObject().value(slot).toObject();
            J background = c["backgrounds"].toObject().value(slot).toObject(opts);
            auto old = std::find_if(stale.begin(), stale.end(),
                                    [&](Backdrop *b) { return b->matches(s, background); });
            if (old == stale.end())
                walls << new Backdrop(s, background);
            else {
                walls << *old;
                stale.erase(old);
            }
            bool found = false;
            QMap<S, A> stacks;
            for (QJsonValue entry : p) {
                auto profile = entry.toObject();
                if (profile["output"] == slot && profile["enabled"].toBool(true))
                    stacks[profile["edge"].toString("bottom")].append(profile);
            }
            QMap<S, Bar *> overlays;
            for (int j = 0; j < p.size(); j++) {
                auto v = p.at(j).toObject();
                if (v["output"].toString().isEmpty() ? v["screen"].toInt() != i
                                                     : v["output"].toString() != slot)
                    continue;
                found = true;
                if (v["enabled"].toBool(true)) {
                    v["mirrors"] = mirrors;
                    v["hasEdgeGaps"] = !gap.isEmpty();
                    // Stacked layer surfaces must keep their creation order.
                    J signature{{"style", appearance},
                                {"profile", v},
                                {"index", j},
                                {"stack", stacks[v["edge"].toString("bottom")]}};
                    if (!v["launch"].toArray().isEmpty())
                        signature["commands"] = commands;
                    auto keep = std::find_if(previousBars.begin(), previousBars.end(), [&](Bar *bar) {
                        return bar->screen() == s && bar->outputName() == s->name() &&
                               bar->outputSize == s->size() && bar->signature == signature;
                    });
                    Bar *bar;
                    if (keep != previousBars.end()) {
                        bar = *keep;
                        previousBars.erase(keep);
                        ++reused;
                    } else {
                        bar = new Bar(s, c, v, j, taskOrders[j]);
                        bar->signature = signature;
                    }
                    bars << bar;
                    if (v["autoHide"].toBool()) {
                        S edge = v["edge"].toString("bottom");
                        if (auto previous = overlays.value(edge))
                            bar->stackAfter(previous);
                        overlays[edge] = bar;
                    }
                }
            }
            // A newly announced port may be a returning monitor. Wait for the
            // output watcher to resolve it before creating a permanent bar.
            if (!found && !list(c["outputsWithoutToolbar"]).contains(slot) && (assignments.isEmpty() || assignments.contains(s->name()) ||
                           !QJsonDocument::fromJson(readFile(root() + "display-history.json"))
                                .object()
                                .value("enabled")
                                .toBool(true))) {
                J v{{"screen", i},
                    {"output", slot},
                    {"order", A::fromStringList(words("menu tasks workspace clock"))}};
                p.append(v);
                bars << new Bar(s, c, v, p.size() - 1, taskOrders[p.size() - 1]);
                save("panels.json", p);
            }
            // Clamp again on mode changes and account for fixed toolbar space.
            QSize remaining = s->size() - QSize(160, 120);
            for (auto bar : bars) {
                if (bar->screen() != s)
                    continue;
                auto b = bar->signature["profile"].toObject();
                if (b["autoHide"].toBool() || b["windowMode"] == "above" || b["windowMode"] == "below")
                    continue;
                if (b["edge"] == "left" || b["edge"] == "right")
                    remaining.rwidth() -= bar->width();
                else
                    remaining.rheight() -= bar->height();
            }
            for (auto side : words("left right top bottom")) {
                int &available = (side == "left" || side == "right") ? remaining.rwidth() : remaining.rheight();
                int pixels = qMin(available, gap[side].toInt());
                if (pixels <= 0)
                    continue;
                available -= pixels;
                auto key = qMakePair(s, side);
                auto oldGap = oldGaps.take(key);
                if (oldGap && oldGap->amount == pixels && oldGap->outputName() == s->name())
                    reservations[key] = oldGap;
                else {
                    delete oldGap;
                    reservations[key] = new EdgeGap(s, side, pixels);
                }
            }
        }
        qDeleteAll(oldGaps);
        qDeleteAll(previousBars);
        qDeleteAll(stale);
        updateClocks();
        qInfo() << "Retained toolbars" << reused;
        qInfo() << "NeonBox Qt surfaces" << walls.size() << "backgrounds" << bars.size() << "toolbars";
        for (auto b : bars)
            qInfo() << b->outputName() << b->size();
    }

  public:
    Shell() {
        startMedia(this);
        watchDisplays(this);
        if (qApp->arguments().contains("--login") && !qEnvironmentVariableIsSet("NEONBOX_REPLACED")) {
            auto mode = cfg()["sessionRestore"].toString();
            if (mode == "previous" || mode == "saved")
                loginRestore = mode;
        }
        // The compositor can still be bringing up outputs. Only consume a
        // session after receiving a complete inventory on the panel socket.
        connect(&inventoryRetry, &QTimer::timeout, this, [this] {
            sendCmd("subscribe", 0, 0, fd);
            inventoryRetry.setInterval(qMin(5000, inventoryRetry.interval() * 2));
        });
        sessionWrite.setSingleShot(true);
        connect(&sessionWrite, &QTimer::timeout, this, [this] { saveSession(lastSession, false); });
        fd = socket(AF_UNIX, SOCK_DGRAM | SOCK_CLOEXEC | SOCK_NONBLOCK, 0);
        sockaddr_un addr{};
        addr.sun_family = AF_UNIX;
        if (::bind(fd, (sockaddr *)&addr, sizeof(sa_family_t)) < 0)
            qFatal("Failed to bind panel socket");
        auto notify = new QSocketNotifier(fd, QSocketNotifier::Read, this);
        connect(notify, &QSocketNotifier::activated, this, [this] {
            // Every packet is a complete inventory. Skip obsolete snapshots
            // queued while the UI thread was occupied, without starving input.
            QByteArray b(110000, Qt::Uninitialized);
            int len = 0;
            for (int i = 0; i < 16; ++i) {
                int n = recv(fd, b.data(), b.size(), MSG_DONTWAIT);
                if (n <= 0)
                    break;
                len = n;
            }
            if (len > 0) {
                b.resize(len);
                if (b.startsWith("D "))
                    beginRestore(b);
                if (!restoring.isEmpty() && b.startsWith("D ") && regroupSession(restoring, b, false)) {
                    restoreDeadline.stop();
                    restoring = {};
                }
                if (rememberSession && restoring.isEmpty() && b.startsWith("D ")) {
                    auto apps = sessionState(b);
                    // An empty first login inventory is not an intentional
                    // close. Preserve the restore target if every app failed.
                    if (!apps["apps"].toArray().isEmpty())
                        protectPrevious = false;
                    if (!protectPrevious && (apps != lastSession || !sessionInitialized)) {
                        lastSession = apps;
                        sessionInitialized = true;
                        if (!sessionWrite.isActive())
                            sessionWrite.start(400);
                    }
                }
                auto state = QSharedPointer<TaskState>::create(b);
                for (auto bar : bars)
                    bar->tick(state);
            }
        });
        auto refresh = new QFileSystemWatcher(this);
        auto sync = [this, refresh, initial = readFile(root() + "refresh")] {
            if (refresh->files().isEmpty())
                refresh->addPath(root() + "refresh");
            QByteArray now = readFile(root() + "refresh");
            // Consume one request only in its original panel, never after relaunch.
            if (now != initial && now.startsWith("restart:" + QByteArray::number(getpid()) + ":")) {
                if (sessionWrite.isActive()) {
                    sessionWrite.stop();
                    saveSession(lastSession, false);
                }
                QCoreApplication::exit(75);
                return;
            }
            for (auto s : qApp->screens())
                now += s->name().toUtf8() + QByteArray::number(s->geometry().x()) + "," +
                       QByteArray::number(s->geometry().y()) + ":" + QByteArray::number(s->size().width()) +
                       ":" + QByteArray::number(s->size().height());
            if (stamp != now) {
                stamp = now;
                rebuild();
                sendCmd("subscribe", 0, 0, fd);
            }
        };
        connect(refresh, &QFileSystemWatcher::fileChanged, this, sync);
        connect(refresh, &QFileSystemWatcher::directoryChanged, this, sync);
        refresh->addPath(root());
        auto changed = [this, sync](QScreen *screen) {
            stamp.clear();
            connect(screen, &QScreen::geometryChanged, this, sync);
            QTimer::singleShot(0, this, sync);
        };
        for (auto screen : qApp->screens())
            connect(screen, &QScreen::geometryChanged, this, sync);
        connect(qApp, &QGuiApplication::screenAdded, this, changed);
        connect(qApp, &QGuiApplication::screenRemoved, this, [this, sync] {
            stamp.clear();
            QTimer::singleShot(0, this, sync);
        });
        clockTimer.setSingleShot(true);
        clockTimer.setTimerType(Qt::PreciseTimer);
        connect(&clockTimer, &QTimer::timeout, this, [this] { updateClocks(); });
        inventoryRetry.start(500);
        sync();
    }
};
QList<L> sessionPrograms() {
    QList<L> commands;
    if (!QStandardPaths::findExecutable("dbus-update-activation-environment").isEmpty()) {
        L update{"dbus-update-activation-environment"};
        auto bus = QDBusConnection::sessionBus().interface();
        if (bus && bus->isServiceRegistered("org.freedesktop.systemd1").value())
            update << "--systemd";
        if (qEnvironmentVariableIsSet("QT_PLUGIN_PATH")) update << "QT_PLUGIN_PATH";
        update << "QT_QPA_PLATFORMTHEME" << "WAYLAND_DISPLAY" << "XDG_CURRENT_DESKTOP"
               << "XDG_SESSION_TYPE" << "XDG_SESSION_DESKTOP";
        commands.append(update);
    }
    if (!qEnvironmentVariableIsSet("WLR_BACKENDS")) {
        auto c = cfg();
        auto agent = Auth::agent();
        if (!agent.isEmpty() && Auth::authorityAvailable())
            commands.append(L{agent});
        if (c["notifications"].toBool(true))
            commands.append(L{exe(), "notify-server"});
    }
    return commands;
}
void panel() {
    writeFile(root() + "panel.pid", QByteArray::number(getpid()));
    if (qApp->arguments().contains("--login"))
        for (const auto &command : sessionPrograms())
            run(command.first(), command.mid(1));
    initTray();
    new Shell;
    QTimer::singleShot(600, [] { appearance(cfg()); });
}
