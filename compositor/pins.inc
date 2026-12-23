// Detached desktop menus share only their immutable action lists. Each copy
// owns its scene, hover state and open children. Drop them before XML reload.
static struct wl_list pins = {&pins, &pins};
static struct {
    struct menuitem *pressed;
    struct menu *moving;
    unsigned button;
    int x, y, dx, dy;
} grip;

static bool desktop_branch(struct menu *menu) {
    return !menu->is_pipemenu && (!strcmp(menu->id, "root-menu") || !strncmp(menu->id, "apps-", 5));
}

static struct menu *pin_copy(struct menu *original, struct menu *parent) {
    struct menu *copy = znew(*copy);
    wl_list_init(&copy->link);
    wl_list_init(&copy->menuitems);
    copy->server = original->server;
    copy->parent = parent;
    copy->pin = parent ? parent->pin : copy;
    copy->id = xstrdup(original->id);
    copy->label = xstrdup(original->label);
    copy->has_icons = original->has_icons;
    struct menuitem *src;
    wl_list_for_each(src, &original->menuitems, link) {
        struct menuitem *item = src->type == LAB_MENU_ITEM ? item_create(copy, src->text, src->arrow != NULL)
                                                           : separator_create(copy, src->text);
        item->source = src->source ? src->source : src;
        item->selectable = src->selectable;
        if (src->icon_name)
            item->icon_name = xstrdup(src->icon_name);
        if (src->submenu && desktop_branch(src->submenu))
            item->submenu = pin_copy(src->submenu, copy);
    }
    menu_update_scene(copy);
    return copy;
}

static void pin_destroy(struct menu *menu) {
    struct menuitem *item;
    wl_list_for_each(item, &menu->menuitems, link) {
        if (item->submenu)
            pin_destroy(item->submenu);
    }
    menu_free(menu);
}

static void pins_finish(void) {
    memset(&grip, 0, sizeof(grip));
    selected_item = NULL;
    struct menu *pin, *tmp;
    wl_list_for_each_safe(pin, tmp, &pins, link) pin_destroy(pin);
}

static void pin_idle(struct menu *pin) {
    if (selected_item && selected_item->parent->pin == pin)
        selected_item = NULL;
    menu_set_selection(pin, NULL);
    if (pin->selection.menu) {
        menu_close(pin->selection.menu);
        pin->selection.menu = NULL;
    }
}

static void pin_position(struct menu *menu, int x, int y) {
    struct output *output =
        output_nearest_to(menu->server, menu->server->seat.cursor->x, menu->server->seat.cursor->y);
    if (output) {
        struct wlr_box area = output_usable_area_in_layout_coords(output);
        if (menu->limit != area.height) menu_layout(menu, area.height, 0);
        x = MAX(area.x, MIN(x, area.x + area.width - menu->size.width));
        y = MAX(area.y, MIN(y, area.y + area.height - menu->size.height));
    }
    wlr_scene_node_set_position(&menu->scene_tree->node, x, y);
    struct menuitem *item;
    wl_list_for_each(item, &menu->menuitems, link) if (item->submenu)
        menu_configure(item->submenu, get_item_anchor_rect(menu->server->theme, item));
}

bool nb_menu_press(struct server *server, struct wlr_scene_node *node, unsigned button) {
    if (grip.pressed)
        return true;
    struct menuitem *item = node_menuitem_from_node(node);
    struct menu *menu = item->parent;
    if (!desktop_branch(menu))
        return false;
    if (server->input_mode != LAB_INPUT_STATE_MENU && server->input_mode != LAB_INPUT_STATE_PASSTHROUGH)
        return false;
    bool title = item->type == LAB_MENU_TITLE && item->link.prev == &menu->menuitems;
    if (!menu->pin && (!title || button != BTN_LEFT))
        return false;
    if (menu->pin && server->menu_current)
        menu_close_root(server);
    grip.pressed = item;
    grip.button = button;
    grip.x = server->seat.cursor->x;
    grip.y = server->seat.cursor->y;
    grip.dx = grip.x - menu->scene_tree->node.x;
    grip.dy = grip.y - menu->scene_tree->node.y;
    if (menu->pin)
        wlr_scene_node_raise_to_top(&menu->scene_tree->node);
    return true;
}

bool nb_menu_motion(struct server *server, struct wlr_scene_node *node) {
    if (grip.pressed && grip.button == BTN_LEFT && grip.pressed->type == LAB_MENU_TITLE) {
        int x = server->seat.cursor->x, y = server->seat.cursor->y;
        struct menu *source = grip.pressed->parent;
        if (grip.pressed->link.prev != &source->menuitems)
            return true;
        if (!grip.moving && abs(x - grip.x) + abs(y - grip.y) >= 5) {
            if (source->pin == source) {
                grip.moving = source;
                pin_idle(source);
            } else {
                if (source->pin)
                    pin_idle(source->pin);
                if (server->menu_current)
                    menu_close_root(server);
                grip.moving = pin_copy(source, NULL);
                wl_list_append(&pins, &grip.moving->link);
            }
            struct wlr_scene_node *root = &grip.moving->scene_tree->node;
            wlr_scene_node_set_enabled(root, true);
            wlr_scene_node_raise_to_top(root);
        }
        if (grip.moving)
            pin_position(grip.moving, x - grip.dx, y - grip.dy);
        return true;
    }
    struct menu *hovered = node ? node_menuitem_from_node(node)->parent->pin : NULL;
    struct menu *pin;
    wl_list_for_each(pin, &pins, link) if (pin != hovered && pin->selection.item) pin_idle(pin);
    // Do not let a floating menu steal selection from a modal keyboard menu.
    return hovered && server->input_mode != LAB_INPUT_STATE_PASSTHROUGH;
}

bool nb_menu_release(struct server *server, struct wlr_scene_node *node, unsigned button) {
    if (!grip.pressed || button != grip.button)
        return false;
    struct menuitem *item = grip.pressed;
    bool moved = grip.moving != NULL;
    memset(&grip, 0, sizeof(grip));
    if (moved || !node || node_menuitem_from_node(node) != item)
        return true;
    struct menu *menu = item->parent;
    if (!menu->pin && server->menu_current == menu && button == BTN_LEFT) {
        query[0] = 0;
        search_update(server);
        return true;
    }
    if (button == BTN_RIGHT && menu->pin == menu && item->type == LAB_MENU_TITLE) {
        pin_idle(menu);
        pin_destroy(menu);
    } else if (button == BTN_LEFT && item->source && item->selectable && !item->submenu) {
        pin_idle(menu->pin);
        actions_run(server->active_view, server, &item->source->actions, NULL);
    }
    return true;
}

static void hide_idle(void *data) {
    struct server *s = data;
    if (s->menu_current)
        menu_close_root(s);
    pins_finish();
}
void nb_hide_menus(struct server *s) {
    wl_event_loop_add_idle(s->wl_event_loop, hide_idle, s);
}
