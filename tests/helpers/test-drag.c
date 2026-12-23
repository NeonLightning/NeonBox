// Test-only client for the private headless session.
#include "pointer.h"
#include <linux/input-event-codes.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#include <wayland-client.h>
static struct zwlr_virtual_pointer_manager_v1 *manager;
static void found(void *data, struct wl_registry *r, uint32_t name, const char *interface, uint32_t version) {
    if (!strcmp(interface, zwlr_virtual_pointer_manager_v1_interface.name))
        manager = wl_registry_bind(r, name, &zwlr_virtual_pointer_manager_v1_interface, 1);
}
static void removed(void *data, struct wl_registry *r, uint32_t name) {}
int main(int argc, char **argv) {
    if (argc != 6 || !getenv("HOME") || strncmp(getenv("HOME"), "/tmp/", 5) || !getenv("XDG_RUNTIME_DIR") ||
        strcmp(getenv("HOME"), getenv("XDG_RUNTIME_DIR")) || !getenv("WAYLAND_DISPLAY") ||
        strcmp(getenv("WAYLAND_DISPLAY"), "wayland-0"))
        return 2;
    struct wl_display *d = wl_display_connect(NULL);
    if (!d)
        return 3;
    struct wl_registry *r = wl_display_get_registry(d);
    const struct wl_registry_listener listener = {found, removed};
    wl_registry_add_listener(r, &listener, NULL);
    wl_display_roundtrip(d);
    if (!manager)
        return 4;
    struct zwlr_virtual_pointer_v1 *p = zwlr_virtual_pointer_manager_v1_create_virtual_pointer(manager, NULL);
    int button = atoi(argv[1]) == 2 ? BTN_MIDDLE : atoi(argv[1]) == 3 ? BTN_RIGHT : BTN_LEFT;
    for (int i = 0; i < 5; i++) {
        struct timespec now;
        clock_gettime(CLOCK_MONOTONIC, &now);
        uint32_t stamp = now.tv_sec * 1000 + now.tv_nsec / 1000000;
        if (i == 0 || i == 2 || i == 3) {
            int step = i == 3 ? 2 : i == 2 ? 1 : 0;
            int x = ((2 - step) * atoi(argv[2]) + step * atoi(argv[4])) / 2;
            int y = ((2 - step) * atoi(argv[3]) + step * atoi(argv[5])) / 2;
            zwlr_virtual_pointer_v1_motion_absolute(p, stamp, x, y, 2560, 720);
        } else if (atoi(argv[1]) == 4 || atoi(argv[1]) == 5) {
            if (i == 1)
                zwlr_virtual_pointer_v1_axis(p, stamp, WL_POINTER_AXIS_VERTICAL_SCROLL,
                    wl_fixed_from_int(atoi(argv[1]) == 4 ? -15 : 15));
        } else if (atoi(argv[1]) != 0)
            zwlr_virtual_pointer_v1_button(p, stamp, button, i == 1);
        zwlr_virtual_pointer_v1_frame(p);
        wl_display_roundtrip(d);
        usleep(90000);
    }
    wl_display_disconnect(d);
    return 0;
}
