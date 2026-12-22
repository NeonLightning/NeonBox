// SPDX-License-Identifier: GPL-2.0-only
// Private session control socket. Only fixed actions, never shell commands.
#include "layers.h"
#include "node.h"
#include "view.h"
#include "workspaces.h"
#include <fcntl.h>
#include <glib.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/mman.h>
#include <sys/un.h>
static bool nb_replacing;
static int flux_fd = -1;
static struct sockaddr_un flux_addr;
static struct wl_event_source *flux_source;
static unsigned flux_serial, flux_stack;

static char *flux_field(const char *s) {
    return (char *)g_base64_encode((const guchar *)(s ? s : ""), s ? MIN(strlen(s), 900) : 0);
}
static unsigned flux_number(struct view *v) {
    if (!v->flux_id)
        v->flux_id = ++flux_serial;
    return v->flux_id;
}

static float flux_active = 1, flux_inactive = 1;
static void flux_opacity(struct wlr_scene_buffer *b, int x, int y, void *data) {
    (void)x;
    (void)y;
    float value = *(float *)data;
    if (b->opacity != value)
        wlr_scene_buffer_set_opacity(b, value);
}
#include "features.inc"
// Only a visible picker owned by the requesting client may ask for the
// window beneath it. Walk the actual scene in stacking order, including SSDs.
static unsigned picked_window(struct server *s, pid_t sender) {
    if (s->input_mode != LAB_INPUT_STATE_PASSTHROUGH || sender <= 1)
        return 0;
    struct cursor_context ctx = get_cursor_context(s);
    if (ctx.type != LAB_SSD_LAYER_SURFACE || !ctx.node || !ctx.surface)
        return 0;
    struct lab_layer_surface *overlay = node_layer_surface_from_node(ctx.node);
    const char *name = overlay->scene_layer_surface->layer_surface->namespace;
    pid_t owner;
    wl_client_get_credentials(wl_resource_get_client(ctx.surface->resource), &owner, NULL, NULL);
    if (owner != sender || !name || strcmp(name, "neonbox-inspect"))
        return 0;
    struct wlr_cursor *cursor = s->seat.cursor;
    struct wlr_scene_node *root;
    wl_list_for_each_reverse(root, &s->scene->tree.children, link) {
        if (root == &ctx.node->parent->node)
            continue;
        struct wlr_scene_node *hit = wlr_scene_node_at(root, cursor->x, cursor->y, NULL, NULL);
        if (!hit)
            continue;
        for (; hit; hit = hit->parent ? &hit->parent->node : NULL) {
            struct node_descriptor *desc = hit->data;
            if (!desc)
                continue;
            if (desc->type == LAB_NODE_DESC_VIEW || desc->type == LAB_NODE_DESC_XDG_POPUP)
                return flux_number(node_view_from_node(hit));
            if (desc->type == LAB_NODE_DESC_SSD_BUTTON)
                return flux_number(ssd_button_get_view(node_ssd_button_from_node(hit)));
        }
        // A panel, menu or unmanaged surface obscures any underlying view.
        return 0;
    }
    return 0;
}
static void flux_snapshot(struct server *s, GString *out, bool geometry) {
    struct workspace *ws;
    wl_list_for_each(ws, &s->workspaces.all, link) {
        char *name = flux_field(ws->name);
        g_string_append_printf(out, "D %d %s\n", ws == s->workspaces.current, name);
        g_free(name);
    }
    struct view *v;
    wl_list_for_each(v, &s->views, link) {
        if ((!v->mapped && !v->minimized) || !v->output)
            continue;
        bool here = v->workspace == s->workspaces.current || v->visible_on_all_workspaces;
        float alpha = v == s->active_view ? (v->nb_alpha ? v->nb_alpha / 255.f : flux_active)
                                          : (v->nb_inactive ? v->nb_inactive / 255.f : flux_inactive);
        if (v->content_tree && v->mapped)
            wlr_scene_node_for_each_buffer(&v->content_tree->node, flux_opacity, &alpha);
        char *app = flux_field(view_get_string_prop(v, "app_id"));
        char *title = flux_field(view_get_string_prop(v, "title"));
        if (v->nb_icon_hidden || v->nb_focus_hidden || v->nb_save_close || v->nb_no_focus)
            g_string_append_printf(out, "H %u %d %d %d %d\n", flux_number(v), v->nb_icon_hidden,
                                   v->nb_focus_hidden, v->nb_save_close, v->nb_no_focus);
        g_string_append_printf(out, "%c %u %d %d %d %u %s %s %s\n", here ? 'W' : 'O', flux_number(v),
                               v == s->active_view, v->minimized, !!v->maximized, v->flux_group,
                               v->output->wlr_output->name, app, title);
        if (v->flux_group)
            g_string_append_printf(out, "T %u %u\n", flux_number(v),
                                   v->flux_rank ? v->flux_rank : flux_number(v));
        int desk = 0;
        wl_list_for_each(ws, &s->workspaces.all, link) {
            if (ws == v->workspace)
                break;
            ++desk;
        }
        if (view_get_root(v) == v) {
            bool away = v->nb_home[0];
            struct wlr_box saved = away ? v->nb_home_box : saved_box(v);
            unsigned flags = (v->maximized == VIEW_AXIS_BOTH) | (v->fullscreen << 1) | (v->minimized << 2) |
                             (v->visible_on_all_workspaces << 3) | (v->shaded << 4);
            g_string_append_printf(out, "S %u %d %s %u %d %d %d %d %u\n", v->flux_id, desk,
                                   away ? v->nb_home : v->output->wlr_output->name,
                                   away ? v->nb_monitor : monitor_id(v->output), saved.x, saved.y,
                                   saved.width, saved.height, flags);
        } else
            g_string_append_printf(out, "C %u\n", v->flux_id);
        if (geometry) {
            struct wlr_box box = v->current;
            if ((v->maximized || v->fullscreen) && !wlr_box_empty(&v->natural_geometry))
                box = v->natural_geometry;
            struct wlr_box area = output_usable_area_in_layout_coords(v->output);
            const char *app_id = view_get_string_prop(v, "app_id");
            const char *caption = view_get_string_prop(v, "title");
            g_string_append_printf(out, "I %u %d %d %d %d %d %d %d %d %d %d %d\n", v->flux_id, desk,
                                   v->visible_on_all_workspaces, v->maximized == VIEW_AXIS_BOTH,
                                   v->fullscreen, v->shaded, box.x - area.x, box.y - area.y, box.width,
                                   box.height, app_id && strlen(app_id) > 900,
                                   caption && strlen(caption) > 900);
            g_string_append_printf(out, "G %u %u %u %d %d %d %d\n", v->flux_id, v->flux_group,
                                   v->nb_layer ? v->nb_layer : 8, v->current.x, v->current.y,
                                   v->current.width, v->current.height);
        }
        g_free(app);
        g_free(title);
        if (out->len > 100000)
            break;
    }
}
// Coalesce changes from one focus, move or map transaction. No recurring
// compositor timer is needed when the desktop is idle.
static struct wl_event_source *task_timer;
static bool task_pending;
static struct sockaddr_un panel_addr;
static socklen_t panel_len;
// Read-only pager subscribers use Linux autobound datagram addresses.
// Keep these separate from the authenticated panel and preview requests.
static struct {
    struct sockaddr_un addr;
    socklen_t len;
} pagers[16];
static unsigned pager_count;
void nb_tasks_changed(void) {
    if (task_timer && (panel_len || pager_count) && !task_pending)
        task_pending = wl_event_source_timer_update(task_timer, 24) == 0;
}
static int publish_tasks(void *data) {
    struct server *s = data;
    task_pending = false;
    if ((!panel_len && !pager_count) || (s->session_lock_manager && s->session_lock_manager->locked))
        return 0;
    GString *out = g_string_new("");
    flux_snapshot(s, out, false);
    if (panel_len && sendto(flux_fd, out->str, out->len, MSG_DONTWAIT, (struct sockaddr *)&panel_addr, panel_len) < 0 &&
        errno == ECONNREFUSED)
        panel_len = 0;
    for (unsigned i = pager_count; i-- > 0;) {
        if (sendto(flux_fd, out->str, out->len, MSG_DONTWAIT,
                   (struct sockaddr *)&pagers[i].addr, pagers[i].len) < 0 && errno == ECONNREFUSED)
            pagers[i] = pagers[--pager_count];
    }
    g_string_free(out, true);
    return 0;
}
// Join only ungrouped siblings so existing mixed groups stay intact.
static void nb_group_app(struct view *target, char *pattern) {
    const char *id = view_get_string_prop(target, "app_id");
    if (!id || !*id || !target->mapped || !view_is_floating(target) || target->shaded ||
        view_get_root(target) != target || !target->ssd)
        return;
    struct view *v;
    GPtrArray *matches = g_ptr_array_new();
    wl_list_for_each(v, &target->server->views, link) {
        if (v == target || v->workspace != target->workspace || v->output != target->output ||
            v->flux_group || !v->mapped || v->minimized || v->shaded || !v->ssd || !view_is_floating(v) ||
            view_get_root(v) != v || v->visible_on_all_workspaces != target->visible_on_all_workspaces ||
            (v->nb_layer ? v->nb_layer : 8) != (target->nb_layer ? target->nb_layer : 8))
            continue;
        const char *app = view_get_string_prop(v, "app_id");
        if (pattern ? nb_matches_view(v, pattern) : (app && !strcmp(id, app)))
            g_ptr_array_add(matches, v);
    }
    if (matches->len) {
        if (!target->flux_group)
            target->flux_group = ++flux_serial;
        for (unsigned i = 0; i < matches->len; i++) {
            v = matches->pdata[i];
            v->flux_group = target->flux_group;
            view_move_resize(v, group_box(v, target));
        }
        update_tabs(target->server, target->flux_group);
        desktop_focus_view(target, true);
    }
    g_ptr_array_free(matches, true);
}
static void flux_group_action(struct server *s, struct view *v, const char *cmd) {
    if (!strcmp(cmd, "mark")) {
        flux_stack = flux_number(v);
    } else if (!strcmp(cmd, "detach")) {
        nb_leave(v);
    } else if (!strcmp(cmd, "join")) {
        struct view *candidate = by_number(s, flux_stack);
        if (!candidate || candidate == v || candidate->workspace != v->workspace ||
            (v->flux_group && candidate->flux_group == v->flux_group))
            return;
        nb_leave(v);
        if (!candidate->flux_group)
            candidate->flux_group = ++flux_serial;
        v->flux_group = candidate->flux_group;
        view_move_resize(v, group_box(v, candidate));
        update_tabs(s, v->flux_group);
    } else {
        GPtrArray *tabs = members(v);
        for (unsigned i = 0; i < tabs->len; i++) {
            if (tabs->pdata[i] != v)
                continue;
            unsigned step = !strcmp(cmd, "previous") ? tabs->len - 1 : 1;
            if (!strcmp(cmd, "movetableft") || !strcmp(cmd, "movetabright")) {
                int index = (int)i + (!strcmp(cmd, "movetableft") ? -1 : 1);
                if (index >= 0 && (unsigned)index < tabs->len) {
                    struct view *other = tabs->pdata[index];
                    unsigned tmp = other->flux_rank;
                    other->flux_rank = v->flux_rank;
                    v->flux_rank = tmp;
                    update_tabs(s, v->flux_group);
                }
            } else
                desktop_focus_view(tabs->pdata[(i + step) % tabs->len], true);
            break;
        }
        g_ptr_array_free(tabs, true);
    }
}
#include "prompt.inc"

#include "commands.inc"
// Render only the requested client's surface tree, even when another window
// covers it. The thumbnail never touches the filesystem or the output scene.
#include <drm_fourcc.h>
#include <wlr/render/pass.h>
#include <wlr/render/wlr_texture.h>
#include <wlr/util/transform.h>
struct preview_pass {
    struct wlr_render_pass *pass;
    double scale;
    bool drawn;
};
static void preview_surface(struct wlr_surface *surface, int x, int y, void *data) {
    struct preview_pass *p = data;
    struct wlr_texture *texture = wlr_surface_get_texture(surface);
    if (!texture)
        return;
    struct wlr_render_texture_options opts = {.texture = texture,
                                              .dst_box = {lround(x * p->scale), lround(y * p->scale),
                                                          MAX(1, lround(surface->current.width * p->scale)),
                                                          MAX(1, lround(surface->current.height * p->scale))},
                                              .transform =
                                                  wlr_output_transform_invert(surface->current.transform)};
    wlr_surface_get_buffer_source_box(surface, &opts.src_box);
    wlr_render_pass_add_texture(p->pass, &opts);
    p->drawn = true;
}
static struct wlr_buffer *render_client(struct view *v, bool full) {
    struct server *s = v->server;
    if ((!v->mapped && !v->minimized) || (!full && v->nb_icon_hidden) || !v->surface ||
        !wlr_surface_get_texture(v->surface))
        return NULL;
    int w = v->surface->current.width, h = v->surface->current.height;
    if (w < 1 || h < 1)
        return NULL;
    // Stay below the Unix datagram limit, including for portrait windows.
    if (full && (w > 16384 || h > 16384 || (int64_t)w * h > 33554432))
        return NULL;
    double scale = full ? 1. : MIN(1., MIN(300. / w, 168. / h));
    int width = MAX(1, lround(w * scale)), height = MAX(1, lround(h * scale));
    uint64_t implicit = DRM_FORMAT_MOD_INVALID;
    struct wlr_drm_format format = {.format = DRM_FORMAT_XRGB8888, .len = 1, .modifiers = &implicit};
    struct wlr_buffer *buf = wlr_allocator_create_buffer(s->allocator, width, height, &format);
    if (!buf)
        return NULL;
    struct preview_pass p = {.pass = wlr_renderer_begin_buffer_pass(s->renderer, buf, NULL), .scale = scale};
    if (p.pass) {
        wlr_render_pass_add_rect(p.pass, &(struct wlr_render_rect_options){.box = {0, 0, width, height},
                                                                           .color = {.04f, .05f, .05f, 1.f}});
        wlr_surface_for_each_surface(v->surface, preview_surface, &p);
        if (wlr_render_pass_submit(p.pass) && p.drawn)
            return buf;
    }
    wlr_buffer_drop(buf);
    return NULL;
}
struct wlr_buffer *nb_thumbnail(struct view *v) {
    return render_client(v, false);
}

// Only the client owning the picker under the pointer can request this image.
// Transfer one anonymous buffer rather than writing a file in the session.
static void send_window_image(struct server *s, int fd, struct sockaddr_un *peer, socklen_t len, unsigned id) {
    struct view *v = id ? by_number(s, id) : NULL;
    struct wlr_buffer *buf = v && v->mapped ? render_client(v, true) : NULL;
    uint32_t dims[2] = {0};
    struct iovec iov = {.iov_base = dims, .iov_len = sizeof dims};
    struct msghdr msg = {.msg_name = peer, .msg_namelen = len, .msg_iov = &iov, .msg_iovlen = 1};
    union { struct cmsghdr align; char data[CMSG_SPACE(sizeof(int))]; } control = {0};
    int image = -1;
    if (buf) {
        size_t size = 4u * buf->width * buf->height;
        image = memfd_create("neonbox-window", MFD_CLOEXEC);
        if (image >= 0 && ftruncate(image, size) == 0) {
            void *pixels = mmap(NULL, size, PROT_WRITE | PROT_READ, MAP_SHARED, image, 0);
            if (pixels != MAP_FAILED) {
                struct wlr_texture *tex = wlr_texture_from_buffer(s->renderer, buf);
                if (tex && wlr_texture_read_pixels(tex, &(struct wlr_texture_read_pixels_options){
                        .data = pixels, .stride = 4 * buf->width, .format = DRM_FORMAT_XRGB8888})) {
                    dims[0] = buf->width;
                    dims[1] = buf->height;
                    msg.msg_control = control.data;
                    msg.msg_controllen = sizeof control.data;
                    struct cmsghdr *c = CMSG_FIRSTHDR(&msg);
                    c->cmsg_level = SOL_SOCKET;
                    c->cmsg_type = SCM_RIGHTS;
                    c->cmsg_len = CMSG_LEN(sizeof image);
                    memcpy(CMSG_DATA(c), &image, sizeof image);
                }
                if (tex)
                    wlr_texture_destroy(tex);
                munmap(pixels, size);
            }
        }
        wlr_buffer_drop(buf);
    }
    sendmsg(fd, &msg, MSG_DONTWAIT | MSG_NOSIGNAL);
    if (image >= 0)
        close(image);
}
static void send_preview(struct server *s, int fd, struct sockaddr_un *peer, socklen_t len, unsigned id,
                         unsigned serial, pid_t pid) {
    if (!id || pid <= 1)
        return;
    struct view *v = by_number(s, id);
    if (!v)
        return;
    struct wlr_buffer *buf = nb_thumbnail(v);
    if (!buf)
        return;
    int width = buf->width, height = buf->height;
    struct wlr_texture *texture = wlr_texture_from_buffer(s->renderer, buf);
    if (texture) {
        size_t size = 16 + 4 * width * height;
        uint32_t *packet = g_malloc(size);
        packet[0] = id;
        packet[1] = serial;
        packet[2] = width;
        packet[3] = height;
        if (wlr_texture_read_pixels(
                texture, &(struct wlr_texture_read_pixels_options){
                             .data = packet + 4, .stride = 4 * width, .format = DRM_FORMAT_XRGB8888}))
            sendto(fd, packet, size, MSG_DONTWAIT, (struct sockaddr *)peer, len);
        g_free(packet);
        wlr_texture_destroy(texture);
    }
    wlr_buffer_drop(buf);
}
// Store IDs rather than pointers: a window can disappear during the hover.
static struct {
    unsigned target, previous, above, workspace;
    bool minimized;
} peek;
static void finish_peek(struct server *s, unsigned id, bool keep) {
    if (!peek.target || id != peek.target)
        return;
    struct view *v = by_number(s, id), *prior = by_number(s, peek.previous);
    peek.target = 0;
    nb_tasks_changed();
    if (keep || (s->active_view && s->active_view != v))
        return;
    if (v && peek.minimized && !v->minimized)
        view_minimize(v, true);
    struct view *above = by_number(s, peek.above);
    if (v && above && above->scene_tree && v->scene_tree &&
        above->scene_tree->node.parent == v->scene_tree->node.parent)
        wlr_scene_node_place_below(&v->scene_tree->node, &above->scene_tree->node);
    unsigned n = 0;
    struct workspace *ws;
    wl_list_for_each(ws, &s->workspaces.all, link) {
        if (n++ == peek.workspace) {
            workspaces_switch_to(ws, false);
            break;
        }
    }
    if (prior && prior->mapped && !prior->minimized && prior->workspace == s->workspaces.current)
        desktop_focus_view(prior, true);
    else if (!prior && s->active_view == v)
        seat_focus_surface(&s->seat, NULL);
    else if (!s->active_view)
        desktop_focus_topmost_view(s);
}
static void start_peek(struct server *s, unsigned id) {
    if (s->input_mode != LAB_INPUT_STATE_PASSTHROUGH)
        return;
    finish_peek(s, peek.target, false);
    struct view *v = by_number(s, id);
    if (!v || v == s->active_view || v->nb_icon_hidden || (!v->mapped && !v->minimized))
        return;
    peek.target = id;
    peek.minimized = v->minimized;
    peek.previous = s->active_view ? flux_number(s->active_view) : 0;
    peek.above = 0;
    if (v->scene_tree) {
        struct view *other;
        wl_list_for_each(other, &s->views, link) if (other->scene_tree && v->scene_tree->node.link.next ==
                                                                              &other->scene_tree->node.link)
            peek.above = flux_number(other);
    }
    peek.workspace = 0;
    struct workspace *ws;
    wl_list_for_each(ws, &s->workspaces.all, link) {
        if (ws == s->workspaces.current)
            break;
        peek.workspace++;
    }
    if (v->workspace != s->workspaces.current && !v->visible_on_all_workspaces)
        workspaces_switch_to(v->workspace, false);
    desktop_focus_view(v, true);
    if (s->active_view != v && v->mapped)
        desktop_focus_view(v, true);
}
// IDs are resolved by the login panel only after the applications have
// mapped. Validate the whole set before changing anyone's group or rank.
static void restore_group(struct server *s, const char *ids, unsigned selected) {
    struct view *tabs[64];
    unsigned count = 0;
    bool focused = false;
    while (*ids) {
        char *end;
        unsigned long id = strtoul(ids, &end, 10);
        if (count == G_N_ELEMENTS(tabs) || id > G_MAXUINT || !id || (*end && *end != ','))
            return;
        struct view *v = by_number(s, id);
        if (!v || !v->mapped || !v->ssd || v->minimized || v->shaded || v != view_get_root(v) ||
            (count && (v->workspace != tabs[0]->workspace || v->flux_group != tabs[0]->flux_group)))
            return;
        for (unsigned i = 0; i < count; i++)
            if (tabs[i] == v)
                return;
        focused |= v == s->active_view;
        tabs[count++] = v;
        ids = *end ? end + 1 : end;
    }
    if (count < 2 || selected >= count)
        return;
    struct view *top = tabs[selected];
    unsigned group = top->flux_group ? top->flux_group : ++flux_serial;
    for (unsigned i = 0; i < count; i++) {
        tabs[i]->flux_group = group;
        tabs[i]->flux_rank = ++flux_serial;
        if (i != selected)
            view_move_resize(tabs[i], group_box(tabs[i], top));
    }
    update_tabs(s, group);
    if (focused)
        desktop_focus_view(top, true);
    else if (s->active_view) {
        view_move_to_front(top);
        view_move_to_front(s->active_view);
    } else
        view_move_to_front(top);
}
static void restore_placement(struct view *v, const char *args) {
    char name[128], desk[32];
    unsigned identity, workspace;
    struct wlr_box box;
    if (!v || view_get_root(v) != v || !v->output ||
        sscanf(args, "%u,%u,%d,%d,%d,%d,%127s", &workspace, &identity, &box.x, &box.y, &box.width,
               &box.height, name) != 7 ||
        workspace > 4096 || box.width < 1 || box.height < 1)
        return;
    snprintf(desk, sizeof(desk), "%u", workspace + 1);
    struct workspace *ws = workspaces_find(v->workspace, desk, false);
    if (ws && ws != v->workspace)
        view_move_to_workspace(v, ws);
    if (v->minimized)
        view_minimize(v, false);
    if (v->fullscreen)
        view_set_fullscreen(v, false);
    if (v->maximized)
        view_maximize(v, VIEW_AXIS_NONE, false);
    struct output *out = return_output(v->server, name, identity);
    if (!out) {
        g_strlcpy(v->nb_home, name, sizeof(v->nb_home));
        v->nb_monitor = identity;
        v->nb_home_box = box;
        out = v->output;
    }
    if (output_is_usable(out))
        restore_box(v, out, box);
    nb_tasks_changed();
}
static void restore_state(struct view *v, unsigned flags) {
    if (!v)
        return;
    if (!!(flags & 8) != v->visible_on_all_workspaces)
        view_toggle_visible_on_all_workspaces(v);
    if (flags & 1)
        view_maximize(v, VIEW_AXIS_BOTH, true);
    if (flags & 2)
        view_set_fullscreen(v, true);
    if (flags & 16)
        view_set_shade(v, true);
    if (flags & 4)
        view_minimize(v, true);
    nb_tasks_changed();
}
static char preferred_output[128];
struct output *nb_initial_output(struct server *s) {
    struct output *preferred = preferred_output[0] ? output_from_name(s, preferred_output) : NULL;
    return output_is_usable(preferred) ? preferred : output_nearest_to_cursor(s);
}
static int flux_receive(int fd, uint32_t mask, void *data) {
    (void)mask;
    struct server *s = data;
    struct sockaddr_un peer = {0};
    socklen_t len = sizeof(peer);
    char buf[800] = {0}, cmd[768] = {0};
    unsigned id = 0, n = 0;
    struct iovec iov = {buf, sizeof(buf) - 1};
    union {
        struct cmsghdr align;
        char bytes[CMSG_SPACE(sizeof(struct ucred))];
    } control;
    struct msghdr msg = {.msg_name = &peer,
                         .msg_namelen = len,
                         .msg_iov = &iov,
                         .msg_iovlen = 1,
                         .msg_control = control.bytes,
                         .msg_controllen = sizeof(control.bytes)};
    if (recvmsg(fd, &msg, 0) <= 0 || (msg.msg_flags & MSG_TRUNC))
        return 0;
    len = msg.msg_namelen;
    if (s->session_lock_manager && s->session_lock_manager->locked)
        return 0;
    if (sscanf(buf, "%767s %u %u", cmd, &id, &n) < 1)
        return 0;
    if (!strcmp(cmd, "reload-config")) {
        raise(SIGHUP);
        return 0;
    }
    if (!strcmp(cmd, "replace-compositor") && getenv("NEONBOX_DISPLAY")) {
        nb_replacing = true;
        wl_display_terminate(s->wl_display);
        return 0;
    }
    if (g_str_has_prefix(cmd, "place:") || !strcmp(cmd, "windowstate") || g_str_has_prefix(cmd, "regroup:") ||
        !strcmp(cmd, "preview") || !strcmp(cmd, "subscribe") || !strcmp(cmd, "peek") ||
        !strcmp(cmd, "unpeek") || !strcmp(cmd, "keepfocus")) {
        struct cmsghdr *c = CMSG_FIRSTHDR(&msg);
        if (c && c->cmsg_level == SOL_SOCKET && c->cmsg_type == SCM_CREDENTIALS &&
            c->cmsg_len == CMSG_LEN(sizeof(struct ucred))) {
            struct ucred creds;
            memcpy(&creds, CMSG_DATA(c), sizeof creds);
            char *path = nb_path("panel.pid"), *panel = NULL;
            bool allowed = creds.uid == getuid() && creds.pid > 1 &&
                           g_file_get_contents(path, &panel, NULL, NULL) && atoi(panel) == creds.pid;
            g_free(path);
            g_free(panel);
            if (!allowed)
                return 0;
            if (g_str_has_prefix(cmd, "place:"))
                restore_placement(by_number(s, id), cmd + 6);
            else if (!strcmp(cmd, "windowstate"))
                restore_state(by_number(s, id), n);
            else if (g_str_has_prefix(cmd, "regroup:")) {
                if (s->input_mode == LAB_INPUT_STATE_PASSTHROUGH)
                    restore_group(s, cmd + 8, id);
            } else if (!strcmp(cmd, "peek"))
                start_peek(s, id);
            else if (!strcmp(cmd, "unpeek") || !strcmp(cmd, "keepfocus"))
                finish_peek(s, id, !strcmp(cmd, "keepfocus"));
            else if (!strcmp(cmd, "subscribe")) {
                panel_addr = peer;
                panel_len = len;
                nb_tasks_changed();
            } else
                send_preview(s, fd, &peer, len, id, n, creds.pid);
        }
        return 0;
    }
    if (g_str_has_prefix(cmd, "preferred:")) {
        g_strlcpy(preferred_output, cmd + 10, sizeof(preferred_output));
        return 0;
    }
    if (!strcmp(cmd, "opacity")) {
        flux_active = CLAMP(id, 1, 255) / 255.f;
        flux_inactive = CLAMP(n, 1, 255) / 255.f;
        return 0;
    }
    if (!strcmp(cmd, "pickimage")) {
        struct cmsghdr *c = CMSG_FIRSTHDR(&msg);
        struct ucred creds = {0};
        if (c && c->cmsg_level == SOL_SOCKET && c->cmsg_type == SCM_CREDENTIALS &&
            c->cmsg_len == CMSG_LEN(sizeof creds))
            memcpy(&creds, CMSG_DATA(c), sizeof creds);
        unsigned selected = creds.uid == getuid() ? picked_window(s, creds.pid) : 0;
        send_window_image(s, fd, &peer, len, selected);
        return 0;
    }
    bool watching = !strcmp(cmd, "watch-tasks");
    if (watching || !strcmp(cmd, "unwatch-tasks")) {
        if (len <= sizeof(sa_family_t) || len > sizeof(peer) || peer.sun_path[0])
            return 0;
        unsigned i = 0;
        while (i < pager_count && (pagers[i].len != len || memcmp(&pagers[i].addr, &peer, len)))
            ++i;
        if (!watching) {
            if (i < pager_count)
                pagers[i] = pagers[--pager_count];
            return 0;
        }
        if (i == pager_count && i < G_N_ELEMENTS(pagers)) {
            pagers[i].addr = peer;
            pagers[i].len = len;
            ++pager_count;
        }
    }
    // Also serve a one-shot snapshot on first contact and resync.
    if (watching || !strcmp(cmd, "list") || !strcmp(cmd, "pick")) {
        GString *out = g_string_new("");
        if (!strcmp(cmd, "pick")) {
            struct cmsghdr *c = CMSG_FIRSTHDR(&msg);
            struct ucred creds = {0};
            if (c && c->cmsg_level == SOL_SOCKET && c->cmsg_type == SCM_CREDENTIALS &&
                c->cmsg_len == CMSG_LEN(sizeof creds))
                memcpy(&creds, CMSG_DATA(c), sizeof creds);
            unsigned selected = creds.uid == getuid() ? picked_window(s, creds.pid) : 0;
            g_string_append_printf(out, "P %u\n", selected);
        }
        flux_snapshot(s, out, !watching);
        sendto(fd, out->str, out->len, MSG_DONTWAIT, (struct sockaddr *)&peer, len);
        g_string_free(out, true);
        return 0;
    }
    if (s->input_mode != LAB_INPUT_STATE_PASSTHROUGH)
        return 0;
    if (!strcmp(cmd, "showdesktop") || !strcmp(cmd, "deiconify") || !strcmp(cmd, "restoreall")) {
        nb_desktop(s, !strcmp(cmd, "showdesktop"), !strcmp(cmd, "restoreall"));
        return 0;
    }
    if (!strcmp(cmd, "focusleft") || !strcmp(cmd, "focusright") || !strcmp(cmd, "focusup") ||
        !strcmp(cmd, "focusdown")) {
        nb_focus_direction(s, cmd);
        return 0;
    }
    if (!strcmp(cmd, "arrange")) {
        nb_arrange(s, n, NULL);
        return 0;
    }
    struct view *v = s->active_view, *item;
    if (!strcmp(cmd, "clocklayer")) {
        if (!id || (n != 6 && n != 8 && n != 10))
            return 0;
        wl_list_for_each(item, &s->views, link) {
            if (!item->mapped || !item->impl->get_pid || item->impl->get_pid(item) != (pid_t)id)
                continue;
            const char *app = view_get_string_prop(item, "app_id");
            if (app && !strcmp(app, "org.neonlightning.neonbox.clock")) {
                set_layer(item, n);
                break;
            }
        }
        return 0;
    }
    if (id) {
        v = NULL;
        wl_list_for_each(item, &s->views, link) if (item->flux_id == id) {
            v = item;
            break;
        }
        if (!v)
            return 0;
    }
    if (v && g_str_has_prefix(cmd, "title:")) {
        gsize length;
        guchar *data = g_base64_decode(cmd + 6, &length);
        if (length < sizeof(v->nb_title) && g_utf8_validate((char *)data, length, NULL)) {
            memcpy(v->nb_title, data, length);
            v->nb_title[length] = 0;
            view_update_title(v);
            nb_tasks_changed();
        }
        g_free(data);
        return 0;
    }
    if (!strcmp(cmd, "menu") || !strcmp(cmd, "controls")) {
        struct menu *m = menu_get_by_id(s, id ? "client-menu" : "root-menu");
        if (m) {
            m->triggered_by_view = id ? v : NULL;
            menu_open_root(m, s->seat.cursor->x, s->seat.cursor->y);
        }
    } else if (!strcmp(cmd, "workspace")) {
        unsigned i = 0;
        struct workspace *ws;
        wl_list_for_each(ws, &s->workspaces.all, link) if (i++ == n) {
            if (id)
                view_move_to_workspace(v, ws);
            else
                workspaces_switch_to(ws, true);
            break;
        }
    } else if (v) {
        if (!strcmp(cmd, "activate")) {
            if (v->workspace != s->workspaces.current && !v->visible_on_all_workspaces)
                workspaces_switch_to(v->workspace, false);
            desktop_focus_view(v, true);
        } else if (!strcmp(cmd, "layer"))
            set_layer(v, n);
        else if (!strcmp(cmd, "groupapp"))
            nb_group_app(v, NULL);
        else if (g_str_has_prefix(cmd, "output:") || !strcmp(cmd, "sendtonexthead") ||
                 !strcmp(cmd, "sendtoprevhead"))
            nb_send_output(v, cmd);
        else if (!strcmp(cmd, "remember")) {
            remember(v, n);
            nb_tasks_changed();
        } else if (!strcmp(cmd, "tab"))
            nb_select(v, (int)n > 0 ? (int)n - 1 : (int)n);
        else if (!strcmp(cmd, "min"))
            view_minimize(v, !v->minimized);
        else if (!strcmp(cmd, "max"))
            view_toggle_maximize(v, VIEW_AXIS_BOTH);
        else if (!strcmp(cmd, "shade"))
            view_set_shade(v, !v->shaded);
        else if (!strcmp(cmd, "close"))
            view_close(v);
        else if (!strcmp(cmd, "full"))
            view_toggle_fullscreen(v);
        else if (!strcmp(cmd, "stick"))
            view_toggle_visible_on_all_workspaces(v);
        else if (!strcmp(cmd, "above"))
            set_layer(v, view_is_always_on_top(v) ? 8 : 6);
        else if (!strcmp(cmd, "below"))
            set_layer(v, view_is_always_on_bottom(v) ? 8 : 10);
        else if (!strcmp(cmd, "left"))
            view_snap_to_edge(v, VIEW_EDGE_LEFT, false, true);
        else if (!strcmp(cmd, "right"))
            view_snap_to_edge(v, VIEW_EDGE_RIGHT, false, true);
        else if (!strcmp(cmd, "move"))
            interactive_begin(v, LAB_INPUT_STATE_MOVE, 0);
        else if (!strcmp(cmd, "resize"))
            interactive_begin(v, LAB_INPUT_STATE_RESIZE, WLR_EDGE_RIGHT | WLR_EDGE_BOTTOM);
        else if (!strcmp(cmd, "mark") || !strcmp(cmd, "join") || !strcmp(cmd, "next") ||
                 !strcmp(cmd, "previous") || !strcmp(cmd, "movetableft") || !strcmp(cmd, "movetabright") ||
                 !strcmp(cmd, "detach"))
            flux_group_action(s, v, cmd);
    }
    return 0;
}
// Physical output lifetime is separate from enabling or disabling an
// existing output. Keep the inode stable for QFileSystemWatcher clients.
static int hotplug_fd = -1;
static char *hotplug_path;
void nb_hotplug(void) {
    if (return_timer)
        wl_event_source_timer_update(return_timer, 1200);
    static unsigned serial;
    if (hotplug_fd >= 0) {
        serial++;
        if (pwrite(hotplug_fd, &serial, sizeof(serial), 0) < 0)
            wlr_log_errno(WLR_ERROR, "Cannot announce output change");
    }
}
static void flux_init(struct server *s) {
    nb_reload();
    flux_addr.sun_family = AF_UNIX;
    int n = snprintf(flux_addr.sun_path, sizeof(flux_addr.sun_path), "%s/neonbox-%s.sock",
                     getenv("XDG_RUNTIME_DIR"), getenv("WAYLAND_DISPLAY"));
    flux_fd = socket(AF_UNIX, SOCK_DGRAM | SOCK_NONBLOCK | SOCK_CLOEXEC, 0);
    if (n < 0 || (size_t)n >= sizeof(flux_addr.sun_path) || flux_fd < 0)
        exit(1);
    int passcred = 1;
    if (setsockopt(flux_fd, SOL_SOCKET, SO_PASSCRED, &passcred, sizeof(passcred)))
        exit(1);
    unlink(flux_addr.sun_path);
    if (bind(flux_fd, (struct sockaddr *)&flux_addr, sizeof(flux_addr)) || chmod(flux_addr.sun_path, 0600))
        exit(1);
    hotplug_path = g_strconcat(flux_addr.sun_path, ".outputs", NULL);
    unlink(hotplug_path);
    hotplug_fd = open(hotplug_path, O_CREAT | O_EXCL | O_WRONLY | O_CLOEXEC, 0600);
    if (hotplug_fd < 0)
        wlr_log_errno(WLR_ERROR, "Cannot watch hotplug");
    return_timer = wl_event_loop_add_timer(s->wl_event_loop, return_windows, s);
    task_timer = wl_event_loop_add_timer(s->wl_event_loop, publish_tasks, s);
    flux_source = wl_event_loop_add_fd(s->wl_event_loop, flux_fd, WL_EVENT_READABLE, flux_receive, s);
}
static void flux_finish(void) {
    prompt_close();
    action_list_free(&prompt_actions);
    if (return_timer)
        wl_event_source_remove(return_timer);
    return_timer = NULL;
    if (task_timer)
        wl_event_source_remove(task_timer);
    task_timer = NULL;
    wl_event_source_remove(flux_source);
    if (hotplug_fd >= 0) {
        close(hotplug_fd);
        hotplug_fd = -1;
        unlink(hotplug_path);
    }
    g_free(hotplug_path);
    close(flux_fd);
    unlink(flux_addr.sun_path);
}
