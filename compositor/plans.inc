struct nb_action {
    char type;
    int arg, index;
    char *match;
    GPtrArray *children;
    struct server *server;
    struct wl_list *actions;
    GList *pending;
};
struct deferred_action {
    struct nb_action *action;
    unsigned target;
    struct wl_event_source *timer;
};

void nb_action_free(struct nb_action *a) {
    if (!a)
        return;
    for (GList *it = a->pending; it; it = it->next) {
        struct deferred_action *d = it->data;
        wl_event_source_remove(d->timer);
    }
    g_list_free_full(a->pending, g_free);
    for (unsigned i = 0; i < a->children->len; ++i)
        nb_action_free(a->children->pdata[i]);
    g_ptr_array_free(a->children, true);
    g_free(a->match);
    g_free(a);
}

static struct nb_action *parse_action_tree(struct server *server, struct wl_list *actions, char ***cursor,
                                           unsigned depth) {
    if (depth > 12 || !**cursor)
        return NULL;
    char **parts = g_strsplit(*(*cursor)++, ":", 3);
    if (g_strv_length(parts) != 3) {
        g_strfreev(parts);
        return NULL;
    }
    int count = atoi(parts[1]);
    struct nb_action *a = g_new0(struct nb_action, 1);
    a->type = parts[0][0];
    a->server = server;
    a->actions = actions;
    a->children = g_ptr_array_new();
    if ((a->type == 'i' || a->type == 'f')) {
        gsize length;
        guchar *bytes = g_base64_decode(parts[2], &length);
        a->match = g_strndup((char *)bytes, length);
        g_free(bytes);
    } else
        a->arg = atoi(parts[2]);
    g_strfreev(parts);
    if (count < 0 || count > 2048 || (a->type == 'a') != (count == 0) || (a->type == 'd' && count != 1) ||
        ((a->type == 'i' || a->type == 'f') && !a->match) || (a->type == 'a' && a->arg < 0)) {
        nb_action_free(a);
        return NULL;
    }
    for (int i = 0; i < count; ++i) {
        struct nb_action *child = parse_action_tree(server, actions, cursor, depth + 1);
        if (!child) {
            nb_action_free(a);
            return NULL;
        }
        g_ptr_array_add(a->children, child);
    }
    return a;
}

// A plan owns timers and stable view IDs. Never keep a view pointer over a
// delayed callback or a command that may change focus or reorder the view list.
static bool condition(struct server *s, struct view *v, char ***pos, unsigned depth) {
    if (!**pos || depth > 12)
        return false;
    char *token = *(*pos)++;
    char op = *token;
    if (!strcmp(token, "true"))
        return true;
    if (op == 'm') {
        if (!v)
            return false;
        gsize n;
        guchar *bytes = g_base64_decode(token + 1, &n);
        char *pattern = g_strndup((char *)bytes, n);
        bool ok = nb_matches_view(v, pattern);
        g_free(pattern);
        g_free(bytes);
        return ok;
    }
    if (op == 'n')
        return !condition(s, v, pos, depth + 1);
    if (op == 's' || op == 'e') {
        char **start = *pos;
        bool result = op == 'e', any = false;
        struct view *candidate;
        wl_list_for_each(candidate, &s->views, link) {
            if (!view_is_focusable(candidate))
                continue;
            any = true;
            *pos = start;
            bool ok = condition(s, candidate, pos, depth + 1);
            result = op == 's' ? result || ok : result && ok;
            if (result == (op == 's'))
                break;
        }
        if (!any)
            condition(s, NULL, pos, depth + 1);
        return result;
    }
    bool result = op == 'a';
    int count = op ? atoi(token + 1) : 0;
    if (count < 2 || count > 2048)
        return false;
    for (int i = 0; i < count && **pos; i++) {
        bool ok = condition(s, v, pos, depth + 1);
        result = op == 'a' ? result && ok : op == 'o' ? result || ok : result != ok;
    }
    return result;
}
static bool evaluate(struct nb_action *a, struct view *v) {
    if (a->match[0] == '(')
        return v && nb_matches_view(v, a->match);
    char **tokens = g_strsplit(a->match, " ", -1), **cursor = tokens;
    bool ok = condition(a->server, v, &cursor, 0) && !*cursor;
    g_strfreev(tokens);
    return ok;
}
static void run_tree(struct nb_action *a, unsigned target);
static int resume_tree(void *data) {
    struct deferred_action *d = data;
    struct nb_action *a = d->action;
    unsigned target = d->target;
    a->pending = g_list_remove(a->pending, d);
    wl_event_source_remove(d->timer);
    g_free(d);
    struct server *s = a->server;
    if (!s->session_lock_manager->locked && s->input_mode == LAB_INPUT_STATE_PASSTHROUGH)
        run_tree(a->children->pdata[0], target);
    return 0;
}
static void run_tree(struct nb_action *a, unsigned target) {
    struct server *s = a->server;
    struct view *v = target ? nb_lookup(s, target) : NULL;
    if (target && !v)
        return;
    unsigned count = a->children->len;
    switch (a->type) {
    case 'a':
        actions_run_index(v, s, a->actions, NULL, a->arg);
        break;
    case 'm':
        for (unsigned i = 0; i < count; i++)
            run_tree(a->children->pdata[i], target);
        break;
    case 't':
        run_tree(a->children->pdata[a->index], target);
        a->index = (a->index + 1) % count;
        break;
    case 'i': {
        unsigned branch = evaluate(a, v ? v : s->active_view) ? 0 : 1;
        if (branch < count)
            run_tree(a->children->pdata[branch], target);
        break;
    }
    case 'f': {
        GArray *ids = g_array_new(false, false, sizeof(unsigned));
        struct view *candidate;
        wl_list_for_each(candidate, &s->views, link) {
            if (!view_is_focusable(candidate) || !evaluate(a, candidate))
                continue;
            unsigned id = nb_identity(candidate);
            g_array_append_val(ids, id);
        }
        for (unsigned i = 0; i < ids->len; i++)
            run_tree(a->children->pdata[0], g_array_index(ids, unsigned, i));
        g_array_free(ids, true);
        break;
    }
    case 'd': {
        struct deferred_action *d = NULL;
        for (GList *it = a->pending; it; it = it->next) {
            struct deferred_action *item = it->data;
            if (item->target == target) {
                d = item;
                break;
            }
        }
        if (!d) {
            d = g_new0(struct deferred_action, 1);
            d->target = target;
            d->action = a;
            d->timer = wl_event_loop_add_timer(s->wl_event_loop, resume_tree, d);
            if (!d->timer) {
                g_free(d);
                break;
            }
            a->pending = g_list_prepend(a->pending, d);
        }
        wl_event_source_timer_update(d->timer, CLAMP(a->arg, 1, 3600000));
        break;
    }
    }
}
void nb_run_tree(struct server *s, struct wl_list *actions, struct nb_action **tree, const char *plan,
                 struct view *v) {
    if (!*tree) {
        char **tokens = g_strsplit(plan, ",", -1), **cursor = tokens;
        *tree = parse_action_tree(s, actions, &cursor, 0);
        g_strfreev(tokens);
    }
    if (*tree)
        run_tree(*tree, nb_identity(v));
}
