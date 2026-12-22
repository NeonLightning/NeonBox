// Read XDG menus directly. Keep internal menu names until after merging,
// allocation and layout. Localized directory labels are presentation only.
#include <optional>
#include <QXmlStreamReader>
namespace Xdg {
struct Element {
    S tag, text, type;
    QList<Element> children;
    bool flatten = false, alias = false;
    int limit = 4;

    S value(const S &key) const {
        for (auto it = children.crbegin(); it != children.crend(); ++it)
            if (it->tag == key)
                return it->text;
        return {};
    }
    int folder(const S &name) const {
        for (int i = 0; i < children.size(); ++i)
            if (children[i].tag == "Menu" && children[i].value("Name") == name)
                return i;
        return -1;
    }
    void append(const Element &item) {
        if (item.tag == "Menu") {
            int index = folder(item.value("Name"));
            if (index >= 0) {
                for (const auto &child : item.children)
                    children[index].append(child);
                return;
            }
        }
        children.append(item);
    }
    void moves() {
        QList<Element> pending;
        for (auto &child : children) {
            if (child.tag == "Menu")
                child.moves();
            else if (child.tag == "Move")
                pending.append(child);
        }
        for (const auto &move : pending) {
            auto old = move.value("Old").split('/', Qt::SkipEmptyParts);
            auto dest = move.value("New").split('/', Qt::SkipEmptyParts);
            if (old.isEmpty() || dest.isEmpty() || dest.mid(0, old.size()) == old || dest.size() > 48)
                continue;
            Element *parent = this;
            auto last = old.takeLast();
            for (auto &part : old) {
                int index = parent->folder(part);
                if (index < 0) {
                    parent = nullptr;
                    break;
                }
                parent = &parent->children[index];
            }
            if (!parent || parent->folder(last) < 0)
                continue;
            auto moved = parent->children.takeAt(parent->folder(last));
            parent = this;
            for (auto &part : dest) {
                int index = parent->folder(part);
                if (index < 0) {
                    index = parent->children.size();
                    Element dir{"Menu"};
                    dir.append({"Name", part});
                    parent->append(dir);
                }
                parent = &parent->children[index];
            }
            for (const auto &item : std::as_const(moved.children))
                if (item.tag != "Name" && item.tag != "Move")
                    parent->append(item);
        }
    }
};

struct Reader {
    L roots = QStandardPaths::standardLocations(QStandardPaths::GenericConfigLocation);
    L data = QStandardPaths::standardLocations(QStandardPaths::GenericDataLocation);
    QSet<S> loaded;
    int budget = 50000;

    Element parse(QXmlStreamReader &xml, const QFileInfo &source, int depth) {
        Element result{xml.name().toString(), {}, xml.attributes().value("type").toString()};
        result.flatten = xml.attributes().value("inline").toString() == "true";
        result.alias = xml.attributes().value("inline_alias").toString() == "true";
        if (xml.attributes().hasAttribute("inline_limit"))
            result.limit = xml.attributes().value("inline_limit").toInt();
        if (depth > 64 || --budget < 0) {
            xml.raiseError("Menu exceeds size or depth limit");
            return {};
        }
        while (!xml.atEnd()) {
            xml.readNext();
            if (xml.isEndElement())
                break;
            if (xml.isCharacters())
                result.text += xml.text();
            if (!xml.isStartElement())
                continue;
            auto child = parse(xml, source, depth + 1);
            if (child.tag == "MergeFile" || child.tag == "MergeDir" || child.tag == "DefaultMergeDirs") {
                L files;
                auto path = source.dir().absoluteFilePath(child.text);
                if (child.tag == "MergeFile") {
                    if (child.type == "parent") {
                        bool below = false;
                        for (auto &root : std::as_const(roots)) {
                            auto candidate = root + "/menus/" + source.fileName();
                            if (below && QFileInfo::exists(candidate)) {
                                files << candidate;
                                break;
                            }
                            below |= QFileInfo(candidate) == source;
                        }
                    } else
                        files << path;
                } else {
                    L dirs;
                    if (child.tag == "MergeDir")
                        dirs << path;
                    else {
                        auto stem = source.completeBaseName();
                        if (stem.endsWith("-applications"))
                            stem = "applications";
                        for (auto &root : std::as_const(roots))
                            dirs.prepend(root + "/menus/" + stem + "-merged");
                    }
                    for (const auto &dir : std::as_const(dirs))
                        for (auto file : QDir(dir).entryList({"*.menu"}, QDir::Files, QDir::Name))
                            files << dir + "/" + file;
                }
                for (const auto &file : std::as_const(files)) {
                    auto merged = read(file, depth + 1);
                    for (const auto &item : std::as_const(merged.children))
                        if (item.tag != "Name")
                            result.append(item);
                }
            } else if (child.tag == "DefaultDirectoryDirs") {
                for (auto it = data.crbegin(); it != data.crend(); ++it)
                    result.append({"DirectoryDir", *it + "/desktop-directories"});
            } else {
                if (child.tag == "DirectoryDir" || child.tag == "AppDir" || child.tag == "LegacyDir")
                    child.text = source.dir().absoluteFilePath(child.text);
                result.append(child);
            }
        }
        result.text = result.text.trimmed();
        return result;
    }
    Element read(S path, int depth = 0) {
        QFileInfo source(path);
        auto key = source.canonicalFilePath();
        if (key.isEmpty() || loaded.contains(key) || loaded.size() >= 512 || !source.isFile() ||
            source.size() > 4194304 || budget <= 0)
            return {};
        loaded.insert(key);
        QFile file(path);
        if (!file.open(QIODevice::ReadOnly))
            return {};
        QXmlStreamReader xml(&file);
        if (!xml.readNextStartElement() || xml.name() != QStringLiteral("Menu"))
            return {};
        auto root = parse(xml, source, depth);
        while (!xml.atEnd())
            xml.readNext();
        return xml.hasError() ? Element{} : root;
    }
};

struct Entry {
    App app;
    L tags;
    S menuId;
    bool matches(const Element &rule) const {
        if (rule.tag == "All")
            return true;
        if (rule.tag == "Filename")
            return (menuId.isEmpty() ? app.id : menuId) == rule.text;
        if (rule.tag == "Category")
            return tags.contains(rule.text);
        auto match = [&](const Element &item) { return matches(item); };
        if (rule.tag == "And")
            return std::all_of(rule.children.begin(), rule.children.end(), match);
        if (rule.tag == "Not")
            return std::none_of(rule.children.begin(), rule.children.end(), match);
        return (rule.tag == "Include" || rule.tag == "Exclude" || rule.tag == "Or") &&
               std::any_of(rule.children.begin(), rule.children.end(), match);
    }
};

// Keep a file URL for launching, while menu rules use the relative desktop ID.
static QList<Entry> appDirectory(const S &path) {
    QList<Entry> entries;
    QDir base(path);
    if (!base.exists() || base.isRoot()) return entries;
    QDirIterator scan(path, {"*.desktop"}, QDir::Files | QDir::Readable, QDirIterator::Subdirectories);
    while (scan.hasNext() && entries.size() < 10000) {
        auto file = scan.next();
        auto item = g_desktop_app_info_new_from_filename(QFile::encodeName(file));
        if (!item) continue;
        if (g_app_info_should_show(G_APP_INFO(item))) {
            auto app = info(G_APP_INFO(item));
            app.id = QUrl::fromLocalFile(file).toString(QUrl::FullyEncoded);
            entries.append({app, S(g_desktop_app_info_get_categories(item)).split(';'),
                            base.relativeFilePath(file).replace('/', '-')});
        }
        g_object_unref(item);
    }
    return entries;
}

struct Folder {
    S key, label;
    bool remainder = false, hidden = false;
    QList<Folder> folders;
    QList<App> apps;
    QList<Element> layout;
    QMap<S,S> menuIds;

    Folder(const Element &menu, QList<Entry> entries, L dirs = {}, QList<Element> inherited = {}) {
        key = label = menu.value("Name");
        L names;
        QList<Element> rules;
        for (const auto &item : menu.children) {
            if (item.tag == "AppDir" || item.tag == "LegacyDir") {
                const auto extra = appDirectory(item.text);
                for (const auto &entry : extra) {
                    entries.removeIf([&](const Entry &old) {
                        return (old.menuId.isEmpty() ? old.app.id : old.menuId) == entry.menuId;
                    });
                    entries.append(entry);
                    if (item.tag == "LegacyDir")
                        rules.append({"Include", {}, {}, {{"Filename", entry.menuId}}});
                }
            } else if (item.tag == "DirectoryDir")
                dirs.prepend(item.text);
            else if (item.tag == "Directory")
                names.prepend(item.text);
            else if (item.tag == "Deleted" || item.tag == "NotDeleted")
                hidden = item.tag == "Deleted";
            else if (item.tag == "OnlyUnallocated" || item.tag == "NotOnlyUnallocated")
                remainder = item.tag == "OnlyUnallocated";
            else if (item.tag == "DefaultLayout")
                inherited = item.children;
            else if (item.tag == "Layout")
                layout = item.children;
            else if (item.tag == "Include" || item.tag == "Exclude")
                rules << item;
        }
        if (hidden)
            return;
        bool found = false;
        for (const auto &name : std::as_const(names)) {
            for (const auto &dir : std::as_const(dirs)) {
                auto path = QFile::encodeName(dir + "/" + name);
                auto file = g_key_file_new();
                if (g_key_file_load_from_file(file, path.constData(), G_KEY_FILE_NONE, nullptr)) {
                    auto text = g_key_file_get_locale_string(file, "Desktop Entry", "Name", nullptr, nullptr);
                    if (text && *text)
                        label = QString::fromUtf8(text);
                    g_free(text);
                    hidden = g_key_file_get_boolean(file, "Desktop Entry", "Hidden", nullptr) ||
                             g_key_file_get_boolean(file, "Desktop Entry", "NoDisplay", nullptr);
                    found = true;
                }
                g_key_file_unref(file);
                if (found)
                    break;
            }
            if (found)
                break;
        }
        if (hidden)
            return;
        if (layout.isEmpty())
            layout = inherited;
        if (layout.isEmpty())
            layout = {{"Merge", {}, "menus"}, {"Merge", {}, "files"}};
        for (const auto &item : menu.children)
            if (item.tag == "Menu")
                folders.emplaceBack(item, entries, dirs, inherited);
        for (const auto &entry : entries) {
            bool included = false;
            for (const auto &rule : std::as_const(rules))
                if (entry.matches(rule))
                    included = rule.tag == "Include";
            if (included) {
                apps << entry.app;
                if (!entry.menuId.isEmpty()) menuIds[entry.app.id] = entry.menuId;
            }
        }
    }
    void allocate(QSet<S> &used, bool secondPass) {
        if (remainder == secondPass) {
            if (remainder)
                apps.removeIf([&](const App &app) { return used.contains(app.id); });
            for (const auto &app : std::as_const(apps))
                used.insert(app.id);
        }
        for (auto &folder : folders)
            folder.allocate(used, secondPass);
    }
    A render() const {
        QMap<S, J> menus, files;
        for (const auto &folder : folders) {
            auto children = folder.render();
            if (!children.isEmpty())
                menus.insert(folder.key, {{"name", folder.label}, {"children", children}});
        }
        for (const auto &app : apps)
            files.insert(menuIds.value(app.id, app.id), {{"name", app.name}, {"id", app.id}, {"icon", app.icon}});
        A result;
        bool separator = false;
        auto add = [&](const J &entry) {
            if (separator && !result.isEmpty())
                result.append(J{{"separator", true}});
            separator = false;
            result.append(entry);
        };
        for (const auto &item : layout) {
            if (item.tag == "Separator")
                separator = true;
            else if (item.tag == "Menuname" && menus.contains(item.text)) {
                auto folder = menus.take(item.text);
                auto children = folder["children"].toArray();
                if (item.flatten && (!item.limit || children.size() <= item.limit)) {
                    for (auto value : children) {
                        auto entry = value.toObject();
                        if (item.alias && children.size() == 1) entry["name"] = folder["name"];
                        add(entry);
                    }
                } else add(folder);
            }
            else if (item.tag == "Filename" && files.contains(item.text))
                add(files.take(item.text));
            else if (item.tag == "Merge") {
                QList<J> remaining;
                auto collect = [&](QMap<S, J> &items, S tag) {
                    QSet<S> reserved;
                    for (const auto &slot : layout)
                        if (slot.tag == tag)
                            reserved.insert(slot.text);
                    for (const auto &name : items.keys())
                        if (!reserved.contains(name))
                            remaining.append(items.take(name));
                };
                if (item.type == "menus" || item.type == "all")
                    collect(menus, "Menuname");
                if (item.type == "files" || item.type == "all")
                    collect(files, "Filename");
                std::stable_sort(remaining.begin(), remaining.end(), [](const J &a, const J &b) {
                    return a["name"].toString().localeAwareCompare(b["name"].toString()) < 0;
                });
                for (const auto &entry : std::as_const(remaining))
                    add(entry);
            }
        }
        return result;
    }
};
} // namespace Xdg

static std::optional<A> xdgMenu() {
    L names{qEnvironmentVariable("XDG_MENU_PREFIX") + "applications.menu", "applications.menu",
            "plasma-applications.menu", "kf5-applications.menu", "xfce-applications.menu"};
    const auto roots = QStandardPaths::standardLocations(QStandardPaths::GenericConfigLocation);
    for (const auto &dir : roots)
        names += QDir(dir + "/menus").entryList({"*-applications.menu"}, QDir::Files);
    auto overridePath = qEnvironmentVariable("NEONBOX_MENU_FILE");
    if (QDir::isAbsolutePath(overridePath)) names.prepend(overridePath);
    names.removeDuplicates();
    for (const auto &name : std::as_const(names)) {
        auto path = QDir::isAbsolutePath(name) ? name : QStandardPaths::locate(QStandardPaths::GenericConfigLocation, "menus/" + name);
        if (path.isEmpty())
            continue;
        Xdg::Reader reader;
        auto menu = reader.read(path);
        if (menu.tag.isEmpty())
            continue;
        menu.moves();
        QList<Xdg::Entry> entries;
        auto all = g_app_info_get_all();
        for (auto l = all; l; l = l->next) {
            auto a = G_APP_INFO(l->data);
            if (!G_IS_DESKTOP_APP_INFO(a) || !g_app_info_should_show(a))
                continue;
            auto app = info(a);
            if (app.id.isEmpty() || app.id.startsWith("org.neonlightning.neonbox.") ||
                app.id == "org.neonlightning.fluxpanel.desktop")
                continue;
            entries.append({app, S(g_desktop_app_info_get_categories(G_DESKTOP_APP_INFO(a))).split(';')});
        }
        g_list_free_full(all, g_object_unref);
        Xdg::Folder root(menu, entries);
        QSet<S> used;
        root.allocate(used, false);
        root.allocate(used, true);
        return root.render();
    }
    return {};
}
