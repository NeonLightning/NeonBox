// SPDX-License-Identifier: GPL-2.0-only
#include "common/scaled-font-buffer.h"
#include "input/keyboard.h"
#include "ssd-internal.h"
#include <linux/input-event-codes.h>
#include <math.h>

static int nb_tab_position, tab_length, tab_align, hover_tabs;
bool nb_warp, nb_outline;
int nb_switch_size, nb_switch_local, nb_switch_skip;
static unsigned dragged, drag_button;
static double drag_x, drag_y;
static char *nb_path(const char *name) {
    if (rc.config_dir)
        return g_build_filename(rc.config_dir, name, NULL);
    return g_build_filename(g_get_user_config_dir(), "neonbox", name, NULL);
}
void nb_reload(void) {
    char *path = nb_path("behavior"), mode[20] = "embedded";
    FILE *f = fopen(path, "r");
    int warp = 0, outline = 0;
    tab_length = tab_align = hover_tabs = 0;
    nb_switch_size = nb_switch_local = nb_switch_skip = 0;
    if (f) {
        if (fscanf(f, "%19s %d %d %d %d %d", mode, &warp, &outline, &tab_length, &tab_align, &hover_tabs) < 3)
            warp = outline = 0;
        if (fscanf(f, "%d %d %d", &nb_switch_size, &nb_switch_local, &nb_switch_skip) != 3)
            nb_switch_size = nb_switch_local = nb_switch_skip = 0;
        fclose(f);
    }
    g_free(path);
    nb_tab_position = !strcmp(mode, "above") ? -1 : !strcmp(mode, "below") ? 1 : 0;
    if (!strcmp(mode, "left"))
        nb_tab_position = -2;
    if (!strcmp(mode, "right"))
        nb_tab_position = 2;
    tab_length = CLAMP(tab_length, 0, 2048);
    nb_outline = outline;
    nb_warp = warp;
}
static struct view *by_number(struct server *s, unsigned id) {
    struct view *v;
    wl_list_for_each(v, &s->views, link) if (id && v->flux_id == id) return v;
    return NULL;
}
unsigned nb_identity(struct view *v) {
    return v ? flux_number(v) : 0;
}
struct view *nb_lookup(struct server *s, unsigned id) {
    return by_number(s, id);
}
static void update_tabs(struct server *s, unsigned group) {
    nb_tasks_changed();
    struct view *v;
    if (!group)
        return;
    wl_list_for_each(v, &s->views, link) if (v->flux_group == group && v->mapped) ssd_update_title(v->ssd);
}
void nb_leave(struct view *v) {
    unsigned old = v->flux_group;
    v->flux_group = v->flux_rank = 0;
    if (old) {
        struct view *remaining = NULL, *it;
        wl_list_for_each(it, &v->server->views, link) {
            if (it->flux_group != old)
                continue;
            if (remaining) {
                remaining = NULL;
                break;
            }
            remaining = it;
        }
        if (remaining) {
            remaining->flux_group = remaining->flux_rank = 0;
            if (remaining->mapped)
                ssd_update_title(remaining->ssd);
        }
    }
    if (old) {
        update_tabs(v->server, old);
        if (v->mapped)
            ssd_update_title(v->ssd);
    }
}
static int compare_id(const void *a, const void *b) {
    struct view *v = *(struct view **)a, *w = *(struct view **)b;
    return (v->flux_rank > w->flux_rank) - (v->flux_rank < w->flux_rank);
}
static GPtrArray *members(struct view *v) {
    GPtrArray *tabs = g_ptr_array_new();
    struct view *w;
    if (v->flux_group)
        wl_list_for_each(w, &v->server->views, link) {
            if (w->flux_group == v->flux_group && w->workspace == v->workspace &&
                (w->mapped || w->minimized)) {
                if (!w->flux_rank)
                    w->flux_rank = flux_number(w);
                g_ptr_array_add(tabs, w);
            }
        }
    g_ptr_array_sort(tabs, compare_id);
    return tabs;
}
// A disconnected connector remains the owner until the user explicitly
// repositions the window. Never retain pointers to a destroyed output.
static unsigned monitor_id(struct output *out) {
    struct wlr_output *o = out->wlr_output;
    unsigned hash = g_str_hash(o->make ? o->make : "");
    hash = 33 * hash + g_str_hash(o->model ? o->model : "");
    return 33 * hash + g_str_hash(o->serial ? o->serial : "");
}
static struct output *return_output(struct server *s, const char *name, unsigned identity) {
    struct output *exact = output_from_name(s, name);
    if (exact && output_is_usable(exact) && monitor_id(exact) == identity)
        return exact;
    struct output *candidate = NULL, *o;
    wl_list_for_each(o, &s->outputs, link) {
        if (!o->wlr_output || monitor_id(o) != identity)
            continue;
        struct wlr_output *w = o->wlr_output;
        bool valid_serial =
            w->serial && *w->serial && strcmp(w->serial, "0") && g_ascii_strcasecmp(w->serial, "unknown");
        bool model = w->make && *w->make && w->model && *w->model && g_ascii_strcasecmp(w->model, "unknown");
        if ((!valid_serial && !model) || candidate)
            return NULL;
        candidate = o;
    }
    return candidate && output_is_usable(candidate) ? candidate : NULL;
}
void nb_moved(struct view *v) {
    struct view *w;
    wl_list_for_each(w, &v->server->views,
                     link) if (w == v || (v->flux_group && w->flux_group == v->flux_group)) {
        if (w->nb_home[0])
            view_invalidate_last_layout_geometry(w);
        w->nb_home[0] = 0;
    }
}
static struct wlr_box saved_box(struct view *v) {
    struct wlr_box box = v->pending;
    if (!view_is_floating(v) && !wlr_box_empty(&v->natural_geometry))
        box = v->natural_geometry;
    struct wlr_box area = output_usable_area_in_layout_coords(v->output);
    box.x -= area.x;
    box.y -= area.y;
    return box;
}
void nb_depart(struct view *v) {
    if (v->nb_home[0] || (!v->mapped && !v->minimized) || !v->output || view_get_root(v) != v)
        return;
    g_strlcpy(v->nb_home, v->output->wlr_output->name, sizeof(v->nb_home));
    v->nb_monitor = monitor_id(v->output);
    v->nb_home_box = saved_box(v);
}
static void restore_box(struct view *v, struct output *out, struct wlr_box box) {
    struct wlr_box area = output_usable_area_in_layout_coords(out);
    struct border m = ssd_get_margin(v->ssd);
    box.width = CLAMP(box.width, 1, MAX(1, area.width - m.left - m.right));
    box.height = CLAMP(box.height, 1, MAX(1, area.height - m.top - m.bottom));
    box.x = area.x + MAX(m.left, MIN(box.x, area.width - box.width - m.right));
    box.y = area.y + MAX(m.top, MIN(box.y, area.height - box.height - m.bottom));
    view_invalidate_last_layout_geometry(v);
    if (view_is_floating(v)) {
        view_set_output(v, out);
        view_move_resize(v, box);
    } else {
        v->natural_geometry = box;
        view_move_to_output(v, out);
    }
}
static struct wl_event_source *return_timer;
static int return_windows(void *data) {
    struct server *s = data;
    if (s->grabbed_view) {
        wl_event_source_timer_update(return_timer, 300);
        return 0;
    }
    struct view *v;
    wl_list_for_each(v, &s->views, link) {
        if (!v->nb_home[0] || (!v->mapped && !v->minimized))
            continue;
        struct output *out = return_output(s, v->nb_home, v->nb_monitor);
        if (!out)
            continue;
        restore_box(v, out, v->nb_home_box);
        v->nb_home[0] = 0;
    }
    nb_tasks_changed();
    return 0;
}
static void nb_send_output(struct view *v, const char *cmd) {
    struct output *dest = NULL;
    if (g_str_has_prefix(cmd, "output:")) {
        dest = output_from_name(v->server, cmd + 7);
    } else if (v->output) {
        struct wl_list *head = &v->server->outputs, *link = &v->output->link;
        do {
            link = !strcmp(cmd, "sendtonexthead") ? link->next : link->prev;
            if (link == head)
                continue;
            dest = wl_container_of(link, dest, link);
            if (output_is_usable(dest))
                break;
        } while (link != &v->output->link);
    }
    nb_move_group(v, dest);
}
void nb_move_group(struct view *v, struct output *dest) {
    if (dest && output_is_usable(dest))
        nb_moved(v);
    if (!dest || !output_is_usable(dest) || dest == v->output)
        return;
    GPtrArray *tabs = members(v);
    if (!tabs->len)
        g_ptr_array_add(tabs, v);
    struct wlr_box area = output_usable_area_in_layout_coords(dest);
    struct wlr_box box = v->pending;
    if (v->output && output_is_usable(v->output)) {
        struct wlr_box old = output_usable_area_in_layout_coords(v->output);
        box.x = area.x + CLAMP(box.x - old.x, 4, MAX(4, area.width - box.width - 4));
        int top = v->server->theme->titlebar_height + 4;
        box.y = area.y + CLAMP(box.y - old.y, top, MAX(top, area.height - box.height - 4));
    }
    for (unsigned i = 0; i < tabs->len; i++) {
        struct view *tab = tabs->pdata[i];
        view_move_to_output(tab, dest);
        if (view_is_floating(tab))
            view_move_resize(tab, box);
    }
    g_ptr_array_free(tabs, true);
}
// Snapshot the membership before changing workspace or stacking order.
void nb_propagate(struct view *v, enum nb_operation op, int value, bool store, struct workspace *ws) {
    static bool busy;
    if (busy || !v->flux_group)
        return;
    busy = true;
    GPtrArray *tabs = members(v);
    for (unsigned i = 0; i < tabs->len; i++) {
        struct view *other = tabs->pdata[i];
        if (other == v)
            continue;
        switch (op) {
        case NB_MINIMIZE:
            view_minimize(other, value);
            break;
        case NB_MAXIMIZE:
            view_maximize(other, value, store);
            break;
        case NB_SHADE:
            view_set_shade(other, value);
            break;
        case NB_WORKSPACE:
            view_move_to_workspace(other, ws);
            break;
        }
    }
    g_ptr_array_free(tabs, true);
    busy = false;
}
void nb_tabs(struct ssd *ssd, int left, int right) {
    struct view *v = ssd->view;
    if (ssd->nb_tabs) {
        wlr_scene_node_destroy(&ssd->nb_tabs->node);
        ssd->nb_tabs = NULL;
    }
    if (v->nb_no_tabs || !v->flux_group || !ssd->titlebar.tree)
        return;
    GPtrArray *tabs = members(v);
    int count = tabs->len;
    struct theme *theme = v->server->theme;
    int h = theme->titlebar_height;
    int mode = nb_tab_position;
    if (mode && v->output && output_is_usable(v->output)) {
        struct wlr_box area = output_usable_area_in_layout_coords(v->output);
        bool above = v->current.y - 2 * h >= area.y;
        bool below = v->current.y + v->current.height + h <= area.y + area.height;
        bool west = v->current.x - h >= area.x;
        bool east = v->current.x + v->current.width + h <= area.x + area.width;
        if (mode == -2 && !west)
            mode = east ? 2 : 0;
        if (mode == 2 && !east)
            mode = west ? -2 : 0;
        if (mode == -1 && !above)
            mode = below ? 1 : 0;
        if (mode == 1 && !below)
            mode = above ? -1 : 0;
    }
    if (v->shaded)
        mode = 0;
    bool vertical = abs(mode) == 2;
    int length = vertical ? v->current.height : v->current.width;
    int width = mode ? length : v->current.width - left - right;
    if (mode && tab_length > 0)
        width = MIN(length, count * tab_length);
    int offset = tab_align == 1 ? (length - width) / 2 : tab_align == 2 ? length - width : 0;
    int x0 = vertical ? (mode < 0 ? -h : v->current.width) : mode ? offset : left;
    int y0 = vertical ? offset : mode < 0 ? -2 * h : mode > 0 ? v->current.height : -h;
    if (count > 1 && width >= count * 6) {
        ssd->nb_tabs = wlr_scene_tree_create(ssd->titlebar.tree);
        ssd->nb_vertical = vertical;
        ssd->nb_box = (struct wlr_box){x0, y0, vertical ? h : width, vertical ? width : h};
        wlr_scene_node_set_position(&ssd->nb_tabs->node, x0, y0);
        for (int i = 0; i < count; i++) {
            struct view *tab = tabs->pdata[i];
            int x = width * i / count, w = width * (i + 1) / count - x;
            int state = tab == v ? THEME_ACTIVE : THEME_INACTIVE;
            float *fg = theme->window[state].label_text_color, *bg = theme->window[state].title_bg_color;
            if (tab == v) {
                bg = theme->menu_items_active_bg_color;
                fg = theme->menu_items_active_text_color;
            }
            int line = tab == v ? 2 : 1;
            struct wlr_scene_rect *rect =
                wlr_scene_rect_create(ssd->nb_tabs, vertical ? h : w, vertical ? w : h, bg);
            wlr_scene_node_set_position(&rect->node, vertical ? 0 : x, vertical ? x : 0);
            rect = wlr_scene_rect_create(ssd->nb_tabs, vertical ? line : w - 1, vertical ? w - 1 : line, fg);
            wlr_scene_node_set_position(&rect->node, vertical ? h - line : x, vertical ? x : h - line);
            struct scaled_font_buffer *label = scaled_font_buffer_create(ssd->nb_tabs);
            const char *title = view_get_string_prop(tab, "title");
            if (label) {
                scaled_font_buffer_update(label, title ? title : "", w - 5, &rc.font_activewindow, fg, bg);
                if (vertical) {
                    wlr_scene_buffer_set_transform(label->scene_buffer, WL_OUTPUT_TRANSFORM_270);
                    wlr_scene_buffer_set_dest_size(label->scene_buffer, label->height, label->width);
                    wlr_scene_node_set_position(&label->scene_buffer->node, (h - label->height) / 2, x + 2);
                } else
                    wlr_scene_node_set_position(&label->scene_buffer->node, x + 2, (h - label->height) / 2);
            }
        }
    }
    g_ptr_array_free(tabs, true);
}
static struct view *hit_tab(struct view *v) {
    struct ssd *ssd = v->ssd;
    if (!ssd || !ssd->nb_tabs)
        return NULL;
    double x = v->server->seat.cursor->x - v->current.x;
    double y = v->server->seat.cursor->y - v->current.y;
    struct wlr_box b = ssd->nb_box;
    if (!wlr_box_contains_point(&b, x, y))
        return NULL;
    GPtrArray *tabs = members(v);
    unsigned i = ssd->nb_vertical ? (y - b.y) * tabs->len / b.height : (x - b.x) * tabs->len / b.width;
    struct view *tab = i < tabs->len ? tabs->pdata[i] : NULL;
    g_ptr_array_free(tabs, true);
    return tab;
}
bool nb_hover(struct view *v) {
    if (!hover_tabs || !v || !v->flux_group || dragged ||
        (v->server->session_lock_manager && v->server->session_lock_manager->locked))
        return false;
    struct view *tab = hit_tab(v);
    if (!tab || tab == v || !tab->mapped)
        return false;
    desktop_focus_view(tab, true);
    return true;
}
void nb_select(struct view *v, int index) {
    GPtrArray *tabs = members(v);
    if (index < 0)
        index += tabs->len;
    if (index >= 0 && (unsigned)index < tabs->len)
        desktop_focus_view(tabs->pdata[index], true);
    g_ptr_array_free(tabs, true);
}
static struct wlr_box group_box(struct view *v, struct view *target) {
    struct wlr_box box = target->pending;
    struct view_size_hints hints = view_get_size_hints(v);
    box.width = MAX(box.width, MAX(hints.min_width, MAX(v->current.width, v->pending.width)));
    box.height = MAX(box.height, MAX(hints.min_height, MAX(v->current.height, v->pending.height)));
    if (target->output && output_is_usable(target->output)) {
        struct wlr_box area = output_usable_area_in_layout_coords(target->output);
        box.x = MAX(area.x, MIN(box.x, area.x + area.width - box.width));
        box.y =
            MAX(area.y + v->server->theme->titlebar_height, MIN(box.y, area.y + area.height - box.height));
    }
    GPtrArray *tabs = members(target);
    for (unsigned i = 0; i < tabs->len; i++) {
        struct view *other = tabs->pdata[i];
        if (other != v)
            view_move_resize(other, box);
    }
    g_ptr_array_free(tabs, true);
    return box;
}
bool nb_on_tab(struct view *v) {
    return v && hit_tab(v);
}
bool nb_press(struct server *s, struct view *v, int type, unsigned button) {
    if (!v || v->nb_no_tabs || s->input_mode != LAB_INPUT_STATE_PASSTHROUGH ||
        (s->session_lock_manager && s->session_lock_manager->locked))
        return false;
    struct view *tab = hit_tab(v);
    if (button != BTN_LEFT && button != BTN_MIDDLE)
        return false;
    if (!tab && (!ssd_part_contains(LAB_SSD_PART_TITLE, type) ||
                 (button == BTN_LEFT && !(keyboard_get_all_modifiers(&s->seat) & WLR_MODIFIER_CTRL))))
        return false;
    if (tab == v && button == BTN_LEFT && !(keyboard_get_all_modifiers(&s->seat) & WLR_MODIFIER_CTRL))
        return false;
    dragged = flux_number(tab ? tab : v);
    drag_button = button;
    drag_x = s->seat.cursor->x;
    drag_y = s->seat.cursor->y;
    return true;
}
bool nb_release(struct server *s, struct view *target, unsigned button) {
    if (!dragged || button != drag_button)
        return false;
    struct view *v = by_number(s, dragged);
    dragged = 0;
    if (!v || s->input_mode != LAB_INPUT_STATE_PASSTHROUGH ||
        (s->session_lock_manager && s->session_lock_manager->locked))
        return true;
    double x = s->seat.cursor->x, y = s->seat.cursor->y;
    if (fabs(x - drag_x) + fabs(y - drag_y) > 6) {
        if (target && target->flux_group && target->flux_group == v->flux_group) {
            struct view *other = hit_tab(target);
            if (other) {
                unsigned rank = v->flux_rank;
                v->flux_rank = other->flux_rank;
                other->flux_rank = rank;
            }
        } else if (target && target != v && !target->nb_no_tabs) {
            nb_leave(v);
            if (!target->flux_group)
                target->flux_group = ++flux_serial;
            v->flux_group = target->flux_group;
            view_move_resize(v, group_box(v, target));
        } else {
            nb_leave(v);
            view_move(v, x - v->current.width / 2, y + s->theme->titlebar_height / 2);
        }
    }
    desktop_focus_view(v, true);
    update_tabs(s, v->flux_group);
    return true;
}
void nb_warp_edge(struct view *v, int *x, int *y) {
    if (!nb_warp)
        return;
    struct server *s = v->server;
    struct wlr_box bounds;
    wlr_output_layout_get_box(s->output_layout, NULL, &bounds);
    double px = s->seat.cursor->x, py = s->seat.cursor->y;
    int dir = px <= bounds.x + 1 ? -1 : px >= bounds.x + bounds.width - 2 ? 1 : 0;
    if (!dir)
        return;
    struct workspace *ws = workspaces_find(v->workspace, dir > 0 ? "right" : "left", true);
    if (!ws || ws == v->workspace)
        return;
    view_move_to_workspace(v, ws);
    workspaces_switch_to(ws, false);
    double nx = dir > 0 ? bounds.x + 10 : bounds.x + bounds.width - 11;
    wlr_cursor_warp_closest(s->seat.cursor, NULL, nx, py);
    *x += s->seat.cursor->x - px;
    *y += s->seat.cursor->y - py;
}
void set_layer(struct view *v, unsigned layer) {
    struct server *s = v->server;
    struct wlr_scene_tree *tree = layer == 2    ? s->nb_above
                                  : layer == 4  ? s->nb_dock
                                  : layer == 6  ? s->view_tree_always_on_top
                                  : layer == 10 ? s->view_tree_always_on_bottom
                                  : layer == 12 ? s->nb_desktop
                                                : v->workspace->tree;
    v->nb_layer = layer;
    wlr_scene_node_set_enabled(&v->scene_tree->node,
                               v->mapped && !v->minimized &&
                                   (v->visible_on_all_workspaces || v->workspace == s->workspaces.current));
    if (v->scene_tree->node.parent != tree)
        wlr_scene_node_reparent(&v->scene_tree->node, tree);
}
static void remember(struct view *v, unsigned flags) {
    const char *app = view_get_string_prop(v, "app_id");
    if (!app || !*app || strpbrk(app, "()\r\n") || strlen(app) > 512)
        return;
    char *path = nb_path("apps"), *pattern = g_regex_escape_string(app, -1);
    char *marker = g_strdup_printf("# NeonBox Remember %s\n", app);
    char *old = NULL;
    GError *error = NULL;
    if (!g_file_get_contents(path, &old, NULL, &error) &&
        !g_error_matches(error, G_FILE_ERROR, G_FILE_ERROR_NOENT))
        goto done;
    g_clear_error(&error);
    GString *data = g_string_new(old);
    const char *endmark = "# End NeonBox Remember\n";
    char *start = strstr(data->str, marker);
    if (start && (start == data->str || start[-1] == '\n')) {
        char *end = strstr(start, endmark);
        char *next = strstr(start + strlen(marker), "# NeonBox Remember ");
        if (!end || (next && next < end)) {
            g_string_free(data, true);
            goto done;
        }
        g_string_erase(data, start - data->str, end - start + strlen(endmark));
    }
    if (flags != 128) {
        if (!flags)
            flags = 127;
        if (data->len && data->str[data->len - 1] != '\n')
            g_string_append_c(data, '\n');
        g_string_append_printf(data, "%s[app] (class=%s)\n", marker, pattern);
        int desk = 0;
        struct workspace *ws;
        wl_list_for_each(ws, &v->server->workspaces.all, link) {
            if (ws == v->workspace)
                break;
            desk++;
        }
        struct wlr_box b = v->current;
        if (v->maximized && !wlr_box_empty(&v->natural_geometry))
            b = v->natural_geometry;
        if (flags & 1)
            g_string_append_printf(data, " [Workspace] {%d}\n", desk);
        if (flags & 2)
            g_string_append_printf(data, " [Dimensions] {%d %d}\n", b.width, b.height);
        if ((flags & 64) && v->output && output_is_usable(v->output)) {
            struct wlr_box area = output_usable_area_in_layout_coords(v->output);
            g_string_append_printf(data, " [Output] {%s}\n", v->output->wlr_output->name);
            b.x -= area.x;
            b.y -= area.y;
        }
        if (flags & 4)
            g_string_append_printf(data, " [Position] (UPPERLEFT) {%d %d}\n", b.x, b.y);
        if (flags & 8)
            g_string_append_printf(data, " [Layer] {%u}\n", v->nb_layer ? v->nb_layer : 8);
        if (flags & 16)
            g_string_append_printf(data, " [Sticky] {%s}\n", v->visible_on_all_workspaces ? "yes" : "no");
        if (flags & 32)
            g_string_append_printf(data, " [Maximized] {%s}\n", v->maximized ? "yes" : "no");
        if (flags & 256)
            g_string_append(data, " [Close] {yes}\n");
        g_string_append(data, "[end]\n");
        g_string_append(data, endmark);
    }
    if (g_file_set_contents(path, data->str, data->len, &error))
        v->nb_save_close = !!(flags & 256);
    g_string_free(data, true);
done:
    if (error) {
        wlr_log(WLR_ERROR, "Remember: %s", error->message);
        g_error_free(error);
    }
    g_free(old);
    g_free(marker);
    g_free(pattern);
    g_free(path);
}
static int rule_pixels(const char *text, int span) {
    char *end;
    long value = strtol(text, &end, 10);
    if (end == text || (*end && strcmp(end, "%")))
        return INT_MIN;
    value = CLAMP(value, -32768, 32768);
    return *end ? (int)((int64_t)value * span / 100) : (int)value;
}
#if HAVE_XWAYLAND
#include "xwayland.h"
#include <wlr/xwayland.h>

// Use a separate connection to our own XWayland display. Never consume
// events from wlroots' window-manager connection or consult a host DISPLAY.
static char *nb_xproperty(struct view *v, const char *name) {
    if (v->type != LAB_XWAYLAND_VIEW || !v->server->xwayland || !*name || strlen(name) > 255)
        return NULL;
    static xcb_connection_t *conn;
    if (conn && xcb_connection_has_error(conn)) {
        xcb_disconnect(conn);
        conn = NULL;
    }
    if (!conn)
        conn = xcb_connect(v->server->xwayland->display_name, NULL);
    if (!conn || xcb_connection_has_error(conn))
        return NULL;
    xcb_intern_atom_reply_t *atom = xcb_intern_atom_reply(conn,
        xcb_intern_atom(conn, 1, strlen(name), name), NULL);
    xcb_atom_t key = atom ? atom->atom : XCB_NONE;
    free(atom);
    if (!key)
        return NULL;
    xcb_window_t id = xwayland_surface_from_view(v)->window_id;
    xcb_get_property_reply_t *prop = xcb_get_property_reply(conn,
        xcb_get_property(conn, 0, id, key, XCB_GET_PROPERTY_TYPE_ANY, 0, 1024), NULL);
    char *result = NULL;
    if (prop && !prop->bytes_after && prop->type != XCB_NONE) {
        void *data = xcb_get_property_value(prop);
        if (prop->format == 8)
            result = g_utf8_make_valid(data, strnlen(data, xcb_get_property_value_length(prop)));
        else if (prop->format == 32 && prop->value_len && prop->type == XCB_ATOM) {
            xcb_get_atom_name_reply_t *value = xcb_get_atom_name_reply(conn,
                xcb_get_atom_name(conn, *(uint32_t *)data), NULL);
            if (value)
                result = g_strndup(xcb_get_atom_name_name(value), xcb_get_atom_name_name_length(value));
            free(value);
        } else if (prop->format == 32 && prop->value_len)
            result = g_strdup_printf("%u", *(uint32_t *)data);
    }
    free(prop);
    return result;
}
#endif
static bool match_value(struct view *v, char *term, char **capture) {
    g_strstrip(term);
    char *eq = strchr(term, '=');
    bool negate = eq && eq > term && eq[-1] == '!';
    if (eq) {
        if (negate)
            eq[-1] = 0;
        *eq++ = 0;
        g_strchomp(term);
        eq = g_strchug(eq);
    } else {
        // A bare property compares against the focused client. Other
        // expressions retain the legacy shorthand for application class.
        static const char *keys[] = {
            "class", "name", "title", "role", "workspace", "workspacename", "screen",
            "head", "output", "layer", "urgent", "focused", "grouped", "transient",
            "stuck", "shaded", "minimized", "iconic", "maximized", "maximizedhorizontal",
            "maximizedvertical", "fullscreen", "focushidden", "iconhidden", "decorated",
            "visible", "floating", "tiled", "appid", NULL };
        int i = 0;
        while (keys[i] && g_ascii_strcasecmp(keys[i], term))
            ++i;
        if (keys[i])
            eq = "[current]";
        else {
            eq = term;
            term = "class";
        }
    }
    const char *val = NULL;
    char number[32];
    struct server *s = v->server;
    bool special = false, match = false;
#define IS(key) (!g_ascii_strcasecmp(term, key))
#if HAVE_XWAYLAND
    g_autofree char *property = NULL;
    if (*term == '@') {
        property = nb_xproperty(v, term + 1);
        val = property;
    } else
#endif
    if (IS("class") || IS("name")) {
        val = IS("class") ? view_get_string_prop(v, "class") : "";
        if (!*val)
            val = view_get_string_prop(v, "app_id");
    } else if (IS("appid"))
        val = view_get_string_prop(v, "app_id");
    else if (IS("screen"))
        val = "0";
    else if (IS("role"))
        val = view_get_string_prop(v, "role");
    else if (IS("urgent"))
        val = v->nb_urgent || !strcmp(view_get_string_prop(v, "urgent"), "yes") ? "yes" : "no";
    else if (IS("title"))
        val = view_get_string_prop(v, "title");
    else if (IS("output") && v->output)
        val = v->output->wlr_output->name;
    else if ((IS("workspace") || IS("workspacename")) && !g_ascii_strcasecmp(eq, "[current]")) {
        special = true;
        match = v->workspace == s->workspaces.current;
    } else if (IS("workspace")) {
        int index = 0;
        struct workspace *ws;
        wl_list_for_each(ws, &s->workspaces.all, link) {
            if (ws == v->workspace)
                break;
            ++index;
        }
        snprintf(number, sizeof(number), "%d", index);
        val = number;
    } else if (IS("workspacename") && v->workspace)
        val = v->workspace->name;
    else if (IS("head") && v->output) {
        if (!g_ascii_strcasecmp(eq, "[mouse]")) {
            special = true;
            struct wlr_cursor *cursor = s->seat.cursor;
            match =
                wlr_output_layout_output_at(s->output_layout, cursor->x, cursor->y) == v->output->wlr_output;
        } else {
            int index = 1;
            struct output *o;
            wl_list_for_each(o, &s->outputs,
                             link) if (output_is_usable(o) &&
                                       strcmp(o->wlr_output->name, v->output->wlr_output->name) < 0)++ index;
            snprintf(number, sizeof(number), "%d", index);
            val = number;
        }
    } else if (IS("layer")) {
        const char *layers[] = {"", "AboveDock", "Dock", "Top", "Normal", "Bottom", "Desktop"};
        unsigned layer = v->nb_layer ? v->nb_layer : 8;
        if (g_ascii_isdigit(*eq)) {
            snprintf(number, sizeof(number), "%u", layer);
            val = number;
        } else if (layer <= 12)
            val = layers[layer / 2];
    } else {
        bool yes;
        if (IS("visible"))
            yes = v->mapped && !v->minimized && (v->visible_on_all_workspaces ||
                    v->workspace == s->workspaces.current);
        else if (IS("decorated"))
            yes = v->ssd_enabled && !v->fullscreen;
        else if (IS("floating"))
            yes = view_is_floating(v);
        else if (IS("tiled"))
            yes = view_is_tiled(v);
        else if (IS("transient"))
            yes = view_get_root(v) != v;
        else if (IS("stuck"))
            yes = v->visible_on_all_workspaces;
        else if (IS("shaded"))
            yes = v->shaded;
        else if (IS("grouped"))
            yes = v->flux_group != 0;
        else if (IS("focused"))
            yes = v == s->active_view;
        else if (IS("minimized") || IS("iconic"))
            yes = v->minimized;
        else if (IS("maximized"))
            yes = v->maximized == VIEW_AXIS_BOTH;
        else if (IS("maximizedhorizontal"))
            yes = (v->maximized & VIEW_AXIS_HORIZONTAL) != 0;
        else if (IS("maximizedvertical"))
            yes = (v->maximized & VIEW_AXIS_VERTICAL) != 0;
        else if (IS("fullscreen"))
            yes = v->fullscreen;
        else if (IS("focushidden"))
            yes = v->nb_focus_hidden;
        else if (IS("iconhidden"))
            yes = v->nb_icon_hidden;
        else
            return false;
        val = yes ? "yes" : "no";
    }
#undef IS
    if (capture) {
        *capture = g_strdup(val);
        return val != NULL;
    }
    if (!special && !g_ascii_strcasecmp(eq, "[current]")) {
        char *key = g_strdup_printf("%s=.*", term), *focused = NULL;
        if (s->active_view)
            match_value(s->active_view, key, &focused);
        bool equal = val && focused && !g_ascii_strcasecmp(val, focused);
        bool comparable = val && focused;
        g_free(key);
        g_free(focused);
        return comparable && (equal != negate);
    }
    if (!special) {
        if (!val)
            return false;
        char *pattern = g_strdup_printf("^(?:%s)$", eq);
        GRegex *regex = g_regex_new(pattern, G_REGEX_CASELESS, 0, NULL);
        g_free(pattern);
        if (!regex)
            return false;
        match = g_regex_match(regex, val, 0, NULL);
        g_regex_unref(regex);
    }
    return match != negate;
}
static bool match_terms(struct view *v, char *line, bool *explicit_focus) {
    bool found = false;
    for (char *p = strchr(line, '('); p; p = strchr(p + 1, '(')) {
        char *end = ++p;
        int depth = 1;
        bool bracket = false;
        for (; *end; end++) {
            if (*end == '\\' && end[1]) {
                ++end;
                continue;
            }
            if (*end == '[')
                bracket = true;
            if (*end == ']')
                bracket = false;
            if (bracket)
                continue;
            if (*end == '(')
                depth++;
            if (*end == ')' && !--depth)
                break;
        }
        if (depth)
            return false;
        char *term = g_strndup(p, end - p);
        if (explicit_focus) {
            const char *key = g_strchug(term);
            if (!g_ascii_strncasecmp(key, "focushidden", 11) &&
                (!key[11] || key[11] == '=' || key[11] == '!' || g_ascii_isspace(key[11])))
                *explicit_focus = true;
        }
        found = match_value(v, term, NULL);
        g_free(term);
        if (!found)
            return false;
        p = end;
    }
    return found;
}
// Each [Close] only captures properties from its own matching section.
// Recheck the file on unmap so Forget and manual edits take effect immediately.
static unsigned property_bit(const char *line) {
    static const char *keys[] = {"[workspace]", "[dimensions]", "[position]", "[layer]",
                                 "[sticky]",    "[maximized]",  "[output]"};
    for (unsigned i = 0; i < G_N_ELEMENTS(keys); i++)
        if (!g_ascii_strncasecmp(line, keys[i], strlen(keys[i])))
            return 1u << i;
    return 0;
}
static int output_order(gconstpointer, gconstpointer);
bool nb_matches_view(struct view *v, char *line) {
    return match_terms(v, line, NULL);
}
static void nb_decorate(struct view *v, const char *style) {
    char *end;
    long mask = strtol(style, &end, 0);
    if (!g_ascii_strcasecmp(style, "tiny"))
        mask = 1 | 8 | 1024;
    else if (!g_ascii_strcasecmp(style, "tool"))
        mask = 1 | 1024;
    else if (!g_ascii_strcasecmp(style, "border"))
        mask = 4 | 1024;
    else if (!g_ascii_strcasecmp(style, "none"))
        mask = 1024;
    else if (!g_ascii_strcasecmp(style, "tab"))
        mask = 4 | 512 | 1024 | (v->flux_group ? 1 : 0);
    else if (!g_ascii_strcasecmp(style, "normal"))
        mask = 2047;
    else if (*end || end == style || mask < 0 || mask > 2047)
        return;
    v->nb_masked = mask != 2047;
    v->nb_decor = mask;
    v->nb_no_tabs = !(mask & 512);
    view_set_decorations(v,
                         (mask & 1)   ? LAB_SSD_MODE_FULL
                         : (mask & 6) ? LAB_SSD_MODE_BORDER
                                      : LAB_SSD_MODE_NONE,
                         true);
    if (v->ssd) {
        ssd_update_margin(v->ssd);
        ssd_titlebar_update(v->ssd);
        ssd_border_update(v->ssd);
        ssd_extents_update(v->ssd);
        ssd_shadow_update(v->ssd);
    }
}
static bool nb_app_matches(struct view *v, char *line) {
    if (!nb_matches_view(v, line))
        return false;
    const char *last = strrchr(line, ')');
    if (!last)
        return false;
    int limit;
    if (sscanf(last + 1, " {%d}", &limit) != 1 || limit < 1)
        return true;
    struct view *other;
    wl_list_for_each(other, &v->server->views,
                     link) if (other != v && other->been_mapped && view_is_focusable(other) &&
                               nb_matches_view(other, line) && !--limit) return false;
    return true;
}
void nb_rules(struct view *v, bool closing) {
    bool jump = false, on_close = false;
    unsigned properties = 0, save = 0;
    char *path = nb_path("apps");
    FILE *fp = fopen(path, "r");
    g_free(path);
    if (!fp)
        return;
    char line[2048];
    bool match = false, group = false, group_ok = true, move = false;
    int minimize = -1;
    unsigned group_id = 0;
    struct wlr_box box = v->pending;
    char width[32] = {0}, height[32] = {0}, posx[32] = {0}, posy[32] = {0}, anchor[32] = {0};
    struct output *out = NULL;
    struct workspace *target = NULL;
    int maximize = -1, fullscreen = -1, sticky = -1, shade = -1, layer = 0;
    while (fgets(line, sizeof line, fp)) {
        char *s = g_strstrip(line);
        if (!g_ascii_strncasecmp(s, "[group]", 7)) {
            group = true;
            group_ok = !strchr(s, '(') || nb_matches_view(v, s);
            match = false;
            group_id = g_str_hash(s + 7) ^ (unsigned)ftell(fp);
            continue;
        }
        if (!g_ascii_strncasecmp(s, "[app]", 5)) {
            bool ok = (!group || group_ok) && nb_app_matches(v, s);
            match = group ? (match || ok) : ok;
            if (group && ok)
                v->nb_auto_group = group_id;
            continue;
        }
        if (!g_ascii_strncasecmp(s, "[end]", 5)) {
            if (match && on_close)
                save |= properties ? properties : 127;
            properties = 0;
            on_close = false;
            match = group = false;
            continue;
        }
        if (!match)
            continue;
        char *arg = strchr(s, '{'), *end = strrchr(s, '}');
        if (!arg || !end || arg >= end)
            continue;
        *end = 0;
        arg++;
        bool yes = !g_ascii_strcasecmp(arg, "yes") || !g_ascii_strcasecmp(arg, "true") || !strcmp(arg, "1");
        properties |= property_bit(s);
        if (!g_ascii_strncasecmp(s, "[close]", 7))
            on_close = yes;
        if (closing)
            continue;
        if (!g_ascii_strncasecmp(s, "[iconhidden]", 12))
            v->nb_icon_hidden = yes;
        else if (!g_ascii_strncasecmp(s, "[focushidden]", 13))
            v->nb_focus_hidden = yes;
        else if (!g_ascii_strncasecmp(s, "[hidden]", 8))
            v->nb_icon_hidden = v->nb_focus_hidden = yes;
        else if (!g_ascii_strncasecmp(s, "[tab]", 5))
            v->nb_no_tabs = !yes;
        else if (!g_ascii_strncasecmp(s, "[minimized]", 11))
            minimize = yes;
        else if (!g_ascii_strncasecmp(s, "[focusnew]", 10) || !g_ascii_strncasecmp(s, "[focusnewwindow]", 16))
            v->nb_no_focus = !yes;
        else if (!g_ascii_strncasecmp(s, "[mousefocus]", 12))
            v->nb_mouse_focus = yes ? 1 : -1;
        else if (!g_ascii_strncasecmp(s, "[clickfocus]", 12))
            v->nb_no_click = !yes;
        else if (!g_ascii_strncasecmp(s, "[jump]", 6))
            jump = yes;
        else if (!g_ascii_strncasecmp(s, "[workspace]", 11)) {
            char number[32];
            snprintf(number, sizeof number, "%d", atoi(arg) + 1);
            target = workspaces_find(v->workspace, number, false);
        } else if (!g_ascii_strncasecmp(s, "[dimensions]", 12)) {
            if (sscanf(arg, "%31s %31s", width, height) != 2)
                width[0] = 0;
        } else if (!g_ascii_strncasecmp(s, "[head]", 6)) {
            GPtrArray *heads = g_ptr_array_new();
            struct output *candidate;
            wl_list_for_each(candidate, &v->server->outputs, link) if (output_is_usable(candidate))
                g_ptr_array_add(heads, candidate);
            g_ptr_array_sort(heads, output_order);
            int n = atoi(arg);
            if (n > 0 && (unsigned)n <= heads->len)
                out = heads->pdata[n - 1];
            g_ptr_array_free(heads, true);
        } else if (!g_ascii_strncasecmp(s, "[output]", 8)) {
            out = output_from_name(v->server, arg);
        } else if (!g_ascii_strncasecmp(s, "[position]", 10)) {
            if (sscanf(arg, "%31s %31s", posx, posy) != 2)
                posx[0] = 0;
            anchor[0] = 0;
            if (strchr(s, '('))
                sscanf(strchr(s, '('), "(%31[^)]", anchor);
        } else if (!g_ascii_strncasecmp(s, "[layer]", 7))
            layer = atoi(arg);
        else if (!g_ascii_strncasecmp(s, "[sticky]", 8))
            sticky = yes;
        else if (!g_ascii_strncasecmp(s, "[maximized]", 11))
            maximize = yes                                ? VIEW_AXIS_BOTH
                       : !g_ascii_strcasecmp(arg, "horz") ? VIEW_AXIS_HORIZONTAL
                       : !g_ascii_strcasecmp(arg, "vert") ? VIEW_AXIS_VERTICAL
                                                          : VIEW_AXIS_NONE;
        else if (!g_ascii_strncasecmp(s, "[BorderlessFullscreen]", 22))
            v->nb_borderless = !g_ascii_strcasecmp(arg, "force") ? 1 :
                               !g_ascii_strcasecmp(arg, "off") ? -1 : 0;
        else if (!g_ascii_strncasecmp(s, "[fullscreen]", 12))
            fullscreen = yes;
        else if (!g_ascii_strncasecmp(s, "[shaded]", 8))
            shade = yes;
        else if (!g_ascii_strncasecmp(s, "[deco]", 6))
            nb_decorate(v, arg);
        else if (!g_ascii_strncasecmp(s, "[alpha]", 7)) {
            int a, b;
            int n = sscanf(arg, "%d %d", &a, &b);
            if (n > 0) {
                v->nb_alpha = CLAMP(a, 1, 255);
                v->nb_inactive = n > 1 ? CLAMP(b, 1, 255) : v->nb_alpha;
            }
        }
    }
    fclose(fp);
    if (closing) {
        if (save)
            remember(v, save | 256);
        return;
    }
    v->nb_save_close = save != 0;
    if (out && !output_is_usable(out))
        out = NULL;
    struct output *ref = out ? out : v->output;
    struct wlr_box area = {0};
    if (ref && output_is_usable(ref))
        area = output_usable_area_in_layout_coords(ref);
    if (width[0]) {
        int w = rule_pixels(width, area.width), h = rule_pixels(height, area.height);
        if (w > 0 && h > 0) {
            box.width = MIN(w, 16384);
            box.height = MIN(h, 16384);
            move = true;
        }
    }
    if (out) {
        box.x = area.x + (area.width - box.width) / 2;
        box.y = area.y + (area.height - box.height) / 2;
        move = true;
    }
    if (posx[0]) {
        int x = rule_pixels(posx, area.width), y = rule_pixels(posy, area.height);
        if (x != INT_MIN && y != INT_MIN) {
            bool center = !g_ascii_strcasecmp(anchor, "CENTER");
            bool right =
                !g_ascii_strcasecmp(anchor, "UPPERRIGHT") || !g_ascii_strcasecmp(anchor, "LOWERRIGHT");
            bool bottom =
                !g_ascii_strcasecmp(anchor, "LOWERLEFT") || !g_ascii_strcasecmp(anchor, "LOWERRIGHT");
            right |= !g_ascii_strcasecmp(anchor, "TopRight") || !g_ascii_strcasecmp(anchor, "BottomRight") ||
                     !g_ascii_strcasecmp(anchor, "Right");
            bottom |= !g_ascii_strcasecmp(anchor, "BottomLeft") ||
                      !g_ascii_strcasecmp(anchor, "BottomRight") || !g_ascii_strcasecmp(anchor, "Bottom");
            bool cx = center || !g_ascii_strcasecmp(anchor, "Top") || !g_ascii_strcasecmp(anchor, "Bottom");
            bool cy = center || !g_ascii_strcasecmp(anchor, "Left") || !g_ascii_strcasecmp(anchor, "Right");
            bool relative = !g_ascii_strcasecmp(anchor, "TopLeft") || cx || cy || out || center || right ||
                            bottom || strchr(posx, '%') || strchr(posy, '%');
            box.x = (relative ? area.x : 0) + (cx      ? (area.width - box.width) / 2 + x
                                               : right ? area.width - box.width - x
                                                       : x);
            box.y = (relative ? area.y : 0) + (cy       ? (area.height - box.height) / 2 + y
                                               : bottom ? area.height - box.height - y
                                                        : y);
            move = true;
        }
    }
    if (target)
        view_move_to_workspace(v, target);
    if (v->nb_auto_group && !v->nb_no_tabs) {
        struct view *other;
        wl_list_for_each(other, &v->server->views, link) {
            if (other == v || other->nb_no_tabs || !other->mapped ||
                other->nb_auto_group != v->nb_auto_group || other->workspace != v->workspace)
                continue;
            if (!other->flux_group)
                other->flux_group = ++flux_serial;
            v->flux_group = other->flux_group;
            box = group_box(v, other);
            move = true;
            break;
        }
    }
    if (move)
        view_move_resize(v, box);
    if (sticky >= 0 && sticky != v->visible_on_all_workspaces)
        view_toggle_visible_on_all_workspaces(v);
    if (layer)
        set_layer(v, layer);
    if (maximize >= 0 && (int)v->maximized != maximize)
        view_maximize(v, maximize, true);
    if (minimize >= 0 && v->minimized != minimize)
        view_minimize(v, minimize);
    if (fullscreen == 0)
        v->nb_borderless = -1;
    if (fullscreen >= 0 && fullscreen != v->fullscreen)
        view_toggle_fullscreen(v);
    if (shade >= 0)
        view_set_shade(v, shade);
    update_tabs(v->server, v->flux_group);
    if (target && jump && target != v->server->workspaces.current)
        workspaces_switch_to(target, true);
    if (target && target != v->server->workspaces.current)
        desktop_focus_topmost_view(v->server);
}

// Split a usable output into cells without losing pixels to integer rounding.
static struct wlr_box nb_cell(struct wlr_box a, int i, int count, int mode) {
    if (mode == 4) {
        int step = MIN(28, MIN(a.width, a.height) / MAX(count * 3, 1));
        a.x += step * i;
        a.y += step * i;
        a.width -= step * (count - 1);
        a.height -= step * (count - 1);
        return a;
    }
    if (mode >= 5 && count > 1) {
        bool horizontal = mode >= 7;
        bool main_first = mode == 6 || mode == 8;
        int *origin = horizontal ? &a.y : &a.x;
        int *extent = horizontal ? &a.height : &a.width;
        int half = *extent / 2;
        if ((i == 0) == main_first)
            *extent = half;
        else {
            *origin += half;
            *extent -= half;
        }
        if (!i)
            return a;
        --i;
        --count;
        mode = 1;
    }
    int cols = mode == 2 ? count : mode == 3 ? 1 : (int)ceil(sqrt((double)count));
    int rows = (count + cols - 1) / cols;
    int row = i / cols, col = i % cols;
    cols = MIN(cols, count - row * cols);
    int x = a.width * col / cols, y = a.height * row / rows;
    return (struct wlr_box){a.x + x, a.y + y, a.width * (col + 1) / cols - x,
                            a.height * (row + 1) / rows - y};
}
static void nb_arrange(struct server *s, unsigned mode, char *pattern) {
    static unsigned serial;
    if (mode > 8)
        return;
    struct output *out = s->active_view ? s->active_view->output : output_nearest_to_cursor(s);
    if (!out || !output_is_usable(out))
        return;
    struct wlr_box area = output_usable_area_in_layout_coords(out);
    GPtrArray *views = g_ptr_array_new();
    GArray *groups = g_array_new(false, false, sizeof(unsigned));
    unsigned last = 0;
    struct view *v;
    // Put the focused group first for master/stack arrangements.
    for (int pass = 0; pass < 2; pass++)
        wl_list_for_each(v, &s->views, link) {
            if (pattern && !nb_matches_view(v, pattern))
                continue;
            if ((v == s->active_view) != (pass == 0) || !v->mapped || v->minimized || v->fullscreen ||
                v->shaded || v->workspace != s->workspaces.current || v->visible_on_all_workspaces ||
                v->output != out || view_get_root(v) != v || (v->nb_layer && v->nb_layer != 8))
                continue;
            const char *app = view_get_string_prop(v, "app_id");
            if (app && !strcmp(app, "org.neonlightning.neonbox.clock") && !v->ssd)
                continue;
            unsigned key = v->flux_group ? v->flux_group : flux_number(v);
            guint j = 0;
            while (j < groups->len && g_array_index(groups, unsigned, j) != key)
                j++;
            if (j == groups->len)
                g_array_append_val(groups, key);
            last = MAX(last, v->nb_layout_serial);
            g_ptr_array_add(views, v);
        }
    if (mode)
        serial++;
    // Capture all members before unmaximizing a group changes its siblings.
    if (mode)
        for (unsigned i = 0; i < views->len; i++) {
            v = views->pdata[i];
            v->nb_before_layout = v->pending;
            v->nb_before_max = v->maximized;
            v->nb_layout_serial = serial;
        }
    for (unsigned i = 0; i < views->len; i++) {
        v = views->pdata[i];
        if (!mode) {
            if (!last || v->nb_layout_serial != last)
                continue;
            v->nb_layout_serial = 0;
            if (v->maximized != v->nb_before_max)
                view_maximize(v, v->nb_before_max, false);
            if (!v->nb_before_max)
                view_move_resize(v, v->nb_before_layout);
            continue;
        }
        unsigned key = v->flux_group ? v->flux_group : flux_number(v);
        guint j = 0;
        while (j < groups->len && g_array_index(groups, unsigned, j) != key)
            j++;
        if (j == groups->len)
            continue;
        if (v->maximized)
            view_maximize(v, VIEW_AXIS_NONE, false);
        if (view_is_tiled(v))
            view_set_untiled(v);
        struct wlr_box cell = nb_cell(area, mode == 4 ? groups->len - 1 - j : j, groups->len, mode);
        struct border margin = ssd_get_margin(v->ssd);
        struct wlr_box b = {cell.x + margin.left, cell.y + margin.top,
                            MAX(1, cell.width - margin.left - margin.right),
                            MAX(1, cell.height - margin.top - margin.bottom)};
        view_adjust_size(v, &b.width, &b.height);
        b.x = MAX(area.x + margin.left, MIN(b.x, area.x + area.width - b.width - margin.right));
        b.y = MAX(area.y + margin.top, MIN(b.y, area.y + area.height - b.height - margin.bottom));
        view_move_resize(v, b);
    }
    g_array_free(groups, true);
    g_ptr_array_free(views, true);
}

static bool nb_on_desktop(struct view *v) {
    return v->workspace == v->server->workspaces.current || v->visible_on_all_workspaces;
}
static bool nb_is_clock(struct view *v) {
    const char *id = view_get_string_prop(v, "app_id");
    return id && !strcmp(id, "org.neonlightning.neonbox.clock") && !v->ssd;
}
static void nb_focus_direction(struct server *s, const char *cmd) {
    struct view *from = s->active_view, *v, *best = NULL;
    if (!from)
        return;
    bool vertical = !strcmp(cmd, "focusup") || !strcmp(cmd, "focusdown");
    int sign = !strcmp(cmd, "focusup") || !strcmp(cmd, "focusleft") ? -1 : 1;
    struct wlr_box a = from->current;
    double distance = INFINITY;
    wl_list_for_each(v, &s->views, link) {
        if (v == from || !nb_on_desktop(v) || !v->mapped || v->minimized || !view_is_focusable(v) ||
            nb_is_clock(v) || (v->flux_group && v->flux_group == from->flux_group))
            continue;
        struct wlr_box b = v->current;
        double x = b.x - a.x + (b.width - a.width) / 2., y = b.y - a.y + (b.height - a.height) / 2.;
        double ahead = sign * (vertical ? y : x), side = fabs(vertical ? x : y);
        if (ahead <= 0)
            continue;
        double score = ahead + 2 * side;
        if (score < distance) {
            best = v;
            distance = score;
        }
    }
    if (best)
        desktop_focus_view(best, true);
}
static void nb_desktop(struct server *s, bool toggle, bool all) {
    struct view *v, *latest = NULL;
    GPtrArray *views = g_ptr_array_new();
    bool visible = false, hidden = false;
    wl_list_for_each(v, &s->views, link) {
        if (!nb_on_desktop(v) || (!v->mapped && !v->minimized) || nb_is_clock(v) || view_get_root(v) != v ||
            v->nb_layer == 12)
            continue;
        if (!v->minimized)
            visible = true;
        if (v->nb_desktop_hidden)
            hidden = true;
        if (v->minimized && (!latest || v->nb_minimized_at > latest->nb_minimized_at))
            latest = v;
        g_ptr_array_add(views, v);
    }
    if (toggle && visible && !hidden) {
        for (unsigned i = 0; i < views->len; i++) {
            v = views->pdata[i];
            v->nb_desktop_hidden = !v->minimized;
        }
        for (unsigned i = 0; i < views->len; i++) {
            v = views->pdata[i];
            if (v->nb_desktop_hidden && !v->minimized)
                view_minimize(v, true);
        }
    } else if (toggle || all) {
        for (int i = (int)views->len - 1; i >= 0; i--) {
            v = views->pdata[i];
            if (v->minimized && (!toggle || !hidden || v->nb_desktop_hidden))
                view_minimize(v, false);
        }
        desktop_focus_topmost_view(s);
    } else if (latest) {
        view_minimize(latest, false);
        desktop_focus_view(latest, true);
    }
    g_ptr_array_free(views, true);
}
