static const QRegularExpression edgePlacement(
    "^(?:(top|bottom)(left|center|right)|(left|right)(top|center|bottom))$");

// A Fluxbox screen owns one toolbar. NeonBox also accepts toolbar2, toolbar3, ...
static int toolbarResource(const S &key, const S &value) {
    static const QRegularExpression re(R"(^toolbar([1-9][0-9]*)?\.([a-z]+)$)");
    auto m = re.match(key);
    if (!m.hasMatch())
        return 2;
    int index = m.captured(1).isEmpty() ? 0 : m.captured(1).toInt() - 1;
    // Avoid resetting unreadable or malformed user profiles to the defaults.
    const S path = root() + "panels.json";
    const S source = QFileInfo::exists(path) ? path : assetRoot() + "/panels.json";
    auto bars = QJsonDocument::fromJson(readFile(source)).array();
    if (index < 0 || index >= bars.size() || !bars[index].isObject())
        return 2;
    auto bar = bars[index].toObject();
    auto property = m.captured(2);
    bool ok = false;
    int n = value.toInt(&ok);
    if (property == "widthpercent" && ok && n >= 1 && n <= 100) {
        bar["width"] = n;
        bar["unit"] = "%";
    } else if (property == "height" && ok && n >= 0 && n <= 150)
        bar["height"] = n;
    else if (property == "placement") {
        auto pos = edgePlacement.match(value);
        if (!pos.hasMatch())
            return 2;
        bar["edge"] = pos.captured(1) + pos.captured(3);
        auto side = pos.captured(2) + pos.captured(4);
        bar["align"] = side == "top" ? S("left") : side == "bottom" ? S("right") : side;
    } else if ((property == "visible" || property == "autohide") &&
               words("true false yes no 0 1").contains(value))
        bar[property == "visible" ? "enabled" : "autoHide"] = words("true yes 1").contains(value);
    else
        return 2;
    bars[index] = bar;
    if (!writeFile(path, QJsonDocument(bars).toJson()))
        return 1;
    return writeFile(root() + "refresh", uid().toUtf8()) ? 0 : 1;
}

// Commands that update the desktop configuration run outside the compositor.
static int fluxCommand(L args) {
    S cmd = args.value(0).toLower(), arg = args.mid(1).join(' ').trimmed();
    auto config = cfg();
    bool style = cmd == "setstyle" || cmd == "reloadstyle";
    if (cmd == "commanddialog") {
        while (true) {
            bool ok = false;
            arg = QInputDialog::getText(nullptr, "NeonBox command", "Fluxbox command", QLineEdit::Normal, arg,
                                        &ok)
                      .trimmed();
            if (!ok)
                return 0;
            QByteArray xml;
            QXmlStreamWriter writer(&xml);
            if (writeFluxMenuAction(writer, "Command", arg) && xml.size() < 65536) {
                fwrite(xml.constData(), 1, xml.size(), stdout);
                return 0;
            }
            warn(nullptr, "Enter a supported Fluxbox command and its arguments.");
        }
    }
    if (cmd == "bindkey") {
        if (!validShortcut(arg))
            return 2;
        auto path = root() + "keys";
        if (!writeFile(path, readFile(path) + "\n" + arg.toUtf8() + "\n"))
            return 1;
        generate(config);
        reload();
        return 0;
    }
    if (cmd == "setresourcevaluedialog" || cmd == "setresourcevalue") {
        if (cmd.endsWith("dialog")) {
            bool ok = false;
            arg = QInputDialog::getText(nullptr, "Change resource", "Resource and value", QLineEdit::Normal,
                                        "session.screen0.workspacewarping true", &ok)
                      .trimmed();
            if (!ok)
                return 0;
            config = cfg();
        }
        arg = arg.simplified();
        auto key = arg.section(' ', 0, 0).toLower();
        if (key.endsWith(':'))
            key.chop(1);
        if (key.startsWith("session.screen0."))
            key = key.mid(16);
        auto value = arg.section(' ', 1).trimmed().toLower();
        if (key.startsWith("toolbar"))
            return toolbarResource(key, value);
        bool flag = words("true yes 1").contains(value), number = false;
        int n = value.toInt(&number);
        if (words("true false yes no 0 1").contains(value) &&
            words("workspacewarping autoraise opaquemove tabs.intitlebar").contains(key)) {
            if (key == "workspacewarping")
                config["warp"] = flag;
            if (key == "autoraise")
                config["AutoRaise"] = flag ? "true" : "false";
            if (key == "opaquemove")
                config["outline"] = !flag;
            if (key == "tabs.intitlebar") {
                auto current = config["tabMode"].toString("embedded");
                if (current != "embedded")
                    config["externalTabMode"] = current;
                config["tabMode"] = flag ? S("embedded") : config["externalTabMode"].toString("above");
            }
        } else if (key == "tab.placement") {
            auto match = edgePlacement.match(value);
            if (!match.hasMatch())
                return 2;
            const auto edge = match.captured(1) + match.captured(3);
            const auto align = match.captured(2) + match.captured(4);
            const S mode = edge == "top" ? S("above") : edge == "bottom" ? S("below") : edge;
            config["externalTabMode"] = mode;
            if (config["tabMode"].toString("embedded") != "embedded")
                config["tabMode"] = mode;
            config["tabAlign"] = align == "center" ? 1 : align == "right" || align == "bottom" ? 2 : 0;
        } else if (key == "focusmodel" && words("clicktofocus mousefocus sloppyfocus strictmousefocus").contains(value))
            config["FocusPolicy"] = value == "clicktofocus" ? "ClickToFocus"
                                    : value == "strictmousefocus" ? "StrictMouseFocus"
                                                                   : "FocusUnderMouse";
        else if (key == "tab.width" && number && n >= 0 && n <= 2048)
            config["tabLength"] = n;
        else if (key == "edgeresistancethreshold" && number && n >= 0 && n <= 500)
            config["WindowSnapZone"] = S::number(n);
        else if (key == "workspaces" && number && n >= 1 && n <= 256) {
            L desks = list(config["desktops"], {"Workspace 1", "Workspace 2", "Workspace 3", "Workspace 4"});
            while (desks.size() < n)
                desks << "Workspace " + S::number(desks.size() + 1);
            config["desktops"] = A::fromStringList(desks.mid(0, n));
        } else {
            if (cmd.endsWith("dialog"))
                warn(nullptr, "Unsupported resource or value.");
            return 2;
        }
    } else if (style) {
        if (cmd == "setstyle") {
            if (arg.startsWith("~/"))
                arg = home() + arg.mid(1);
            if (!QFileInfo(pathFor(arg)).isFile())
                return 2;
            config["style"] = arg;
        }
    } else {
        L names = list(config["desktops"], {"Workspace 1", "Workspace 2", "Workspace 3", "Workspace 4"});
        if (cmd == "addworkspace") {
            if (names.size() >= 256)
                return 2;
            names << "Workspace " + S::number(names.size() + 1);
        } else if (cmd == "removelastworkspace") {
            if (names.size() < 2)
                return 2;
            names.removeLast();
        } else if (cmd == "setworkspacename" || cmd == "setworkspacenamedialog") {
            int active = -1;
            for (auto line : windowSnapshot().split('\n')) {
                if (!line.startsWith("D "))
                    continue;
                ++active;
                if (line.startsWith("D 1 "))
                    break;
            }
            if (active < 0 || active >= names.size())
                return 2;
            if (cmd == "setworkspacenamedialog") {
                bool ok = false;
                arg = QInputDialog::getText(nullptr, "Rename workspace", "Name", QLineEdit::Normal,
                                            names[active], &ok)
                          .trimmed();
                if (!ok)
                    return 0;
                if (cfg() != config)
                    return warn(nullptr, "Settings changed. Please reopen the dialog."), 1;
            }
            if (arg.isEmpty() || arg.size() > 128)
                return 2;
            names[active] = arg;
        } else
            return 2;
        config["desktops"] = A::fromStringList(names);
    }
    if (!writeFile(root() + "settings.json", QJsonDocument(config).toJson()))
        return 1;
    generate(config);
    if (style)
        appearance(config);
    reload();
    return 0;
}
