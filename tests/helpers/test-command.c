// The headless seat has no physical keyboard. Keep one keyboard alive long
// enough for Qt to bind wl_keyboard and process the command before teardown.
#include "keyboard.h"
#include <linux/input-event-codes.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#include <stdio.h>
#include <xkbcommon/xkbcommon.h>

static struct wl_seat *seat;
static struct zwp_virtual_keyboard_manager_v1 *manager;
static void found(void *data, struct wl_registry *r, uint32_t name, const char *iface, uint32_t version) {
    if (!strcmp(iface, wl_seat_interface.name))
        seat = wl_registry_bind(r, name, &wl_seat_interface, 1);
    if (!strcmp(iface, zwp_virtual_keyboard_manager_v1_interface.name))
        manager = wl_registry_bind(r, name, &zwp_virtual_keyboard_manager_v1_interface, 1);
}
static void removed(void *data, struct wl_registry *r, uint32_t name) {}

int main(void) {
    const char *home = getenv("HOME"), *runtime = getenv("XDG_RUNTIME_DIR"), *display = getenv("WAYLAND_DISPLAY");
    if (!home || !runtime || !display || strncmp(home, "/tmp/", 5) || strcmp(home, runtime) ||
        strcmp(display, "wayland-0") || !getenv("WLR_BACKENDS") || strcmp(getenv("WLR_BACKENDS"), "headless"))
        return 2;
    struct wl_display *d = wl_display_connect(NULL);
    if (!d) return 3;
    const struct wl_registry_listener listener = {found, removed};
    wl_registry_add_listener(wl_display_get_registry(d), &listener, NULL);
    if (wl_display_roundtrip(d) < 0 || !manager || !seat) return 4;
    struct xkb_context *ctx = xkb_context_new(XKB_CONTEXT_NO_FLAGS);
    struct xkb_rule_names names = {.layout = "us"};
    struct xkb_keymap *map = xkb_keymap_new_from_names(ctx, &names, XKB_KEYMAP_COMPILE_NO_FLAGS);
    if (!map) return 5;
    char *text = xkb_keymap_get_as_string(map, XKB_KEYMAP_FORMAT_TEXT_V1);
    FILE *file = tmpfile();
    if (!file || !text || fwrite(text, strlen(text)+1, 1, file) != 1 || fflush(file)) return 6;
    struct zwp_virtual_keyboard_v1 *kbd = zwp_virtual_keyboard_manager_v1_create_virtual_keyboard(manager, seat);
    zwp_virtual_keyboard_v1_keymap(kbd, WL_KEYBOARD_KEYMAP_FORMAT_XKB_V1, fileno(file), strlen(text)+1);
    if (wl_display_roundtrip(d) < 0) return 7;
    fclose(file);
    free(text);
    xkb_keymap_unref(map);
    xkb_context_unref(ctx);
    usleep(350000);
    const int command[] = {KEY_S, KEY_E, KEY_T, KEY_L, KEY_A, KEY_Y, KEY_E, KEY_R,
                           KEY_SPACE, KEY_T, KEY_O, KEY_P, KEY_ENTER};
    for (unsigned i = 0; i < sizeof(command)/sizeof(command[0]); ++i) {
        struct timespec now;
        clock_gettime(CLOCK_MONOTONIC, &now);
        uint32_t ms = now.tv_sec*1000 + now.tv_nsec/1000000;
        zwp_virtual_keyboard_v1_key(kbd, ms, command[i], WL_KEYBOARD_KEY_STATE_PRESSED);
        zwp_virtual_keyboard_v1_key(kbd, ms, command[i], WL_KEYBOARD_KEY_STATE_RELEASED);
        if (wl_display_roundtrip(d) < 0) return 8;
        usleep(20000);
    }
    zwp_virtual_keyboard_v1_destroy(kbd);
    wl_display_flush(d);
    wl_display_disconnect(d);
}
