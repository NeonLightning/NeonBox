/* XDG has no "borderless game" hint. Match a client-selected size to
 * this output in logical pixels, never to the combined desktop. */
static void
nb_borderless_size(struct view *view, struct wlr_box size, bool first)
{
	if (!view->mapped || !output_is_usable(view->output)
			|| view->nb_borderless < 0 || wlr_box_empty(&size)
			|| xdg_toplevel_from_view(view)->parent) {
		return;
	}
	int width, height;
	wlr_output_effective_resolution(view->output->wlr_output, &width, &height);
	bool exact = size.width == width && size.height == height;

	if (view->fullscreen) {
		/* A client can switch back to windowed by resizing itself. */
		if (view->nb_promoted && !first && !exact && !view->maximized) {
			view->natural_geometry.width = size.width;
			view->natural_geometry.height = size.height;
			view_set_fullscreen(view, false);
		}
		return;
	}

	bool force = view->nb_borderless > 0;
	if (view->shaded || view->minimized || view->server->grabbed_view == view
			|| (!force && view->ssd_enabled)) {
		return;
	}
	if ((exact && view_is_floating(view))
			|| (force && view->maximized == VIEW_AXIS_BOTH)) {
		view->nb_promoted = true;
		view_set_fullscreen(view, true);
	}
}
