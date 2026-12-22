#include <wlr/render/pixman.h>
#include <stdlib.h>
#include <string.h>

static struct wlr_renderer *
neonbox_renderer(struct wlr_backend *backend)
{
	struct wlr_renderer *renderer = wlr_renderer_autocreate(backend);
	const char *choice = getenv("WLR_RENDERER");
	if (!renderer && (!choice || !*choice || !strcmp(choice, "auto"))) {
		wlr_log(WLR_INFO, "Renderer probe failed, retrying with Pixman");
		renderer = wlr_pixman_renderer_create();
	}
	if (renderer) {
		const char *name = wlr_renderer_is_pixman(renderer) ? "pixman" : "gles2";
		setenv("NEONBOX_RENDERER", name, 1);
		wlr_log(WLR_INFO, "NeonBox renderer %s", name);
	}
	return renderer;
}
