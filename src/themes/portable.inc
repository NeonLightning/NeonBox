struct BackupOptions {
    bool themes = false, wallpapers = false, sessions = false;
    bool portable() const { return themes || wallpapers || sessions; }
};
static QMap<S, S> themeLocations() {
    return {{"flux", home() + "/.fluxbox/styles"},  {"openbox", dataDir() + "neonbox/openbox"},
            {"themes", dataDir() + "themes"},       {"legacy", home() + "/.themes"},
            {"kde", dataDir() + "color-schemes"},   {"qt", NeonPaths::config() + "/qt6ct/colors"},
            {"colors", dataDir() + "qt6ct/colors"}, {"kv", NeonPaths::config() + "/Kvantum"},
            {"kvdata", dataDir() + "Kvantum"}};
}
static bool themeEntry(S kind, QFileInfo info) {
    if (!safe(info.fileName()) || info.isSymLink())
        return false;
    if (kind == "kde")
        return info.isFile() && info.suffix() == "colors";
    if (kind == "qt" || kind == "colors")
        return info.isFile() && info.suffix() == "conf";
    if (kind == "flux")
        return info.isFile() || info.isDir();
    if (!info.isDir())
        return false;
    if (kind.startsWith("kv"))
        return QFile::exists(info.filePath() + "/" + info.fileName() + ".kvconfig");
    if (kind == "themes" && info.fileName() == "NeonBox")
        return false; // generated compositor data
    for (S f : words("gtk-3.0/gtk.css gtk-4.0/gtk.css openbox-3/themerc"))
        if (QFile::exists(info.filePath() + "/" + f))
            return true;
    return false;
}
static const S sessionFolder = "/neonbox/";
static void mapBackgrounds(J &settings, std::function<J(J)> convert) {
    if (settings.contains("wallpaper") && !settings.contains("background"))
        settings["background"] = J{{"kind", "image"}, {"path", settings["wallpaper"]}};
    if (settings.contains("background")) {
        settings["background"] = convert(settings.value("background").toObject());
        settings.remove("wallpaper");
    }
    if (settings.contains("backgrounds")) {
        auto monitors = settings["backgrounds"].toObject();
        for (auto name : monitors.keys())
            monitors[name] = convert(monitors.value(name).toObject());
        settings["backgrounds"] = monitors;
    }
}
static bool stagePortable(const QTemporaryDir &stage, BackupOptions options) {
    S path = stage.filePath("config/settings.json");
    auto doc = QJsonDocument::fromJson(readFile(path));
    if (!doc.isObject())
        return false;
    auto settings = doc.object();
    J meta{{"home", home()},
           {"base", assetRoot()},
           {"data", NeonPaths::data()},
           {"config", NeonPaths::config()},
           {"themes", options.themes},
           {"sessions", options.sessions},
           {"wallpapers", options.wallpapers}};
    int count = 0;
    qint64 bytes = 0;
    // Bound staging before copying any large collection from a mounted drive.
    auto add = [&](QFileInfo file, S name) {
        if (!file.isFile() || file.isSymLink() || file.size() > 128LL * 1024 * 1024 || ++count > 20000 ||
            (bytes += file.size()) > 2LL * 1024 * 1024 * 1024 ||
            !QDir().mkpath(QFileInfo(name).absolutePath()) || !QFile::copy(file.filePath(), name))
            throw S("Cannot include ") + file.filePath() +
                ". Check available space and the portable backup limits.";
    };
    if (options.themes) {
        auto locations = themeLocations();
        for (auto [kind, dir] : locations.asKeyValueRange()) {
            for (auto entry :
                 QDir(dir).entryInfoList(QDir::AllEntries | QDir::NoDotAndDotDot | QDir::NoSymLinks)) {
                if (!themeEntry(kind, entry))
                    continue;
                S dest = stage.filePath("library/" + kind + "/");
                if (entry.isFile())
                    add(entry, dest + entry.fileName());
                else {
                    QDirIterator it(entry.filePath(), QDir::Files | QDir::NoSymLinks,
                                    QDirIterator::Subdirectories);
                    while (it.hasNext()) {
                        auto file = it.nextFileInfo();
                        add(file, dest + QDir(dir).relativeFilePath(file.filePath()));
                    }
                }
            }
        }
    }
    if (options.sessions)
        for (auto name : words("saved.json previous.json")) {
            auto file = NeonPaths::state() + sessionFolder + name;
            if (QFile::exists(file))
                add(QFileInfo(file), stage.filePath("sessions/" + name));
        }
    if (options.wallpapers) {
        QMap<S, S> copied;
        auto formats = QImageReader::supportedImageFormats();
        auto collect = [&](S original, bool folder, bool recursive) -> S {
            S key = (folder ? (recursive ? "recursive/" : "folder/") : "image/") + original;
            if (copied.contains(key))
                return copied.value(key);
            if (!QDir::isAbsolutePath(original))
                throw S("Missing wallpaper path.");
            S target = S::number(copied.size());
            auto dest = stage.filePath("pictures/" + target);
            if (folder) {
                QDirIterator it(original, QDir::Files | QDir::NoSymLinks,
                                recursive ? QDirIterator::Subdirectories : QDirIterator::NoIteratorFlags);
                int before = count;
                while (it.hasNext()) {
                    auto file = it.nextFileInfo();
                    if (!formats.contains(file.suffix().toLower().toLatin1()))
                        continue;
                    add(file, dest + "/" + QDir(original).relativeFilePath(file.filePath()));
                }
                if (count == before)
                    throw S("No wallpaper files found in ") + original;
            } else {
                QFileInfo file(original);
                target += "/" + file.fileName();
                add(file, stage.filePath("pictures/" + target));
            }
            return copied[key] = "neonbox-pictures/" + target;
        };
        mapBackgrounds(settings, [&](J wall) {
            if (wall["kind"] == "image")
                wall["path"] = collect(wall.value("path").toString(), false, false);
            else if (wall["kind"] == "random") {
                A folders;
                for (auto f : list(wall["folders"]))
                    folders.append(collect(f, true, wall["recursive"].toBool()));
                wall["folders"] = folders;
            }
            return wall;
        });
    }
    return writeFile(path, QJsonDocument(settings).toJson()) &&
           writeFile(stage.filePath("portable.json"), QJsonDocument(meta).toJson());
}
static void restorePortable(const QTemporaryDir &stage, InstallBatch &batch) {
    auto meta = QJsonDocument::fromJson(readFile(stage.filePath("portable.json"))).object();
    auto oldHome = meta["home"].toString(), oldBase = meta["base"].toString();
    if (!QDir::isAbsolutePath(oldHome) || !QDir::isAbsolutePath(oldBase))
        throw S("Invalid portable backup.");
    auto path = stage.filePath("config/settings.json");
    auto settings = QJsonDocument::fromJson(readFile(path)).object();
    auto relocate = [&](S key) {
        if (key.startsWith(oldBase + "/styles/"))
            return assetRoot() + key.mid(oldBase.size());
        // Backups made before XDG support used the default directories.
        auto data = meta["data"].toString(oldHome + "/.local/share");
        auto config = meta["config"].toString(oldHome + "/.config");
        if (data.startsWith('/') && key.startsWith(data + "/"))
            return NeonPaths::data() + key.mid(data.size());
        if (config.startsWith('/') && key.startsWith(config + "/"))
            return NeonPaths::config() + key.mid(config.size());
        if (key.startsWith(oldHome + "/"))
            return home() + key.mid(oldHome.size());
        return key;
    };
    if (settings.contains("style"))
        settings["style"] = relocate(settings.value("style").toString());
    for (auto field : words("opacity qtMap gtkMap")) {
        auto entries = settings.value(field).toObject();
        if (entries.isEmpty())
            continue;
        J adjusted;
        for (auto k : entries.keys())
            adjusted[relocate(k)] = entries.value(k);
        settings[field] = adjusted;
    }
    if (meta["wallpapers"].toBool()) {
        auto destination = dataDir() + "neonbox/wallpapers/" + uid();
        auto src = stage.filePath("pictures");
        auto locate = [&](S ref, bool folder) {
            const S prefix = "neonbox-pictures/";
            auto relative = ref.mid(prefix.size());
            auto file = QFileInfo(src + "/" + relative);
            if (!ref.startsWith(prefix) || relative.isEmpty() || relative.startsWith('/') ||
                relative.split('/').contains("..") || (folder ? !file.isDir() : !file.isFile()))
                throw S("Incomplete wallpaper backup.");
            return destination + "/" + relative;
        };
        mapBackgrounds(settings, [&](J wall) {
            if (wall["kind"] == "image")
                wall["path"] = locate(wall.value("path").toString(), false);
            else if (wall["kind"] == "random") {
                A folders;
                for (auto f : list(wall["folders"]))
                    folders.append(locate(f, true));
                wall["folders"] = folders;
            }
            return wall;
        });
        if (QFileInfo(src).isDir())
            batch.add(src, destination);
    }
    if (meta["themes"].toBool()) {
        auto locations = themeLocations();
        for (auto [kind, dir] : locations.asKeyValueRange()) {
            auto source = QDir(stage.filePath("library/" + kind));
            for (auto entry : source.entryInfoList(QDir::AllEntries | QDir::NoDotAndDotDot)) {
                if (!themeEntry(kind, entry))
                    throw S("Invalid theme in backup: ") + entry.fileName();
                batch.add(entry.filePath(), dir + "/" + entry.fileName(), true);
            }
        }
    }
    if (meta["sessions"].toBool())
        for (auto name : words("saved.json previous.json")) {
            auto file = stage.filePath("sessions/" + name);
            if (!QFile::exists(file))
                continue;
            auto doc = QJsonDocument::fromJson(readFile(file));
            if (!doc.isArray() && !doc.object().value("apps").isArray())
                throw S("Invalid saved session.");
            batch.add(file, NeonPaths::state() + sessionFolder + name, true);
            // The live panel continues recording previous.json until logout.
            if (name == "previous.json" && settings["sessionRestore"] == "previous")
                batch.add(file, NeonPaths::state() + sessionFolder + "restore-once.json", true);
        }
    if (!writeFile(path, QJsonDocument(settings).toJson()))
        throw S("Cannot restore theme and wallpaper paths.");
}
