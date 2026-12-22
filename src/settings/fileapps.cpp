#include "control.h"
#include <gio/gdesktopappinfo.h>

namespace {
const S terminalFile = "terminal.json";
S preferredTerminal() {
    return QJsonDocument::fromJson(readFile(root() + terminalFile)).object()["desktop"].toString();
}
S defaultId(S mime) {
    if (mime == "terminal")
        return preferredTerminal();
    auto info = g_app_info_get_default_for_type(mime.toUtf8(), false);
    if (!info)
        return {};
    S id = g_app_info_get_id(info);
    g_object_unref(info);
    return id;
}
S defaultLabel(const L &types) {
    L ids;
    for (auto type : types)
        ids << defaultId(type);
    ids.removeDuplicates();
    if (ids.size() > 1) {
        if (types.contains("x-scheme-handler/http") && ids.first().isEmpty() &&
            defaultId("x-scheme-handler/https").isEmpty())
            return "No default browser";
        return "Different apps by type";
    }
    if (ids.value(0).isEmpty())
        return types.contains("terminal") ? "Session default" : "No default";
    return lookup(ids.first()).name;
}
S saveDefault(const L &types, S id) {
    auto app = g_desktop_app_info_new(id.toUtf8());
    if (!app)
        return "The selected application is no longer installed.";
    S error;
    if (types == L{"terminal"}) {
        if (!writeFile(root() + terminalFile, QJsonDocument(J{{"desktop", id}}).toJson()))
            error = "Could not save the terminal preference.";
    } else {
        L failed;
        for (auto type : types) {
            GError *err = nullptr;
            if (!g_app_info_set_as_default_for_type(G_APP_INFO(app), type.toUtf8(), &err)) {
                failed << type + " · " + (err ? S::fromUtf8(err->message) : "Unable to save");
                g_clear_error(&err);
            } else if (defaultId(type) != id)
                failed << type + " · Another preference takes precedence";
        }
        if (!failed.isEmpty())
            error = "These associations did not change:\n" + failed.join('\n');
    }
    g_object_unref(app);
    return error;
}
QIcon iconFor(S name) {
    return QFileInfo(name).isAbsolute()
               ? QIcon(name)
               : QIcon::fromTheme(name, QIcon::fromTheme("application-x-executable"));
}
S pickApplication(QWidget *owner, S name, L types) {
    QDialog dialog(owner);
    dialog.setWindowTitle("Default application · " + name);
    dialog.resize(490, 480);
    auto box = new QVBoxLayout(&dialog);
    box->addWidget(sectionLabel("Choose an application for " + name));
    auto details =
        new QLabel(types == L{"terminal"} ? "Used by NeonBox for Super+Enter." : types.join("   ·   "));
    details->setWordWrap(true);
    details->setTextFormat(Qt::PlainText);
    box->addWidget(details);
    auto filter = new QLineEdit;
    filter->setPlaceholderText("Find an installed application");
    filter->setClearButtonEnabled(true);
    box->addWidget(filter);
    auto list = new QListWidget;
    list->setIconSize({22, 22});
    box->addWidget(list, 1);
    QSet<S> suggested;
    for (auto type : types) {
        if (type == "terminal")
            continue;
        auto recommended = g_app_info_get_recommended_for_type(type.toUtf8());
        for (auto l = recommended; l; l = l->next)
            suggested.insert(g_app_info_get_id(G_APP_INFO(l->data)));
        g_list_free_full(recommended, g_object_unref);
    }
    auto current = defaultId(types.first());
    QMap<S, App> entries;
    auto apps = g_app_info_get_all();
    for (auto it = apps; it; it = it->next) {
        auto info = G_APP_INFO(it->data);
        S id = g_app_info_get_id(info);
        if (id.isEmpty() || !G_IS_DESKTOP_APP_INFO(info))
            continue;
        bool terminal = S::fromUtf8(g_desktop_app_info_get_categories(G_DESKTOP_APP_INFO(info)))
                            .split(';')
                            .contains("TerminalEmulator");
        if (types == L{"terminal"} && terminal)
            suggested.insert(id);
        if (!g_app_info_should_show(info) && !suggested.contains(id) && current != id)
            continue;
        auto app = lookup(id);
        entries[(suggested.contains(id) ? "0" : "1") + app.name.toCaseFolded() + id] = app;
    }
    g_list_free_full(apps, g_object_unref);
    for (auto app : entries) {
        auto item = new QListWidgetItem(
            iconFor(app.icon), app.name + (suggested.contains(app.id) ? "   ·   Recommended" : ""), list);
        item->setData(Qt::UserRole, app.id);
        item->setToolTip(app.id);
        if (app.id == current)
            list->setCurrentItem(item);
    }
    auto row = line(box);
    auto menu = new QMenu(&dialog);
    auto browse = push(row, "From menu…", [] {});
    browse->setMenu(menu);
    push(row, "Cancel", [&] { dialog.reject(); });
    auto save = push(row, "Set default", [&] { dialog.accept(); });
    save->setDefault(true);
    save->setEnabled(list->currentItem());
    QObject::connect(list, &QListWidget::currentItemChanged, &dialog,
                     [=](QListWidgetItem *item) { save->setEnabled(item); });
    QObject::connect(filter, &QLineEdit::textChanged, &dialog, [=](S text) {
        for (int i = 0; i < list->count(); ++i) {
            auto item = list->item(i);
            item->setHidden(!(item->text() + " " + item->toolTip()).contains(text, Qt::CaseInsensitive));
        }
        if (list->currentItem() && list->currentItem()->isHidden())
            list->setCurrentRow(-1);
    });
    fillApplicationMenu(menu, cfg()["menuLayout"], [=](App app) {
        filter->clear();
        for (int i = 0; i < list->count(); ++i)
            if (list->item(i)->data(Qt::UserRole) == app.id) {
                list->setCurrentRow(i);
                return;
            }
        auto item = new QListWidgetItem(iconFor(app.icon), app.name, list);
        item->setData(Qt::UserRole, app.id);
        list->setCurrentItem(item);
    });
    if (current.isEmpty())
        list->setCurrentRow(-1);
    filter->setFocus();
    if (dialog.exec() != QDialog::Accepted || !list->currentItem())
        return {};
    return list->currentItem()->data(Qt::UserRole).toString();
}
void chooseApp(QWidget *owner, S name, L types) {
    auto desktop = pickApplication(owner, name, types);
    if (desktop.isEmpty())
        return;
    auto error = saveDefault(types, desktop);
    if (!error.isEmpty())
        warn(owner, error);
}
#include "extensions.inc"
} // namespace

int openLocation(S path) {
    QFileInfo file(path);
    if (!file.exists())
        return 1;
    auto uri = QUrl::fromLocalFile(file.absoluteFilePath()).toEncoded();
    GError *err = nullptr;
    if (g_app_info_launch_default_for_uri(uri.constData(), nullptr, &err))
        return 0;
    S why = err ? S::fromUtf8(err->message) : S("No default application found.");
    g_clear_error(&err);
    warn(nullptr, why + "\nChoose an application in NeonBox Control Center.");
    return 1;
}
int openTerminal() {
    auto id = preferredTerminal();
    if (!id.isEmpty()) {
        auto app = g_desktop_app_info_new(id.toUtf8());
        if (app) {
            bool ok = g_app_info_launch(G_APP_INFO(app), nullptr, nullptr, nullptr);
            g_object_unref(app);
            if (ok)
                return 0;
        }
    }
    for (auto cmd :
         words(qEnvironmentVariable("TERMINAL") + " xdg-terminal-exec x-terminal-emulator foot konsole kitty "
                                                  "alacritty gnome-terminal xfce4-terminal wezterm xterm"))
        if (!QStandardPaths::findExecutable(cmd).isEmpty()) {
            run(cmd);
            return 0;
        }
    warn(nullptr, "Choose a terminal in NeonBox Control Center.");
    return 1;
}
QWidget *defaultAppsPage() {
    auto page = new QWidget;
    auto box = new QVBoxLayout(page);
    box->setContentsMargins(0, 0, 0, 0);
    auto form = new QFormLayout;
    form->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
    form->setVerticalSpacing(9);
    box->addLayout(form);
    auto add = [=](S name, S icon, L types) {
        auto button = new QPushButton;
        button->setMinimumHeight(31);
        button->setStyleSheet("QPushButton {text-align:left;padding-left:10px;}");
        auto update = [=] {
            button->setIcon(controlIcon(icon));
            button->setText(defaultLabel(types).replace("&", "&&"));
            L details;
            for (auto type : types)
                details << type + " · " + defaultLabel({type});
            button->setToolTip(details.join("\n"));
        };
        update();
        QObject::connect(button, &QPushButton::clicked, page, [=] {
            chooseApp(page, name, types);
            update();
        });
        form->addRow(name, button);
        return update;
    };
    add("File manager", "system-file-manager", {"inode/directory"});
    add("Web browser", "web-browser",
        {"x-scheme-handler/http", "x-scheme-handler/https", "text/html", "application/xhtml+xml"});
    add("Email", "internet-mail", {"x-scheme-handler/mailto"});
    auto terminal = add("Terminal", "utilities-terminal", {"terminal"});
    add("Text editor", "accessories-text-editor", {"text/plain"});
    add("PDF viewer", "application-pdf", {"application/pdf"});
    add("Photos", "image-x-generic", {"image/jpeg", "image/png", "image/webp", "image/gif"});
    add("Music", "audio-x-generic", {"audio/mpeg", "audio/flac", "audio/ogg"});
    add("Video", "video-x-generic", {"video/mp4", "video/x-matroska", "video/webm"});
    box->addStretch();
    auto row = line(box);
    push(row, "Open home folder", [] { run(exe(), {"open", home()}); });
    push(row, "Open terminal", [] { run(exe(), {"terminal"}); });
    push(row, "Reset terminal", [=] {
        if (QFile::exists(root() + terminalFile) && !QFile::remove(root() + terminalFile))
            return warn(page, "Could not reset terminal.");
        terminal();
    });
    return page;
}

QWidget *fileTypesPage() {
    auto page = new QWidget;
    auto box = new QVBoxLayout(page);
    box->setContentsMargins(0, 0, 0, 0);
    auto row = line(box);
    auto filter = new QLineEdit;
    filter->setPlaceholderText("Search by extension, name or MIME type");
    filter->setClearButtonEnabled(true);
    row->addWidget(filter, 1);
    auto table = new QTreeWidget;
    table->setRootIsDecorated(false);
    table->setUniformRowHeights(true);
    table->setHeaderLabels({"File type", "Extensions", "MIME type"});
    table->header()->setSectionResizeMode(0, QHeaderView::Stretch);
    table->header()->resizeSection(1, 112);
    table->header()->resizeSection(2, 205);
    box->addWidget(table, 1);
    auto byMime = std::make_shared<QMap<S, QTreeWidgetItem *>>();
    for (auto type : QMimeDatabase().allMimeTypes()) {
        auto patterns = type.globPatterns().join(" ");
        auto item = new QTreeWidgetItem(table, {type.comment(), patterns, type.name()});
        item->setToolTip(1, patterns);
        item->setToolTip(2, type.name());
        byMime->insert(type.name(), item);
    }
    table->sortItems(0, Qt::AscendingOrder);
    auto action = line(box);
    auto label = new QLabel;
    label->setTextFormat(Qt::PlainText);
    label->setWordWrap(true);
    action->addWidget(label, 1);
    auto change = push(action, "Change application…", [=] {
        auto item = table->currentItem();
        if (!item)
            return;
        chooseApp(page, item->text(0), {item->text(2)});
        label->setText("Opens with  ·  " + defaultLabel({item->text(2)}));
    });
    auto update = [=] {
        auto item = table->currentItem();
        change->setEnabled(item);
        label->setText(item ? "Opens with  ·  " + defaultLabel({item->text(2)}) : "No matching file types");
    };
    QObject::connect(table, &QTreeWidget::currentItemChanged, page, update);
    QObject::connect(table, &QTreeWidget::itemActivated, page, [=] { change->click(); });
    QObject::connect(filter, &QLineEdit::textChanged, page, [=](S query) {
        QTreeWidgetItem *first = nullptr;
        table->setUpdatesEnabled(false);
        for (int i = 0; i < table->topLevelItemCount(); ++i) {
            auto item = table->topLevelItem(i);
            bool match = false;
            for (int c = 0; c < 3; ++c)
                match |= item->text(c).contains(query.trimmed(), Qt::CaseInsensitive);
            item->setHidden(!match);
            if (match && !first)
                first = item;
        }
        table->setCurrentItem(first);
        table->setUpdatesEnabled(true);
    });
    auto custom = new QComboBox;
    auto tools = line(box);
    auto add = push(tools, "Add extension…", [] {});
    tools->addWidget(custom, 1);
    auto remove = push(tools, "Remove extension", [] {});
    auto refresh = [=] {
        custom->clear();
        auto added = extensions();
        for (auto it = added.cbegin(); it != added.cend(); ++it) {
            auto ext = it.key(), mime = it.value();
            auto item = byMime->value(mime);
            if (!item) {
                item = new QTreeWidgetItem(table, {ext.toUpper() + " file", "", mime});
                byMime->insert(mime, item);
            }
            auto patterns = words(item->text(1));
            if (!patterns.contains("*." + ext))
                patterns << "*." + ext;
            item->setText(1, patterns.join(' '));
            item->setToolTip(1, item->text(1));
            custom->addItem("." + ext + "  ·  " + mime, ext);
        }
        custom->setVisible(!added.isEmpty());
        remove->setVisible(!added.isEmpty());
    };
    auto select = [=](S mime) {
        filter->clear();
        if (auto item = byMime->value(mime)) {
            table->setCurrentItem(item);
            table->scrollToItem(item);
        }
        update();
    };
    QObject::connect(custom, &QComboBox::activated, page, [=] {
        select(extensions().value(custom->currentData().toString()));
    });
    QObject::connect(add, &QPushButton::clicked, page, [=] {
        auto current = table->currentItem();
        auto mime = addExtension(page, current ? current->text(2) : S(), extensionName(filter->text()));
        if (!mime.isEmpty()) {
            refresh();
            select(mime);
        }
    });
    QObject::connect(remove, &QPushButton::clicked, page, [=] {
        auto ext = custom->currentData().toString();
        auto mime = extensions().value(ext);
        if (mime.isEmpty() || !confirm(page, "Remove the ." + ext + " association for this account?"))
            return;
        auto error = updateExtension(ext, {});
        if (!error.isEmpty())
            return warn(page, error);
        if (auto item = byMime->value(mime)) {
            auto patterns = words(item->text(1));
            patterns.removeAll("*." + ext);
            item->setText(1, patterns.join(' '));
            item->setToolTip(1, item->text(1));
            if (mime == ownType(ext) && patterns.isEmpty())
                delete byMime->take(mime);
        }
        refresh();
        select(mime);
    });
    refresh();
    push(row, "Identify file…", [=] {
        auto file = QFileDialog::getOpenFileName(page, "Identify file type");
        if (file.isEmpty())
            return;
        auto name = QMimeDatabase().mimeTypeForFile(file).name();
        int longest = 0;
        const auto added = extensions();
        for (auto it = added.cbegin(); it != added.cend(); ++it)
            if (it.key().size() > longest && file.endsWith("." + it.key(), Qt::CaseInsensitive)) {
                name = it.value();
                longest = it.key().size();
            }
        auto item = byMime->value(name);
        if (!item)
            return warn(page, "No registered type for this file.");
        filter->setText(name);
        table->setCurrentItem(item);
        table->scrollToItem(item);
    });
    table->setCurrentItem(byMime->value("text/plain"));
    update();
    return page;
}

int extensionChecks() {
    const auto ext = extensionName("*.NB-Test.123");
    if (ext != "nb-test.123" || !extensionName("../bad").isEmpty() ||
        !extensionName("*").isEmpty() || !extensionName("a/b").isEmpty())
        return 1;
    const auto mime = ownType(ext);
    const auto id = S("neonbox-extension-test.desktop");
    auto error = updateExtension(ext, mime, id);
    if (!error.isEmpty() || extensions().value(ext) != mime || defaultId(mime) != id ||
        updateExtension(ext, "text/plain").isEmpty()) {
        qWarning() << error << extensions() << defaultId(mime);
        return 1;
    }
    if (!updateExtension("nbalias", "text/plain").isEmpty() ||
        extensions().value("nbalias") != "text/plain" || !updateExtension("nbalias", {}).isEmpty() ||
        extensions().contains("nbalias"))
        return 1;
    QScopedPointer<QWidget> page(fileTypesPage());
    return page->findChild<QTreeWidget *>()->findItems(mime, Qt::MatchExactly, 2).size() == 1 ? 0 : 1;
}
void integrationChecks() {
    if (!qEnvironmentVariableIsEmpty("XDG_CONFIG_HOME") || !qEnvironmentVariableIsEmpty("XDG_DATA_HOME"))
        qFatal("Use isolated XDG paths for default app tests");
    S id = "neonbox-fixture.desktop";
    QDir().mkpath(dataDir() + "applications");
    if (!writeFile(dataDir() + "applications/" + id,
                   "[Desktop Entry]\nType=Application\nName=NeonBox Fixture\nNoDisplay=true\nExec=/bin/true "
                   "%U\nMimeType=text/plain;inode/directory;\n"))
        qFatal("Default app fixture");
    L types{"text/plain", "inode/directory"};
    auto error = saveDefault(types, id);
    if (!error.isEmpty() || defaultLabel(types) != "NeonBox Fixture" ||
        saveDefault(types, "nb-missing.desktop").isEmpty() || defaultId("text/plain") != id)
        qFatal("Default applications: %s", qPrintable(error));
    if (openLocation(home()) != 0)
        qFatal("Open directory");
    if (!saveDefault({"terminal"}, id).isEmpty() || preferredTerminal() != id || openTerminal() != 0)
        qFatal("Terminal selection");
    QFile::remove(root() + terminalFile);
    qInfo() << "File associations and terminal passed";
}
