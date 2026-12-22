void configureOutputs(const Outputs &target, const Outputs &before, bool test = false) {
    if (!activeCount(target))
        throw S("Keep at least one display enabled.");
    DisplayConnection link;
    auto current = parseHeads(link.read());
    if (current != before || current.size() != target.size())
        throw S("Displays changed. Refresh the layout and try again.");
    auto config = zwlr_output_manager_v1_create_configuration(link.manager, link.serial);
    using Config = DisplayConnection::Config;
    using Link = DisplayConnection;
    static const zwlr_output_configuration_v1_listener events{
        [](void *p, Config *) {
            auto l = static_cast<Link *>(p);
            l->finished = l->accepted = true;
        },
        [](void *p, Config *) { static_cast<Link *>(p)->finished = true; },
        [](void *p, Config *) { static_cast<Link *>(p)->finished = true; }};
    zwlr_output_configuration_v1_add_listener(config, &events, &link);
    QList<zwlr_output_configuration_head_v1 *> settings;
    auto cleanup = qScopeGuard([&] {
        for (auto h : settings)
            zwlr_output_configuration_head_v1_destroy(h);
        zwlr_output_configuration_v1_destroy(config);
    });
    for (auto &[head, info] : link.heads) {
        if (info.data["gone"].toBool())
            continue;
        auto it = std::find_if(target.cbegin(), target.cend(),
                               [&](const Output &o) { return o.name == info.data["name"].toString(); });
        if (it == target.cend())
            throw S("Monitor disconnected.");
        const auto &o = *it;
        if (!o.enabled) {
            zwlr_output_configuration_v1_disable_head(config, head);
            continue;
        }
        auto h = zwlr_output_configuration_v1_enable_head(config, head);
        settings << h;
        if (!info.modes.isEmpty() && !o.mode.size.isEmpty()) {
            auto mode = info.modes.cbegin();
            for (; mode != info.modes.cend(); ++mode) {
                auto m = mode.value();
                if (!m["gone"].toBool() && QSize(m["width"].toInt(), m["height"].toInt()) == o.mode.size &&
                    (!o.mode.refresh || qRound(1000 * m["refresh"].toDouble()) == o.mode.refresh))
                    break;
            }
            if (mode == info.modes.cend())
                throw S("Display mode no longer available.");
            zwlr_output_configuration_head_v1_set_mode(h, mode.key());
        }
        zwlr_output_configuration_head_v1_set_position(h, o.box.x(), o.box.y());
        int transform = transforms.indexOf(o.transform);
        if (transform < 0 || o.scale < .1 || o.scale > 16)
            throw S("Invalid rotation or scale.");
        zwlr_output_configuration_head_v1_set_transform(h, transform);
        zwlr_output_configuration_head_v1_set_scale(h, wl_fixed_from_double(o.scale));
        if (o.adaptive != info.data["adaptive_sync"].toBool()) {
            if (zwlr_output_configuration_head_v1_get_version(h) < 4)
                throw S("Adaptive sync is unavailable.");
            zwlr_output_configuration_head_v1_set_adaptive_sync(h, o.adaptive);
        }
    }
    if (test)
        zwlr_output_configuration_v1_test(config);
    else
        zwlr_output_configuration_v1_apply(config);
    link.receiveUntil(link.finished);
    if (!link.accepted)
        throw S("The compositor rejected this arrangement.");
}
