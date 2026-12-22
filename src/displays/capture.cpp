#include "../common/nb.h"
#include "screencopy.h"
#include "../common/wayclient.h"
#include <LayerShellQt/Window>
#include <QScopeGuard>
#include <poll.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>
namespace {
struct Capture : WayClient {
    using Frame = zwlr_screencopy_frame_v1;
    using Manager = zwlr_screencopy_manager_v1;
    struct Screen {
        S name;
        int transform = 0;
    };
    std::map<wl_output *, Screen> outputs;
    Manager *manager = nullptr;
    wl_shm *shm = nullptr;
    void global(uint32_t name, QByteArray interface, uint32_t version) override {
        if (interface == zwlr_screencopy_manager_v1_interface.name)
            manager = bind<Manager>(name, zwlr_screencopy_manager_v1_interface, 1);
        if (interface == wl_shm_interface.name)
            shm = bind<wl_shm>(name, wl_shm_interface, 1);
        if (interface != wl_output_interface.name || version < 4)
            return;
        auto output = bind<wl_output>(name, wl_output_interface, 4);
        static const wl_output_listener listener{
            [](void *p, wl_output *, int, int, int, int, int, const char *, const char *, int transform) {
                static_cast<Screen *>(p)->transform = transform;
            },
            [](void *, wl_output *, uint32_t, int, int, int) {},
            [](void *, wl_output *) {},
            [](void *, wl_output *, int) {},
            [](void *p, wl_output *, const char *name) { static_cast<Screen *>(p)->name = name; },
            [](void *, wl_output *, const char *) {}};
        wl_output_add_listener(output, &listener, &outputs[output]);
    }
    ~Capture() {
        for (auto &o : outputs)
            wl_output_destroy(o.first);
        if (shm)
            wl_shm_destroy(shm);
        if (manager)
            zwlr_screencopy_manager_v1_destroy(manager);
    }
    struct Pending {
        uint32_t format = 0, width = 0, height = 0, stride = 0, flags = 0;
        bool offered = false, done = false, success = false;
    };
    QImage grab(S name) {
        if (!manager || !shm)
            throw S("This compositor does not offer Wayland screen capture.");
        auto out = std::find_if(outputs.begin(), outputs.end(),
                                [&](const auto &pair) { return pair.second.name == name; });
        if (out == outputs.end())
            throw S("Output unavailable: ") + name;
        auto frame = zwlr_screencopy_manager_v1_capture_output(manager, 0, out->first);
        auto cleanup = qScopeGuard([&] { zwlr_screencopy_frame_v1_destroy(frame); });
        Pending request;
        static const zwlr_screencopy_frame_v1_listener events{
            [](void *p, Frame *, uint32_t fmt, uint32_t w, uint32_t h, uint32_t stride) {
                *static_cast<Pending *>(p) = {fmt, w, h, stride, 0, true, false, false};
            },
            [](void *p, Frame *, uint32_t flags) { static_cast<Pending *>(p)->flags = flags; },
            [](void *p, Frame *, uint32_t, uint32_t, uint32_t) {
                auto r = static_cast<Pending *>(p);
                r->done = r->success = true;
            },
            [](void *p, Frame *) {
                auto r = static_cast<Pending *>(p);
                r->offered = r->done = true;
            },
            nullptr,
            nullptr,
            nullptr};
        zwlr_screencopy_frame_v1_add_listener(frame, &events, &request);
        receiveUntil(request.offered);
        auto &r = request;
        qint64 bytes = qint64(r.stride) * r.height;
        if (r.done || !r.width || r.width > 32768 || !r.height || r.height > 32768 ||
            bytes > 512 * 1024 * 1024)
            throw S("Invalid screenshot buffer.");
        QImage::Format format;
        int pixelBytes = 4;
        switch (r.format) {
        // Wayland names the most significant component first. The packed
        // 24-bit formats are little-endian, while Qt names bytes in order.
        case WL_SHM_FORMAT_BGR888:
            format = QImage::Format_RGB888;
            pixelBytes = 3;
            break;
        case WL_SHM_FORMAT_RGB888:
            format = QImage::Format_BGR888;
            pixelBytes = 3;
            break;
        case WL_SHM_FORMAT_XRGB8888:
        case WL_SHM_FORMAT_ARGB8888:
            format = QImage::Format_RGB32;
            break;
        case WL_SHM_FORMAT_XBGR8888:
        case WL_SHM_FORMAT_ABGR8888:
            format = QImage::Format_RGBX8888;
            break;
        case WL_SHM_FORMAT_XRGB2101010:
        case WL_SHM_FORMAT_ARGB2101010:
            format = QImage::Format_RGB30;
            break;
        case WL_SHM_FORMAT_XBGR2101010:
        case WL_SHM_FORMAT_ABGR2101010:
            format = QImage::Format_BGR30;
            break;
        default:
            throw S("Unsupported compositor pixel format.");
        }
        if (r.stride < pixelBytes * r.width)
            throw S("Invalid screenshot stride.");
        QTemporaryFile file(qEnvironmentVariable("XDG_RUNTIME_DIR") + "/neonbox-shot.XXXXXX");
        if (!file.open() || !file.resize(bytes))
            throw S("Cannot allocate screenshot memory.");
        auto pixels = file.map(0, bytes);
        if (!pixels)
            throw S("Cannot map screenshot buffer.");
        auto pool = wl_shm_create_pool(shm, file.handle(), bytes);
        auto buffer = wl_shm_pool_create_buffer(pool, 0, r.width, r.height, r.stride, r.format);
        wl_shm_pool_destroy(pool);
        auto release = qScopeGuard([&] { wl_buffer_destroy(buffer); });
        zwlr_screencopy_frame_v1_copy(frame, buffer);
        receiveUntil(request.done);
        if (!r.success)
            throw S("The compositor denied screen capture.");
        QImage image = QImage(pixels, r.width, r.height, r.stride, format).copy();
        if (r.flags & ZWLR_SCREENCOPY_FRAME_V1_FLAGS_Y_INVERT)
            image = image.mirrored(false, true);
        int transform = out->second.transform;
        if (transform >= 4)
            image = image.mirrored(true, false);
        if (transform % 4)
            image = image.transformed(QTransform().rotate(-90 * (transform % 4)));
        return image;
    }
};

QImage pickedImage() {
    int sock = socket(AF_UNIX, SOCK_DGRAM | SOCK_CLOEXEC | SOCK_NONBLOCK, 0);
    if (sock < 0)
        return {};
    auto closeSocket = qScopeGuard([&] { close(sock); });
    sockaddr_un local{};
    local.sun_family = AF_UNIX;
    if (bind(sock, reinterpret_cast<sockaddr *>(&local), sizeof(sa_family_t)) ||
        !sendCmd("pickimage", 0, 0, sock))
        return {};
    pollfd event{sock, POLLIN, 0};
    if (poll(&event, 1, 2500) <= 0)
        return {};
    quint32 dims[2]{};
    iovec io{dims, sizeof dims};
    alignas(cmsghdr) char control[CMSG_SPACE(sizeof(int))]{};
    msghdr msg{};
    msg.msg_iov = &io;
    msg.msg_iovlen = 1;
    msg.msg_control = control;
    msg.msg_controllen = sizeof control;
    auto n = recvmsg(sock, &msg, MSG_CMSG_CLOEXEC);
    if (n < 0)
        return {};
    auto c = CMSG_FIRSTHDR(&msg);
    if (!c || c->cmsg_level != SOL_SOCKET || c->cmsg_type != SCM_RIGHTS)
        return {};
    int fd;
    memcpy(&fd, CMSG_DATA(c), sizeof fd);
    auto release = qScopeGuard([&] { close(fd); });
    if (n != sizeof dims || !dims[0] || !dims[1] || dims[0] > 16384 || dims[1] > 16384 ||
        quint64(dims[0]) * dims[1] > 33554432)
        return {};
    QImage image(dims[0], dims[1], QImage::Format_RGB32);
    if (image.isNull() || pread(fd, image.bits(), image.sizeInBytes(), 0) != image.sizeInBytes())
        return {};
    return image;
}

struct Choice {
    QImage window;
    QEventLoop loop;
    S mode, name;
    QRect area;
};
class Selector : public QWidget {
    Choice &choice;
    S name;
    QPoint start, now;
    bool dragging = false;
    void paintEvent(QPaintEvent *) override {
        QPainter p(this);
        p.fillRect(rect(), QColor(0, 0, 0, 95));
        p.setPen(Qt::white);
        S hint = choice.mode == "window" ? "Click the window to capture"
                 : choice.mode == "share"   ? "Click to share " + name
                 : choice.mode == "pixel" ? "Click a pixel"
                                          : "Drag to select a region";
        p.drawText(rect(), Qt::AlignCenter, hint + "   ·   Esc to cancel");
        if (dragging) {
            QRect r = QRect(start, now).normalized();
            p.setCompositionMode(QPainter::CompositionMode_Source);
            p.fillRect(r, Qt::transparent);
            p.setPen(QPen(palette().highlight(), 2));
            p.drawRect(r);
        }
    }
    void keyPressEvent(QKeyEvent *e) override {
        if (e->key() == Qt::Key_Escape)
            choice.loop.quit();
    }
    void mousePressEvent(QMouseEvent *e) override {
        if (e->button() != Qt::LeftButton) {
            choice.loop.quit();
            return;
        }
        start = now = e->pos();
        dragging = true;
        update();
    }
    void mouseMoveEvent(QMouseEvent *e) override {
        if (dragging) {
            now = e->pos();
            update();
        }
    }
    void mouseReleaseEvent(QMouseEvent *e) override {
        if (!dragging)
            return;
        if (choice.mode == "window")
            choice.window = pickedImage();
        choice.name = name;
        choice.area =
            QRect(start, choice.mode == "pixel" ? start : e->pos()).normalized().intersected(rect());
        choice.loop.quit();
    }

  public:
    Selector(Choice &data, QScreen *screen)
        : QWidget(nullptr, Qt::FramelessWindowHint), choice(data), name(screen->name()) {
        setScreen(screen);
        setAttribute(Qt::WA_TranslucentBackground);
        setCursor(Qt::CrossCursor);
        resize(screen->size());
        create();
        windowHandle()->setScreen(screen);
        using Layer = LayerShellQt::Window;
        auto layer = Layer::get(windowHandle());
        layer->setLayer(Layer::LayerOverlay);
        layer->setScreenConfiguration(Layer::ScreenFromQWindow);
        layer->setScope(choice.mode == "window" ? "neonbox-inspect" : "neonbox-selector");
        layer->setExclusiveZone(-1);
        layer->setAnchors(Layer::Anchors(Layer::AnchorTop) | Layer::AnchorBottom | Layer::AnchorLeft |
                          Layer::AnchorRight);
        layer->setKeyboardInteractivity(Layer::KeyboardInteractivityExclusive);
        show();
    }
};
} // namespace
QImage desktopImage(S mode) {
    Choice choice;
    choice.mode = mode;
    if (mode == "window" || mode == "share" || mode == "region" || mode == "pixel") {
        QList<Selector *> selectors;
        bool quit = qApp->quitOnLastWindowClosed();
        qApp->setQuitOnLastWindowClosed(false);
        for (auto screen : qApp->screens())
            selectors << new Selector(choice, screen);
        QObject::connect(qApp, &QGuiApplication::screenRemoved, &choice.loop, &QEventLoop::quit);
        QTimer::singleShot(60000, &choice.loop, &QEventLoop::quit);
        choice.loop.exec();
        qDeleteAll(selectors);
        qApp->setQuitOnLastWindowClosed(quit);
        if (choice.name.isEmpty())
            return {};
        if (mode == "window") {
            if (choice.window.isNull())
                throw S("Cannot capture this window. Select an application in a current NeonBox session.");
            return choice.window;
        }
        if (mode == "share") {
            puts(choice.name.toUtf8());
            return QImage(1, 1, QImage::Format_RGB32);
        }
        QEventLoop settle;
        QTimer::singleShot(125, &settle, &QEventLoop::quit);
        settle.exec();
        mode = choice.name;
    }
    Capture capture;
    capture.open();
    QRect bounds;
    QList<QScreen *> screens = qApp->screens();
    for (auto s : screens)
        bounds |= s->geometry();
    if (mode != "all" && !mode.isEmpty()) {
        for (auto screen : screens)
            if (screen->name() == mode) {
                auto image = capture.grab(mode);
                if (choice.area.isEmpty())
                    return image;
                double x = image.width() / double(screen->size().width()),
                       y = image.height() / double(screen->size().height());
                auto r = choice.area;
                if (choice.mode == "pixel")
                    return image.copy(int(r.x() * x), int(r.y() * y), 1, 1);
                return image.copy(QRectF(r.x() * x, r.y() * y, r.width() * x, r.height() * y)
                                      .toAlignedRect()
                                      .intersected(image.rect()));
            }
        throw S("The selected display disconnected.");
    }
    if (screens.size() == 1)
        return capture.grab(screens.first()->name());
    if (qint64(bounds.width()) * bounds.height() > 134217728)
        throw S("The combined desktop image is too large.");
    QImage result(bounds.size(), QImage::Format_RGB32);
    if (result.isNull())
        throw S("Cannot allocate desktop image.");
    result.fill(Qt::black);
    QPainter painter(&result);
    painter.setRenderHint(QPainter::SmoothPixmapTransform);
    for (auto s : screens)
        painter.drawImage(s->geometry().translated(-bounds.topLeft()), capture.grab(s->name()));
    painter.end();
    return result;
}
int captureCommand(QStringList args) {
    auto mode = args.value(0);
    try {
        if (mode == "portal") {
            // Version 1 of the wlroots screenshot portal delegates consent to the backend.
            QMessageBox ask(QMessageBox::Question, "NeonBox Permissions",
                            "An application wants a screenshot of all displays. Allow this capture?");
            auto deny = ask.addButton("Deny", QMessageBox::RejectRole);
            auto allow = ask.addButton("Allow once", QMessageBox::AcceptRole);
            ask.setDefaultButton(deny);
            ask.setEscapeButton(deny);
            QTimer::singleShot(60000, &ask, &QDialog::reject);
            ask.exec();
            if (ask.clickedButton() != allow)
                return 1;
            mode = "all";
        }
        auto image = desktopImage(mode);
        if (image.isNull())
            return 1;
        if (mode == "share")
            return 0;
        if (mode == "pixel") {
            auto color = image.pixelColor(0, 0);
            printf("P6\n1 1\n255\n");
            putchar(color.red());
            putchar(color.green());
            putchar(color.blue());
            return 0;
        }
        QSaveFile file(args.value(1));
        return !(file.open(QIODevice::WriteOnly) && image.save(&file, "PNG") && file.commit());
    } catch (const S &why) {
        qWarning() << why;
        return 1;
    }
}

int magnifyDesktop() {
    class Magnifier : public QGraphicsView {
        void zoom(double factor) {
            double next = qBound(0.25, transform().m11() * factor, 12.);
            setTransform(QTransform::fromScale(next, next));
            setWindowTitle(QString("NeonBox Magnifier · %1% · Esc to close").arg(qRound(next * 100)));
        }
        void wheelEvent(QWheelEvent *event) override {
            zoom(event->angleDelta().y() > 0 ? 1.25 : .8);
        }
        void keyPressEvent(QKeyEvent *event) override {
            switch (event->key()) {
            case Qt::Key_Plus:
            case Qt::Key_Equal: zoom(1.25); break;
            case Qt::Key_Minus: zoom(.8); break;
            case Qt::Key_Escape: close(); break;
            default: QGraphicsView::keyPressEvent(event);
            }
        }
      public:
        explicit Magnifier(const QImage &image) {
            setScene(new QGraphicsScene(this));
            scene()->addPixmap(QPixmap::fromImage(image));
            setTransformationAnchor(AnchorUnderMouse);
            setDragMode(ScrollHandDrag);
            setAccessibleName("Desktop snapshot magnifier");
            resize(900, 580);
            zoom(2.);
            QRect bounds;
            for (auto screen : qApp->screens())
                bounds |= screen->geometry();
            centerOn(QCursor::pos() - bounds.topLeft());
        }
    };
    try {
        Magnifier window(desktopImage("all"));
        window.showMaximized();
        return qApp->exec();
    } catch (const QString &error) {
        QMessageBox::warning(nullptr, "Magnifier", error);
        return 1;
    }
}
