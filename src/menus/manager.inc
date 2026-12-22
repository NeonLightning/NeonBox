#include "../shell/order.h"
// The editor and compositor consume the same generated menu. Preview never
// dispatches actions, even for entries loaded from an included file.
namespace {
using Item = QTreeWidgetItem;
struct MenuManager : QDialog, ApplicationFolders {
    Order windows;
    bool windowsDirty = false;
    static L parseWindowMenu(S path, L &unknown) {
        L items;
        for (auto e : fluxEntries(path)) {
            auto key = e.op == "sendto" ? S("workspace") : e.op;
            if (key == "begin" || key == "end")
                continue;
            if (!windowMenuChoices.contains(key))
                unknown << key;
            else if (!items.contains(key) || key == "separator")
                items << key;
        }
        return items;
    }
    void windowPage(QVBoxLayout *p) {
        windows.setup(p, windowMenuChoices, "Window menu");
        auto list = windows.used->model();
        auto mark = [this] {
            if (!changing)
                windowsDirty = true;
        };
        connect(list, &QAbstractItemModel::rowsInserted, this, mark);
        connect(list, &QAbstractItemModel::rowsRemoved, this, mark);
        connect(list, &QAbstractItemModel::rowsMoved, this, mark);
        auto row = line(p);
        push(row, "Import windowmenu…", [this] {
            auto path =
                QFileDialog::getOpenFileName(this, "Import window menu", home() + "/.fluxbox/windowmenu");
            if (path.isEmpty())
                return;
            if (QFileInfo(path).size() > 1048576)
                return warn(this, "File exceeds 1 MiB.");
            L unknown;
            auto items = parseWindowMenu(path, unknown);
            if (items.isEmpty())
                return warn(this, "No supported entries found.");
            if (!unknown.isEmpty() &&
                !confirm(this, "Skip unsupported entries and replace the draft? " + unknown.join(", ")))
                return;
            windows.load(items);
        });
        push(row, "Add separator", [this] { ::entry(windows.used, "separator"); });
        row->addStretch();
        push(row, "Defaults", [this] { windows.load(normalWindowMenu); });
    }
    J baseline;
    QByteArray original;
    QListWidget *sections = new QListWidget, *utilities = new QListWidget;
    QLineEdit *heading = new QLineEdit;
    QTreeWidget *custom = new QTreeWidget;
    QLabel *status = new QLabel;
    bool changing = false, layoutDirty = false, customDirty = false;
    bool dirty() const { return menuIcons->isChecked() != baseline.value("menuIcons").toBool() || windowsDirty || menuEdited || menuReset || customDirty || layoutDirty; }
    void reject() override {
        if (!dirty() || confirm(this, "Discard unsaved menu edits?"))
            QDialog::reject();
    }
    static void populate(QListWidget *list, A rows) {
        list->clear();
        for (QJsonValue entry : rows) {
            auto item = new QListWidgetItem(entry["name"].toString(), list);
            item->setData(Qt::UserRole, entry["id"].toString());
            item->setCheckState(entry["hidden"].toBool() ? Qt::Unchecked : Qt::Checked);
            item->setSizeHint({0, 29});
        }
        list->setCurrentRow(0);
    }
    static A order(QListWidget *list) {
        A result;
        for (int i = 0; i < list->count(); ++i) {
            auto item = list->item(i);
            result.append(J{{"id", item->data(Qt::UserRole).toString()},
                            {"hidden", item->checkState() == Qt::Unchecked}});
        }
        return result;
    }
    void layoutColumn(QHBoxLayout *row, S name, QListWidget *list, const MenuParts &parts) {
        auto column = new QVBoxLayout;
        row->addLayout(column, 1);
        column->addWidget(sectionLabel(name));
        list->setDragDropMode(QAbstractItemView::InternalMove);
        list->setDefaultDropAction(Qt::MoveAction);
        column->addWidget(list, 1);
        auto buttons = line(column);
        auto move = [list](int step) {
            int index = list->currentRow();
            if (index < 0 || index + step < 0 || index + step >= list->count())
                return;
            list->insertItem(index + step, list->takeItem(index));
            list->setCurrentRow(index + step);
        };
        push(buttons, "Up", [=] { move(-1); });
        push(buttons, "Down", [=] { move(1); });
        buttons->addStretch();
        push(buttons, "Defaults", [=] { populate(list, orderedParts(parts, {})); });
        auto mark = [this] {
            if (!changing)
                layoutDirty = true;
        };
        connect(list, &QListWidget::itemChanged, this, mark);
        connect(list->model(), &QAbstractItemModel::rowsMoved, this, mark);
        connect(list->model(), &QAbstractItemModel::rowsInserted, this, mark);
    }
    static FluxEntry entry(Item *item) {
        return {item->text(1), item->data(0, Qt::UserRole).toString(), item->text(2),
                item->data(1, Qt::UserRole).toString()};
    }
    static void setEntry(Item *item, const FluxEntry &e) {
        item->setText(0, e.label.isEmpty() ? titleCase(e.op) : e.label);
        item->setText(1, e.op);
        item->setText(2, e.value);
        item->setToolTip(2, e.value);
        item->setData(0, Qt::UserRole, e.label);
        item->setData(1, Qt::UserRole, e.icon);
        bool folder = e.op == "submenu";
        item->setFlags(item->flags().setFlag(Qt::ItemIsDropEnabled, folder));
        auto icon = e.icon.isEmpty() ? (folder ? "folder" : "application-x-executable") : e.icon;
        item->setIcon(0, icon.startsWith('/') ? QIcon(icon) : QIcon::fromTheme(icon));
    }
    Item *parentForNew() {
        auto item = custom->currentItem();
        if (!item)
            return custom->invisibleRootItem();
        if (item->text(1) == "submenu")
            return item;
        return item->parent() ? item->parent() : custom->invisibleRootItem();
    }
    void insert(FluxEntry e) {
        auto parent = parentForNew();
        auto item = new Item(parent);
        setEntry(item, e);
        parent->setExpanded(true);
        custom->setCurrentItem(item);
        custom->scrollToItem(item);
    }
    void appendEntries(const QList<FluxEntry> &entries, bool loading) {
        auto rootItem = custom->invisibleRootItem(), parent = rootItem;
        for (auto e : entries) {
            if (e.op == "begin") {
                if (loading && !e.label.isEmpty())
                    heading->setText(e.label);
                continue;
            }
            if (e.op == "end") {
                if (parent != rootItem)
                    parent = parent->parent() ? parent->parent() : rootItem;
                continue;
            }
            auto item = new Item(parent);
            setEntry(item, e);
            if (e.op == "submenu")
                parent = item;
        }
        custom->expandToDepth(1);
    }
    QList<FluxEntry> entries() {
        QList<FluxEntry> result;
        S title = heading->text().trimmed();
        result.append(FluxEntry{"begin", title.isEmpty() ? "NeonBox" : title, {}, {}});
        std::function<void(Item *, int)> visit = [&](Item *parent, int depth) {
            if (depth > 48)
                throw S("Limit custom folders to 48 levels.");
            for (int i = 0; i < parent->childCount(); ++i) {
                auto item = parent->child(i);
                auto e = entry(item);
                result << e;
                if (e.op == "submenu") {
                    visit(item, depth + 1);
                    result.append(FluxEntry{"end", {}, {}, {}});
                }
            }
        };
        visit(custom->invisibleRootItem(), 0);
        result.append(FluxEntry{"end", {}, {}, {}});
        return result;
    }
    void editEntry(Item *item, S op = {}) {
        FluxEntry e = item ? entry(item) : FluxEntry{op, {}, {}, {}};
        QDialog editor(this);
        editor.setWindowTitle(item ? "Edit menu entry" : "New menu entry");
        editor.setMinimumWidth(510);
        auto box = new QVBoxLayout(&editor);
        auto fields = form(box);
        auto type = combo();
        for (auto pair : MenuParts{{"exec", "Shell command"},
                                   {"launch", "Installed application"},
                                   {"submenu", "Submenu"},
                                   {"separator", "Separator"},
                                   {"nop", "Disabled label"},
                                   {"include", "Include file or folder"},
                                   {"workspaces", "Workspace list"},
                                   {"style", "Apply theme"},
                                   {"stylesdir", "Themes submenu"},
                                   {"stylesmenu", "Theme list"},
                                   {"wallpapers", "Wallpaper list"},
                                   {"config", "Settings"},
                                   {"reconfig", "Refresh menu"},
                                   {"restart", "Restart shell or compositor…"},
                                   {"exit", "Log out"},
                                   {"clientmenu", "Window list"},
                                   {"custommenu", "Separate menu file"},
                                   {"hidemenus", "Hide menus"},
                                   {"action", "Fluxbox action"}})
            type->addItem(pair.second, pair.first);
        bool other = type->findData(e.op) < 0;
        select(type, other ? "action" : e.op);
        type->setEnabled(!item || !item->childCount());
        auto label = new QLineEdit(e.label);
        auto action = new QLineEdit(other ? e.op : S());
        auto value = new QLineEdit(e.value);
        auto icon = new QLineEdit(e.icon);
        auto hint = new QLabel;
        hint->setWordWrap(true);
        fields->addRow("Type", type);
        fields->addRow("Label or path", label);
        fields->addRow("Action name", action);
        fields->addRow("Command or value", value);
        auto icons = new QHBoxLayout;
        icons->addWidget(icon, 1);
        push(icons, "Browse…", [&] {
            auto file =
                QFileDialog::getOpenFileName(&editor, "Menu icon", home(), "Images (*.svg *.png *.xpm)");
            if (!file.isEmpty())
                icon->setText(file);
        });
        fields->addRow("Icon", icons);
        auto update = [=] {
            auto tag = val(type);
            fields->setRowVisible(action, tag == "action");
            fields->setRowVisible(
                value, words("exec launch submenu style stylesdir wallpapers clientmenu custommenu restart action")
                           .contains(tag));
            label->setEnabled(tag != "separator");
            hint->setText(
                tag == "action"
                    ? "Enter a command such as NextWindow and put the window pattern in the value field."
                : tag == "restart" ? "Leave the value blank for a shell restart. Enter neonbox for a compositor replacement with confirmation."
                : tag == "submenu" ? "The optional value sets a separate title for the submenu."
                : tag == "launch"  ? "Enter a desktop file ID such as org.kde.kate.desktop."
                : tag == "exec"
                    ? "This shell command runs only when you choose the entry. Use trusted commands."
                : words("include stylesmenu wallpapers").contains(tag)
                    ? "Enter the full file or directory path in the label field."
                    : "The icon can be a system icon name or a local file.");
        };
        connect(type, &QComboBox::currentIndexChanged, &editor, update);
        update();
        box->addWidget(hint);
        auto buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
        box->addWidget(buttons);
        connect(buttons, &QDialogButtonBox::accepted, &editor, &QDialog::accept);
        connect(buttons, &QDialogButtonBox::rejected, &editor, &QDialog::reject);
        while (editor.exec() == QDialog::Accepted) {
            e = {val(type), label->isEnabled() ? label->text().trimmed() : S(),
                 value->isHidden() ? S() : value->text().trimmed(), icon->text().trimmed()};
            if (e.op == "restart" && !e.value.isEmpty() && e.value != "neonbox") {
                warn(&editor, "Use neonbox or leave the value blank.");
                continue;
            }
            if (e.op == "action") {
                e.op = action->text().trimmed().toLower();
                QByteArray scratch;
                QXmlStreamWriter xml(&scratch);
                if (!QRegularExpression("^[a-z]+$").match(e.op).hasMatch() ||
                    !writeFluxMenuAction(xml, "test", e.op + " " + e.value)) {
                    warn(&editor, "Unsupported action or invalid arguments.");
                    continue;
                }
            }
            if ((words("exec launch submenu nop include wallpapers stylesmenu").contains(e.op) &&
                 e.label.isEmpty()) ||
                (words("exec launch style stylesdir custommenu").contains(e.op) && e.value.isEmpty())) {
                warn(&editor, "Complete the label, path or command for this entry.");
                continue;
            }
            if (item)
                setEntry(item, e);
            else
                insert(e);
            break;
        }
    }
    void customPage(QVBoxLayout *p) {
        auto name = line(p);
        name->addWidget(new QLabel("Desktop menu title"));
        name->addWidget(heading, 1);
        auto row = line(p);
        auto apps = push(row, "Add from menu…", [] {});
        auto picker = new QMenu(this);
        apps->setMenu(picker);
        connect(picker, &QMenu::aboutToShow, this, [=] {
            picker->clear();
            try {
                fillApplicationMenu(picker, currentLayout(),
                                    [this](App app) { insert({"launch", app.name, app.id, app.icon}); });
            } catch (const S &why) {
                warn(this, why);
            }
        });
        push(row, "Add entry…", [=] { editEntry(nullptr, "exec"); });
        push(row, "Submenu…", [=] { editEntry(nullptr, "submenu"); });
        push(row, "Separator", [=] { insert({"separator", {}, {}, {}}); });
        row->addStretch();
        push(row, "Import…", [=] {
            auto path = QFileDialog::getOpenFileName(this, "Append Fluxbox menu", home() + "/.fluxbox/menu");
            if (path.isEmpty())
                return;
            if (QFileInfo(path).size() > 1048576)
                return warn(this, "Menu exceeds 1 MiB.");
            if (confirm(this, "Append this menu? Review imported commands and includes before applying.")) {
                auto incoming = fluxEntries(path);
                appendEntries(incoming, custom->topLevelItemCount() == 0);
            }
        });
        push(row, "Export…", [=] {
            auto path = QFileDialog::getSaveFileName(this, "Export custom menu", home() + "/neonbox.menu");
            if (path.isEmpty())
                return;
            try {
                if (path == root() + "menu" || !writeFile(path, fluxText(entries()).toUtf8() + "\n"))
                    warn(this, "Use Apply for the live menu. Choose a writable export path.");
            } catch (const S &why) {
                warn(this, why);
            }
        });
        p->addWidget(
            new QLabel("Select a submenu to add entries inside it. Drag entries to reorder or nest them."));
        custom->setHeaderLabels({"Label", "Type", "Command or value"});
        custom->setDragDropMode(QAbstractItemView::InternalMove);
        custom->setDefaultDropAction(Qt::MoveAction);
        custom->setColumnWidth(0, 285);
        custom->setColumnWidth(1, 118);
        p->addWidget(custom, 1);
        auto buttons = line(p);
        auto edit = push(buttons, "Edit…", [=] {
            if (auto item = custom->currentItem())
                editEntry(item);
        });
        connect(custom, &QTreeWidget::itemDoubleClicked, this, [=] { edit->click(); });
        auto remove = push(buttons, "Remove", [=] {
            if (auto item = custom->currentItem())
                if (!item->childCount() || confirm(this, "Remove this folder and its entries?"))
                    delete item;
        });
        auto out = push(buttons, "Move out", [=] {
            auto item = custom->currentItem();
            if (!item || !item->parent())
                return;
            auto parent = item->parent();
            auto outer = parent->parent() ? parent->parent() : custom->invisibleRootItem();
            outer->insertChild(outer->indexOfChild(parent) + 1,
                               parent->takeChild(parent->indexOfChild(item)));
            custom->setCurrentItem(item);
        });
        buttons->addStretch();
        auto updateButtons = [=](Item *item) {
            edit->setEnabled(item);
            remove->setEnabled(item);
            out->setEnabled(item && item->parent());
        };
        connect(custom, &QTreeWidget::currentItemChanged, this, updateButtons);
        connect(custom->model(), &QAbstractItemModel::rowsMoved, this,
                [=] { updateButtons(custom->currentItem()); });
        updateButtons(nullptr);
        auto mark = [this] {
            if (!changing)
                customDirty = true;
        };
        connect(heading, &QLineEdit::textChanged, this, mark);
        connect(custom, &QTreeWidget::itemChanged, this, mark);
        connect(custom->model(), &QAbstractItemModel::rowsInserted, this, mark);
        connect(custom->model(), &QAbstractItemModel::rowsRemoved, this, mark);
        connect(custom->model(), &QAbstractItemModel::rowsMoved, this, mark);
    }
    QJsonValue currentLayout() {
        if (menuReset)
            return QJsonValue(QJsonValue::Undefined);
        if (menuEdited)
            return readMenu(menuTree->invisibleRootItem());
        return baseline.value("menuLayout");
    }
    J draft() {
        J next = cfg();
        next["menuLayout"] = currentLayout();
        next["menuIcons"] = menuIcons->isChecked();
        if (windowsDirty) {
            auto items = values(windows.used);
            if (items.isEmpty() || items.count("separator") == items.size())
                throw S("Keep at least one window action.");
            next["windowMenu"] = windows.get();
        }
        if (layoutDirty) {
            next["menuTools"] = order(utilities);
            next["menuSections"] = order(sections);
        }
        return next;
    }
    void load() {
        changing = true;
        baseline = cfg();
        original = readFile(root() + "menu");
        populate(sections, orderedParts(rootParts, baseline.value("menuSections")));
        populate(utilities, orderedParts(utilityParts(), baseline.value("menuTools")));
        custom->clear();
        heading->setText("NeonBox");
        appendEntries(desktopEntries(), true);
        menuIcons->setChecked(baseline.value("menuIcons").toBool());
        reloadFolders(baseline.value("menuLayout"));
        windows.load(list(baseline.value("windowMenu"), normalWindowMenu));
        windowsDirty = changing = layoutDirty = customDirty = false;
        status->setText("Changes take effect when you apply.");
    }
    void preview() {
        auto xml = menuXml(draft(), entries());
        QXmlStreamReader reader(xml);
        QMenu popup(this);
        popup.setStyleSheet("QMenu { border: 1px solid palette(highlight); }");
        QMenu *parent = &popup;
        int level = 0;
        while (!reader.atEnd()) {
            reader.readNext();
            auto tag = reader.name().toString();
            if (reader.isEndElement() && tag == "menu") {
                if (!--level)
                    break;
                parent = qobject_cast<QMenu *>(parent->parent());
            } else if (reader.isStartElement()) {
                auto attr = reader.attributes();
                auto name = attr.value("label").toString();
                auto icon = attr.value("icon").toString();
                auto image = icon.startsWith('/') ? QIcon(icon) : QIcon::fromTheme(icon);
                if (tag == "menu") {
                    if (level++)
                        parent = parent->addMenu(image, name);
                } else if (tag == "separator") {
                    if (name.isEmpty())
                        parent->addSeparator();
                    else
                        parent->addSection(name);
                } else if (tag == "item")
                    parent->addAction(image, name)->setEnabled(!attr.hasAttribute("disabled"));
            }
        }
        popup.exec(QCursor::pos());
    }
    static bool hasAction(const QByteArray &xml) {
        QXmlStreamReader reader(xml);
        int depth = 0;
        while (!reader.atEnd()) {
            reader.readNext();
            if (reader.name() == u"menu") {
                if (reader.isStartElement())
                    ++depth;
                if (reader.isEndElement() && !--depth)
                    break;
            } else if (reader.isStartElement() && reader.name() == u"item" &&
                       !reader.attributes().hasAttribute("disabled"))
                return true;
        }
        return false;
    }
    void commit(bool notify = true) {
        if (!dirty())
            return;
        auto current = cfg();
        for (auto key : words("menuIcons menuLayout menuTools menuSections windowMenu"))
            if (current.value(key) != baseline.value(key))
                throw S("Another editor changed the menu layout. Reload before saving.");
        if (readFile(root() + "menu") != original)
            throw S("The custom menu changed on disk. Reload before saving.");
        auto next = draft();
        auto items = entries();
        auto xml = menuXml(next, items);
        if (!hasAction(xml))
            throw S("Keep at least one menu item.");
        auto path = root() + "menu";
        auto text = fluxText(items).toUtf8() + "\n";
        if (customDirty) {
            if (text.size() > 1048576)
                throw S("The custom menu exceeds 1 MiB.");
            if (!original.isEmpty() && !writeFile(path + ".before-manager", original))
                throw S("Could not back up the previous custom menu.");
            if (!writeFile(path, text))
                throw S("Cannot save custom entries.");
        }
        if (!writeFile(root() + "settings.json", QJsonDocument(next).toJson()) || !menu()) {
            if (customDirty)
                writeFile(path, original);
            writeFile(root() + "settings.json", QJsonDocument(current).toJson());
            throw S("Failed to write the menu configuration.");
        }
        if (notify)
            reload();
        original = readFile(path);
        baseline = next;
        windowsDirty = menuReset = menuEdited = customDirty = layoutDirty = false;
        status->setText("Menu applied.");
    }
    MenuManager() {
        setWindowTitle("NeonBox Menu Manager");
        resize(884, 590);
        auto box = new QVBoxLayout(this);
        auto tabs = new QTabWidget;
        box->addWidget(tabs, 1);
        auto p = page(tabs, "Layout");
        p->addWidget(new QLabel(
            "Drag to reorder. Uncheck entries to hide them. Installed tools appear when available."));
        auto columns = line(p);
        layoutColumn(columns, "Desktop menu", sections, rootParts);
        layoutColumn(columns, "NeonBox submenu", utilities, utilityParts());
        customPage(page(tabs, "Custom entries"));
        windowPage(page(tabs, "Window menu"));
        menuPage(page(tabs, "Applications"), cfg().value("menuLayout"));
        auto row = line(box);
        row->addWidget(status, 1);
        push(row, "Reload", [this] {
            if (!dirty() || confirm(this, "Discard unsaved edits and reload?"))
                load();
        });
        push(row, "Preview", [this] {
            try {
                preview();
            } catch (const S &why) {
                warn(this, why);
            }
        });
        push(row, "Close", [this] { reject(); });
        push(row, "Apply", [this] {
            try {
                commit();
            } catch (const S &why) {
                warn(this, why);
            }
        });
        for (auto b : findChildren<QPushButton *>())
            b->setAutoDefault(false);
        load();
    }
};
} // namespace
static int manageMenu() {
    MenuManager dialog;
    dialog.exec();
    return 0;
}
static void managerChecks() {
    auto before = readFile(root() + "settings.json");
    auto previous = readFile(root() + "menu");
    auto initial = cfg();
    initial.remove("menuIcons");
    save("settings.json", initial);
    MenuManager editor;
    try {
        editor.menuIcons->setChecked(true);
        editor.commit(false);
        if (!cfg().value("menuIcons").toBool() || editor.dirty())
            qFatal("Menu Manager first Apply");
        editor.menuIcons->setChecked(false);
        editor.commit(false);
        MenuManager reopened;
        if (reopened.menuIcons->isChecked() || reopened.dirty())
            qFatal("Menu Manager repeated Apply");
    } catch (const S &why) {
        qFatal("%s", qPrintable(why));
    }
    editor.heading->setText("Test desktop");
    editor.insert({"submenu", "My tools", "Shortcuts", {}});
    editor.insert({"exec", "A ) test", "printf '%s' ${HOME}", "utilities-terminal"});
    editor.sections->item(7)->setCheckState(Qt::Unchecked);
    editor.utilities->item(0)->setCheckState(Qt::Unchecked);
    auto config = editor.draft();
    auto xml = menuXml(config, editor.entries());
    auto rootPart = xml.split('\n').first();
    if (!rootPart.contains("Test desktop") || !xml.contains("A ) test") ||
        xml.contains("label=\"Log out\"") || xml.contains(" settings\""))
        qFatal("Menu Manager layout");
    QTemporaryDir tmp;
    auto path = tmp.filePath("menu");
    if (!writeFile(path, fluxText(editor.entries()).toUtf8()) ||
        fluxEntries(path).size() != editor.entries().size() || fluxEntries(path).at(2).label != "A ) test")
        qFatal("Menu Manager round trip");
    try {
        L skipped;
        if (!writeFile(path, "[begin]\n[shade]\n[sendto]\n[layer]\n[alpha]\n[settitledialog]\n[extramenus]\n["
                             "close]\n[end]\n"))
            qFatal("Window fixture");
        auto win = MenuManager::parseWindowMenu(path, skipped);
        if (!skipped.isEmpty() || win != words("shade workspace layer alpha settitledialog extramenus close"))
            qFatal("Window import");
        editor.windows.load(win);
        xml = menuXml(editor.draft(), editor.entries());
        if (!xml.contains("window-layer") || !xml.contains("window-alpha") || !xml.contains("Rename window"))
            qFatal("Window menu XML");
        editor.commit(false);
        MenuManager restored;
        if (restored.dirty() || values(restored.windows.used) != win ||
            restored.heading->text() != "Test desktop" ||
            restored.sections->item(7)->checkState() != Qt::Unchecked ||
            restored.utilities->item(0)->checkState() != Qt::Unchecked ||
            fluxText(restored.entries()) != fluxText(editor.entries()) ||
            readFile(root() + "menu.xml") != xml)
            qFatal("Menu Manager save and reopen");
        for (int i = 0; i < restored.sections->count(); ++i)
            restored.sections->item(i)->setCheckState(Qt::Unchecked);
        if (MenuManager::hasAction(menuXml(restored.draft(), restored.entries())))
            qFatal("Empty desktop menu");
    } catch (const S &why) {
        qFatal("%s", qPrintable(why));
    }
    if (previous.isEmpty())
        QFile::remove(root() + "menu");
    else
        writeFile(root() + "menu", previous);
    if (before.isEmpty())
        QFile::remove(root() + "settings.json");
    else
        writeFile(root() + "settings.json", before);
    menu();
    qInfo() << "Menu Manager hierarchy, visibility, escaping and persistence passed";
}
