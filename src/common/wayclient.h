#pragma once
#include <QtCore>
#include <poll.h>
#include <wayland-client.h>

// Separate connections keep protocol failures isolated from Qt's event queue.
class WayClient {
    wl_registry *registry = nullptr;

  public:
    wl_display *display = nullptr;
    bool stale = false;
    virtual void global(uint32_t name, QByteArray interface, uint32_t version) = 0;
    template <class T> T *bind(uint32_t name, const wl_interface &interface, uint32_t version) {
        return static_cast<T *>(
            wl_registry_bind(registry, name, &interface, qMin(version, uint32_t(interface.version))));
    }
    void receiveUntil(const bool &done) {
        QDeadlineTimer deadline(4500);
        while (!done) {
            if (wl_display_dispatch_pending(display) < 0)
                break;
            if (done)
                return;
            auto flushed = wl_display_flush(display);
            if (flushed < 0 && errno != EAGAIN)
                break;
            pollfd fd{wl_display_get_fd(display), short(POLLIN | (flushed < 0 ? POLLOUT : 0)), 0};
            if (deadline.hasExpired() || poll(&fd, 1, int(deadline.remainingTime())) <= 0)
                break;
            if (fd.revents & POLLIN) {
                if (wl_display_dispatch(display) < 0)
                    break;
            } else if (!(fd.revents & POLLOUT))
                break;
        }
        if (!done)
            throw QString("Wayland request failed or timed out.");
    }
    void sync() {
        bool done = false;
        auto cb = wl_display_sync(display);
        static const wl_callback_listener listener{
            [](void *p, wl_callback *, uint32_t) { *static_cast<bool *>(p) = true; }};
        wl_callback_add_listener(cb, &listener, &done);
        try {
            receiveUntil(done);
        } catch (...) {
            wl_callback_destroy(cb);
            throw;
        }
        wl_callback_destroy(cb);
    }
    void open() {
        display = wl_display_connect(nullptr);
        if (!display)
            throw QString("Cannot connect to the Wayland compositor.");
        registry = wl_display_get_registry(display);
        static const wl_registry_listener listener{
            [](void *p, wl_registry *, uint32_t n, const char *i, uint32_t v) {
                static_cast<WayClient *>(p)->global(n, i, v);
            },
            [](void *, wl_registry *, uint32_t) {}};
        wl_registry_add_listener(registry, &listener, this);
        sync();
        sync();
    }
    virtual ~WayClient() {
        if (registry)
            wl_registry_destroy(registry);
        if (display)
            wl_display_disconnect(display);
    }
};
