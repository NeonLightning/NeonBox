// The manager serial and the mode handles must come from the same connection.
struct DisplayConnection : WayClient {
    using Head = zwlr_output_head_v1;
    using Timing = zwlr_output_mode_v1;
    using Manager = zwlr_output_manager_v1;
    using Config = zwlr_output_configuration_v1;
    struct Info {
        J data;
        QMap<Timing *, J> modes;
        Timing *current = nullptr;
    };
    std::map<Head *, Info> heads;
    Manager *manager = nullptr;
    uint32_t serial = 0;
    bool ready = false, finished = false, accepted = false;
    void global(uint32_t name, QByteArray interface, uint32_t version) override {
        if (interface != zwlr_output_manager_v1_interface.name)
            return;
        manager = bind<Manager>(name, zwlr_output_manager_v1_interface, version);
        static const zwlr_output_mode_v1_listener timings{
            [](void *p, Timing *, int w, int h) {
                auto &m = *static_cast<J *>(p);
                m["width"] = w;
                m["height"] = h;
            },
            [](void *p, Timing *, int rate) { (*static_cast<J *>(p))["refresh"] = rate / 1000.; },
            [](void *p, Timing *) { (*static_cast<J *>(p))["preferred"] = true; },
            [](void *p, Timing *) { (*static_cast<J *>(p))["gone"] = true; }};
        static const zwlr_output_head_v1_listener details{
            [](void *p, Head *, const char *v) { static_cast<Info *>(p)->data["name"] = v; },
            [](void *, Head *, const char *) {},
            [](void *, Head *, int, int) {},
            [](void *p, Head *, Timing *mode) {
                auto h = static_cast<Info *>(p);
                zwlr_output_mode_v1_add_listener(mode, &timings, &h->modes[mode]);
            },
            [](void *p, Head *, int v) { static_cast<Info *>(p)->data["enabled"] = bool(v); },
            [](void *p, Head *, Timing *v) { static_cast<Info *>(p)->current = v; },
            [](void *p, Head *, int x, int y) {
                static_cast<Info *>(p)->data["position"] = J{{"x", x}, {"y", y}};
            },
            [](void *p, Head *, int v) { static_cast<Info *>(p)->data["transform"] = transforms.value(v); },
            [](void *p, Head *, wl_fixed_t v) {
                static_cast<Info *>(p)->data["scale"] = wl_fixed_to_double(v);
            },
            [](void *p, Head *) { static_cast<Info *>(p)->data["gone"] = true; },
            [](void *p, Head *, const char *v) { static_cast<Info *>(p)->data["make"] = v; },
            [](void *p, Head *, const char *v) { static_cast<Info *>(p)->data["model"] = v; },
            [](void *p, Head *, const char *v) { static_cast<Info *>(p)->data["serial"] = v; },
            [](void *p, Head *, uint32_t v) { static_cast<Info *>(p)->data["adaptive_sync"] = bool(v); }};
        static const zwlr_output_manager_v1_listener events{
            [](void *p, Manager *, Head *h) {
                auto self = static_cast<DisplayConnection *>(p);
                zwlr_output_head_v1_add_listener(h, &details, &self->heads[h]);
            },
            [](void *p, Manager *, uint32_t serial) {
                auto self = static_cast<DisplayConnection *>(p);
                self->serial = serial;
                self->ready = true;
            },
            [](void *p, Manager *) { static_cast<DisplayConnection *>(p)->stale = true; }};
        zwlr_output_manager_v1_add_listener(manager, &events, this);
    }
    A read() {
        open();
        if (!ready || stale)
            throw S("Wayland output management is unavailable.");
        A result;
        for (auto &[head, info] : heads) {
            if (info.data["gone"].toBool())
                continue;
            A modes;
            for (auto it = info.modes.cbegin(); it != info.modes.cend(); ++it) {
                auto m = it.value();
                if (m["gone"].toBool())
                    continue;
                m["current"] = it.key() == info.current;
                modes.append(m);
            }
            info.data["modes"] = modes;
            info.data["adaptive_control"] = zwlr_output_head_v1_get_version(head) >= 4;
            info.data["hdr_monitor"] = monitorHdr(info.data["name"].toString());
            info.data["hdr_output"] = false;
            result.append(info.data);
        }
        return result;
    }
    ~DisplayConnection() {
        for (auto &[head, info] : heads) {
            for (auto m : info.modes.keys())
                zwlr_output_mode_v1_destroy(m);
            zwlr_output_head_v1_destroy(head);
        }
        if (manager)
            zwlr_output_manager_v1_destroy(manager);
    }
};
