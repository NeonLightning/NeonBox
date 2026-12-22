// Theme bundles contain only data. Widget engines and fonts are supplied by the destination.
static bool writeBundle(S dir, S title, J config) {
    auto prefs = qtPrefs(config);
    auto gtk = gtkName(config);
    auto style = prefs["style"].toString("Fusion");
    auto colors = prefs["colors"].toString("gtk");
    if (!safe(title) || !safe(gtk) || !safe(style))
        return false;
    auto from = gtkDir(gtk);
    if (!from.isEmpty()) {
        for (auto part : words("gtk-3.0 gtk-4.0 neonbox-editor.json assets"))
            if (QFile::exists(from + "/" + part) && !copyTree(from + "/" + part, dir + "/gtk/" + part))
                return false;
    }
    if (style.startsWith("kv:")) {
        S name = style.mid(3);
        if (!safe(name))
            return false;
        for (auto path : L{NeonPaths::config() + "/Kvantum/", dataDir() + "Kvantum/", "/usr/share/Kvantum/"}) {
            if (!QFile::exists(path + name + "/" + name + ".kvconfig"))
                continue;
            if (!copyTree(path + name, dir + "/kv"))
                return false;
            break;
        }
        if (!QFileInfo(dir + "/kv").isDir())
            return false;
    }
    if (colors != "gtk" && colors != "fluxbox") {
        if (!palettes().contains(colors) ||
            !writeFile(dir + "/palette.conf", paletteBytes(scheme(colors, config))))
            return false;
        colors = "embedded";
    }
    J manifest{{"format", "NeonBox-theme-1"},
               {"name", title},
               {"gtk", gtk},
               {"style", style},
               {"colors", colors},
               {"layout", A::fromStringList(list(config["layout"], layoutDefault()))}};
    return writeFile(dir + "/bundle.json", QJsonDocument(manifest).toJson());
}
static S readBundle(S archive, S title, bool activate) {
    QTemporaryDir dir;
    if (!dir.isValid() || !unpack(archive, dir.path()))
        throw S("Cannot read this theme bundle.");
    J meta = QJsonDocument::fromJson(readFile(dir.filePath("bundle.json"))).object();
    if (title.isEmpty())
        title = meta["name"].toString();
    auto gtk = meta["gtk"].toString(), colors = meta["colors"].toString(), style = meta["style"].toString();
    if (!safe(title) || !safe(gtk) || !safe(style) || meta["format"] != "NeonBox-theme-1" ||
        Theme(dir.filePath("desktop")).keys.isEmpty())
        throw S("Invalid NeonBox theme bundle.");
    L layout = list(meta["layout"]);
    QSet<S> seen;
    for (const auto &k : layout) {
        if ((k != "title" && !buttons().contains(k)) || seen.contains(k))
            throw S("Invalid title bar layout.");
        seen.insert(k);
    }
    InstallBatch batch;
    S key = styleRoot() + title;
    batch.add(dir.filePath("desktop"), key);
    if (QFile::exists(dir.filePath("gtk/gtk-3.0/gtk.css")) ||
        QFile::exists(dir.filePath("gtk/gtk-4.0/gtk.css"))) {
        if (gtkThemes().contains(title))
            throw S("GTK theme already exists. Choose another bundle name.");
        batch.add(dir.filePath("gtk"), dataDir() + "themes/" + title);
        gtk = title;
    } else if (!gtkThemes().contains(gtk))
        throw S("Missing GTK theme: ") + gtk;
    if (style.startsWith("kv:")) {
        auto old = style.mid(3);
        if (!safe(old))
            throw S("Invalid Kvantum name.");
        for (auto ext : L{".kvconfig", ".svg"}) {
            auto path = dir.filePath("kv/" + old + ext);
            if (!QFileInfo(path).isFile() ||
                (old != title && !QFile::rename(path, dir.filePath("kv/" + title + ext))))
                throw S("Incomplete Kvantum theme.");
        }
        batch.add(dir.filePath("kv"), NeonPaths::config() + "/Kvantum/" + title);
        style = "kv:" + title;
    }
    if (colors == "embedded") {
        auto palette = dir.filePath("palette.conf");
        if (!validPalette(palette, false))
            throw S("Invalid palette.");
        batch.add(palette, NeonPaths::config() + "/qt6ct/colors/" + title + ".conf");
        colors = "qt6ct/" + title;
    } else if (colors != "gtk" && colors != "fluxbox")
        throw S("Invalid palette selection.");
    J c = cfg();
    setMap(c, "gtkMap", key, gtk);
    setMap(c, "qtMap", key, J{{"style", style}, {"colors", colors}});
    if (activate) {
        c["style"] = key;
        c["mode"] = "theme";
        c["layout"] = meta["layout"];
        saveApplicationThemes(c, gtk, J{{"style", style}, {"colors", colors}});
    }
    if (!writeFile(root() + "settings.json", QJsonDocument(c).toJson()))
        throw S("Could not save theme associations.");
    batch.commit();
    if (activate)
        apply(c, profiles());
    notifyInstall("maker", key);
    return key;
}
