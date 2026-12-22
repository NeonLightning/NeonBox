#include <QDialog>
#include <QWindow>
#include <QTimer>
#include <QGuiApplication>
#include <qpa/qplatformnativeinterface.h>
#include <wayland-client.h>
#include "xdg-activation-v1.h"
#include "xdg-foreign-unstable-v2.h"

namespace {
class WindowLink : public QObject {
    wl_registry *registry = nullptr;
    zxdg_imported_v2 *parentLink = nullptr;
    xdg_activation_v1 *activation = nullptr;
    xdg_activation_token_v1 *pending = nullptr;
    QDialog *dialog;
    QByteArray handle, token;

    wl_surface *surface() const {
        auto native = QGuiApplication::platformNativeInterface();
        return native && dialog->windowHandle() ? static_cast<wl_surface *>(
            native->nativeResourceForWindow("surface", dialog->windowHandle())) : nullptr;
    }
    void global(wl_registry *reg, uint32_t id, const QByteArray &type) {
        auto window = surface();
        if (!window)
            return;
        if (!parentLink && !handle.isEmpty() && type == zxdg_importer_v2_interface.name) {
            auto importer = static_cast<zxdg_importer_v2 *>(wl_registry_bind(reg, id, &zxdg_importer_v2_interface, 1));
            parentLink = zxdg_importer_v2_import_toplevel(importer, handle.constData());
            static const zxdg_imported_v2_listener listener{
                [](void *p, zxdg_imported_v2 *link) {
                    static_cast<WindowLink *>(p)->parentLink = nullptr;
                    zxdg_imported_v2_destroy(link);
                }};
            zxdg_imported_v2_add_listener(parentLink, &listener, this);
            zxdg_imported_v2_set_parent_of(parentLink, window);
            zxdg_importer_v2_destroy(importer);
        }
        if (!activation && type == xdg_activation_v1_interface.name) {
            activation = static_cast<xdg_activation_v1 *>(wl_registry_bind(reg, id, &xdg_activation_v1_interface, 1));
            if (!token.isEmpty())
                xdg_activation_v1_activate(activation, token.constData(), window);
        }
    }
  public:
    WindowLink(QDialog *w, QString parent, QString startToken)
        : QObject(w), dialog(w), token(startToken.toUtf8()) {
        if (parent.startsWith("wayland:"))
            handle = parent.mid(8).toUtf8();
        auto native = QGuiApplication::platformNativeInterface();
        auto display = native ? static_cast<wl_display *>(native->nativeResourceForIntegration("wl_display")) : nullptr;
        if (!display || !surface())
            return;
        registry = wl_display_get_registry(display);
        static const wl_registry_listener listener{
            [](void *p, wl_registry *reg, uint32_t id, const char *name, uint32_t) {
                static_cast<WindowLink *>(p)->global(reg, id, name);
            },
            [](void *, wl_registry *, uint32_t) {}};
        wl_registry_add_listener(registry, &listener, this);
        wl_display_flush(display);
    }
    bool activate() {
        if (!activation || !surface())
            return false;
        if (pending)
            return true;
        pending = xdg_activation_v1_get_activation_token(activation);
        static const xdg_activation_token_v1_listener listener{
            [](void *p, xdg_activation_token_v1 *, const char *value) {
                auto w = static_cast<WindowLink *>(p)->dialog;
                if (w->isVisible()) {
                    w->setProperty("portalToken", QString::fromUtf8(value));
                    w->QDialog::accept();
                }
            }};
        xdg_activation_token_v1_add_listener(pending, &listener, this);
        xdg_activation_token_v1_set_surface(pending, surface());
        xdg_activation_token_v1_commit(pending);
        QTimer::singleShot(500, this, [this] {
            if (dialog->isVisible())
                dialog->QDialog::accept();
        });
        return true;
    }
    ~WindowLink() override {
        if (pending) xdg_activation_token_v1_destroy(pending);
        if (activation) xdg_activation_v1_destroy(activation);
        if (parentLink) zxdg_imported_v2_destroy(parentLink);
        if (registry) wl_registry_destroy(registry);
    }
};
}
void linkPortalWindow(QDialog *dialog, QString parent, QString token) {
    if (QGuiApplication::platformName().startsWith("wayland"))
        new WindowLink(dialog, parent, token);
}
bool requestPortalToken(QDialog *dialog) {
    for (auto child : dialog->children())
        if (auto link = dynamic_cast<WindowLink *>(child))
            return link->activate();
    return false;
}
