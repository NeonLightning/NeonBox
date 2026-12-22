/* All sizes here describe outer frames in logical output coordinates. */
static bool
nb_tile_peer(struct view *view, struct view *peer, struct output *output)
{
    return peer != view && peer->mapped && !peer->minimized && !peer->fullscreen
        && !peer->maximized && peer->output == output && peer->workspace == view->workspace
        && peer->tiled != VIEW_EDGE_INVALID;
}

static int
nb_tile_minimum(struct view *view, bool horizontal)
{
    struct view_size_hints hints = view_get_size_hints(view);
    struct border frame = ssd_get_margin(view->ssd);
    return horizontal ? MAX(1, hints.min_width) + frame.left + frame.right
                      : MAX(1, hints.min_height) + frame.top + frame.bottom;
}

struct wlr_box
nb_tile_frame(struct view *view, struct output *output, enum view_edge edge)
{
    struct wlr_box box = output_usable_area_in_layout_coords(output);
    if (edge == VIEW_EDGE_CENTER)
        return box;

    bool horizontal = edge == VIEW_EDGE_LEFT || edge == VIEW_EDGE_RIGHT;
    enum view_edge first = horizontal ? VIEW_EDGE_LEFT : VIEW_EDGE_UP;
    enum view_edge last = horizontal ? VIEW_EDGE_RIGHT : VIEW_EDGE_DOWN;
    int gap = MIN(MAX(0, rc.gap), MIN(box.width, box.height) / 4);
    box.x += gap;
    box.y += gap;
    box.width -= 2 * gap;
    box.height -= 2 * gap;
    int *origin = horizontal ? &box.x : &box.y;
    int *extent = horizontal ? &box.width : &box.height;
    int available = *extent - gap;
    int before = 1, after = 1;
    struct view *peer;
    wl_list_for_each(peer, &view->server->views, link) {
        if (peer != view && !nb_tile_peer(view, peer, output))
            continue;
        enum view_edge side = peer == view ? edge : peer->tiled;
        if (side != first && side != last)
            continue;
        int minimum = nb_tile_minimum(peer, horizontal);
        if (side == first)
            before = MAX(before, minimum);
        else
            after = MAX(after, minimum);
    }
    /* Use a single divider. If the minimums cannot coexist, request
     * equal halves and let the clients decide whether to accept them. */
    int split = available / 2;
    if (before <= available - after)
        split = MAX(before, MIN(split, available - after));
    if (edge == first) {
        *extent = split;
    } else {
        *origin += split + gap;
        *extent = available - split;
    }
    return box;
}

static struct wlr_box
view_get_edge_snap_box(struct view *view, struct output *output, enum view_edge edge)
{
    struct wlr_box box = nb_tile_frame(view, output, edge);
    struct border frame = ssd_get_margin(view->ssd);
    box.x += frame.left;
    box.y += frame.top;
    box.width = MAX(1, box.width - frame.left - frame.right);
    box.height = MAX(1, box.height - frame.top - frame.bottom);
    return box;
}
