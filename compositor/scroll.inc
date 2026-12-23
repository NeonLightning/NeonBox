// Keep entire rows visible. Reuse the themed row scenes and resize only the frame.
static void menu_frame(struct menu *menu, int height) {
    if (menu->frame && menu->size.height == height)
        return;
    if (menu->frame)
        wlr_scene_node_destroy(&menu->frame->node);
    menu->size.height = height;
    menu->frame = wlr_scene_tree_create(menu->scene_tree);
    struct theme *theme = menu->server->theme;
    if (theme->menu_frame_image) {
        struct wlr_scene_buffer *cells[9] = {0};
        neon_frame(menu->frame, cells, theme->menu_frame_image, 0,
            menu->size.width, height, theme->menu_border_width);
    } else {
        float transparent[4] = {0};
        scaled_rect_buffer_create(menu->frame, menu->size.width, height,
            theme->menu_border_width, transparent, theme->menu_border_color);
        wlr_scene_node_lower_to_bottom(&menu->frame->node);
    }
}

static void menu_layout(struct menu *menu, int limit, int offset) {
    int border = menu->server->theme->menu_border_width;
    int y = border, index = 0;
    menu->limit = limit;
    struct menuitem *row;
    wl_list_for_each(row, &menu->menuitems, link) {
        row->sticky = row->link.prev == &menu->menuitems && row->type == LAB_MENU_TITLE
            && row->height + menu->server->theme->menu_item_height + 2 * border <= limit;
        if (row->sticky)
            y += row->height;
        else
            row->index = index++;
    }
    // Find the earliest start that still shows the last row on the last page.
    int room = limit - y - border;
    menu->max_offset = 0;
    wl_list_for_each_reverse(row, &menu->menuitems, link) {
        if (!row->sticky && (room -= row->height) < 0) {
            menu->max_offset = MIN(index - 1, row->index + 1);
            break;
        }
    }
    menu->offset = MAX(0, MIN(offset, menu->max_offset));
    menu->visible = 0;
    bool full = false;
    wl_list_for_each(row, &menu->menuitems, link) {
        if (row->sticky) {
            wlr_scene_node_set_enabled(&row->tree->node, true);
            wlr_scene_node_set_position(&row->tree->node, border, border);
            continue;
        }
        bool show = !full && row->index >= menu->offset;
        if (show && y + row->height + border > limit && menu->visible)
            full = true;
        wlr_scene_node_set_enabled(&row->tree->node, show && !full);
        if (show && !full) {
            wlr_scene_node_set_position(&row->tree->node, border, y);
            y += row->height;
            menu->visible++;
        }
    }
    menu_frame(menu, y + border);
}

static void menu_scroll_to(struct menu *menu, int offset) {
    if (!menu->max_offset)
        return;
    menu_layout(menu, menu->limit, offset);
    struct wlr_scene_node *node = &menu->scene_tree->node;
    struct output *output = output_nearest_to(menu->server, node->x, node->y);
    if (output) {
        struct wlr_box area = output_usable_area_in_layout_coords(output);
        wlr_scene_node_set_position(node, node->x, MAX(area.y, MIN(node->y,
            area.y + area.height - menu->size.height)));
    }
}

static void menu_reveal(struct menuitem *item) {
    if (item->tree->node.enabled)
        return;
    struct menu *menu = item->parent;
    int first = item->index;
    if (first > menu->offset) {
        int room = menu->limit - 2 * menu->server->theme->menu_border_width - item->height;
        struct menuitem *row;
        wl_list_for_each(row, &menu->menuitems, link) {
            if (row->sticky)
                room -= row->height;
            break;
        }
        row = item;
        while (row->link.prev != &menu->menuitems) {
            row = wl_container_of(row->link.prev, row, link);
            if (row->sticky || (room -= row->height) < 0)
                break;
            first = row->index;
        }
    }
    menu_scroll_to(menu, first);
}
