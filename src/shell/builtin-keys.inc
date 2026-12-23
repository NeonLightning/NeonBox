// Shared by the keyboard page and the compositor configuration writer.
// IDs stay stable when a label, executable path or default combination changes.
namespace {
struct DesktopKey {
    S id, label, keys, action;
    QMap<S, S> args;
    bool available;
};
QList<DesktopKey> desktopKeys(const J &c) {
    QList<DesktopKey> items;
    auto add = [&](S id, S label, S keys, S action, QMap<S, S> args = {}, bool available = true) {
        items.append(DesktopKey{id, label, keys, action, args, available});
    };
    auto launch = [&](S id, S label, S keys, S command, bool available = true) {
        add(id, label, keys, "Execute", {{"command", quoted(exe()) + " " + command}}, available);
    };
    launch("settings", "Settings", "Super space", "settings");
    launch("run", "Run command", "Alt F2", "run");
    launch("files", "File manager", "Super e", "open");
    launch("terminal", "Terminal", "Super Return", "terminal");
    add("launcher", "External launcher (bemenu-run)", "Alt F3", "Execute", {{"command", "bemenu-run"}});
    launch("lock", "Lock screen", "Super l", "lock", !Auth::locker().isEmpty());
    launch("clipboard", "Clipboard", "Super v", "clipboard", c.value("clipShortcut").toBool(true));
    launch("magnify", "Magnifier", "Super Alt m", "magnify");
    launch("print", "Screenshot", "Print", "screenshot");
    launch("printSuper", "Screenshot (alternate)", "Super Print", "screenshot");
    launch("snip", "Screenshot (third shortcut)", "Super Shift s", "screenshot");
    add("root", "Root menu", "", "ShowMenu", {{"menu", "root-menu"}});
    add("windowMenu", "Window menu", "Alt space", "ShowMenu", {{"menu", "client-menu"}, {"atCursor", "no"}});
    add("next", "Next window", "Alt Tab", "NextWindow");
    add("previous", "Previous window", "Alt Shift Tab", "PreviousWindow");
    add("close", "Close window", "Alt F4", "Close");
    add("maximize", "Toggle maximize", "Super a", "ToggleMaximize");
    launch("mark", "Mark window for grouping", "Super Alt g", "mark");
    launch("join", "Join marked group", "Super Alt j", "join");
    launch("nextTab", "Next tab", "Super Alt n", "next");
    launch("prevTab", "Previous tab", "Super Alt p", "previous");
    launch("detach", "Detach tab", "Super Alt u", "detach");
    for (S edge : words("Left Right Up Down")) {
        add("snap" + edge, "Snap " + edge.toLower(), "Super " + edge, "SnapToEdge",
            {{"direction", edge.toLower()}});
        // Leave browser and file manager history navigation with the focused application.
        add("move" + edge, "Move to edge · " + edge, edge == "Left" || edge == "Right" ? S() : "Alt " + edge,
            "MoveToEdge", {{"direction", edge.toLower()}});
    }
    int zones = c.value("zoneKeys").toBool(true) ? snapZones(c).size() : 0;
    for (int i = 1; i <= 4; ++i) {
        S n = S::number(i);
        add("zone" + n, "Snap to zone " + n, "Super Control " + n, "SnapToRegion", {{"region", "zone" + n}},
            i <= zones);
    }
    for (S entry : words("RaiseVolume:louder LowerVolume:quieter Mute:mute MicMute:micmute "
                         "Play:play-pause Pause:play-pause Prev:previous Next:next Stop:stop")) {
        S id = entry.section(':', 0, 0);
        launch("media" + id, "Audio · " + titleCase(id), "XF86Audio" + id, "media " + entry.section(':', 1),
               c.value("mediaKeys").toBool(true));
    }
    for (S direction : words("Up Down"))
        add("brightness" + direction, "Brightness " + direction.toLower(), "XF86MonBrightness" + direction,
            "Execute",
            {{"command", direction == "Up" ? "brightnessctl set +10%" : "brightnessctl set 10%-"}});
    return items;
}
} // namespace

void writeDesktopKeys(QXmlStreamWriter &xml, const J &c) {
    auto overrides = c.value("desktopKeys").toObject();
    bool emitted = false;
    for (const auto &item : desktopKeys(c)) {
        auto key = chord(overrides.value(item.id).toString(item.keys));
        if (!item.available || key.isEmpty())
            continue;
        emitted = true;
        xml.writeStartElement("keybind");
        xml.writeAttribute("key", key);
        if (item.id == "print" || item.id == "printSuper" || item.id == "snip")
            xml.writeAttribute("nbshot", "yes");
        xml.writeEmptyElement("action");
        xml.writeAttribute("name", item.action);
        for (auto it = item.args.begin(); it != item.args.end(); ++it)
            xml.writeAttribute(it.key(), it.value());
        xml.writeEndElement();
    }
    if (!emitted) {
        // An empty keyboard makes labwc silently reinstate its entire default map.
        // A None entry is discarded after loading, even if every shortcut is disabled.
        xml.writeStartElement("keybind");
        xml.writeAttribute("key", "A-Left");
        xml.writeEmptyElement("action");
        xml.writeAttribute("name", "None");
        xml.writeEndElement();
    }
}

void Shortcuts::setupDefaults(QTabWidget *tabs, QVBoxLayout *p, J &config) {
    auto search = new QLineEdit;
    search->setPlaceholderText("Filter actions or keys…");
    p->addWidget(search);
    auto table = new QTableWidget;
    table->setColumnCount(3);
    table->setHorizontalHeaderLabels({"Action", "Shortcut", "Status"});
    table->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Stretch);
    table->horizontalHeader()->setSectionResizeMode(1, QHeaderView::Stretch);
    table->horizontalHeader()->setSectionResizeMode(2, QHeaderView::ResizeToContents);
    table->verticalHeader()->hide();
    table->setSelectionBehavior(QAbstractItemView::SelectRows);
    table->setSelectionMode(QAbstractItemView::SingleSelection);
    table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    p->addWidget(table, 1);
    auto overrides = config.value("desktopKeys").toObject();
    auto items = desktopKeys(config);
    for (const auto &item : items) {
        int row = table->rowCount();
        table->insertRow(row);
        table->setItem(row, 0, new QTableWidgetItem(item.label));
        table->setItem(row, 2, new QTableWidgetItem);
        auto field = new QLineEdit(overrides.value(item.id).toString(item.keys));
        field->setPlaceholderText("Unassigned");
        field->setClearButtonEnabled(true);
        field->setAccessibleName(item.label);
        field->setToolTip("Default: " + (item.keys.isEmpty() ? S("Unassigned") : item.keys));
        table->setCellWidget(row, 1, field);
        defaults[item.id] = field;
    }
    auto update = [this, table, search, &config] {
        const auto custom = parseFile(edit->toPlainText());
        auto entries = desktopKeys(config);
        QMap<S, int> used;
        for (const auto &item : entries)
            if (item.available)
                ++used[chord(defaults[item.id]->text())];
        int row = 0;
        for (const auto &item : entries) {
            S text = defaults[item.id]->text().simplified();
            S combo = chord(text);
            S status =
                text.isEmpty()          ? "Off"
                : combo.isEmpty()       ? "Invalid key"
                : !item.available       ? "Feature off"
                : used.value(combo) > 1 ? "Conflict"
                : custom.bindings.contains("///" + combo) || custom.bindings.contains("//default/" + combo)
                    ? "Overridden in Keys"
                : text == item.keys ? "Default"
                                    : "Custom";
            if (text.isEmpty()) {
                for (const auto &binding : custom.bindings) {
                    if (binding.context.isEmpty() && binding.mode.isEmpty() &&
                        binding.action == item.action && binding.args == item.args) {
                        status = "Assigned in Keys";
                        break;
                    }
                }
            }
            table->item(row, 2)->setText(status);
            table->setRowHidden(
                row, !(item.label + " " + text + " " + status).contains(search->text(), Qt::CaseInsensitive));
            ++row;
        }
    };
    for (auto field : defaults)
        QObject::connect(field, &QLineEdit::textChanged, table, [=] {
            if (search->text().isEmpty() || !field->hasFocus())
                update();
        });
    for (auto field : defaults)
        QObject::connect(field, &QLineEdit::editingFinished, table, update);
    QObject::connect(search, &QLineEdit::textChanged, table, update);
    QObject::connect(edit, &QPlainTextEdit::textChanged, table, update);
    QObject::connect(tabs, &QTabWidget::currentChanged, table, [=] {
        if (tabs->currentWidget() == p->parentWidget())
            update();
    });
    auto row = line(p);
    push(row, "Restore selected", [=] {
        int i = table->currentRow();
        if (i >= 0 && !table->isRowHidden(i))
            defaults[items[i].id]->setText(items[i].keys);
    });
    push(row, "Restore all built-ins", [=] {
        if (confirm(table, "Restore all built-in shortcuts? Custom entries in Keys will be kept.")) {
            for (const auto &item : items) {
                QSignalBlocker block(defaults[item.id]);
                defaults[item.id]->setText(item.keys);
            }
            update();
        }
    });
    row->addStretch();
    auto help = new QLabel("Enter a combination like Super F2 or Alt Shift Left. Clear the field to disable. "
                           "Custom entries in Keys take priority.");
    help->setWordWrap(true);
    p->addWidget(help);
    update();
}

bool Shortcuts::saveDefaults(J &config) {
    J overrides = config.value("desktopKeys").toObject();
    QMap<S, S> used;
    for (const auto &item : desktopKeys(config)) {
        auto field = defaults.value(item.id);
        S text = field->text().simplified(), combo = chord(text);
        if (!text.isEmpty() && combo.isEmpty()) {
            warn(edit, "Invalid shortcut for " + item.label + ": " + text);
            return false;
        }
        if (!combo.isEmpty() && item.available) {
            if (used.contains(combo)) {
                warn(edit, "Choose different shortcuts for " + used[combo] + " and " + item.label + ".");
                return false;
            }
            used[combo] = item.label;
        }
        if (text == item.keys)
            overrides.remove(item.id);
        else
            overrides[item.id] = text;
    }
    config["desktopKeys"] = overrides;
    return true;
}
