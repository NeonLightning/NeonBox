#include "../common/ui.h"
#include <archive.h>
#include <archive_entry.h>
static bool safe(S name) {
    return !name.isEmpty() && name.size() < 150 && !name.startsWith('.') && !name.contains('/') &&
           !name.contains('\\') && !name.contains(QRegularExpression("[\\x00-\\x1f]"));
}
static bool copyTree(S src, S dest) {
    QFileInfo info(src);
    if (info.isSymLink())
        return false;
    if (info.isFile()) {
        QFile input(src);
        if (!input.open(QIODevice::ReadOnly))
            return false;
        auto bytes = input.readAll();
        return bytes.size() == info.size() && writeFile(dest, bytes);
    }
    if (!info.isDir() || QDir::cleanPath(dest).startsWith(info.canonicalFilePath() + "/") ||
        !QDir().mkpath(dest))
        return false;
    for (auto i : QDir(src).entryInfoList(QDir::NoDotAndDotDot | QDir::AllEntries | QDir::NoSymLinks))
        if (!copyTree(i.filePath(), dest + "/" + i.fileName()))
            return false;
    return true;
}
struct ArchiveLimits {
    bool portable;
    int count = 0;
    qint64 bytes = 0;
    bool accept(qint64 size) {
        return size >= 0 && ++count <= (portable ? 20000 : 4000) &&
               size <= (portable ? 128 : 32) * 1024LL * 1024 &&
               (bytes += size) <= (portable ? 2048 : 128) * 1024LL * 1024;
    }
};
static bool unpack(S file, S folder, bool portable = false) {
    auto a = archive_read_new();
    archive_read_support_filter_all(a);
    archive_read_support_format_zip(a);
    archive_read_support_format_tar(a);
    bool ok = archive_read_open_filename(a, file.toUtf8(), 16384) == ARCHIVE_OK;
    archive_entry *e;
    int status = 0;
    ArchiveLimits limits{portable};
    while (ok && (status = archive_read_next_header(a, &e)) == ARCHIVE_OK) {
        if (!limits.accept(archive_entry_size(e))) {
            ok = false;
            break;
        }
        S path = QDir::cleanPath(S::fromUtf8(archive_entry_pathname(e)));
        if (path.startsWith('/') || path == ".." || path.startsWith("../") || path.contains('\\')) {
            ok = false;
            break;
        }
        if (archive_entry_filetype(e) != AE_IFREG || archive_entry_hardlink(e) || archive_entry_symlink(e))
            continue;
        auto size = archive_entry_size(e);

        QByteArray bytes(size, 0);
        ok = archive_read_data(a, bytes.data(), size) == size && writeFile(folder + "/" + path, bytes);
    }
    archive_read_free(a);
    return ok && status == ARCHIVE_EOF;
}
static bool zip(S dir, S dest, bool portable = false) {
    ArchiveLimits limits{portable};
    auto a = archive_write_new();
    archive_write_set_format_zip(a);
    QSaveFile file(dest);
    if (!file.open(QIODevice::WriteOnly)) {
        archive_write_free(a);
        return false;
    }
    bool ok = archive_write_open_fd(a, file.handle()) == ARCHIVE_OK;
    QDirIterator it(dir, QDir::Files | QDir::NoSymLinks, QDirIterator::Subdirectories);
    while (ok && it.hasNext()) {
        S path = it.next();
        QFile input(path);
        if (!input.open(QIODevice::ReadOnly) || !limits.accept(input.size())) {
            ok = false;
            break;
        }
        auto bytes = input.readAll();
        if (bytes.size() != input.size()) {
            ok = false;
            break;
        }
        auto e = archive_entry_new();
        archive_entry_set_pathname(e, QDir(dir).relativeFilePath(path).toUtf8());
        archive_entry_set_size(e, bytes.size());
        archive_entry_set_filetype(e, AE_IFREG);
        archive_entry_set_perm(e, 0644);
        ok = archive_write_header(a, e) == ARCHIVE_OK &&
             archive_write_data(a, bytes.data(), bytes.size()) == bytes.size();
        archive_entry_free(e);
    }
    ok = archive_write_close(a) == ARCHIVE_OK && ok;
    archive_write_free(a);
    return ok && file.commit();
}
static bool installCopy(S source, S dest, bool replace) {
    QDir parent = QFileInfo(dest).dir();
    if (!parent.mkpath("."))
        return false;
    QTemporaryDir stage(parent.filePath(".neonbox-XXXXXX"));
    if (!stage.isValid() || !copyTree(source, stage.filePath("new")))
        return false;
    S backup = parent.filePath(".backup-" + uid());
    bool exists = QFileInfo::exists(dest);
    if (exists && (!replace || !parent.rename(dest, backup)))
        return false;
    if (parent.rename(stage.filePath("new"), dest))
        return true;
    if (exists)
        parent.rename(backup, dest);
    return false;
}
// A failed multi-file installation must not leave a partly installed theme or session.
class InstallBatch {
    QList<QPair<S, S>> installed;

  public:
    void add(S src, S dest, bool replace = false) {
        S backup;
        QFileInfo info(dest);
        if (info.isSymLink())
            throw S("Cannot replace a symbolic link: ") + dest;
        if (info.exists()) {
            if (!replace)
                throw S("Already installed. Choose a new name: ") + dest;
            backup = info.dir().filePath(".before-neonbox-" + uid() + "-" + info.fileName());
            if (!QDir().rename(dest, backup))
                throw S("Cannot preserve ") + dest;
        }
        if (!installCopy(src, dest, false)) {
            if (!backup.isEmpty())
                QDir().rename(backup, dest);
            throw S("Cannot install ") + dest;
        }
        installed.append({dest, backup});
    }
    void commit() { installed.clear(); }
    ~InstallBatch() {
        while (!installed.isEmpty()) {
            auto [path, backup] = installed.takeLast();
            if (QFileInfo(path).isDir())
                QDir(path).removeRecursively();
            else
                QFile::remove(path);
            if (!backup.isEmpty())
                QDir().rename(backup, path);
        }
    }
};
#include "portable.inc"
// Runtime state must stay with the running session. Generated files are rebuilt
// from the restored preferences. Do not follow links outside the config tree.
static const L transientFiles =
    words("panel.pid display-live.json refresh installed qemu-dual rc.xml behavior menu.xml");
static bool exportConfig(S source, S dest, BackupOptions options = {}) {
    QTemporaryDir stage;
    if (!stage.isValid() ||
        !writeFile(stage.filePath("format"), options.portable() ? "NeonBox-2" : "NeonBox-1"))
        return false;
    QDir rootDir(source);
    QDirIterator it(source, QDir::Files | QDir::NoSymLinks, QDirIterator::Subdirectories);
    int count = 1;
    qint64 total = 0;
    while (it.hasNext()) {
        auto file = it.nextFileInfo();
        S relative = rootDir.relativeFilePath(file.filePath());
        if (transientFiles.contains(relative) || file.suffix() == "zip")
            continue;
        if (++count > 4000 || file.size() > 33554432 || (total += file.size()) > 134217728)
            return false;
        QFile input(file.filePath());
        if (!input.open(QIODevice::ReadOnly))
            return false;
        auto bytes = input.readAll();
        if (bytes.size() != file.size() || !writeFile(stage.filePath("config/" + relative), bytes))
            return false;
    }
    if (!QFile::exists(stage.filePath("config/settings.json")) &&
        !writeFile(stage.filePath("config/settings.json"), "{}"))
        return false;
    if (!QFile::exists(stage.filePath("config/panels.json")) &&
        !writeFile(stage.filePath("config/panels.json"), QJsonDocument(profiles()).toJson()))
        return false;
    if (options.portable() && !stagePortable(stage, options))
        return false;
    return zip(stage.path(), dest, options.portable());
}
static S restoreConfig(S source, S target) {
    target = QDir::cleanPath(target);
    if (QFileInfo(target).isSymLink())
        throw S("Cannot replace a linked configuration directory.");
    QTemporaryDir stage(QFileInfo(target).absolutePath() + "/.neonbox-restore-XXXXXX");
    S next = stage.filePath("config");
    if (!stage.isValid() || !unpack(source, stage.path(), true))
        throw S("Cannot read the backup archive.");
    auto version = readFile(stage.filePath("format"));
    if (version != "NeonBox-1" && version != "NeonBox-2")
        throw S("Not a valid NeonBox configuration backup.");
    for (auto key : words("settings panels commands autostart display-profiles display-history")) {
        S file = next + "/" + key + ".json";
        if (key != "settings" && key != "panels" && !QFile::exists(file))
            continue;
        auto doc = QJsonDocument::fromJson(readFile(file));
        if ((key == "panels" || key == "autostart") ? !doc.isArray() : !doc.isObject())
            throw S("Invalid configuration file in backup: ") + key;
        if (key == "panels") {
            if (doc.array().isEmpty())
                throw S("Empty toolbar list.");
            for (QJsonValue item : doc.array())
                if (!item.isObject())
                    throw S("Invalid toolbar in backup.");
        }
    }
    for (auto name : transientFiles) {
        auto file = next + "/" + name;
        if (QFile::exists(file))
            throw S("Backup contains session-specific files.");
        auto old = target + "/" + name;
        if (QFileInfo(old).isFile() && !QFileInfo(old).isSymLink() && !QFile::copy(old, file))
            throw S("Cannot preserve session files.");
    }
    InstallBatch batch;
    if (version == "NeonBox-2")
        restorePortable(stage, batch);
    S previous = target + "-before-restore-" + uid();
    QDir dir;
    if (!dir.rename(target, previous))
        throw S("Cannot preserve existing configuration.");
    if (!dir.rename(next, target)) {
        if (!dir.rename(previous, target))
            throw S("Restore failed. Previous configuration is at ") + previous;
        throw S("Cannot activate backup. Original configuration restored.");
    }
    batch.commit();
    return previous;
}
void configBackup(QWidget *owner, bool restore) {
    if (!restore) {
        QDialog dlg(owner);
        dlg.setWindowTitle("Export NeonBox settings");
        QVBoxLayout box(&dlg);
        box.addWidget(new QLabel("Settings, toolbars, menus, rules and shortcuts are always included."));
        QCheckBox themes("Personal desktop, GTK, Qt and Kvantum themes"),
            pictures("Wallpaper images and pictures in selected rotation folders"),
            sessions("Saved and previous window sessions");
        for (auto w : {&themes, &pictures, &sessions})
            box.addWidget(w);
        box.addWidget(
            new QLabel("Portable backups allow up to 20,000 files, 128 MiB per file and 2 GiB total."));
        auto row = line(&box);
        row->addStretch();
        push(row, "Cancel", [&] { dlg.reject(); });
        push(row, "Choose file…", [&] { dlg.accept(); });
        if (!dlg.exec())
            return;
        BackupOptions options{themes.isChecked(), pictures.isChecked(), sessions.isChecked()};
        auto dest = QFileDialog::getSaveFileName(
            owner, "Export NeonBox settings",
            home() + "/NeonBox-" + QDate::currentDate().toString(Qt::ISODate) + ".zip", "ZIP (*.zip)");
        if (dest.isEmpty())
            return;
        try {
            if (!exportConfig(root(), dest, options))
                return warn(owner, "Could not export. Check disk space, permissions and backup size.");
        } catch (const S &error) {
            return warn(owner, error);
        }
        QMessageBox::information(owner, "NeonBox", "Saved desktop configuration to " + dest);
        return;
    }
    auto source = QFileDialog::getOpenFileName(owner, "Restore NeonBox settings", home(), "ZIP (*.zip)");
    if (source.isEmpty() ||
        !confirm(owner,
                 "Restore this configuration and discard unsaved edits? Only use a trusted backup. It can "
                 "contain startup commands and shortcuts. Included themes and sessions replace matching "
                 "names. Previous copies are kept."))
        return;
    try {
        S previous = restoreConfig(source, root());
        apply(cfg(), profiles());
        QMessageBox::information(
            owner, "NeonBox",
            "Restored desktop settings. Sign in again for login options. Previous configuration saved in " +
                previous);
        settings({"session"});
        owner->close();
    } catch (const S &error) {
        warn(owner, error);
    }
}
static S styleRoot() {
    return home() + "/.fluxbox/styles/";
}
// Only remove whole desktop styles managed by the personal style installers.
S removableStyle(S path) {
    QFileInfo file(pathFor(path));
    if (!file.isFile() || file.isSymLink() || file == QFileInfo(pathFor(currentStyle(cfg()))))
        return {};
    S target = path;
    S rootDir = home() + "/.fluxbox/styles";
    if (path.endsWith("/openbox-3/themerc")) {
        rootDir = dataDir() + "neonbox/openbox";
        target.chop(S("/openbox-3/themerc").size());
    }
    QFileInfo item(target);
    if (item.isSymLink() || item.fileName().startsWith('.') || item.absolutePath() != rootDir ||
        item.canonicalFilePath() != item.absoluteFilePath() ||
        file.canonicalFilePath() != file.absoluteFilePath())
        return {};
    return target;
}
bool trashStyle(QWidget *owner, S path) {
    S target = removableStyle(path);
    if (target.isEmpty())
        return false;
    if (QMessageBox::question(
            owner, "Delete desktop style", "Move “" + labelFor(path) + "” to the Trash?\n" + target,
            QMessageBox::Yes | QMessageBox::Cancel, QMessageBox::Cancel) != QMessageBox::Yes)
        return false;
    if (target != removableStyle(path) || !QFile::moveToTrash(target)) {
        warn(owner, "Could not move this style to the Trash. Check that it is inactive and writable.");
        return false;
    }
    save("installed", J{{"type", "removed"}, {"key", path}, {"id", uid()}});
    return true;
}
static S gtkDir(S name) {
    for (auto d : L{home() + "/.themes/", dataDir() + "themes/", "/usr/share/themes/"})
        if (QFile::exists(d + name))
            return d + name;
    return {};
}
static void notifyInstall(S type, S key) {
    save("installed", J{{"type", type}, {"key", key}, {"id", uid()}});
}
static bool validPalette(S file, bool kde) {
    if (QFileInfo(file).size() > 2097152)
        return false;
    QSettings ini(file, QSettings::IniFormat);
    if (kde) {
        for (S group : words("Window View Selection"))
            for (S role : words("BackgroundNormal ForegroundNormal")) {
                auto channels = ini.value("Colors:" + group + "/" + role).toStringList();
                if (channels.size() < 3)
                    return false;
                for (auto v : channels) {
                    bool ok;
                    int i = v.toInt(&ok);
                    if (!ok || i < 0 || i > 255)
                        return false;
                }
            }
    } else
        for (S group : words("active inactive disabled")) {
            auto row = ini.value("ColorScheme/" + group + "_colors").toStringList();
            if (row.size() != 21 && row.size() != 22)
                return false;
            for (auto value : row)
                if (!QColor(value.trimmed()).isValid())
                    return false;
        }
    return true;
}
#include "bundles.inc"
void installTheme(QWidget *w, S type) {
    QMenu menu;
    auto folder = menu.addAction("Install from folder…");
    menu.addAction("Install from file or archive…");
    auto choice = menu.exec(QCursor::pos());
    if (!choice)
        return;
    S path = choice == folder ? QFileDialog::getExistingDirectory(w) : QFileDialog::getOpenFileName(w);
    if (path.isEmpty())
        return;
    QTemporaryDir temp;
    if (!temp.isValid())
        return;
    if (path.contains(QRegularExpression("\\.(zip|tar|tar\\.gz|tgz|tar\\.xz|tar\\.bz2|obt)$",
                                         QRegularExpression::CaseInsensitiveOption))) {
        if (!unpack(path, temp.path())) {
            warn(w, "Could not read the theme archive.");
            return;
        }
        path = temp.path();
    }
    L files;
    if (QFileInfo(path).isDir()) {
        QDirIterator it(path, QDir::Files | QDir::NoSymLinks, QDirIterator::Subdirectories);
        while (it.hasNext())
            files << it.next();
    } else
        files << path;
    struct Candidate {
        S src, dest, type, key;
    };
    QMap<S, Candidate> choices;
    for (auto f : files) {
        QFileInfo i(f);
        S name = i.completeBaseName(), dir = i.absolutePath();
        Candidate a;
        if (type == "GTK" && f.endsWith("/gtk.css") && i.dir().dirName().startsWith("gtk-")) {
            S src = QFileInfo(dir).absolutePath();
            name = QFileInfo(src).fileName();
            a = {src, dataDir() + "themes/" + name, "gtk", name};
        } else if (type == "Qt" && i.suffix() == "kvconfig" && QFile::exists(dir + "/" + name + ".svg"))
            a = {dir, NeonPaths::config() + "/Kvantum/" + name, "kv", "kv:" + name};
        else if (type == "Qt" && i.suffix() == "colors" && validPalette(f, true))
            a = {f, dataDir() + "color-schemes/" + i.fileName(), "qt", name};
        else if (type == "Qt" && i.suffix() == "conf" && validPalette(f, false))
            a = {f, NeonPaths::config() + "/qt6ct/colors/" + i.fileName(), "qt", "qt6ct/" + name};
        else if (type == "Fluxbox/Openbox" && i.fileName() == "themerc") {
            name = QFileInfo(QFileInfo(dir).absolutePath()).fileName();
            S dest = dataDir() + "neonbox/openbox/" + name + "/openbox-3";
            a = {dir, dest, "maker", dest + "/themerc"};
        } else if (type == "Fluxbox/Openbox" &&
                   (i.fileName() == "theme.cfg" || i.suffix().isEmpty() || i.suffix() == "style" ||
                    files.size() == 1) &&
                   i.size() < 2097152 &&
                   S(readFile(f)).contains(QRegularExpression("(?im)^(menu|window|toolbar|\\*)[^:]*:"))) {
            bool folder = i.fileName() == "theme.cfg";
            if (folder)
                name = i.dir().dirName();
            a = {folder ? dir : f, styleRoot() + name, "maker", styleRoot() + name};
        } else
            continue;
        if (safe(name))
            choices[name] = a;
    }
    if (choices.isEmpty()) {
        warn(w, "No matching themes found.");
        return;
    }
    S name = choices.size() == 1
                 ? choices.firstKey()
                 : QInputDialog::getItem(w, "Install theme", "Theme", choices.keys(), 0, false);
    if (name.isEmpty())
        return;
    auto a = choices[name];
    QTemporaryDir staged;
    if (!staged.isValid())
        return;
    if (a.type == "kv") {
        for (S ext : L{".kvconfig", ".svg"})
            if (!copyTree(a.src + "/" + name + ext, staged.filePath(name + ext))) {
                warn(w, "Incomplete Kvantum theme.");
                return;
            }
        a.src = staged.path();
    } else if (a.type == "maker" && QFileInfo(a.src).isFile()) {
        Theme source(a.src);
        if (!copyTree(a.src, staged.filePath("theme.cfg"))) {
            warn(w, "Cannot copy style.");
            return;
        }
        for (auto [k, v] : source.keys.asKeyValueRange())
            if (k.endsWith(".pixmap") && !v.isEmpty()) {
                S file = QFileInfo(v).fileName();
                if (!safe(file))
                    continue;
                for (S part : L{"/pixmaps/", "/"})
                    if (QFileInfo(source.dir + part + file).isFile() &&
                        copyTree(source.dir + part + file, staged.filePath("pixmaps/" + file)))
                        break;
            }
        a.src = staged.path();
    }
    if (!installCopy(a.src, a.dest, false)) {
        warn(w, "Installation failed. Check for an existing theme with that name.");
        return;
    }
    notifyInstall(a.type, a.key);
    QMessageBox::information(w, "Installed", "Installed " + name + ". Select Apply changes to activate it.");
}
static L components() {
    return words("toolbar toolbar.button toolbar.button.pressed toolbar.clock toolbar.workspace "
                 "toolbar.iconbar.empty toolbar.iconbar.focused "
                 "toolbar.iconbar.unfocused menu.title menu.frame menu.hilite "
                 "window.title.focus window.title.unfocus window.label.focus window.label.unfocus "
                 "window.button.focus window.button.unfocus");
}
static S elementLabel(S key) {
    static const QMap<S, S> names = {{"toolbar", "Toolbar background"},
                                     {"toolbar.button", "Arrow buttons"},
                                     {"toolbar.button.pressed", "Pressed arrows"},
                                     {"toolbar.iconbar.empty", "Empty task area"},
                                     {"menu.submenu", "Submenu marker"},
                                     {"toolbar.clock", "Clock"},
                                     {"toolbar.workspace", "Workspace"},
                                     {"toolbar.iconbar.focused", "Active task"},
                                     {"toolbar.iconbar.unfocused", "Inactive task"},
                                     {"menu.title", "Menu title"},
                                     {"menu.frame", "Menu items"},
                                     {"menu.hilite", "Selected item"},
                                     {"window.title.focus", "Active title bar"},
                                     {"window.title.unfocus", "Inactive title bar"},
                                     {"window.label.focus", "Active label"},
                                     {"window.label.unfocus", "Inactive label"},
                                     {"window.button.focus", "Active buttons"},
                                     {"window.button.unfocus", "Inactive buttons"},
                                     {"toolbar.border", "Toolbar border"},
                                     {"menu.border", "Menu border"},
                                     {"window.border", "Window border"},
                                     {"lhalf", "Left half"},
                                     {"rhalf", "Right half"},
                                     {"desk", "Stick"},
                                     {"max", "Maximize"},
                                     {"iconify", "Minimize"},
                                     {"max_toggled", "Restore"},
                                     {"desk_toggled", "Unstick"},
                                     {"shade_toggled", "Unshade"}};
    return names.value(key, titleCase(key));
}
static QComboBox *elementChoices(const L &keys) {
    auto box = combo();
    for (const auto &k : keys)
        box->addItem(elementLabel(k), k);
    return box;
}
// Draw from the maker's in-memory style. No files are installed or reloaded.
class DesktopSample : public QWidget {
    const Theme &t;
    L layout;
    QPoint origins[2] = {{46, 50}, {275, 130}};
    int active = 1, dragging = -1;
    QPoint hover{-1, -1}, offset, menuAt{12, 12};
    bool menuOpen = true;
    int barHeight() const { return qBound(14, t.num("toolbar.height", 24), 96); }
    int titleHeight() const { return qBound(1, t.num("window.title.height", 21), 64); }
    QRect windowBox(int i) const {
        QSize sz(qMin(520, width() * 3 / 5), qMin(300, (height() - barHeight()) * 3 / 5));
        auto at = origins[i];
        return {qBound(0, at.x(), width() - sz.width()),
                qBound(0, at.y(), height() - barHeight() - sz.height()), sz.width(), sz.height()};
    }
    int menuHeight(bool title) const {
        return title ? qBound(10, t.num("menu.titleheight", 21), 64)
                     : qBound(10, t.num("menu.itemheight", 21), 64);
    }
    QRect menuBox() const {
        int h = menuHeight(true) + 5 * menuHeight(false);
        return {qBound(0, menuAt.x(), width() - 210), qBound(0, menuAt.y(), height() - barHeight() - h), 210,
                h};
    }
    QRect task(int i) const {
        return {42 + i * (width() - 242) / 2, height() - barHeight(), (width() - 242) / 2, barHeight()};
    }
    void mouseMoveEvent(QMouseEvent *e) override {
        hover = e->pos();
        if (dragging >= 0)
            origins[dragging] = hover - offset;
        update();
    }
    void leaveEvent(QEvent *) override {
        hover = {-1, -1};
        update();
    }
    // Paint order also determines which layered surface owns a click.
    QList<QPair<QRect, S>> targets;
    QPoint pressed;
    S target;
    void mouseReleaseEvent(QMouseEvent *e) override {
        dragging = -1;
        if (e->button() == Qt::LeftButton && editTarget && !target.isEmpty() &&
            (pressed - e->pos()).manhattanLength() < QApplication::startDragDistance())
            editTarget(target);
        target.clear();
    }
    void mousePressEvent(QMouseEvent *e) override {
        auto pos = e->pos();
        pressed = pos;
        target.clear();
        if (e->button() == Qt::LeftButton)
            for (const auto &item : std::as_const(targets))
                if (item.first.contains(pos))
                    target = item.second;
        if (e->button() == Qt::RightButton || (pos.x() < 42 && pos.y() >= height() - barHeight())) {
            menuAt = pos;
            menuOpen = true;
        } else {
            bool inMenu = menuOpen && menuBox().contains(pos);
            menuOpen = false;
            if (!inMenu)
                for (int i : {active, 1 - active}) {
                    if (task(i).contains(pos)) {
                        active = i;
                        break;
                    }
                    QRect r = windowBox(i);
                    if (!r.contains(pos))
                        continue;
                    active = i;
                    offset = pos - r.topLeft();
                    if (offset.y() < qMax(12, titleHeight()))
                        dragging = i;
                    break;
                }
        }
        update();
    }
    void paintEvent(QPaintEvent *) override {
        QPainter p(this);
        QLinearGradient bg(rect().topLeft(), rect().bottomRight());
        bg.setColorAt(0, QColor("#394a63"));
        bg.setColorAt(1, QColor("#142430"));
        p.fillRect(rect(), bg);
        targets.clear();
        auto surface = [&](QRect r, S k, S label, S alpha, S fontKey = {}) {
            if (r.isEmpty())
                return;
            targets.append({r, k});
            p.save();
            p.setOpacity(t.alpha[alpha].toInt(255) / 255.);
            p.drawImage(r, t.texture(k, r.size(), t.background(k)));
            p.restore();
            p.setFont(t.font(fontKey.isEmpty() ? k : fontKey));
            p.setPen(label == "Disabled entry"
                         ? t.color("menu.frame.disablecolor", t.foreground(k).darker(155))
                         : t.foreground(k));
            t.previewText(p, r, k, label);
        };
        L names = {"Files", "Terminal"};
        for (int i : {1 - active, active}) {
            QRect r = windowBox(i);
            int h = titleHeight(), n = qMax(1, h - 2), x = r.left() + 2;
            targets.append({r, {}});
            p.fillRect(r, QColor(i ? "#161c21" : "#293440"));
            p.setPen(QColor("#cddeeb"));
            p.setFont(QApplication::font());
            p.drawText(r.adjusted(14, h + 14, -12, 0), Qt::AlignLeft | Qt::AlignTop,
                       i ? "neonbox ~ $ _" : "Home   /   Pictures\n\nBackgrounds\nScreenshots");
            S state = i == active ? "focus" : "unfocus", alpha = i == active ? "title" : "unfocused";
            QRect title(r.x(), r.y(), r.width(), h);
            surface(title, "window.title." + state, {}, alpha);
            for (int j = 0; j < layout.size(); ++j) {
                S k = layout[j];
                if (k == "title") {
                    int right = r.right() - 1 - (layout.size() - j - 1) * (n + 1);
                    surface({x, r.y(), right - x, h}, "window.label." + state, names[i], alpha);
                    x = right;
                } else if (h >= 4) {
                    QRect b(x, r.y() + 1, n, n);
                    if (k != "icon")
                        targets.append({b, resource(k, i == active, b.contains(hover))});
                    if (k == "icon")
                        QIcon::fromTheme(i ? "utilities-terminal" : "system-file-manager").paint(&p, b);
                    else
                        p.drawImage(b, t.button(k, i == active,
                                                b.contains(hover) && !(menuOpen && menuBox().contains(hover)),
                                                n));
                    x += n + 1;
                }
            }
            int handle = t.num("window.handlewidth", t.num("handlewidth", 0, 32), 32);
            if (handle) {
                QRect bar(r.left(), r.bottom() - handle + 1, r.width(), handle);
                p.fillRect(bar, t.color("window.handle." + state + ".color",
                                       t.color("window.bordercolor", t.color("bordercolor"))));
                auto grip = t.color("window.grip." + state + ".color", t.foreground("window.label." + state));
                bar.setWidth(qMin(20, r.width() / 2));
                p.fillRect(bar, grip);
                bar.moveRight(r.right());
                p.fillRect(bar, grip);
            }
            t.frame(p, r, "window", t.num("window.borderwidth", t.num("borderwidth", 1)));
        }
        int h = barHeight();
        QRect bar(0, height() - h, width(), h);
        surface(bar, "toolbar", {}, "toolbar");
        if (!t.get("toolbar.iconbar.empty.color").isEmpty() ||
            !t.get("toolbar.iconbar.empty.pixmap").isEmpty())
            surface({42, bar.y(), bar.width() - 242, h}, "toolbar.iconbar.empty", {}, "toolbar");
        surface({0, bar.y(), 42, h},
                hover.x() < 42 && bar.contains(hover) ? "toolbar.button.pressed" : "toolbar.button", "☰",
                "toolbar");
        for (int i : {0, 1})
            surface(task(i), i == active ? "toolbar.iconbar.focused" : "toolbar.iconbar.unfocused", names[i],
                    "toolbar");
        surface({width() - 200, bar.y(), 114, h}, "toolbar.workspace", "Workspace 1", "toolbar");
        surface({width() - 86, bar.y(), 86, h}, "toolbar.clock", "12:34", "toolbar");
        t.frame(p, bar, "toolbar", t.num("toolbar.borderwidth", 1));
        if (menuOpen) {
            auto r = menuBox();
            int y = r.top();
            for (S name :
                 L{"NeonBox", "Applications   ›", "Workspaces   ›", "Run…", "Settings", "Disabled entry"}) {
                bool title = y == r.top();
                QRect row(r.x(), y, r.width(), menuHeight(title));
                surface(row,
                        title                                             ? "menu.title"
                        : row.contains(hover) && name != "Disabled entry" ? "menu.hilite"
                                                                          : "menu.frame",
                        name, "menu");
                y += row.height();
            }
            t.frame(p, r, "menu", t.num("menu.borderwidth", 1));
        }
    }

  public:
    std::function<void(S)> editTarget;
    DesktopSample(const Theme &theme, QWidget *parent)
        : QWidget(parent), t(theme), layout(list(cfg()["layout"], layoutDefault())) {
        setMinimumSize(640, 440);
        setMouseTracking(true);
    }
};

class Editor : public QWidget {
    friend void editorChecks();
    S kind, source, style;
    bool maker, gtk, dirty = false, loading = false;
    Theme theme;
    QPointer<DesktopSample> desktopSample;
    QPalette palette;
    QTemporaryDir tmp;
    J meta;
    QComboBox *library = combo();
    QLineEdit *name = new QLineEdit;
    QLabel *note = new QLabel, *preview = new QLabel;
    QTabWidget *tabs = new QTabWidget;
    QCheckBox *activate = new QCheckBox("Apply after install");
    QPushButton *install, *overwrite;
    QPlainTextEdit *extra = nullptr;
    QSpinBox *radius, *padding;
    QWidget *sample = nullptr;
    QMap<S, S> assets;
    QPushButton *deleteStyle = nullptr;
    void updateDelete() {
        if (!deleteStyle)
            return;
        deleteStyle->setEnabled(!dirty && !removableStyle(source).isEmpty());
        deleteStyle->setToolTip(dirty ? "Save or reset your edits before deleting a style."
                                      : "Only inactive personal desktop styles can be moved to the Trash.");
    }
    QList<Theme> history;
    int cursor = -1;
    Theme saved;
    QPushButton *undo = nullptr, *redo = nullptr;
    QMap<S, QWidget *> controls;
    QList<QPair<QRect, S>> previewTargets;
    bool eventFilter(QObject *object, QEvent *event) override {
        if (object == preview && event->type() == QEvent::MouseButtonPress) {
            auto mouse = static_cast<QMouseEvent *>(event);
            auto area = preview->contentsRect();
            QPoint pos = mouse->pos() - area.topLeft() -
                         QPoint((area.width() - preview->pixmap().width()) / 2,
                                (area.height() - preview->pixmap().height()) / 2);
            if (mouse->button() == Qt::LeftButton)
                for (auto it = previewTargets.crbegin(); it != previewTargets.crend(); ++it)
                    if (it->first.contains(pos)) {
                        focusElement(it->second);
                        return true;
                    }
        }
        return QWidget::eventFilter(object, event);
    }
    void focusElement(S key) {
        auto w = controls.value(key);
        if (!w)
            return;
        if (desktopSample)
            desktopSample->window()->hide();
        for (int i = 0; i < tabs->count(); ++i)
            if (tabs->widget(i)->isAncestorOf(w))
                tabs->setCurrentIndex(i);
        raise();
        activateWindow();
        w->setFocus(Qt::MouseFocusReason);
        note->setText(w->accessibleName().isEmpty() ? w->toolTip() : w->accessibleName());
    }
    void historyButtons() {
        undo->setEnabled(cursor > 0);
        redo->setEnabled(cursor + 1 < history.size());
    }
    void restoreStep(int step) {
        if (cursor + step < 0 || cursor + step >= history.size())
            return;
        loading = true;
        cursor += step;
        theme = history.at(cursor);
        int pageIndex = tabs->currentIndex();
        while (tabs->count())
            delete tabs->widget(0);
        makerTabs();
        tabs->setCurrentIndex(pageIndex);
        loading = false;
        dirty = theme.keys != saved.keys || theme.alpha != saved.alpha;
        historyButtons();
        updateDelete();
        render();
        note->setText(dirty ? "Unsaved changes" : "Original theme");
    }
    void changed() {
        if (loading)
            return;
        if (maker) {
            if (cursor >= 0 && history.at(cursor).keys == theme.keys &&
                history.at(cursor).alpha == theme.alpha)
                return;
            history.resize(cursor + 1);
            history.append(theme);
            if (history.size() > 101)
                history.removeFirst();
            cursor = history.size() - 1;
            historyButtons();
        }
        dirty = true;
        if (deleteStyle)
            deleteStyle->setEnabled(false);
        render();
        note->setText("Unsaved changes");
    }
    void render() {
        if (maker) {
            auto c = cfg();
            c["mode"] = "theme";
            preview->setPixmap(theme.preview(c, &previewTargets));
            if (desktopSample)
                desktopSample->update();
        } else if (sample) {
            auto shown = palette;
            if (!gtk) {
                auto state = tabs->currentIndex() == 2   ? QPalette::Disabled
                             : tabs->currentIndex() == 1 ? QPalette::Inactive
                                                         : QPalette::Active;
                for (int i = 0; i < QPalette::NColorRoles; ++i) {
                    auto role = QPalette::ColorRole(i);
                    shown.setBrush(role, palette.brush(state, role));
                }
            }
            sample->setPalette(shown);
            for (auto w : sample->findChildren<QWidget *>())
                w->setPalette(shown);
        }
    }
    void refresh() {
        library->clear();
        if (maker)
            for (auto k : installedStyles())
                styleChoice(library, k);
        else if (gtk)
            for (auto k : gtkThemes())
                library->addItem(k, k);
        else
            fillPalettes(library);
        if (maker && !source.isEmpty() && library->findData(source) < 0)
            styleChoice(library, source);
        library->setCurrentIndex(library->findData(source));
    }
    void imageEdit(S key) {
        QDialog dlg(this);
        dlg.setWindowTitle("Edit image · " + elementLabel(key));
        QVBoxLayout l(&dlg);
        QLabel view;
        view.setFixedSize(240, 240);
        view.setAlignment(Qt::AlignCenter);
        l.addWidget(&view, 0, Qt::AlignCenter);
        const bool on = !key.contains(".unfocus"), hover = key.endsWith(".hover");
        S role;
        for (const auto &button : buttons() + words("max_toggled desk_toggled shade_toggled"))
            if (resource(button, on, hover) == key)
                role = button;
        auto update = [&] {
            auto image = role.isEmpty() ? theme.image(key, {240, 240}) : theme.button(role, on, hover, 32);
            if (image.isNull())
                view.setText("Generated by NeonBox");
            else
                view.setPixmap(QPixmap::fromImage(
                    image.scaled(240, 240, Qt::KeepAspectRatio, Qt::SmoothTransformation)));
        };
        update();
        auto r = line(&l);
        auto refreshImage = [&] {
            syncTitle(key);
            updateFill(key);
            if (!role.isEmpty())
                setGenerated(on ? "window.button.focus" : "window.button.unfocus", false);
            update();
            changed();
        };
        push(r, "Choose image…", [&] {
            auto f = QFileDialog::getOpenFileName(&dlg, "Choose image", {},
                                                  "Images (*.svg *.png *.ico *.xpm *.jpg *.jpeg)");
            if (f.isEmpty())
                return;
            S path = tmp.filePath("pixmaps/" + uid() + "." + QFileInfo(f).suffix());
            if (!writeFile(path, readFile(f)) || QImage(path).isNull()) {
                warn(&dlg, "Unsupported image.");
                return;
            }
            theme.keys[key + ".pixmap"] = QFileInfo(path).fileName();
            if (key.endsWith(".border") && !theme.num(key + "width", theme.num("borderwidth", 1)))
                borderWidths[key.section('.', 0, 0)]->setValue(4);
            refreshImage();
        });
        push(r, "Clear", [&] {
            theme.keys[key + ".pixmap"] = "";
            refreshImage();
        });
        push(r, "Restore original", [&] {
            theme.keys[key + ".pixmap"] = assets.value(key + ".pixmap");
            refreshImage();
        });
        push(r, "Done", [&] { dlg.accept(); });
        dlg.exec();
    }
    QMap<S, QComboBox *> fills;
    QMap<S, QCheckBox *> generated;
    QList<Fn> refreshButtons;
    QMap<S, QPushButton *> endColors;
    void updateFill(S key) {
        auto fill = fills.value(key);
        if (!fill)
            return;
        bool image = !theme.get(key + ".pixmap").isEmpty();
        fill->setItemText(0, image ? "Theme image" : "Original");
        auto current = theme.get(key).toLower();
        fill->setCurrentIndex(0);
        if (image)
            return;
        if (current.contains("gradient")) {
            for (int j = fill->count() - 1; j >= 2; --j)
                if (current.contains(fill->itemData(j).toString())) {
                    fill->setCurrentIndex(j);
                    return;
                }
        } else
            select(fill, "solid");
    }
    void setGenerated(S key, bool on) {
        theme.keys["neonbox." + key + ".generated"] = on ? "1" : "0";
        if (auto box = generated.value(key))
            box->setChecked(on);
    }
    void syncTitle(S key) {
        if (key.startsWith("window.label.") || key.startsWith("window.title."))
            theme.keys["neonbox.splitlabels"] = "1";
    }
    void setSurfaceColor(S k, S prop, QColor color) {
        theme.keys[k + prop] = color.name();
        if (prop == ".color" || prop == ".colorto") {
            bool image = !theme.get(k + ".pixmap").isEmpty();
            theme.keys[k + ".pixmap"] = "";
            if (image || !theme.get(k).contains("gradient", Qt::CaseInsensitive)) {
                theme.keys[k] = prop == ".colorto" ? "Flat Gradient vertical" : "Flat Solid";
            }
            updateFill(k);
            swatch(endColors[k], theme.color(k + ".colorto", theme.background(k)));
        }
        if (k.startsWith("window.button."))
            setGenerated(k, true);
        syncTitle(k);
        changed();
    }
    QMap<S, QSpinBox *> borderWidths;
    void setBorderColor(S k, QColor color) {
        if (!borderWidths[k]->value())
            borderWidths[k]->setValue(1);
        theme.keys[k + ".bordercolor"] = color.name();
        theme.keys[k + ".border.pixmap"] = "";
        if (k == "window")
            for (S state : words("active inactive"))
                theme.keys["window." + state + ".border.color"] = color.name();
        changed();
    }
    void makerTabs() {
        controls.clear();
        fills.clear();
        endColors.clear();
        generated.clear();
        refreshButtons.clear();
        for (S group : words("toolbar menu window")) {
            auto p = page(tabs, titleCase(group));
            auto grid = new QGridLayout;
            p->addLayout(grid);
            grid->setColumnStretch(0, 2);
            for (int j = 1; j < 5; ++j)
                grid->setColumnStretch(j, 3);
            int i = 0;
            for (auto s : L{"Element", "Background", "Text / icon", "Fill", "End color"})
                grid->addWidget(sectionLabel(s), 0, i++);
            i = 0;
            for (S k : components())
                if (k.startsWith(group + ".") || k == group) {
                    ++i;
                    grid->addWidget(new QLabel(elementLabel(k)), i, 0);
                    for (int j : {1, 2, 4}) {
                        if (j == 2 && (k.startsWith("window.title.") || k == "toolbar.iconbar.empty"))
                            continue;
                        S prop = j == 1                 ? ".color"
                                 : j == 4               ? ".colorto"
                                 : k.contains("button") ? ".piccolor"
                                                        : ".textcolor";
                        QColor value = j == 2   ? theme.foreground(k)
                                       : j == 1 ? theme.background(k)
                                                : theme.color(k + prop, theme.background(k));
                        auto sw = colorBtn(value, [=](QColor col) { setSurfaceColor(k, prop, col); });
                        if (j == 1)
                            controls[k] = sw;
                        sw->setAccessibleName(elementLabel(k) + " " + prop.mid(1));
                        if (j == 4) {
                            endColors[k] = sw;
                            sw->setToolTip(
                                "Choosing an end color turns a solid fill into a vertical gradient.");
                        }
                        grid->addWidget(sw, i, j);
                    }
                    auto fill = combo({"original", "solid", "horizontal", "vertical", "diagonal",
                                       "crossdiagonal", "pipecross", "elliptic", "rectangle", "pyramid"});
                    fills[k] = fill;
                    updateFill(k);
                    grid->addWidget(fill, i, 3);
                    connect(fill, &QComboBox::activated, this, [=](int index) {
                        theme.keys[k] = index == 0   ? assets.value(k)
                                        : index == 1 ? "Flat Solid"
                                                     : "Flat Gradient " + val(fill);
                        theme.keys[k + ".pixmap"] = index == 0 ? assets.value(k + ".pixmap") : "";
                        if (k.startsWith("window.button."))
                            setGenerated(k, index != 0);
                        updateFill(k);
                        syncTitle(k);
                        changed();
                    });
                }
            if (group == "window") {
                auto r = line(p);
                for (S state : words("focus unfocus")) {
                    S key = "window.button." + state;
                    auto box =
                        new QCheckBox(state == "focus" ? "Generate active icons" : "Generate inactive icons");
                    generated[key] = box;
                    box->setChecked(theme.get("neonbox." + key + ".generated") == "1");
                    r->addWidget(box);
                    connect(box, &QCheckBox::clicked, this, [=](bool on) {
                        setGenerated(key, on);
                        changed();
                    });
                }
                p->addWidget(new QLabel(
                    "Button colors enable generated icons. Uncheck to restore the theme’s icon images."));
            }

            p->addStretch();
        }
        auto p = page(tabs, "Borders and opacity");
        auto r = line(p);
        auto *left = new QFormLayout, *right = new QFormLayout;
        r->addLayout(left);
        r->addLayout(right);
        auto sizeBox = [this](QFormLayout *f, S label, S key, int low, int high, int def) {
            auto b = spin(low, high, theme.num(key, def), " px");
            if (key.endsWith(".borderwidth"))
                borderWidths[key.section('.', 0, 0)] = b;
            f->addRow(label, b);
            connect(b, &QSpinBox::valueChanged, this, [=](int v) {
                theme.keys[key] = S::number(v);
                changed();
            });
        };
        left->addRow(sectionLabel("Borders"));
        right->addRow(sectionLabel("Opacity"));
        for (S k : words("toolbar window menu")) {
            sizeBox(left, titleCase(k) + " border", k + ".borderwidth", 0, k == "toolbar" ? 12 : 24,
                    theme.num("borderwidth", 1));
            left->addRow("Color", colorBtn(theme.color(k + ".bordercolor", theme.color("bordercolor")),
                                           [=](QColor col) { setBorderColor(k, col); }));
        }
        for (auto k : alphaKeys()) {
            auto b = spin(5, 100, qRound(theme.alpha[k].toInt() / 2.55), " %");
            const QMap<S, S> names = {{"active", "Active window"},
                                      {"inactive", "Inactive window"},
                                      {"title", "Active title bar"},
                                      {"unfocused", "Inactive title bar"}};
            right->addRow(names.value(k, titleCase(k)), b);
            connect(b, &QSpinBox::valueChanged, this, [=](int v) {
                theme.alpha[k] = qRound(v * 2.55);
                theme.keys["neonbox." + k + ".alpha"] = S::number(theme.alpha[k].toInt());
                changed();
            });
        }
        p = page(tabs, "Images");
        auto options =
            elementChoices(components() + words("toolbar.border menu.border menu.submenu window.border"));
        auto imageRow = line(p);
        imageRow->addWidget(new QLabel("Element"));
        imageRow->addWidget(options, 1);
        auto imagePreview = new QLabel;
        imagePreview->setAlignment(Qt::AlignCenter);
        imagePreview->setFrameStyle(QFrame::StyledPanel | QFrame::Sunken);
        auto updateImage = [=] {
            auto key = val(options);
            auto img = theme.image(key, {440, 120});
            if (img.isNull())
                imagePreview->setText("No image assigned");
            else
                imagePreview->setPixmap(
                    QPixmap::fromImage(img.scaled(440, 120, Qt::KeepAspectRatio, Qt::SmoothTransformation)));
            imagePreview->setToolTip(theme.get(key + ".pixmap"));
        };
        connect(options, &QComboBox::currentIndexChanged, imagePreview, updateImage);
        connect(tabs, &QTabWidget::currentChanged, imagePreview, [=](int i) {
            if (i == 4)
                updateImage();
        });
        push(imageRow, "Edit image…", [=] {
            imageEdit(val(options));
            updateImage();
        });
        p->addWidget(imagePreview, 1);
        updateImage();
        p = page(tabs, "Button icons");
        auto grid = new QGridLayout;
        p->addLayout(grid);
        int j = 0;
        auto keys = buttons() + words("max_toggled desk_toggled shade_toggled");
        keys.removeAll("icon");
        for (S k : keys) {
            ++j;
            auto label = new QLabel(elementLabel(k));
            label->setAlignment(Qt::AlignCenter);
            grid->addWidget(label, 0, j);
            for (int i = 0; i < 4; i++) {
                bool on = i % 2 == 0, hover = i >= 2;
                S key = resource(k, on, hover);
                auto b = new QToolButton;
                controls[key] = b;
                b->setToolTip("Edit " + elementLabel(k) + (on ? " · Active" : " · Inactive") +
                              (hover ? " hover" : ""));
                b->setIconSize({30, 30});
                auto show = [=] { b->setIcon(QPixmap::fromImage(theme.button(k, on, hover, 32))); };
                show();
                refreshButtons.append(show);
                connect(tabs, &QTabWidget::currentChanged, b, [=](int index) {
                    if (index == 5)
                        show();
                });
                connect(b, &QToolButton::clicked, this, [=] {
                    imageEdit(key);
                    // Choosing artwork can switch a whole state out of generated mode.
                    for (const auto &refresh : refreshButtons)
                        refresh();
                });
                grid->addWidget(b, i + 1, j, Qt::AlignCenter);
            }
        }
        int row = 1;
        for (S label : L{"Active", "Inactive", "Hover", "Inactive hover"})
            grid->addWidget(new QLabel(label), row++, 0);
        p = page(tabs, "Fonts and heights");
        auto h = line(p);
        auto *a = new QFormLayout, *b = new QFormLayout;
        h->addLayout(a);
        h->addLayout(b);
        a->addRow(sectionLabel("Heights"));
        b->addRow(sectionLabel("Font"));
        sizeBox(a, "Toolbar height", "toolbar.height", 14, 70, 24);
        sizeBox(a, "Window title height", "window.title.height", 1, 64, 21);
        sizeBox(a, "Resize handle", "window.handlewidth", 0, 32, theme.num("handlewidth", 0, 32));
        for (S state : words("focus unfocus")) {
            for (S part : words("handle grip")) {
                auto key = "window." + part + "." + state + ".color";
                auto fallback = part == "handle" ? theme.color("window.bordercolor", theme.color("bordercolor"))
                                                  : theme.foreground("window.label." + state);
                a->addRow((state == "focus" ? S("Active ") : S("Inactive ")) + part,
                          colorBtn(theme.color(key, fallback), [=](QColor c) {
                              theme.keys[key] = c.name();
                              changed();
                          }));
            }
        }
        sizeBox(a, "Menu title height", "menu.titleheight", 10, 80, 21);
        sizeBox(a, "Menu item height", "menu.itemheight", 10, 80, 21);
        auto keysFont =
            words("toolbar toolbar.workspace toolbar.clock toolbar.iconbar.focused toolbar.iconbar.unfocused "
                  "menu.title menu.frame menu.hilite window.label.focus window.label.unfocus");
        auto target = elementChoices(keysFont);
        target->setItemText(0, "Toolbar");
        auto family = new QFontComboBox;
        auto pt = spin(5, 32, 9, " pt");
        auto *bold = new QCheckBox("Bold"), *italic = new QCheckBox("Italic");
        b->addRow("Element", target);
        b->addRow("Family", family);
        b->addRow("Point size", pt);
        b->addRow(bold, italic);
        auto read = [=] {
            QSignalBlocker x(family), y(pt);
            auto f = theme.font(val(target));
            family->setCurrentFont(f);
            pt->setValue(f.pointSize());
            bold->setChecked(f.bold());
            italic->setChecked(f.italic());
        };
        read();
        auto write = [=](bool all = false) {
            S spec = family->currentFont().family() + "-" + S::number(pt->value()) +
                     (bold->isChecked() ? ":bold" : "") + (italic->isChecked() ? ":italic" : "");
            for (auto key : all ? keysFont : L{val(target)})
                theme.keys[key + ".font"] = spec;
            changed();
        };
        connect(target, &QComboBox::activated, this, read);
        connect(family, &QFontComboBox::currentFontChanged, this, [=] { write(); });
        connect(pt, &QSpinBox::valueChanged, this, [=] { write(); });
        for (auto check : {bold, italic})
            connect(check, &QCheckBox::clicked, this, [=] { write(); });
        auto copyFont = new QPushButton("Use font for all elements");
        connect(copyFont, &QPushButton::clicked, this, [=] { write(true); });
        b->addRow(copyFont);

        auto detail = page(tabs, "Details");
        auto columns = line(detail);
        auto menuForm = new QFormLayout;
        auto barForm = new QFormLayout;
        columns->addLayout(menuForm, 1);
        columns->addLayout(barForm, 1);
        auto option = [this](QFormLayout *f, S label, S key, L values, S fallback) {
            auto choice = combo(values);
            choice->setObjectName(key);
            select(choice, theme.get(key, fallback).toLower());
            f->addRow(label, choice);
            connect(choice, &QComboBox::currentIndexChanged, this, [=] {
                if (val(choice) == "inherit")
                    theme.keys.remove(key);
                else
                    theme.keys[key] = val(choice);
                changed();
            });
        };
        menuForm->addRow(sectionLabel("Menu"));
        option(menuForm, "Submenu marker", "menu.bullet",
               {"arrow", "triangle", "diamond", "square", "empty", "none"}, "arrow");
        option(menuForm, "Marker side", "menu.bullet.position", {"left", "right"}, "right");
        auto editMarker = new QPushButton("Marker image…");
        menuForm->addRow(editMarker);
        connect(editMarker, &QPushButton::clicked, this, [this] { imageEdit("menu.submenu"); });
        editMarker->setToolTip("An assigned image overrides the marker shape. Clear it to use the shape.");
        L aligns{"left", "center", "right"};
        option(menuForm, "Title alignment", "menu.title.justify", aligns, "center");
        option(menuForm, "Item alignment", "menu.frame.justify", aligns, "left");
        option(menuForm, "Highlight alignment", "menu.hilite.justify", L{"inherit"} + aligns, "inherit");
        sizeBox(menuForm, "Item padding", "menu.bevelwidth", 0, 24, 7);
        menuForm->addRow("Disabled text", colorBtn(theme.color("menu.frame.disablecolor",
                                                               theme.foreground("menu.frame").darker(155)),
                                                   [this](QColor c) {
                                                       theme.keys["menu.frame.disablecolor"] = c.name();
                                                       changed();
                                                   }));
        menuForm->addRow(sectionLabel("Windows"));
        option(menuForm, "Title alignment", "window.justify", aligns, "center");
        sizeBox(menuForm, "Button spacing", "window.bevelwidth", 0, 12, 1);
        barForm->addRow(sectionLabel("Toolbar"));
        sizeBox(barForm, "Padding", "toolbar.bevelwidth", 0, 12, 0);
        option(barForm, "Text alignment", "toolbar.justify", aligns, "center");
        option(barForm, "Task alignment", "toolbar.iconbar.justify", L{"inherit"} + aligns, "inherit");
        barForm->addRow(sectionLabel("Component borders and text"));
        auto parts = elementChoices(words("toolbar.iconbar toolbar.iconbar.focused toolbar.iconbar.unfocused "
                                          "toolbar.clock toolbar.workspace toolbar.button"));
        parts->setItemText(0, "Task area defaults");
        auto width = spin(-1, 8, -1, " px");
        width->setSpecialValueText("Inherit");
        auto ink = new QPushButton;
        auto align = combo(L{"inherit"} + aligns);
        auto readPart = [=] {
            QSignalBlocker block(width);
            S key = val(parts);
            width->setValue(theme.num(key + ".borderwidth", -1, 8));
            auto color = theme.color("toolbar.bordercolor", theme.color("bordercolor"));
            if (key.startsWith("toolbar.iconbar."))
                color = theme.color("toolbar.iconbar.bordercolor", color);
            swatch(ink, theme.color(key + ".bordercolor", color));
            select(align, theme.get(key + ".justify", "inherit").toLower());
            align->setEnabled(key != "toolbar.iconbar" && key != "toolbar.button");
        };
        barForm->addRow("Element", parts);
        barForm->addRow("Border width", width);
        barForm->addRow("Border color", ink);
        barForm->addRow("Alignment", align);
        connect(parts, &QComboBox::currentIndexChanged, this, readPart);
        connect(width, &QSpinBox::valueChanged, this, [=](int v) {
            S key = val(parts) + ".borderwidth";
            if (v < 0)
                theme.keys.remove(key);
            else
                theme.keys[key] = S::number(v);
            changed();
        });
        connect(ink, &QPushButton::clicked, this, [=] {
            auto color = QColorDialog::getColor(QColor(ink->text()), this);
            if (color.isValid()) {
                theme.keys[val(parts) + ".bordercolor"] = color.name();
                readPart();
                changed();
            }
        });
        connect(align, &QComboBox::activated, this, [=] {
            S key = val(parts) + ".justify";
            if (val(align) == "inherit")
                theme.keys.remove(key);
            else
                theme.keys[key] = val(align);
            changed();
        });
        readPart();
    }
    void toolkitTabs() {
        if (gtk) {
            auto p = page(tabs, "GTK colors");
            auto g = new QGridLayout;
            p->addLayout(g);
            int i = 0;
            L keys = words(
                "bg fg base text selected selectionText button buttonText border hover header headerText");
            for (S k : keys) {
                QPalette::ColorRole role =
                    QPalette::ColorRole(QList<int>{10, 0, 9, 6, 12, 13, 1, 8, 5, 12, 1, 8}[i]);
                auto colors = meta["colors"].toObject();
                auto col = QColor(colors[k].toString(palette.color(role).name()));
                setMap(meta, "colors", k, col.name());
                const L names = {"Window",    "Window text",   "Input",  "Input text",
                                 "Selection", "Selected text", "Button", "Button text",
                                 "Border",    "Hover",         "Header", "Header text"};
                g->addWidget(new QLabel(names[i]), i % 6, i / 6 * 2);
                g->addWidget(colorBtn(col,
                                      [=](QColor c) {
                                          setMap(meta, "colors", k, c.name());
                                          palette.setColor(role, c);
                                          changed();
                                      }),
                             i % 6, i / 6 * 2 + 1);
                i++;
            }
            g->setColumnStretch(1, 1);
            g->setColumnStretch(3, 1);
            g->setHorizontalSpacing(14);
            auto h = line(p);
            radius = spin(0, 40, meta["radius"].toInt(4), " px");
            padding = spin(0, 30, meta["padding"].toInt(5), " px");
            h->addWidget(new QLabel("Corner radius"));
            h->addWidget(radius);
            h->addWidget(new QLabel("Padding"));
            h->addWidget(padding);
            extra = new QPlainTextEdit(meta["extra"].toString());
            page(tabs, "Additional CSS")->addWidget(extra);
            connect(extra, &QPlainTextEdit::textChanged, this, [this] { changed(); });
            for (auto b : {radius, padding})
                connect(b, &QSpinBox::valueChanged, this, [this] { changed(); });
            for (S v : words("3 4"))
                push(h, "Preview GTK " + v, [=] {
                    S path = tmp.filePath("themes/NeonBoxPreview");
                    if (writeGtk(path))
                        gtkPreview("NeonBoxPreview", v, tmp.path());
                });
        } else
            for (auto group : {QPalette::Active, QPalette::Inactive, QPalette::Disabled}) {
                auto p = page(tabs, group == QPalette::Active     ? "Active"
                                    : group == QPalette::Inactive ? "Inactive"
                                                                  : "Disabled");
                auto grid = new QGridLayout;
                p->addLayout(grid);
                using P = QPalette;
                const QList<QPair<P::ColorRole, S>> fields = {{P::Window, "Window"},
                                                              {P::WindowText, "Window text"},
                                                              {P::Base, "Input"},
                                                              {P::Text, "Input text"},
                                                              {P::PlaceholderText, "Placeholder"},
                                                              {P::AlternateBase, "Alternate row"},
                                                              {P::BrightText, "Bright text"},
                                                              {P::Button, "Button"},
                                                              {P::ButtonText, "Button text"},
                                                              {P::Highlight, "Selection"},
                                                              {P::HighlightedText, "Selected text"},
                                                              {P::Accent, "Accent"},
                                                              {P::Link, "Link"},
                                                              {P::LinkVisited, "Visited link"},
                                                              {P::ToolTipBase, "Tooltip"},
                                                              {P::ToolTipText, "Tooltip text"},
                                                              {P::Light, "Light"},
                                                              {P::Midlight, "Midlight"},
                                                              {P::Mid, "Mid"},
                                                              {P::Dark, "Dark"},
                                                              {P::Shadow, "Shadow"}};
                const L sections = {"Windows and inputs", "Buttons and links", "Tooltips and shading"};
                grid->setRowStretch(8, 1);
                for (int j = 0; j < 3; ++j) {
                    grid->addWidget(sectionLabel(sections[j]), 0, j * 2, 1, 2);
                    grid->setColumnStretch(j * 2 + 1, 1);
                }
                grid->setHorizontalSpacing(10);
                for (int i = 0; i < fields.size(); ++i) {
                    const auto role = fields[i].first;
                    const auto label = fields[i].second;
                    int col = i / 7 * 2, row = 1 + i % 7;
                    grid->addWidget(new QLabel(label), row, col);
                    grid->addWidget(colorBtn(palette.color(group, role),
                                             [=](QColor c) {
                                                 palette.setColor(group, role, c);
                                                 changed();
                                             }),
                                    row, col + 1);
                }
            }
    }
    bool writeGtk(S path) {
        auto src = gtkDir(source);
        if (!src.isEmpty() && !copyTree(src, path))
            return false;
        meta["radius"] = radius->value();
        meta["padding"] = padding->value();
        meta["extra"] = extra->toPlainText();
        if (!writeFile(path + "/neonbox-editor.json", QJsonDocument(meta).toJson()))
            return false;
        S rules = R"CSS(
@define-color theme_bg_color $bg;
@define-color theme_fg_color $fg;
@define-color theme_base_color $base;
@define-color theme_text_color $text;
@define-color theme_selected_bg_color $selected;
@define-color theme_selected_fg_color $selectionText;
window, .background { background-color:$bg; color:$fg; }
entry, textview, text, treeview { background-color:$base; color:$text; }
button { background-image:none; background-color:$button; color:$buttonText; }
button, entry { border:1px solid $border; border-radius:$radiuspx; padding:$paddingpx; box-shadow:none; }
button:hover { background-color:$hover; }
selection, *:selected { background-color:$selected; color:$selectionText; }
headerbar { background-image:none; background-color:$header; color:$headerText; }
)CSS";
        auto colors = meta["colors"].toObject();
        auto keys = colors.keys();
        std::sort(keys.begin(), keys.end(), [](S a, S b) { return a.size() > b.size(); });
        for (auto k : keys)
            rules.replace("$" + k, colors[k].toString());
        rules.replace("$radius", S::number(radius->value())).replace("$padding", S::number(padding->value()));
        for (auto v : words("3 4")) {
            S target = path + "/gtk-" + v + ".0/gtk.css", marker = "/* NeonBox editor */";
            S baseText = S(readFile(target)).section(marker, 0, 0);
            if (baseText.isEmpty())
                baseText =
                    v == "3"
                        ? "@import url(\"resource:///org/gtk/libgtk/theme/Adwaita/gtk-contained.css\");\n"
                        : "@import url(\"resource:///org/gtk/libgtk/theme/Default/Default-light.css\");\n";
            if (!writeFile(target, (baseText + marker + rules + extra->toPlainText() + "\n").toUtf8()))
                return false;
        }
        return true;
    }
    bool buildStyle(S folder, bool complete = false) {
        S text;
        auto keys = theme.keys;
        if (complete)
            for (auto k : alphaKeys())
                keys["neonbox." + k + ".alpha"] = S::number(theme.alpha[k].toInt());
        for (auto [key, value] : keys.asKeyValueRange()) {
            if (key.endsWith(".pixmap") && !value.isEmpty()) {
                S file = QFileInfo(value).fileName();
                if (!safe(file))
                    continue;
                auto src = theme.dir + "/pixmaps/" + file;
                if (!QFile::exists(src))
                    src = theme.dir + "/" + file;
                if (!QFile::exists(src) || !copyTree(src, folder + "/pixmaps/" + file)) {
                    if (complete)
                        return false;
                    continue;
                }
                value = file;
            }
            text += key + ": " + value + "\n";
        }
        return writeFile(folder + "/theme.cfg", text.toUtf8());
    }
    bool exportBundle(S title, S dest) {
        QTemporaryDir stage;
        J config = cfg();
        if (!source.isEmpty())
            config["style"] = source;
        return stage.isValid() && buildStyle(stage.filePath("desktop"), true) &&
               writeBundle(stage.path(), title, config) && zip(stage.path(), dest);
    }
    void importBundle() {
        if (dirty && !confirm(this, "Discard unsaved edits if installation succeeds?"))
            return;
        auto path =
            QFileDialog::getOpenFileName(this, "Install a trusted NeonBox bundle", home(), "ZIP (*.zip)");
        if (path.isEmpty())
            return;
        bool ok = false;
        auto title = QInputDialog::getText(this, "Install theme bundle",
                                           activate->isChecked()
                                               ? "Install and apply theme, GTK, Qt and title bar layout as"
                                               : "Install theme and toolkit styles as",
                                           QLineEdit::Normal, QFileInfo(path).completeBaseName(), &ok)
                         .trimmed();
        if (!ok || title.isEmpty())
            return;
        try {
            auto key = readBundle(path, title, activate->isChecked());
            dirty = false;
            load(key);
            note->setText("Installed bundle · " + title);
        } catch (const S &error) {
            warn(this, error);
        }
    }
    void saveTheme(bool replace, bool exportZip) {
        S title = name->text().trimmed();
        if (replace)
            title = maker ? labelFor(source) : S(source).remove("qt6ct/");
        if (!safe(title)) {
            warn(this, "Choose a valid theme name.");
            return;
        }
        bool kde = replace && !maker && !gtk && !source.startsWith("qt6ct/");
        S filename = title + (maker || gtk ? "" : kde ? ".colors" : ".conf");
        QTemporaryDir stage;
        if (!stage.isValid())
            return;
        S src = stage.filePath(filename);
        bool ok = maker ? buildStyle(src)
                  : gtk ? writeGtk(src)
                        : writeFile(src, (kde ? QByteArray("# NeonBox palette v1\n") : QByteArray()) +
                                             paletteBytes(palette));
        if (!ok) {
            warn(this, "Could not prepare theme files.");
            return;
        }
        if (exportZip) {
            S path = QFileDialog::getSaveFileName(this, "Export theme", title + ".zip", "ZIP (*.zip)");
            if (!path.isEmpty() && !zip(stage.path(), path))
                warn(this, "Export failed.");
            return;
        }
        S dest = (maker ? styleRoot()
                  : gtk ? dataDir() + "themes/"
                  : kde ? dataDir() + "color-schemes/"
                        : NeonPaths::config() + "/qt6ct/colors/") +
                 filename;
        if (replace &&
            !confirm(this, "Replace " + title +
                               " in your personal themes? An existing personal copy will be backed up."))
            return;
        if (!installCopy(src, dest, replace)) {
            warn(this, "Could not install. If the name is already in use, choose another name or use Save "
                       "over current.");
            return;
        }
        S key = maker ? dest : gtk || kde ? title : "qt6ct/" + title;
        auto c = cfg();
        const bool refreshActive = maker && replace &&
            QFileInfo(pathFor(currentStyle(c))) == QFileInfo(pathFor(key));
        if (activate->isChecked()) {
            if (maker)
                c["style"] = key;
            else if (gtk)
                saveApplicationThemes(c, key, qtPrefs(c));
            else {
                auto prefs = qtPrefs(c);
                prefs["colors"] = key;
                saveApplicationThemes(c, gtkName(c), prefs);
            }
            apply(c, profiles());
        } else if (refreshActive) {
            // Recompile decorations without switching themes or rewriting panel settings.
            refreshDesktopStyle(c);
        }
        notifyInstall(kind, key);
        source = key;
        if (maker) {
            saved = theme;
            assets = theme.keys;
        }
        dirty = false;
        updateDelete();
        refresh();
        overwrite->setEnabled(true);
        note->setText((activate->isChecked() || refreshActive ? "Installed and applied · " : "Installed · ") +
                      title);
    }
    void load(S key) {
        if (dirty && !confirm(this, "Discard unsaved changes?")) {
            library->setCurrentIndex(library->findData(source));
            return;
        }
        loading = true;
        source = key;
        refresh();
        int index = tabs->currentIndex();
        while (tabs->count())
            delete tabs->widget(0);
        overwrite->setEnabled(!key.isEmpty() && (maker || gtk || !words("fluxbox gtk").contains(key)));
        name->setText(key.isEmpty() || (!maker && !gtk && words("fluxbox gtk").contains(key))
                          ? (maker ? "Neon Green"
                             : gtk ? "Neon GTK"
                                   : "Neon Qt")
                          : (maker ? labelFor(key) : S(key).remove("qt6ct/")) + " copy");
        if (maker) {
            QDir(tmp.filePath("pixmaps")).removeRecursively();
            theme = Theme(key, cfg());
            if (key.isEmpty()) {
                for (auto k : components()) {
                    theme.keys[k + ".color"] = k == "menu.hilite" ? "#127e50" : "#10261e";
                    theme.keys[k + ".textcolor"] = "#caffdc";
                }
                theme.keys["bordercolor"] = "#20ad72";
                theme.keys["toolbar.height"] = "28";
            }
            assets = theme.keys;
            for (auto [k, v] : assets.asKeyValueRange())
                if (k.endsWith(".pixmap") && !v.isEmpty()) {
                    S file = QFileInfo(v).fileName();
                    if (!safe(file))
                        continue;
                    S src = theme.dir + "/pixmaps/" + file;
                    if (!QFile::exists(src))
                        src = theme.dir + "/" + file;
                    if (QFileInfo(src).isFile())
                        copyTree(src, tmp.filePath("pixmaps/" + file));
                }
            theme.dir = tmp.path();
            history = {theme};
            saved = theme;
            cursor = 0;
            historyButtons();
            makerTabs();
        } else {
            auto c = cfg();
            if (!style.isEmpty())
                c["style"] = style;
            if (gtk)
                saveApplicationThemes(c, key, qtPrefs(c));
            palette = key.isEmpty() ? QApplication::style()->standardPalette() : scheme(gtk ? "gtk" : key, c);
            meta =
                gtk ? QJsonDocument::fromJson(readFile(gtkDir(key) + "/neonbox-editor.json")).object() : J();
            toolkitTabs();
        }
        tabs->setCurrentIndex(qMax(0, index));
        dirty = false;
        updateDelete();
        loading = false;
        render();
        note->setText(key.isEmpty() ? "New theme" : "Editing " + library->currentText());
        note->setToolTip(key);
    }
    void closeEvent(QCloseEvent *e) override {
        if (dirty && !confirm(this, "Discard unsaved changes?"))
            e->ignore();
    }

  public:
    Editor(L args)
        : kind(args.value(0)), source(args.value(1)), style(args.value(2)), maker(kind == "maker"),
          gtk(kind == "gtk") {
        if (!tmp.isValid())
            qFatal("Cannot create an editor workspace");
        if (source.isEmpty() || source.startsWith("--"))
            source = maker ? currentStyle(cfg())
                     : gtk ? gtkName(cfg())
                           : qtPrefs(cfg())["colors"].toString("gtk");
        setWindowTitle(maker ? "NeonBox Theme Maker"
                       : gtk ? "NeonBox GTK Theme Editor"
                             : "NeonBox Qt Theme Editor");
        resize(864, maker ? 670 : 495);
        auto l = new QVBoxLayout(this);
        auto r = line(l);
        library->setAccessibleName(maker ? "Desktop style" : gtk ? "GTK theme" : "Qt palette");
        library->setPlaceholderText("New theme");
        r->addWidget(new QLabel(library->accessibleName()));
        r->addWidget(library, 1);
        connect(library, &QComboBox::activated, this, [this] {
            if (val(library) != source)
                load(val(library));
        });
        push(r, "New", [this] { load({}); });
        if (maker)
            push(r, "Open file…", [this] {
                auto f = QFileDialog::getOpenFileName(this);
                if (!f.isEmpty())
                    load(f);
            });
        push(r, "Reset", [this] { load(source); });
        if (maker)
            deleteStyle = push(r, "Delete…", [this] {
                if (!dirty && trashStyle(this, source))
                    load(currentStyle(cfg()));
                else
                    updateDelete();
            });
        if (maker)
            for (auto k : words("gtk qt"))
                push(r, k == "gtk" ? "GTK editor…" : "Qt editor…", [=] { openEditor(this, {k}); });
        if (maker) {
            preview->setAlignment(Qt::AlignCenter);
            preview->setToolTip("Click a menu item, window control or toolbar element to edit it");
            preview->installEventFilter(this);
            preview->setFrameStyle(QFrame::StyledPanel | QFrame::Sunken);
            l->addWidget(preview);
            auto sampleButton = push(r, "Preview desktop…", [this] {
                if (desktopSample) {
                    desktopSample->window()->showNormal();
                    desktopSample->window()->raise();
                    desktopSample->window()->activateWindow();
                    return;
                }
                auto dlg = new QDialog(this);
                dlg->setAttribute(Qt::WA_DeleteOnClose);
                dlg->setWindowTitle("NeonBox — Live theme preview");
                auto v = new QVBoxLayout(dlg);
                desktopSample = new DesktopSample(theme, dlg);
                desktopSample->editTarget = [this](S k) { focusElement(k); };
                v->addWidget(desktopSample, 1);
                v->addWidget(new QLabel("Click an element to edit it. Drag a title bar to move it or "
                                        "right-click for the menu."));
                dlg->resize(800, 520);
                dlg->show();
            });
            if (args.contains("--preview"))
                QTimer::singleShot(0, sampleButton, &QPushButton::click);
        } else {
            sample = new QWidget;
            sample->setAutoFillBackground(true);
            auto h = new QHBoxLayout(sample);
            h->addWidget(new QLabel("Sample text"));
            h->addWidget(new QLineEdit("Editable text"));
            h->addWidget(new QPushButton("Button"));
            auto progress = new QProgressBar;
            progress->setValue(65);
            h->addWidget(progress);
            l->addWidget(sample);
        }
        l->addWidget(tabs, 1);
        if (!maker && !gtk)
            connect(tabs, &QTabWidget::currentChanged, this, [this] {
                if (!loading)
                    render();
            });
        r = line(l);
        r->addWidget(new QLabel("Install as"));
        r->addWidget(name, 1);
        r->addWidget(activate);
        if (maker) {
            undo = push(r, "Undo", [this] { restoreStep(-1); });
            redo = push(r, "Redo", [this] { restoreStep(1); });
            undo->setShortcut(QKeySequence::Undo);
            redo->setShortcut(QKeySequence::Redo);
        }
        r = line(l);
        note->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
        note->setTextFormat(Qt::PlainText);
        r->addWidget(note, 1);
        if (maker) {
            auto manage = push(r, "Bundle", [] {});
            auto m = new QMenu(manage);
            manage->setMenu(m);
            m->addAction("Install bundle…", this, [this] { importBundle(); });
            m->addAction("Export with GTK and Qt…", this, [this] {
                auto title = name->text().trimmed();
                if (!safe(title))
                    return warn(this, "Choose a valid theme name.");
                auto file =
                    QFileDialog::getSaveFileName(this, "Export theme bundle", title + ".zip", "ZIP (*.zip)");
                if (file.isEmpty())
                    return;
                if (!exportBundle(title, file))
                    return warn(this, "Cannot export bundle. Check image files, GTK and Qt resources.");
                note->setText("Bundle saved · " + title);
            });
        }
        push(r, "Export ZIP…", [this] { saveTheme(false, true); });
        overwrite = push(r, "Save over current…", [this] { saveTheme(true, false); });
        overwrite->setToolTip("Keep a backup and replace the personal theme. "
                              "Saving the active desktop theme refreshes it immediately.");
        activate->setChecked(!maker);
        install = push(r, maker ? "Install only" : "Install and apply", [this] { saveTheme(false, false); });
        connect(activate, &QCheckBox::toggled, this,
                [this](bool on) { install->setText(on ? "Install and apply" : "Install only"); });
        load(source);
        if (maker && args.contains("--details"))
            tabs->setCurrentIndex(7);
        if (args.contains("--fonts"))
            tabs->setCurrentIndex(6);
        if (args.contains("--buttons"))
            tabs->setCurrentIndex(5);
    }
};
void openEditor(QWidget *, L args) {
    run(exe(), args);
}
void editor(L args) {
    auto w = new Editor(args);
    w->show();
}
#include "../checks/checks.inc"
