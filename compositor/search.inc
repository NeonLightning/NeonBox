// Search copies labels and icons only. Actions stay owned by the loaded XML.
static struct menu *search_root;

static void search_restore(struct server *server) {
    if (!search_root)
        return;
    struct menu *results = server->menu_current;
    server->menu_current = search_root;
    search_root = NULL;
    selected_item = NULL;
    menu_free(results);
    wlr_scene_node_set_enabled(&server->menu_current->scene_tree->node, true);
}

static void search_collect(struct menu *results, struct menu *menu, const char *needle, GHashTable *seen) {
    if (menu->is_pipemenu || !g_hash_table_add(seen, menu))
        return;
    struct menuitem *row;
    wl_list_for_each(row, &menu->menuitems, link) {
        if (!row->selectable || row->execute)
            continue;
        if (row->submenu) {
            search_collect(results, row->submenu, needle, seen);
            continue;
        }
        if (!row->text || wl_list_empty(&row->actions))
            continue;
        char *name = g_utf8_casefold(row->text, -1);
        bool match = strstr(name, needle) != NULL;
        g_free(name);
        if (!match)
            continue;
        struct menuitem *copy = item_create(results, row->text, false);
        copy->source = row;
        if (row->icon_name) {
            copy->icon_name = xstrdup(row->icon_name);
            results->has_icons = true;
        }
    }
}

static void search_update(struct server *server) {
    search_restore(server);
    search_root = server->menu_current;
    menu_close(search_root);
    selected_item = NULL;
    struct menu *results = znew(*results);
    wl_list_init(&results->link);
    wl_list_init(&results->menuitems);
    results->server = server;
    results->id = xstrdup("neonbox-search");
    results->label = xstrdup("Search");
    char title[sizeof(query) + 24];
    snprintf(title, sizeof(title), "Search: %s", query);
    separator_create(results, title);
    if (*query) {
        GHashTable *seen = g_hash_table_new(g_direct_hash, g_direct_equal);
        char *needle = g_utf8_casefold(query, -1);
        search_collect(results, search_root, needle, seen);
        g_free(needle);
        g_hash_table_destroy(seen);
        if (wl_list_length(&results->menuitems) == 1)
            separator_create(results, "No matches");
    } else {
        separator_create(results, "Type to search");
    }
    menu_update_scene(results);
    struct wlr_scene_node *anchor = &search_root->scene_tree->node;
    menu_configure(results, (struct wlr_box){.x = anchor->x, .y = anchor->y});
    server->menu_current = results;
    wlr_scene_node_set_enabled(&results->scene_tree->node, true);
    menu_item_select_next(server);
}

bool nb_menu_key(struct server *server, uint32_t key) {
    struct menu *menu = get_selection_leaf(server);
    if (!menu || waiting_for_pipe_menu || grip.pressed)
        return false;
    if (key == XKB_KEY_Home || key == XKB_KEY_End ||
            key == XKB_KEY_Page_Up || key == XKB_KEY_Page_Down) {
        bool down = key == XKB_KEY_End || key == XKB_KEY_Page_Down;
        int step = MAX(1, menu->visible - 1);
        int at = menu->selection.item ? menu->selection.item->index : menu->offset;
        int target = key == XKB_KEY_Home ? 0 : key == XKB_KEY_End ? INT_MAX :
            at + (down ? step : -step);
        struct menuitem *row, *best = NULL;
        wl_list_for_each(row, &menu->menuitems, link) {
            if (!row->selectable)
                continue;
            if (!best || (down ? best->index < target : row->index <= target))
                best = row;
        }
        if (best)
            menu_process_item_selection(best);
        return true;
    }
    if (!search_root && !desktop_branch(server->menu_current))
        return false;
    if (!search_root)
        query[0] = 0;
    if (key == XKB_KEY_Escape && search_root) {
        search_restore(server);
        return true;
    }
    if (key == XKB_KEY_BackSpace && search_root) {
        if (*query)
            *g_utf8_find_prev_char(query, query + strlen(query)) = 0;
        if (!*query) {
            search_restore(server);
            return true;
        }
    } else {
        uint32_t ch = xkb_keysym_to_utf32(key);
        if (!g_unichar_isprint(ch) || !ch)
            return false;
        size_t len = strlen(query);
        if (len + 6 >= sizeof(query))
            return true;
        query[len + g_unichar_to_utf8(ch, query + len)] = 0;
    }
    search_update(server);
    return true;
}

void nb_menu_scroll(struct wlr_scene_node *node, int direction) {
    struct menu *menu = node_menuitem_from_node(node)->parent;
    if (!menu->max_offset || waiting_for_pipe_menu || grip.pressed)
        return;
    int target = MAX(0, MIN(menu->max_offset, menu->offset + direction * 3));
    if (target == menu->offset)
        return;
    selected_item = NULL;
    menu_set_selection(menu, NULL);
    if (menu->selection.menu) {
        menu_close(menu->selection.menu);
        menu->selection.menu = NULL;
    }
    menu_scroll_to(menu, target);
    struct wlr_cursor *cursor = menu->server->seat.cursor;
    struct menuitem *row;
    wl_list_for_each(row, &menu->menuitems, link) {
        int y = menu->scene_tree->node.y + row->tree->node.y;
        if (row->tree->node.enabled && cursor->y >= y && cursor->y < y + row->height) {
            menu_process_item_selection(row);
            break;
        }
    }
}
