// Only the child launched by CommandDialog writes to this pipe. The desktop
// control socket never accepts action XML or executable commands.
#include "action.h"
#include <libxml/parser.h>
static struct wl_event_source *prompt_source;
static int prompt_fd = -1;
static GString *prompt_data;
static unsigned prompt_target;
static struct wl_list prompt_actions = {&prompt_actions, &prompt_actions};
static void prompt_close(void) {
    if (prompt_source)
        wl_event_source_remove(prompt_source);
    if (prompt_fd >= 0)
        close(prompt_fd);
    if (prompt_data)
        g_string_free(prompt_data, true);
    prompt_source = NULL;
    prompt_fd = -1;
    prompt_data = NULL;
}
static int prompt_ready(int fd, uint32_t mask, void *data) {
    struct server *s = data;
    char chunk[4096];
    ssize_t n = read(fd, chunk, sizeof(chunk));
    if (n > 0 && prompt_data->len + n < 65536) {
        g_string_append_len(prompt_data, chunk, n);
        return 0;
    }
    if (n < 0 && (errno == EAGAIN || errno == EINTR))
        return 0;
    unsigned id = prompt_target;
    xmlDoc *doc = NULL;
    if (!n && prompt_data->len && !s->session_lock_manager->locked)
        doc = xmlReadMemory(prompt_data->str, prompt_data->len, NULL, NULL, XML_PARSE_NONET);
    prompt_close();
    if (!doc)
        return 0;
    xmlNode *item = xmlDocGetRootElement(doc);
    action_list_free(&prompt_actions);
    if (item)
        for (xmlNode *node = item->children; node; node = node->next) {
            if (xmlStrcmp(node->name, BAD_CAST "action"))
                continue;
            xmlChar *name = xmlGetProp(node, BAD_CAST "name");
            struct action *action = name ? action_create((char *)name) : NULL;
            xmlFree(name);
            if (!action)
                continue;
            for (xmlAttr *a = node->properties; a; a = a->next) {
                if (!xmlStrcmp(a->name, BAD_CAST "name"))
                    continue;
                xmlChar *value = xmlGetProp(node, a->name);
                if (value)
                    action_arg_from_xml_node(action, (const char *)a->name, (const char *)value);
                xmlFree(value);
            }
            if (!action_is_valid(action)) {
                action_free(action);
                action_list_free(&prompt_actions);
                break;
            }
            wl_list_insert(prompt_actions.prev, &action->link);
        }
    xmlFreeDoc(doc);
    struct view *target = by_number(s, id);
    if (!id || target)
        actions_run(target, s, &prompt_actions, NULL);
    return 0;
}
static void prompt_start(struct server *s, struct view *v, char *exe) {
    if (prompt_source || !*exe)
        return;
    char *argv[] = {exe, "flux", "commanddialog", NULL};
    if (!g_spawn_async_with_pipes(NULL, argv, NULL, G_SPAWN_CLOEXEC_PIPES, NULL, NULL, NULL, NULL, &prompt_fd,
                                  NULL, NULL))
        return;
    prompt_target = v ? flux_number(v) : 0;
    prompt_data = g_string_new(NULL);
    prompt_source = wl_event_loop_add_fd(s->wl_event_loop, prompt_fd, WL_EVENT_READABLE, prompt_ready, s);
    if (!prompt_source)
        prompt_close();
}
