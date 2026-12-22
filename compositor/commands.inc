// Native actions from the generated XML. Keep window titles and regexes out
// of command lines and evaluate them against the current compositor state.
static int number_order(gconstpointer a, gconstpointer b) {
    unsigned x = *(const unsigned *)a, y = *(const unsigned *)b;
    return (x > y) - (x < y);
}
static void nb_select_matching(struct server *s, const char *kind, int index, int flags, char *pattern) {
    bool attach = !strcmp(kind, "attach");
    bool cycle = !strcmp(kind, "cycle");
    bool grouped = flags & 1, ordered = flags & 2;
    struct view *v;
    GArray *ids = g_array_new(false, false, sizeof(unsigned));
    GHashTable *groups = g_hash_table_new(g_direct_hash, g_direct_equal);
    wl_list_for_each(v, &s->views, link) {
        if (!view_is_focusable(v) || nb_is_clock(v) || (attach && v->nb_no_tabs))
            continue;
        if (attach && (!v->mapped || !v->ssd || !view_is_floating(v) || v->minimized || v->shaded ||
                       view_get_root(v) != v || v->workspace != s->workspaces.current))
            continue;
        bool explicit_focus = false;
        if ((*pattern && !match_terms(v, pattern, &explicit_focus)) || (v->nb_focus_hidden && !explicit_focus))
            continue;
        if (grouped && v->flux_group && !g_hash_table_add(groups, GUINT_TO_POINTER(v->flux_group)))
            continue;
        unsigned id = flux_number(v);
        g_array_append_val(ids, id);
    }
    g_hash_table_unref(groups);
    if (!ids->len) {
        g_array_free(ids, true);
        return;
    }
    if (ordered)
        g_array_sort(ids, number_order);
    unsigned current = s->active_view ? flux_number(s->active_view) : 0;
    // Preserve a focus-order cycle while raising the selected views. Compare IDs,
    // never saved view pointers, so closing a window invalidates the sequence.
    static GArray *ring;
    static unsigned last;
    static char *previous;
    if (cycle && !ordered) {
        bool same = ring && ring->len == ids->len && current == last && !g_strcmp0(pattern, previous);
        if (same) {
            GHashTable *set = g_hash_table_new(g_direct_hash, g_direct_equal);
            for (unsigned i = 0; i < ids->len; i++)
                g_hash_table_add(set, GUINT_TO_POINTER(g_array_index(ids, unsigned, i)));
            for (unsigned i = 0; i < ring->len; i++)
                if (!g_hash_table_contains(set, GUINT_TO_POINTER(g_array_index(ring, unsigned, i))))
                    same = false;
            g_hash_table_unref(set);
        }
        if (same) {
            g_array_unref(ids);
            ids = g_array_ref(ring);
        } else {
            if (ring)
                g_array_unref(ring);
            ring = g_array_ref(ids);
            g_free(previous);
            previous = g_strdup(pattern);
        }
    }
    int count = (int)ids->len;
    int pos = index > 0 ? index - 1 : count + index;
    if (cycle) {
        pos = index < 0 ? count - 1 : 0;
        for (int i = 0; i < count; i++)
            if (g_array_index(ids, unsigned, i) == current) {
                pos = (i + index + count) % count;
                break;
            }
    }
    v = pos >= 0 && pos < count ? by_number(s, g_array_index(ids, unsigned, pos)) : NULL;
    g_array_unref(ids);
    if (!v)
        return;
    last = cycle && !ordered ? flux_number(v) : 0;
    if (attach) {
        nb_group_app(v, pattern);
        return;
    }
    if (v->workspace != s->workspaces.current && !v->visible_on_all_workspaces)
        workspaces_switch_to(v->workspace, false);
    desktop_focus_view(v, true);
}
// Workspace steps use the live order, including changes since login.
static void nb_step(struct server *s, struct view *v, int delta, int flags) {
    int n = wl_list_length(&s->workspaces.all);
    bool send = flags & 2, follow = flags & 4;
    if (n < 1 || (send && !v))
        return;
    struct workspace *ws;
    int at = 0;
    wl_list_for_each(ws, &s->workspaces.all, link) {
        if (ws == s->workspaces.current)
            break;
        at++;
    }
    int to = at + delta;
    if (flags & 1)
        to = ((to % n) + n) % n;
    if (to < 0 || to >= n || to == at)
        return;
    wl_list_for_each(ws, &s->workspaces.all, link) {
        if (to-- != 0)
            continue;
        if (send)
            view_move_to_workspace(v, ws);
        if (!send || follow)
            workspaces_switch_to(ws, true);
        else if (v == s->active_view)
            desktop_focus_topmost_view(s);
        break;
    }
}
static int output_order(gconstpointer a, gconstpointer b) {
    struct output *left = *(struct output **)a, *right = *(struct output **)b;
    return strcmp(left->wlr_output->name, right->wlr_output->name);
}
static void nb_head(struct view *v, int n, bool absolute) {
    GPtrArray *heads = g_ptr_array_new();
    struct output *o;
    wl_list_for_each(o, &v->server->outputs, link) if (output_is_usable(o)) g_ptr_array_add(heads, o);
    int count = heads->len, at = n - 1;
    if (absolute)
        g_ptr_array_sort(heads, output_order);
    else if (count)
        for (int i = 0; i < count; i++)
            if (heads->pdata[i] == v->output) {
                at = (((i + n) % count) + count) % count;
                break;
            }
    if (at >= 0 && at < count)
        nb_move_group(v, heads->pdata[at]);
    g_ptr_array_free(heads, true);
}
static void nb_geometry(struct view *v, int kind, int anchor, char *args) {
    if (!v->output || !view_is_floating(v))
        return;
    char x[24], y[24];
    if (sscanf(args, "%23s %23s", x, y) != 2)
        return;
    struct wlr_box box = v->pending, area = output_usable_area_in_layout_coords(v->output);
    int a = rule_pixels(x, area.width), b = rule_pixels(y, area.height);
    if ((a == INT_MIN && strcmp(x, "*")) || (b == INT_MIN && strcmp(y, "*")))
        return;
    if (kind == 0) {
        struct border m = ssd_get_margin(v->ssd);
        int w = area.width - box.width - m.left - m.right, h = area.height - box.height - m.top - m.bottom;
        if (a != INT_MIN)
            box.x = area.x + m.left + w * (anchor % 3) / 2 + ((anchor % 3) == 2 ? -a : a);
        if (b != INT_MIN)
            box.y = area.y + m.top + h * (anchor / 3) / 2 + (anchor / 3 == 2 ? -b : b);
    } else {
        if (a != INT_MIN)
            box.width = CLAMP((kind == 1 ? 0 : box.width) + a, 1, 32768);
        if (b != INT_MIN)
            box.height = CLAMP((kind == 1 ? 0 : box.height) + b, 1, 32768);
        view_adjust_size(v, &box.width, &box.height);
    }
    view_move_resize(v, box);
}
static int nb_alpha_value(int value, int mode, int previous, float fallback) {
    if (!mode)
        return 0;
    if (mode == 2)
        value += previous ? previous : (int)(fallback * 255);
    return CLAMP(value, 1, 255);
}
static void nb_unminimize(struct server *s, int mode, int dest) {
    struct view *v, *latest = NULL;
    GPtrArray *list = g_ptr_array_new();
    wl_list_for_each(v, &s->views, link) {
        if (!v->minimized || (!(mode & 2) && !nb_on_desktop(v)) || nb_is_clock(v))
            continue;
        if (!latest || v->nb_minimized_at > latest->nb_minimized_at)
            latest = v;
        if (mode & 1)
            g_ptr_array_add(list, v);
    }
    if (!(mode & 1) && latest)
        g_ptr_array_add(list, latest);
    for (unsigned i = 0; i < list->len; i++) {
        v = list->pdata[i];
        if (!dest && !nb_on_desktop(v))
            view_move_to_workspace(v, s->workspaces.current);
        view_minimize(v, false);
    }
    if (latest && dest != 1) {
        if (!nb_on_desktop(latest))
            workspaces_switch_to(latest->workspace, false);
        desktop_focus_view(latest, true);
    }
    g_ptr_array_free(list, true);
}
void nb_command(struct server *s, struct view *target, const char *command) {
    char kind[24];
    int index, flags, length = 0;
    if (sscanf(command, "%23s %d %d%n", kind, &index, &flags, &length) != 3 || index < -100000 ||
        index > 100000 || flags < 0 || flags > 8)
        return;
    char *pattern = g_strdup(command + length);
    g_strstrip(pattern);
    if (!strcmp(kind, "prompt"))
        prompt_start(s, target, pattern);
    else if (!strcmp(kind, "env")) {
        char *eq = strchr(pattern, '=');
        if (eq && eq != pattern) {
            *eq++ = 0;
            g_setenv(pattern, eq, true);
        }
    } else if (!strcmp(kind, "closeall")) {
        struct view *candidate, *next;
        wl_list_for_each_safe(candidate, next, &s->views,
                              link) if (view_is_focusable(candidate) && !nb_is_clock(candidate))
            view_close(candidate);
    } else if (target && !strcmp(kind, "decor"))
        nb_decorate(target, pattern);
    else if (!strcmp(kind, "clients"))
        nb_client_menu(s, pattern);
    else if (!strcmp(kind, "hide"))
        nb_hide_menus(s);
    else if (target && !strcmp(kind, "settitle")) {
        if (strlen(pattern) < sizeof(target->nb_title) && g_utf8_validate(pattern, -1, NULL)) {
            g_strlcpy(target->nb_title, pattern, sizeof(target->nb_title));
            view_update_title(target);
            nb_tasks_changed();
        }
    } else if (target && !strcmp(kind, "title") && *pattern) {
        char id[24];
        snprintf(id, sizeof(id), "%u", flux_number(target));
        char *argv[] = {pattern, "rename-window", id, NULL};
        g_spawn_async(NULL, argv, NULL, 0, NULL, NULL, NULL, NULL);
    } else if (!strcmp(kind, "arrange") && *pattern && index > 0 && index <= 8)
        nb_arrange(s, index, pattern);
    else if (!strcmp(kind, "cycle") || !strcmp(kind, "goto") || (!strcmp(kind, "attach") && *pattern))
        nb_select_matching(s, kind, index, flags, pattern);
    else if (!strcmp(kind, "step"))
        nb_step(s, target, index, flags);
    else if (!strcmp(kind, "restore"))
        nb_unminimize(s, index, flags);
    else if (target) {
        if (!strcmp(kind, "activatetab") || !strcmp(kind, "starttabbing")) {
            struct view *tab = hit_tab(target);
            if (!strcmp(kind, "activatetab")) {
                if (tab)
                    desktop_focus_view(tab, true);
            } else if (!target->nb_no_tabs && index >= BTN_LEFT && index <= BTN_EXTRA) {
                dragged = flux_number(tab ? tab : target);
                drag_button = index;
                drag_x = s->seat.cursor->x;
                drag_y = s->seat.cursor->y;
            }
        } else if (!strcmp(kind, "resizeedge") && index >= 0 && index < 12) {
            const unsigned edges[] = {0, 0, 0, 0, 5, 1, 9, 4, 8, 6, 2, 10};
            double dx = (s->seat.cursor->x - target->current.x) / MAX(1, target->current.width) - .5;
            double dy = (s->seat.cursor->y - target->current.y) / MAX(1, target->current.height) - .5;
            unsigned x = dx < 0 ? WLR_EDGE_LEFT : WLR_EDGE_RIGHT, y = dy < 0 ? WLR_EDGE_TOP : WLR_EDGE_BOTTOM;
            unsigned edge = edges[index];
            if (index <= 3)
                edge = index == 1 || (index == 2 && MIN(fabs(dx), fabs(dy)) < .25)
                           ? (fabs(dx) > fabs(dy) ? x : y)
                           : x | y;
            interactive_begin(target, LAB_INPUT_STATE_RESIZE, edge);
            if (s->grabbed_view == target)
                s->nb_center = index == 3;
        } else if (!strcmp(kind, "head"))
            nb_head(target, index, flags != 0);
        else if (!strcmp(kind, "geometry"))
            nb_geometry(target, index, flags, pattern);
        else if (!strcmp(kind, "shade"))
            view_set_shade(target, index != 0);
        else if (!strcmp(kind, "layer")) {
            int prior = target->nb_layer ? (int)target->nb_layer : 8;
            unsigned layer = CLAMP(flags ? prior + index * 2 : index, 2, 12);
            GPtrArray *tabs = members(target);
            if (!tabs->len)
                g_ptr_array_add(tabs, target);
            for (unsigned i = 0; i < tabs->len; i++)
                set_layer(tabs->pdata[i], layer);
            g_ptr_array_free(tabs, true);
        } else if (!strcmp(kind, "alpha")) {
            int a, b;
            if (sscanf(pattern, "%d %d", &a, &b) == 2 && a >= -255 && a <= 255 && b >= -255 && b <= 255) {
                target->nb_alpha = nb_alpha_value(a, index, target->nb_alpha, flux_active);
                target->nb_inactive = nb_alpha_value(b, flags, target->nb_inactive, flux_inactive);
            }
        }
    }
    nb_tasks_changed();
    g_free(pattern);
}
