#include "../common/auth.h"
#include "../menus/appfolders.h"
#include "../shell/order.h"
#include "../shell/zones.h"
class Settings : public QWidget, public ApplicationFolders {
    friend void settingsCheck();
    J c = cfg(), commands = QJsonDocument::fromJson(readFile(root() + "commands.json")).object(),
      wall = c["background"].toObject(), defaultWall = wall, wallOverrides = c["backgrounds"].toObject();
    QComboBox *wallScreen = combo();
    QCheckBox *inherit = new QCheckBox("Use default wallpaper");
    QMap<S, QPushButton *> wallColors;
    QListWidget *folders = new QListWidget;
    QSpinBox *rotation = spin(0, 1440, 0, " min");
    QCheckBox *recursive = new QCheckBox("Include subfolders");
    QWidget *randomPanel = new QWidget;
    QFormLayout *wallForm = nullptr;
    QPushButton *chooseImage = nullptr;
    int previewRequest = 0;
    S sample;

    A profilesList = profiles(), savedPanels = profilesList;
    int idx = -1;
    QList<QWidget *> barControls;
    QTabWidget *toolbarPages = new QTabWidget;
    QComboBox *windowMode = combo({"reserve", "above", "below"});
    QComboBox *gapScreen = combo();
    QMap<S, QSpinBox *> gaps;
    QLabel *gapPreview = new QLabel;
    void drawGaps() {
        auto size = gapScreen->currentData(Qt::UserRole + 1).toSize();
        if (size.isEmpty())
            return;
        auto values = c["edgeGaps"].toObject().value(val(gapScreen)).toObject();
        for (auto it = gaps.begin(); it != gaps.end(); ++it) {
            QSignalBlocker block(it.value());
            it.value()->setValue(values[it.key()].toInt());
        }
        auto area = size.scaled(370, 150, Qt::KeepAspectRatio);
        auto inner = QRect(QPoint(), size).adjusted(gaps["left"]->value(), gaps["top"]->value(),
                                                     -gaps["right"]->value(), -gaps["bottom"]->value());
        QPixmap image(area);
        image.fill(palette().mid().color());
        QPainter painter(&image);
        painter.scale(double(area.width()) / size.width(), double(area.height()) / size.height());
        if (!inner.isEmpty())
            painter.fillRect(inner, palette().highlight());
        painter.end();
        gapPreview->setPixmap(image);
    }
    void editGaps(QVBoxLayout *page) {
        auto note = new QLabel("Keep maximized and tiled windows away from these edges. "
                               "Gaps add to reserved toolbar space. Fullscreen ignores them.");
        note->setWordWrap(true);
        page->addWidget(note);
        auto f = form(page);
        f->addRow("Screen", gapScreen);
        for (auto side : words("top right bottom left")) {
            auto field = spin(0, 16384, 0, " px");
            field->setSpecialValueText("No gap");
            gaps[side] = field;
            f->addRow(titleCase(side), field);
            connect(field, &QSpinBox::valueChanged, this, [this, side](int amount) {
                S slot = val(gapScreen);
                if (slot.isEmpty())
                    return;
                auto map = c["edgeGaps"].toObject();
                auto current = map[slot].toObject();
                if (amount)
                    current[side] = amount;
                else
                    current.remove(side);
                if (current.isEmpty())
                    map.remove(slot);
                else
                    map[slot] = current;
                c["edgeGaps"] = map;
                drawGaps();
            });
        }
        push(page, "Clear gaps on this screen", [this] {
            for (auto field : gaps)
                field->setValue(0);
        });
        gapPreview->setAlignment(Qt::AlignCenter);
        page->addWidget(gapPreview, 1);
        connect(gapScreen, &QComboBox::currentIndexChanged, this, [this] { drawGaps(); });
        drawGaps();
    }
    Shortcuts shortcuts;
    QComboBox *taskFilter = combo(words("any visible minimized")),
              *taskAlign = combo(words("fill start center end")),
              *placement = combo(words("center automatic cursor cascade")),
              *tabMode = combo(words("embedded above below left right")),
              *tabAlign = combo(words("start center end"));
    QComboBox *switchMode = combo(words("cards list none"));
    QSpinBox *switchWidth = spin(160, 360, c["switchWidth"].toInt(248), " px");
    QSpinBox *tabLength = spin(0, 2048, 0, " px");
    QCheckBox *hoverTabs = new QCheckBox("Select a tab when the pointer moves over it");
    QSpinBox *taskSize = spin(20, 1600, 150, " px");
    QCheckBox *allDesktops = new QCheckBox("All workspaces"),
              *warp = new QCheckBox("Drag past an outer screen edge to switch workspaces"),
              *outline = new QCheckBox("Show outlines while moving and resizing");
    QMap<S, QPlainTextEdit *> files;
    QMap<S, QByteArray> original;
    void fileEditor(QVBoxLayout *layout, S id, S hint, S example) {
        original[id] = readFile(root() + id);
        auto edit = files[id] = new QPlainTextEdit(S::fromUtf8(original[id]));
        auto header = new QLabel(hint);
        header->setWordWrap(true);
        layout->addWidget(header);
        edit->setPlaceholderText(example);
        edit->setFont(QFontDatabase::systemFont(QFontDatabase::FixedFont));
        layout->addWidget(edit, 1);
        auto r = line(layout);
        if (id == "apps") {
            push(r, "Pick on screen…", [=] { inspectWindow(edit, true); });
            push(r, "From open window…", [=] { inspectWindow(edit); });
            auto revise = push(r, "Edit rule…", [edit] { editWindowRule(edit); });
            auto update = [edit, revise] { revise->setEnabled(!edit->document()->isEmpty()); };
            connect(edit, &QPlainTextEdit::textChanged, revise, update);
            update();
        }
        push(r, "Import…", [=] {
            S path = QFileDialog::getOpenFileName(this, "Import " + id, home() + "/.fluxbox/" + id);
            if (path.isEmpty())
                return;
            if (QFileInfo(path).size() > 1048576)
                return warn(this, "File is too large.");
            auto contents = S::fromUtf8(readFile(path));
            if (id == "mouse") {
                L errors;
                contents = importMouse(contents, &errors);
                QMessageBox review(
                    QMessageBox::Information, "Import mouse bindings",
                    S("%1 mouse bindings found. %2 lines skipped. Review commands before applying.")
                        .arg(contents.isEmpty() ? 0 : contents.count('\n') + 1)
                        .arg(errors.size()),
                    QMessageBox::Cancel, this);
                review.setDetailedText(contents + "\n" + errors.join('\n'));
                if (!contents.isEmpty())
                    review.addButton("Append", QMessageBox::AcceptRole);
                review.exec();
                if (!review.clickedButton() ||
                    review.buttonRole(review.clickedButton()) != QMessageBox::AcceptRole)
                    return;
            } else if (id == "menu") {
                contents = importFluxMenu(path);
            }
            edit->appendPlainText(contents);
        });
        push(r, "Insert example", [=] { edit->appendPlainText(example); });
        push(r, "Reload", [=] {
            if (edit->document()->isModified() && !confirm(this, "Discard edits and reload this file?"))
                return;
            original[id] = readFile(root() + id);
            edit->setPlainText(S::fromUtf8(original[id]));
        });
        r->addStretch();
    }
    QTabWidget *tabs = new QTabWidget;
    QLabel *status = new QLabel, *preview = new QLabel, *wallPreview = new QLabel;
    QComboBox *themes = combo(), *bars = combo(), *screen = combo(),
              *edge = combo(words("bottom top left right")), *align = combo(words("left center right")),
              *unit = combo({"%", "px"}), *scope = combo({"screen", "all"}),
              *focus = combo({"ClickToFocus", "FocusUnderMouse", "StrictMouseFocus"}),
              *mode = combo({"theme", "strip", "custom"}), *gtk = combo(), *qt = combo(), *colors = combo(),
              *kind = combo(words("solid gradient image random")),
              *direction = combo(words("vertical horizontal diagonal")),
              *fit = combo(words("fill fit stretch center"));
    QSpinBox *widthBox = spin(1, 16384, 80), *heightBox = spin(0, 150, 0, " px"),
             *opacity = spin(0, 100, 0, " %"), *snap = spin(0, 200, c.contains("WindowSnapZone") ? c["WindowSnapZone"].toVariant().toInt() : 12),
             *titleHeight = spin(10, 64, c["height"].toInt(21), " px");
    QCheckBox *enabled = new QCheckBox("Enabled"), *autoHide = new QCheckBox("Auto-hide"),
              *arrows = new QCheckBox("Task arrows"), *workspaceArrows = new QCheckBox("Workspace arrows"),
              *raise = new QCheckBox("Raise on focus");
    QCheckBox *taskPreviews = new QCheckBox("Show window previews on hover");
    QSpinBox *previewDelay = spin(0, 2000, 550, " ms"), *previewWidth = spin(160, 420, 280, " px");
    QMap<S, QSpinBox *> alphas;
    QListWidget *pins = new QListWidget, *desks = new QListWidget;
    Order order, title, task, trayOrder, windowActions;
    QComboBox *displayMode = combo(words("text icons both")),
              *groupMode = combo(words("none tabs application"));
    QSpinBox *lockMinutes = spin(0, 1440, 0, " min"), *blankMinutes = spin(0, 1440, 0, " min");
    QSpinBox *suspendMinutes = spin(0, 1440, 0, " min");
    QCheckBox *lockSleep = new QCheckBox("Lock before suspend"),
              *notifications = new QCheckBox("Start NeonBox notifications at login");
    QLineEdit *clockFormat = new QLineEdit;
    void store() {
        if (idx < 0 || idx >= profilesList.size())
            return;
        auto b = profilesList.at(idx).toObject();
        // A display refresh can temporarily select the first row. Only a user
        // selection may reassign an existing named toolbar to a different port.
        if (b["output"].toString().isEmpty()) {
            b["screen"] = screen->currentData().toInt();
            b["output"] = screen->currentData(Qt::UserRole + 1).toString();
        }
        b["enabled"] = enabled->isChecked();
        b["autoHide"] = autoHide->isChecked();
        b["windowMode"] = val(windowMode);
        b["taskArrows"] = arrows->isChecked();
        b["workspaceArrows"] = workspaceArrows->isChecked();
        b["width"] = widthBox->value();
        b["unit"] = val(unit);
        b["height"] = heightBox->value();
        b["opacity"] = opacity->value();
        b["edge"] = val(edge);
        b["align"] = val(align);
        b["tasks"] = val(scope);
        b["taskPreviews"] = taskPreviews->isChecked();
        b["previewDelay"] = previewDelay->value();
        b["previewWidth"] = previewWidth->value();
        b["taskDisplay"] = val(displayMode);
        b["taskGroup"] = val(groupMode);
        b["trayOrder"] = trayOrder.get();
        b["clockFormat"] = clockFormat->text();
        b["taskFilter"] = val(taskFilter);
        b["taskAlign"] = val(taskAlign);
        b["taskSize"] = taskSize->value();
        b["allDesktops"] = allDesktops->isChecked();
        b["launch"] = A::fromStringList(values(pins));
        b["order"] = order.get();
        b["taskMenu"] = task.get();
        profilesList[idx] = b;
    }
    void addPin(S id, bool reveal = true) {
        if (reveal)
            order.load(withQuicklinks(values(order.used)));
        if (values(pins).contains(id))
            return;
        auto a = lookup(id);
        entry(pins, id, commands.value(id).toObject()["name"].toString(a.name));
        pins->item(pins->count() - 1)->setIcon(QIcon::fromTheme(a.icon));
    }
    void load(int i) {
        if (i < 0 || i >= profilesList.size())
            return;
        idx = i;
        auto b = profilesList.at(i).toObject();
        S output = b["output"].toString();
        int match = output.isEmpty() ? screen->findData(b["screen"].toInt())
                                     : screen->findData(output, Qt::UserRole + 1);
        screen->setCurrentIndex(qMax(0, match));
        enabled->setChecked(b["enabled"].toBool(true));
        autoHide->setChecked(b["autoHide"].toBool());
        select(windowMode, b["windowMode"].toString("reserve"));
        windowMode->setEnabled(!autoHide->isChecked());
        arrows->setChecked(b["taskArrows"].toBool(true));
        workspaceArrows->setChecked(b["workspaceArrows"].toBool(true));
        select(unit, b["unit"].toString("%"));
        widthBox->setValue(b["width"].toInt(100));
        heightBox->setValue(b["height"].toInt());
        opacity->setValue(b["opacity"].toInt());
        select(edge, b["edge"].toString());
        select(align, b["align"].toString("center"));
        select(scope, b["tasks"].toString("screen"));
        select(displayMode, b["taskDisplay"].toString());
        select(groupMode, b["taskGroup"].toString());
        taskPreviews->setChecked(b["taskPreviews"].toBool(true));
        previewDelay->setValue(b["previewDelay"].toInt(550));
        previewWidth->setValue(b["previewWidth"].toInt(280));
        trayOrder.load(list(b["trayOrder"], trayOrder.choices));
        clockFormat->setText(b["clockFormat"].toString());
        select(taskFilter, b["taskFilter"].toString());
        select(taskAlign, b["taskAlign"].toString());
        taskSize->setValue(b["taskSize"].toInt(150));
        allDesktops->setChecked(b["allDesktops"].toBool());
        order.load(list(b["order"], parts()));
        task.load(list(b["taskMenu"], ::actions()));
        pins->clear();
        for (auto id : list(b["launch"]))
            addPin(id, false);
    }
    void rebuildBars(int index) {
        QSignalBlocker block(bars);
        bars->clear();
        for (auto control : barControls)
            control->setEnabled(!profilesList.isEmpty());
        if (profilesList.isEmpty()) {
            idx = -1;
            bars->setPlaceholderText("No toolbars · choose Add to create one");
            return;
        }
        int i = 0;
        for (auto v : profilesList) {
            auto b = v.toObject();
            bars->addItem(b["name"].toString("Toolbar " + S::number(++i)) + "  ·  Screen " +
                          (b["output"].toString().isEmpty() ? S::number(1 + b["screen"].toInt())
                                                            : b["output"].toString()));
        }
        bars->setCurrentIndex(index);
        load(index);
    }
    void editCommand(bool edit) {
        S id = edit ? selected(pins) : "flux-command-" + uid() + ".desktop";
        if (edit && !commands.contains(id))
            return;
        auto old = commands.value(id).toObject();
        QDialog dialog(this);
        dialog.setWindowTitle("Quicklink command");
        QFormLayout f(&dialog);
        QLineEdit name(old["name"].toString()), cmd(old["command"].toString()),
            icon(old["icon"].toString("utilities-terminal"));
        f.addRow("Name", &name);
        f.addRow("Command", &cmd);
        f.addRow("Icon name or path", &icon);
        QDialogButtonBox buttons(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
        f.addRow(&buttons);
        connect(&buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
        connect(&buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
        dialog.resize(510, 150);
        if (!dialog.exec() || cmd.text().isEmpty() || name.text().isEmpty())
            return;
        commands[id] = J{{"name", name.text()}, {"command", cmd.text()}, {"icon", icon.text()}};
        if (edit)
            pins->currentItem()->setText(name.text());
        else
            addPin(id);
    }
    void appMenu() {
        auto m = new QMenu(this);
        m->setAttribute(Qt::WA_DeleteOnClose);
        for (const auto &id : words("@file-manager @terminal")) {
            auto item = lookup(id);
            m->addAction(QIcon::fromTheme(item.icon), item.name, this, [this, id] { addPin(id); });
        }
        m->addSeparator();
        try {
            QJsonValue layout = menuReset ? QJsonValue() : c.value("menuLayout");
            if (menuEdited && !menuReset)
                layout = readMenu(menuTree->invisibleRootItem());
            fillApplicationMenu(m, layout, [this](App a) { addPin(a.id); });
        } catch (const S &error) {
            delete m;
            return warn(this, error);
        }
        if (!commands.isEmpty()) {
            auto saved = m->addMenu("Saved commands");
            for (auto id : commands.keys())
                saved->addAction(commands.value(id).toObject()["name"].toString(), this, [=] { addPin(id); });
        }
        m->popup(QCursor::pos());
    }
    QList<Fn> iconPreviews;
    QComboBox *desktopIcons = combo();
    QComboBox *pointerTheme = combo();
    QSpinBox *pointerSize = spin(12, 128, c["cursorSize"].toInt(24), " px");
    QCheckBox *perStyleApps = new QCheckBox("Remember application themes per NeonBox theme");
    QPushButton *deleteStyle = nullptr;
    void removeStyle() {
        S path = val(themes);
        if (!trashStyle(this, path))
            return;
        loadStyles(currentStyle(cfg()));
        status->setText("Moved to Trash · " + labelFor(path));
    }
    void loadStyles(S path) {
        QSignalBlocker block(themes);
        themes->clear();
        gtk->clear();
        for (auto k : gtkThemes())
            gtk->addItem(k, k);
        fillPalettes(colors);
        QSignalBlocker blockMode(perStyleApps);
        perStyleApps->setChecked(c["perStyleApps"].toBool());
        auto styles = installedStyles();
        if (!styles.contains(path))
            styles << path;
        for (const auto &k : styles)
            styleChoice(themes, k);
        select(themes, path);
        for (const auto &preview : iconPreviews)
            preview();
        showStyle(true);
    }
    void showThemeValue(QSpinBox *box, S label, S value) {
        const S text = label + " · " + value;
        box->setSpecialValueText(text);
        box->setToolTip(text + "\nSet to 0 to follow the theme.");
    }
    void showApplicationThemes() {
        auto config = c;
        config["style"] = val(themes);
        config["perStyleApps"] = perStyleApps->isChecked();
        select(gtk, gtkName(config));
        auto pref = qtPrefs(config);
        select(qt, pref["style"].toString("Fusion"));
        select(colors, pref["colors"].toString("gtk"));
    }
    void showStyle(bool reloadApps = false) {
        S path = val(themes);
        if (path.isEmpty())
            return;
        deleteStyle->setEnabled(!removableStyle(path).isEmpty());
        deleteStyle->setToolTip(
            deleteStyle->isEnabled()
                ? "Move this desktop style to the Trash"
                : "Only inactive personal Fluxbox and NeonBox Openbox styles can be deleted");
        auto cfg = c;
        cfg["style"] = path;
        if (reloadApps || perStyleApps->isChecked())
            showApplicationThemes();
        Theme t(path, cfg);
        showThemeValue(heightBox, "Theme height", S::number(t.num("toolbar.height", 24, 70)) + " px");
        mode->setItemText(0, "Use theme height · " +
                                 S::number(qMax(1, t.num("window.title.height", 21, 64))) + " px");
        preview->setPixmap(t.preview(cfg));
        for (auto k : alphaKeys())
            if (alphas.contains(k))
                alphas[k]->setValue(qRound(t.alpha[k].toInt() / 2.55));
        showThemeValue(opacity, "Theme opacity", S::number(alphas["toolbar"]->value()) + "%");
    }
    void addFolder(S path) {
        QFileInfo info(path);
        if (path.isEmpty() || !info.isDir() || !info.isReadable())
            return warn(this, "Select a readable wallpaper folder.");
        path = info.canonicalFilePath();
        if (path.isEmpty())
            return;
        auto known = folders->findItems(path, Qt::MatchExactly | Qt::MatchCaseSensitive);
        if (!known.isEmpty()) {
            folders->setCurrentItem(known.first());
            return;
        }
        auto item = new QListWidgetItem(path, folders);
        item->setToolTip(path);
        folders->setCurrentItem(item);
        refreshWall();
    }
    void chooseFolder() {
        S start = QStandardPaths::writableLocation(QStandardPaths::PicturesLocation);
        if (folders->count())
            start = QFileInfo(folders->item(folders->count() - 1)->text()).absolutePath();
        QFileDialog dialog(this, "Add wallpaper folder", QDir(start).exists() ? start : home());
        dialog.setOption(QFileDialog::DontUseNativeDialog);
        dialog.setFileMode(QFileDialog::Directory);
        dialog.setOption(QFileDialog::ShowDirsOnly);
        dialog.setLabelText(QFileDialog::Accept, "Add folder");
        auto places = dialog.sidebarUrls();
        auto place = [&](const S &folder) {
            auto url = QUrl::fromLocalFile(folder);
            if (!places.contains(url) && QDir(folder).exists())
                places << url;
        };
        for (auto root : L{"/mnt", "/media", "/run/media"})
            place(root);
        for (const auto &drive : QStorageInfo::mountedVolumes()) {
            auto path = drive.rootPath();
            if (drive.isValid() && drive.isReady() &&
                (path.startsWith("/mnt/") || path.startsWith("/media/") || path.startsWith("/run/media/")))
                place(path);
        }
        dialog.setSidebarUrls(places);
        if (dialog.exec() == QDialog::Accepted)
            addFolder(dialog.selectedFiles().value(0));
    }
    void loadWall() {
        auto output = val(wallScreen);
        QSignalBlocker bk(kind), bd(direction), bf(fit), bi(inherit);
        inherit->setVisible(!output.isEmpty());
        inherit->setChecked(!output.isEmpty() && !wallOverrides.contains(output));
        wall = wallOverrides.value(output).toObject(defaultWall);
        QSignalBlocker br(rotation), bs(recursive);
        folders->clear();
        for (auto path : list(wall["folders"]))
            (new QListWidgetItem(path, folders))->setToolTip(path);
        rotation->setValue(wall["minutes"].toInt());
        recursive->setChecked(wall["recursive"].toBool());
        sample.clear();
        select(kind, wall["kind"].toString());
        select(direction, wall["direction"].toString());
        select(fit, wall["mode"].toString());
        for (auto [k, b] : wallColors.asKeyValueRange())
            swatch(b, QColor(wall[k].toString(k == "first" ? "#000000" : "#00784a")));
        refreshWall();
    }
    void refreshWall() {
        wall["kind"] = val(kind);
        wall["direction"] = val(direction);
        wall["mode"] = val(fit);
        bool random = val(kind) == "random";
        wallForm->setRowVisible(direction, val(kind) == "gradient");
        wallForm->setRowVisible(wallColors["last"], val(kind) == "gradient");
        wallForm->setRowVisible(fit, random || val(kind) == "image");
        chooseImage->setVisible(val(kind) == "image");
        randomPanel->setVisible(random);
        if (random) {
            A paths;
            for (int i = 0; i < folders->count(); ++i)
                paths.append(folders->item(i)->text());
            wall["folders"] = paths;
            wall["recursive"] = recursive->isChecked();
            wall["minutes"] = rotation->value();
        }
        if (val(wallScreen).isEmpty())
            defaultWall = wall;
        else if (!inherit->isChecked())
            wallOverrides[val(wallScreen)] = wall;
        int request = ++previewRequest;
        wallPreview->setToolTip({});
        if (!random) {
            wallPreview->setPixmap(QPixmap::fromImage(wallpaper(wall, {500, 245})));
            return;
        }
        if (!folders->count()) {
            wallPreview->setText("Add one or more folders to preview a random image.");
            return;
        }
        wallPreview->setText("Loading sample…");
        pickWallpaper(this, wall, {400, 180}, sample, [this, request](WallpaperPick pick) {
            if (request != previewRequest)
                return;
            sample = pick.path;
            if (pick.image.isNull()) {
                wallPreview->setText("No readable pictures found. Check the folders and subfolder option.");
                return;
            }
            wallPreview->setToolTip(sample);
            wallPreview->setPixmap(QPixmap::fromImage(pick.image));
        });
    }
    QComboBox *primaryLayout = combo(), *secondLayout = combo(), *switchLayout = combo();
    QCheckBox *pointer = new QCheckBox("Customize pointer settings"),
              *flat = new QCheckBox("Flat acceleration"),
              *leftHanded = new QCheckBox("Swap left and right buttons"),
              *natural = new QCheckBox("Natural scrolling");
    QSpinBox *pointerSpeed = spin(-100, 100, 0, " %"), *repeatRate = spin(0, 100, 25, " keys/s"),
             *repeatDelay = spin(100, 2000, 600, " ms");
    void inputPage(QVBoxLayout *p) {
        auto prefs = c["input"].toObject();
        p->addWidget(sectionLabel("Keyboard"));
        auto f = form(p);
        primaryLayout->addItem("System default", S());
        secondLayout->addItem("None", S());
        bool layouts = false;
        for (auto line : readFile("/usr/share/X11/xkb/rules/evdev.lst").split('\n')) {
            if (line.startsWith('!')) {
                layouts = line.trimmed() == "! layout";
                continue;
            }
            if (!layouts)
                continue;
            S text = S::fromUtf8(line).simplified();
            if (text.isEmpty())
                continue;
            S id = text.section(' ', 0, 0);
            for (auto box : {primaryLayout, secondLayout})
                box->addItem(text.section(' ', 1) + "  (" + id + ")", id);
        }
        switchLayout->addItem("Alt + Shift", "grp:alt_shift_toggle");
        switchLayout->addItem("Ctrl + Shift", "grp:ctrl_shift_toggle");
        switchLayout->addItem("Both Shift keys", "grp:shifts_toggle");
        switchLayout->addItem("Caps Lock", "grp:caps_toggle");
        select(primaryLayout, prefs["layout"].toString());
        select(secondLayout, prefs["secondary"].toString());
        select(switchLayout, prefs["switch"].toString());
        auto update = [this] {
            secondLayout->setEnabled(primaryLayout->currentIndex() > 0);
            switchLayout->setEnabled(secondLayout->isEnabled() && secondLayout->currentIndex() > 0);
        };
        for (auto box : {primaryLayout, secondLayout})
            connect(box, &QComboBox::currentIndexChanged, this, update);
        update();
        f->addRow("Layout", primaryLayout);
        f->addRow("Second layout", secondLayout);
        f->addRow("Switch layouts", switchLayout);
        repeatRate->setValue(prefs["rate"].toInt(25));
        repeatDelay->setValue(prefs["delay"].toInt(600));
        repeatRate->setSpecialValueText("Off");
        f->addRow("Repeat rate", repeatRate);
        f->addRow("Repeat delay", repeatDelay);
        p->addWidget(sectionLabel("Mouse and touchpad"));
        p->addWidget(pointer);
        auto controls = new QWidget;
        auto fields = new QFormLayout(controls);
        fields->setContentsMargins(0, 0, 0, 0);
        fields->addRow("Pointer speed", pointerSpeed);
        fields->addRow(flat);
        fields->addRow(leftHanded);
        fields->addRow(natural);
        p->addWidget(controls);
        pointerSpeed->setValue(prefs["speed"].toInt());
        flat->setChecked(prefs["flat"].toBool());
        leftHanded->setChecked(prefs["left"].toBool());
        natural->setChecked(prefs["natural"].toBool());
        pointer->setChecked(prefs["pointer"].toBool());
        controls->setEnabled(pointer->isChecked());
        connect(pointer, &QCheckBox::toggled, controls, &QWidget::setEnabled);
        p->addStretch();
    }
    void commit() {
        auto emptyFolders = [](J opts) {
            return opts["kind"] == "random" && list(opts["folders"]).isEmpty();
        };
        if (emptyFolders(defaultWall))
            return warn(this, "Add a folder for the default random wallpaper.");
        for (auto output : wallOverrides.keys())
            if (emptyFolders(wallOverrides.value(output).toObject()))
                return warn(this, "Add a wallpaper folder for " + output + " or use the default wallpaper.");
        for (int i = 0; i < gapScreen->count(); ++i) {
            auto size = gapScreen->itemData(i, Qt::UserRole + 1).toSize();
            auto v = c["edgeGaps"].toObject().value(gapScreen->itemData(i).toString()).toObject();
            if (v.isEmpty())
                continue;
            if (v["left"].toInt() + v["right"].toInt() > qMax(0, size.width() - 160) ||
                v["top"].toInt() + v["bottom"].toInt() > qMax(0, size.height() - 120))
                return warn(this, "Reduce the edge gaps on " + gapScreen->itemText(i) +
                                  " to leave at least 160 × 120 pixels.");
        }
        auto live = profiles();
        if (live != savedPanels) {
            if (!confirm(
                    this,
                    "The toolbar list changed outside Settings. Replace it with the list in this window?"))
                return;
        }
        store();
        L names;
        for (int i = 0; i < desks->count(); i++) {
            auto name = desks->item(i)->text().trimmed();
            if (!name.isEmpty())
                names << name;
        }
        if (names.isEmpty()) {
            warn(this, "At least one workspace is required.");
            return;
        }
        c["desktops"] = A::fromStringList(names);
        c["input"] = J{{"layout", val(primaryLayout)},    {"secondary", val(secondLayout)},
                       {"switch", val(switchLayout)},     {"rate", repeatRate->value()},
                       {"delay", repeatDelay->value()},   {"pointer", pointer->isChecked()},
                       {"flat", flat->isChecked()},       {"left", leftHanded->isChecked()},
                       {"natural", natural->isChecked()}, {"speed", pointerSpeed->value()}};
        auto actions = windowActions.get();
        if (actions.isEmpty() || (actions.size() == 1 && actions.at(0) == "separator"))
            return warn(this, "Keep at least one title-bar menu action.");
        c["windowMenu"] = actions;
        c["menuIcons"] = menuIcons->isChecked();
        if (menuReset)
            c.remove("menuLayout");
        else if (menuEdited) {
            try {
                c["menuLayout"] = readMenu(menuTree->invisibleRootItem());
            } catch (const S &error) {
                return warn(this, error);
            }
        }
        c["layout"] = title.get();
        c["mode"] = val(mode);
        c["height"] = titleHeight->value();
        c["background"] = defaultWall;
        c["backgrounds"] = wallOverrides;
        c["placement"] = val(placement);
        c["tabMode"] = val(tabMode);
        c["tabAlign"] = tabAlign->currentIndex();
        c["tabLength"] = tabLength->value();
        c["hoverTabs"] = hoverTabs->isChecked();
        c["warp"] = warp->isChecked();
        c["outline"] = outline->isChecked();
        c["switchMode"] = val(switchMode);
        c["switchWidth"] = switchWidth->value();
        c["FocusPolicy"] = val(focus);
        c["lockMinutes"] = lockMinutes->value();
        c["blankMinutes"] = blankMinutes->value();
        c["suspendMinutes"] = suspendMinutes->value();
        c["lockSleep"] = lockSleep->isChecked();
        c["notifications"] = notifications->isChecked();
        c["AutoRaise"] = raise->isChecked() ? "true" : "false";
        c["WindowSnapZone"] = snap->value();
        S path = val(themes);
        if (path.isEmpty())
            return;
        if (!QFileInfo(pathFor(path)).isFile()) {
            warn(this, "This desktop style is no longer available. Choose another style.");
            loadStyles(currentStyle(cfg()));
            return;
        }
        for (auto [id, edit] : files.asKeyValueRange()) {
            if (!edit->document()->isModified())
                continue;
            if (original[id] != readFile(root() + id) &&
                !confirm(this, id + " changed externally. Replace it?"))
                return;
            auto data = edit->toPlainText().toUtf8();
            if (!writeFile(root() + id, data))
                return warn(this, "Could not save " + id);
            original[id] = data;
            edit->document()->setModified(false);
        }
        if (!shortcuts.saveDefaults(c) || !shortcuts.commit())
            return;
        c["desktopIcons"] = val(desktopIcons);
        c["cursorTheme"] = val(pointerTheme);
        c["cursorSize"] = pointerSize->value();
        c["style"] = path;
        c["perStyleApps"] = perStyleApps->isChecked();
        auto prefs = qtPrefs(c);
        prefs["style"] = val(qt);
        prefs["colors"] = val(colors);
        saveApplicationThemes(c, val(gtk), prefs);
        Theme t(path, c);
        auto overrides = c["opacity"].toObject()[path].toObject();
        for (auto k : alphaKeys())
            if (qRound(t.alpha[k].toInt() / 2.55) != alphas[k]->value())
                overrides[k] = qRound(alphas[k]->value() * 2.55);
        setMap(c, "opacity", path, overrides);
        save("commands.json", commands);
        L empty = list(c["outputsWithoutToolbar"]);
        for (const auto &entry : savedPanels) {
            S output = entry.toObject()["output"].toString();
            if (!output.isEmpty() && !empty.contains(output))
                empty << output;
        }
        for (const auto &entry : profilesList)
            empty.removeAll(entry.toObject()["output"].toString());
        c["outputsWithoutToolbar"] = A::fromStringList(empty);
        apply(c, profilesList);
        deleteStyle->setEnabled(false);
        deleteStyle->setToolTip("Apply a different style before deleting the active one.");
        savedPanels = profilesList;
        status->setText("Applied · " + labelFor(path));
        rebuildBars(idx);
    }

  public:
    Settings(L args) {
        setWindowTitle("NeonBox Settings");
        resize(824, 620);
        auto layout = new QVBoxLayout(this);
        layout->addWidget(tabs);
        auto p = page(tabs, "Toolbar");
        auto r = line(p);
        r->addWidget(bars, 1);
        r->addWidget(enabled);
        r->addWidget(autoHide);
        autoHide->setToolTip("Move the pointer to this toolbar's edge to reveal it over maximized windows.");
        push(r, "Add", [this] {
            store();
            J b{{"screen", screen->currentData().toInt()},
                {"output", screen->currentData(Qt::UserRole + 1).toString()},
                {"id", uid()},
                {"width", 100},
                {"unit", "%"},
                {"edge", "top"},
                {"order", A::fromStringList(parts())}};
            profilesList.append(b);
            rebuildBars(profilesList.size() - 1);
        });
        barControls << push(r, "Duplicate", [this] {
            store();
            auto b = profilesList.at(idx).toObject();
            b["id"] = uid();
            b.remove("name");
            profilesList.append(b);
            rebuildBars(profilesList.size() - 1);
        });
        barControls << push(r, "Rename", [this] {
            auto n = QInputDialog::getText(this, "Rename toolbar", "Name");
            if (n.trimmed().isEmpty())
                return;
            store();
            J b = profilesList.at(idx).toObject();
            b["name"] = n;
            profilesList[idx] = b;
            rebuildBars(idx);
        });
        barControls << push(r, "Remove", [this] {
            profilesList.removeAt(idx);
            rebuildBars(qMin(idx, int(profilesList.size()) - 1));
        });
        barControls << toolbarPages << enabled << autoHide;
        connect(screen, &QComboBox::activated, this, [this](int row) {
            if (idx < 0 || idx >= profilesList.size())
                return;
            auto b = profilesList.at(idx).toObject();
            b["screen"] = screen->itemData(row).toInt();
            b["output"] = screen->itemData(row, Qt::UserRole + 1).toString();
            profilesList[idx] = b;
        });
        p->addWidget(toolbarPages, 1);
        p = page(toolbarPages, "Layout");
        auto refreshMonitors = [this] {
            QSignalBlocker barBlock(screen), wallBlock(wallScreen), gapBlock(gapScreen);
            auto routing = QJsonDocument::fromJson(readFile(root() + "display-live.json")).object();
            auto assignments = routing["assignments"].toObject();
            S primary = routing["primary"].toString();
            S gapSlot = val(gapScreen);
            if (gapSlot.isEmpty())
                gapSlot = assignments.value(primary).toString(primary);
            gapScreen->clear();
            auto selected = screen->currentData(Qt::UserRole + 1).toString();
            auto selectedWall = val(wallScreen);
            auto selectedIndex = screen->currentData().toInt();
            screen->clear();
            wallScreen->clear();
            wallScreen->addItem("Default for all monitors", S());
            int n = 0;
            for (auto s : qApp->screens()) {
                auto slot = assignments.value(s->name()).toString(s->name());
                screen->addItem(S::number(n + 1) + " · " + s->name(), n);
                screen->setItemData(n, slot, Qt::UserRole + 1);
                wallScreen->addItem(s->name(), slot);
                gapScreen->addItem(s->name() + S(" · %1 × %2").arg(s->size().width()).arg(s->size().height()), slot);
                gapScreen->setItemData(n, s->size(), Qt::UserRole + 1);
                n++;
            }
            for (auto b : profilesList)
                while (b.toObject()["output"].toString().isEmpty() && b.toObject()["screen"].toInt() >= n &&
                       n < 64) {
                    screen->addItem(S::number(n + 1) + " · disconnected", n);
                    ++n;
                }
            for (auto value : profilesList) {
                auto b = value.toObject();
                S output = b["output"].toString();
                if (!output.isEmpty() && screen->findData(output, Qt::UserRole + 1) < 0) {
                    screen->addItem(output + " · disconnected", b["screen"].toInt());
                    screen->setItemData(screen->count() - 1, output, Qt::UserRole + 1);
                }
            }
            if (!selected.isEmpty() && screen->findData(selected, Qt::UserRole + 1) < 0) {
                screen->addItem(selected + " · disconnected", selectedIndex);
                screen->setItemData(screen->count() - 1, selected, Qt::UserRole + 1);
            }
            int match = selected.isEmpty() ? screen->findData(selectedIndex)
                                           : screen->findData(selected, Qt::UserRole + 1);
            screen->setCurrentIndex(qMax(0, match));
            for (auto output : wallOverrides.keys() + L{selectedWall})
                if (!output.isEmpty() && wallScreen->findData(output) < 0)
                    wallScreen->addItem(output + " (offline)", output);
            select(wallScreen, selectedWall);
            select(gapScreen, gapSlot);
            if (!gaps.isEmpty())
                drawGaps();
        };
        refreshMonitors();
        connect(qApp, &QGuiApplication::screenAdded, this,
                [this, refreshMonitors] { QTimer::singleShot(750, this, refreshMonitors); });
        connect(qApp, &QGuiApplication::screenRemoved, this, refreshMonitors, Qt::QueuedConnection);
        auto f = form(p);
        f->addRow("Screen", screen);
        auto h = new QHBoxLayout;
        h->addWidget(edge);
        h->addWidget(align);
        f->addRow("Position", h);
        h = new QHBoxLayout;
        h->addWidget(widthBox);
        h->addWidget(unit);
        auto length = new QLabel;
        f->addRow(length, h);
        auto thickness = new QLabel;
        auto orientation = [=] {
            bool side = val(edge) == "left" || val(edge) == "right";
            length->setText(side ? "Length" : "Width");
            thickness->setText(side ? "Thickness and opacity" : "Height and opacity");
            align->setItemText(0, side ? "Top" : "Left");
            align->setItemText(2, side ? "Bottom" : "Right");
        };
        connect(edge, &QComboBox::currentIndexChanged, this, orientation);
        orientation();
        h = new QHBoxLayout;
        h->addWidget(heightBox);
        h->addWidget(opacity);
        f->addRow(thickness, h);
        windowMode->setItemText(0, "Reserve space · maximized windows stop at the edge");
        windowMode->setItemText(1, "Stay above maximized windows");
        windowMode->setItemText(2, "Allow windows to cover this panel");
        f->addRow("Window behavior", windowMode);
        connect(autoHide, &QCheckBox::toggled, this, [this](bool on) {
            windowMode->setDisabled(on);
            windowMode->setToolTip(on ? "Auto-hide always reveals above windows. Turn it off to choose a layer." : S());
        });
        scope->setItemText(0, "This screen");
        scope->setItemText(1, "All screens");
        f->addRow("Show tasks from", scope);
        r = line(p);
        r->addWidget(arrows);
        r->addWidget(workspaceArrows);
        order.setup(p, parts() + words("load memory uptime"), "Visible components");
        p = page(toolbarPages, "Quicklinks");
        auto quickPage = p->parentWidget();
        p->addWidget(new QLabel("Pinned applications and commands · drag to reorder"));
        p->addWidget(pins);
        pins->setDragDropMode(QAbstractItemView::InternalMove);
        r = line(p);
        push(r, "Add from menu…", [this] { appMenu(); });
        push(r, "New command…", [this] { editCommand(false); });
        push(r, "Edit command…", [this] { editCommand(true); });
        push(r, "Remove", [this] { delete pins->takeItem(pins->currentRow()); });
        push(r, "Delete command", [this] {
            S id = selected(pins);
            if (!commands.contains(id) || !confirm(this, "Delete this saved command from all toolbars?"))
                return;
            commands.remove(id);
            delete pins->takeItem(pins->currentRow());
            for (int i = 0; i < profilesList.size(); i++) {
                auto b = profilesList.at(i).toObject();
                auto ids = list(b["launch"]);
                ids.removeAll(id);
                b["launch"] = A::fromStringList(ids);
                profilesList[i] = b;
            }
        });

        p = page(toolbarPages, "Task buttons");
        f = form(p);
        taskFilter->setItemText(0, "All windows");
        taskFilter->setItemText(1, "Not minimized");
        displayMode->setItemText(0, "Text only");
        displayMode->setItemText(1, "Icons only");
        displayMode->setItemText(2, "Icons and text");
        groupMode->setItemText(0, "Separate buttons");
        groupMode->setItemText(1, "By window tabs");
        groupMode->setItemText(2, "By application");
        f->addRow("Appearance", displayMode);
        f->addRow("Group windows", groupMode);
        f->addRow("Show", taskFilter);
        f->addRow(allDesktops);
        f->addRow("Alignment", taskAlign);
        f->addRow("Maximum length", taskSize);
        f->addRow(taskPreviews);
        f->addRow("Hover delay", previewDelay);
        f->addRow("Preview width", previewWidth);
        auto tip = new QLabel(
            "Hover a preview for one second to focus its window temporarily. Click to keep it focused.");
        tip->setWordWrap(true);
        p->addWidget(tip);
        previewDelay->setSingleStep(50);
        previewWidth->setSingleStep(20);
        for (auto box : {previewDelay, previewWidth}) {
            box->setEnabled(false);
            connect(taskPreviews, &QCheckBox::toggled, box, &QWidget::setEnabled);
        }
        connect(taskAlign, &QComboBox::currentIndexChanged, this,
                [this] { taskSize->setEnabled(val(taskAlign) != "fill"); });
        taskSize->setEnabled(false);
        p->addStretch();
        p = page(toolbarPages, "Task menu");
        auto taskPage = p->parentWidget();
        task.setup(p, ::actions(), "Right-click actions");
        push(p, "Restore all actions", [this] { task.load(::actions()); });
        p = page(toolbarPages, "Tray and clock");
        auto trayPage = p->parentWidget();
        f = form(p);
        clockFormat->setPlaceholderText("dd MMM, ddd HH:mm:ss");
        clockFormat->setMaxLength(100);
        auto clockControls = line(p);
        clockControls->addStretch();
        push(clockControls, "Open floating clock", [] { run(exe(), {"clock"}); });
        f->addRow("Digital format", clockFormat);
        auto clockPreview = new QLabel;
        auto previewTime = [=] {
            auto pattern = clockFormat->text();
            clockPreview->setText(QDateTime::currentDateTime().toString(
                pattern.isEmpty() ? clockFormat->placeholderText() : pattern));
        };
        connect(clockFormat, &QLineEdit::textChanged, this, previewTime);
        previewTime();
        f->addRow("Preview", clockPreview);
        p->addWidget(new QLabel(
            "Use HH:mm for 24-hour time or h:mm AP for 12-hour time. Leave blank for the default."));
        trayOrder.setup(p, words("audio network bluetooth usb notifiers"), "Tray items");
        p = page(tabs, "Windows");
        auto windowsPage = p->parentWidget();
        auto windowTabs = new QTabWidget;
        p->addWidget(windowTabs);
        p = page(windowTabs, "Behavior");
        p->addWidget(sectionLabel("Focus and snapping"));
        f = form(p);
        select(focus, c["FocusPolicy"].toString());
        raise->setChecked(c["AutoRaise"] == "true");
        focus->setToolTip("FocusUnderMouse follows pointer movement. StrictMouseFocus also follows "
                          "changes beneath a stationary pointer, such as closing a window.");
        f->addRow("Focus", focus);
        f->addRow(raise);
        snap->setSpecialValueText("Off");
        snap->setSuffix(" px");
        f->addRow("Edge snap distance", snap);
        select(placement, c["placement"].toString());
        select(tabMode, c["tabMode"].toString());
        warp->setChecked(c["warp"].toBool());
        outline->setChecked(c["outline"].toBool());
        f->addRow("New window placement", placement);

        f->addRow(warp);
        f->addRow(outline);
        p->addStretch();
        auto tabPage = page(windowTabs, "Tabs");
        auto tabWidget = tabPage->parentWidget();
        p = tabPage;
        p->addWidget(sectionLabel("Grouped windows"));
        f = form(p);
        tabLength->setSpecialValueText("Fill edge");
        tabLength->setValue(c["tabLength"].toInt());
        tabAlign->setCurrentIndex(qBound(0, c["tabAlign"].toInt(), 2));
        hoverTabs->setChecked(c["hoverTabs"].toBool());
        f->addRow("Tab position", tabMode);
        f->addRow("Maximum tab length", tabLength);
        f->addRow("Alignment", tabAlign);
        f->addRow(hoverTabs);
        auto updateTabs = [this] {
            bool external = val(tabMode) != "embedded";
            tabLength->setEnabled(external);
            tabAlign->setEnabled(external && tabLength->value() > 0);
        };
        connect(tabMode, &QComboBox::currentIndexChanged, this, updateTabs);
        connect(tabLength, &QSpinBox::valueChanged, this, updateTabs);
        updateTabs();
        auto help =
            new QLabel("Middle-drag a title onto another window to group them. Middle-drag a tab onto the "
                       "desktop to detach it. Left-drag the selected tab to move the group.");
        help->setWordWrap(true);
        p->addWidget(help);
        p->addStretch();
        fileEditor(page(windowTabs, "Window rules"), "apps",
                   "Click inside a rule and choose Edit rule, or pick an open window. Apply to save. Rules "
                   "take effect when new "
                   "windows open.",
                   "[app] (class=org\\.kde\\.kate)\n  [Workspace] {0}\n  [Dimensions] {800 550}\n  "
                   "[Position] (UPPERLEFT) {40 60}\n[end]");
        p = page(windowTabs, "Title bar");
        p->addWidget(sectionLabel("Title bar height"));
        r = line(p);
        mode->setItemText(0, "Use theme height");
        mode->setItemText(1, "Thin strip");
        mode->setItemText(2, "Custom height");
        select(mode, c["mode"].toString());
        r->addWidget(mode);
        r->addWidget(titleHeight);
        p->addWidget(
            new QLabel("Drag entries to change button order. The window title separates the two sides."));
        title.setup(p, buttons() + L{"title"}, "Title bar");
        title.load(list(c["layout"], layoutDefault()));
        p = page(windowTabs, "Window menu");
        p->addWidget(new QLabel("Right-click the title bar or choose Window controls from a task button."));
        windowActions.setup(p, windowMenuChoices, "Window actions");
        windowActions.load(list(c["windowMenu"], normalWindowMenu));
        push(p, "Restore defaults", [this] { windowActions.load(normalWindowMenu); });
        auto switchPage = page(windowTabs, "Alt+Tab");
        switchPage->addWidget(sectionLabel("Window switcher"));
        auto switchForm = form(switchPage);
        switchMode->setItemText(0, "Window thumbnails");
        switchMode->setItemText(1, "Text list");
        switchMode->setItemText(2, "No overlay");
        select(switchMode, c["switchMode"].toString("cards"));
        switchForm->addRow("Appearance", switchMode);
        switchForm->addRow("Thumbnail width", switchWidth);
        auto switchOptions = [this] { switchWidth->setEnabled(val(switchMode) == "cards"); };
        connect(switchMode, &QComboBox::currentIndexChanged, this, switchOptions);
        switchOptions();
        auto switchFlag = [&](S key, S label) {
            auto box = new QCheckBox(label);
            box->setChecked(c[key].toBool());
            connect(box, &QCheckBox::toggled, this, [this, key](bool on) { c[key] = on; });
            switchPage->addWidget(box);
        };
        switchFlag("switchLocal", "Only windows on the focused monitor");
        switchFlag("switchAll", "Include other workspaces");
        switchFlag("switchSkip", "Skip minimized windows");
        switchFlag("switchRaise", "Temporarily raise the selected window");
        switchFlag("switchOutline", "Outline the selected window");
        switchPage->addStretch();
        auto helpSwitch = new QLabel("Hold Alt and press Tab to cycle. Shift reverses the order. Click a window on "
                                     "any screen or release Alt to select it. Esc cancels.");
        helpSwitch->setWordWrap(true);
        switchPage->addWidget(helpSwitch);
        auto gapPage = page(windowTabs, "Edge gaps");
        editGaps(gapPage);
        auto zonePage = page(windowTabs, "Snap zones");
        auto zoneForm = form(zonePage);
        auto preset = combo();
        L zoneNames{"Off",      "Side by side",  "Stacked",
                    "Quarters", "Three columns", "Large left and two right"};
        int ni = 0;
        for (auto key : words("off columns rows quarters thirds main"))
            preset->addItem(zoneNames.at(ni++), key);
        select(preset, c["zones"].toString("off"));
        auto horizontal = spin(15, 85, c["zoneX"].toInt(50), " %");
        auto vertical = spin(15, 85, c["zoneY"].toInt(50), " %");
        auto corner = spin(0, 500, c["cornerGuard"].toInt(), " px");
        corner->setSpecialValueText("Off");
        corner->setToolTip("Block crossing between screens near corners. Set to zero to disable.");
        zoneForm->addRow("Block screen crossings near corners", corner);
        connect(corner, &QSpinBox::valueChanged, this, [this](int px) { c["cornerGuard"] = px; });
        zoneForm->addRow("Layout", preset);
        zoneForm->addRow("Left width", horizontal);
        zoneForm->addRow("Top height", vertical);
        auto keyBox = new QCheckBox("Enable snap zone shortcuts (configure under Built-ins)");
        auto previewBox = new QCheckBox("Show a preview while dragging");
        keyBox->setChecked(c["zoneKeys"].toBool(true));
        previewBox->setChecked(c["snapPreview"].toBool(true));
        zonePage->addWidget(keyBox);
        zonePage->addWidget(previewBox);
        auto example = new QLabel;
        example->setAlignment(Qt::AlignCenter);
        zonePage->addWidget(example, 1);
        auto updateZones = [=] {
            auto mode = val(preset);
            c["zones"] = mode;
            c["zoneX"] = horizontal->value();
            c["zoneY"] = vertical->value();
            c["zoneKeys"] = keyBox->isChecked();
            c["snapPreview"] = previewBox->isChecked();
            horizontal->setEnabled(words("columns quarters main").contains(mode));
            vertical->setEnabled(words("rows quarters main").contains(mode));
            keyBox->setEnabled(mode != "off");
            QPixmap img(400, 200);
            img.fill(palette().color(QPalette::Base));
            QPainter painter(&img);
            int i = 0;
            for (auto area : snapZones(c)) {
                QRect tile(area.x() * 4 + 2, area.y() * 2 + 2, area.width() * 4 - 4, area.height() * 2 - 4);
                painter.fillRect(tile, palette().color(QPalette::Highlight));
                painter.setPen(palette().color(QPalette::HighlightedText));
                painter.drawText(tile, Qt::AlignCenter, S::number(++i));
            }
            painter.end();
            if (i)
                example->setPixmap(img);
            else
                example->setText(
                    "Choose a layout to preview its zones. Corner blocking works with any layout.");
        };
        connect(preset, &QComboBox::currentIndexChanged, this, updateZones);
        for (auto spinBox : {horizontal, vertical})
            connect(spinBox, &QSpinBox::valueChanged, this, updateZones);
        for (auto box : {keyBox, previewBox})
            connect(box, &QCheckBox::clicked, this, updateZones);
        updateZones();
        auto hint = new QLabel("Drag a title bar, then hold Shift. Release the mouse to tile the window. Set "
                               "the corner distance to zero to turn blocking off.");
        hint->setWordWrap(true);
        zonePage->addWidget(hint);

        p = page(tabs, "Workspaces");
        p->addWidget(sectionLabel("Double-click to rename · drag to reorder"));
        p->addWidget(desks);
        desks->setDragDropMode(QAbstractItemView::InternalMove);
        auto addDesk = [this](S name) {
            auto item = new QListWidgetItem(name, desks);
            item->setFlags(item->flags() | Qt::ItemIsEditable);
        };
        for (auto name : list(c["desktops"], {"Workspace 1", "Workspace 2", "Workspace 3", "Workspace 4"}))
            addDesk(name);
        r = line(p);
        push(r, "Add", [=] { addDesk("Workspace " + S::number(desks->count() + 1)); });
        push(r, "Remove", [this] {
            if (desks->count() > 1)
                delete desks->takeItem(desks->currentRow());
        });
        p = page(tabs, "Themes");
        auto themesPage = p->parentWidget();
        r = line(p);
        r->addWidget(new QLabel("Desktop style"));
        r->addWidget(themes, 1);
        themes->setAccessibleName("Desktop style");
        push(r, "Open file…", [this] {
            S file = QFileDialog::getOpenFileName(this, "Open desktop style");
            if (!file.isEmpty())
                loadStyles(file);
        });
        push(r, "Install style…", [this] { installTheme(this, "Fluxbox/Openbox"); });
        push(r, "Edit style…", [this] { openEditor(this, {"maker", val(themes)}); });
        deleteStyle = push(r, "Delete…", [this] { removeStyle(); });
        auto themePages = new QTabWidget;
        p->addWidget(themePages, 1);
        p = page(themePages, "Style and applications");
        preview->setAlignment(Qt::AlignCenter);
        preview->setFrameStyle(QFrame::StyledPanel | QFrame::Sunken);
        preview->setMinimumHeight(204);
        p->addWidget(preview, 1);
        p->addWidget(sectionLabel("Application appearance"));
        for (S k : QStyleFactory::keys())
            if (!k.contains("qt6ct", Qt::CaseInsensitive))
                qt->addItem(k, k);
        for (S d : L{"/usr/share/Kvantum", NeonPaths::config() + "/Kvantum", dataDir() + "Kvantum"})
            for (auto k : QDir(d).entryList(QDir::Dirs | QDir::NoDotAndDotDot))
                if (QFile::exists(d + "/" + k + "/" + k + ".kvconfig"))
                    qt->addItem("Kvantum · " + k, "kv:" + k);
        auto apps = new QGridLayout;
        apps->setColumnStretch(1, 1);
        p->addLayout(apps);
        auto field = [apps](int i, S label, QComboBox *box) {
            auto caption = new QLabel(label);
            caption->setBuddy(box);
            apps->addWidget(caption, i, 0);
            apps->addWidget(box, i, 1);
        };
        auto action = [apps](int row, int col, S text, Fn fn) {
            auto button = new QPushButton(text);
            apps->addWidget(button, row, col, 1, row == 0 ? 1 : 3);
            connect(button, &QPushButton::clicked, button, fn);
        };
        field(0, "GTK theme", gtk);
        field(1, "Qt style", qt);
        field(2, "Qt colors", colors);
        desktopIcons->addItem("System default", "");
        desktopIcons->addItem("Follow console style", "@console");
        L iconRoots = QIcon::themeSearchPaths();
        iconRoots << home() + "/.icons";
        for (auto dir : QStandardPaths::standardLocations(QStandardPaths::GenericDataLocation))
            iconRoots << dir + "/icons";
        iconRoots.removeDuplicates();
        L iconNames;
        for (const auto &dir : iconRoots) {
            for (const auto &name : QDir(dir).entryList(QDir::Dirs | QDir::NoDotAndDotDot)) {
                if (name == "hicolor" || iconNames.contains(name))
                    continue;
                const S index = dir + "/" + name + "/index.theme";
                if (QFileInfo::exists(index) && readFile(index).contains("Directories="))
                    iconNames << name;
            }
        }
        iconNames.sort(Qt::CaseInsensitive);
        for (const auto &name : iconNames)
            desktopIcons->addItem(name, name);
        const S savedIcons = c["desktopIcons"].toString();
        if (desktopIcons->findData(savedIcons) < 0)
            desktopIcons->addItem(savedIcons + " (missing)", savedIcons);
        select(desktopIcons, savedIcons);
        field(4, "Desktop icon theme", desktopIcons);
        auto *samples = new QHBoxLayout;
        apps->addLayout(samples, 4, 2, 1, 3);
        for (auto key : words("folder user-home utilities-terminal text-x-generic user-trash")) {
            auto *sample = new QLabel;
            auto preview = [=, this] {
                S name = val(desktopIcons);
                if (name == "@console")
                    name = "NeonBox-" + labelFor(val(themes)).replace(' ', '-');
                S file = QStandardPaths::locate(QStandardPaths::GenericDataLocation,
                    "icons/" + name + "/scalable/" + key + ".svg");
                sample->setVisible(!file.isEmpty());
                sample->setPixmap(QIcon(file).pixmap(28));
                sample->setToolTip(file.isEmpty() ? "Current desktop icon" : name);
            };
            connect(desktopIcons, &QComboBox::currentIndexChanged, sample, preview);
            connect(themes, &QComboBox::currentIndexChanged, sample, preview);
            samples->addWidget(sample);
            iconPreviews.append(preview);
            preview();
        }
        pointerTheme->addItem("Session default", "");
        L roots = qEnvironmentVariable("XCURSOR_PATH").split(':', Qt::SkipEmptyParts);
        if (roots.isEmpty()) {
            roots << home() + "/.icons";
            for (auto dir : QStandardPaths::standardLocations(QStandardPaths::GenericDataLocation))
                roots << dir + "/icons";
        }
        L names;
        for (auto dir : roots) {
            if (dir.startsWith("~/"))
                dir.replace(0, 1, home());
            for (auto name : QDir(dir).entryList(QDir::Dirs | QDir::NoDotAndDotDot)) {
                const S prefix = dir + "/" + name + "/cursors/";
                if ((QFile::exists(prefix + "left_ptr") || QFile::exists(prefix + "default"))
                    && !names.contains(name))
                    names << name;
            }
        }
        names.sort(Qt::CaseInsensitive);
        for (auto name : names)
            pointerTheme->addItem(name, name);
        auto saved = c["cursorTheme"].toString();
        if (!saved.isEmpty() && !names.contains(saved))
            pointerTheme->addItem(saved + " (missing)", saved);
        select(pointerTheme, saved);
        field(3, "Cursor theme", pointerTheme);
        apps->addWidget(new QLabel("Size"), 3, 2);
        apps->addWidget(pointerSize, 3, 3, 1, 2);
        auto updateSize = [this] { pointerSize->setEnabled(!val(pointerTheme).isEmpty()); };
        connect(pointerTheme, &QComboBox::currentIndexChanged, this, updateSize);
        updateSize();
        action(0, 2, "Preview GTK 3", [this] { gtkPreview(val(gtk), "3"); });
        action(0, 3, "Install GTK…", [this] { installTheme(this, "GTK"); });
        action(0, 4, "Edit GTK…", [this] { openEditor(this, {"gtk", val(gtk)}); });
        action(1, 2, "Install Qt style or palette…", [this] { installTheme(this, "Qt"); });
        action(2, 2, "Edit Qt colors…", [this] { openEditor(this, {"qt", val(colors), val(themes)}); });
        p->addWidget(perStyleApps);
        perStyleApps->setToolTip("When off, all desktop styles share the same GTK theme, Qt style and Qt colors. "
                                 "Saved per-theme choices are kept.");
        connect(perStyleApps, &QCheckBox::toggled, this, [this] { showApplicationThemes(); });
        connect(themes, &QComboBox::currentIndexChanged, this, [this] { showStyle(); });
        p = page(themePages, "Opacity");
        auto opacityPage = p->parentWidget();
        f = form(p);
        for (auto k : alphaKeys()) {
            alphas[k] = spin(5, 100, 100, " %");
            f->addRow(titleCase(k), alphas[k]);
        }
        connect(alphas["toolbar"], &QSpinBox::valueChanged, this,
                [this](int percent) { showThemeValue(opacity, "Theme opacity", S::number(percent) + "%"); });
        push(p, "Restore style opacity", [this] {
            Theme t(val(themes));
            for (auto k : alphaKeys())
                alphas[k]->setValue(qRound(t.alpha[k].toInt() / 2.55));
        });
        p->addStretch();
        p = page(tabs, "Wallpaper");
        f = form(p);
        fit->setItemText(3, "Original size");
        if (wall.isEmpty() && c.contains("wallpaper"))
            wall = {{"kind", "image"}, {"path", c["wallpaper"]}};
        defaultWall = wall;
        f->addRow("Monitor", wallScreen);
        f->addRow(inherit);
        auto controls = new QWidget;
        p->addWidget(controls);
        auto group = new QVBoxLayout(controls);
        group->setContentsMargins(0, 0, 0, 0);
        f = wallForm = form(group);
        kind->setItemText(3, "Random from folders");
        f->addRow("Background", kind);
        f->addRow("Gradient direction", direction);
        f->addRow("Image sizing", fit);
        for (S k : words("first last"))
            f->addRow(titleCase(k) + " color",
                      wallColors[k] = colorBtn(QColor(wall[k].toString(k == "first" ? "#000000" : "#00784a")),
                                               [=](QColor col) {
                                                   wall[k] = col.name();
                                                   refreshWall();
                                               }));
        chooseImage = push(group, "Choose image…", [this] {
            S path = QFileDialog::getOpenFileName(this);
            if (path.isEmpty())
                return;
            wall["path"] = path;
            select(kind, "image");
            refreshWall();
        });
        group->addWidget(randomPanel);
        auto randomLayout = new QVBoxLayout(randomPanel);
        randomLayout->setContentsMargins(0, 0, 0, 0);
        auto folderRow = line(randomLayout);
        folders->setFixedHeight(84);
        folders->setTextElideMode(Qt::ElideMiddle);
        folders->setSelectionMode(QAbstractItemView::ExtendedSelection);
        folderRow->addWidget(folders, 1);
        auto actions = new QVBoxLayout;
        folderRow->addLayout(actions);
        push(actions, "Add folder…", [this] {
            chooseFolder();
        })->setToolTip("Add one folder at a time. Folders on other drives stay in the list.");
        auto removeFolder = push(actions, "Remove", [this] {
            qDeleteAll(folders->selectedItems());
            refreshWall();
        });
        removeFolder->setEnabled(false);
        connect(folders, &QListWidget::itemSelectionChanged, this,
                [=] { removeFolder->setEnabled(!folders->selectedItems().isEmpty()); });
        auto rotationRow = line(randomLayout);
        rotationRow->addWidget(recursive);
        rotationRow->addStretch();
        rotationRow->addWidget(new QLabel("Change every"));
        rotation->setSpecialValueText("Login only");
        rotation->setKeyboardTracking(false);
        rotationRow->addWidget(rotation);
        push(rotationRow, "Shuffle preview", [this] { refreshWall(); });
        connect(rotation, &QSpinBox::valueChanged, this, [this] { refreshWall(); });
        connect(recursive, &QCheckBox::toggled, this, [this] { refreshWall(); });
        p->addWidget(wallPreview, 1, Qt::AlignCenter);
        for (auto b : {kind, direction, fit})
            connect(b, &QComboBox::currentIndexChanged, this, [this] { refreshWall(); });
        connect(wallScreen, &QComboBox::currentIndexChanged, this, [=] {
            loadWall();
            controls->setEnabled(!inherit->isChecked());
        });
        connect(inherit, &QCheckBox::clicked, this, [=](bool useDefault) {
            if (useDefault)
                wallOverrides.remove(val(wallScreen));
            else
                wallOverrides[val(wallScreen)] = wall;
            loadWall();
            controls->setEnabled(!useDefault);
        });
        loadWall();
        r = line(layout);
        r->addWidget(status, 1);
        push(r, "Close", [this] { close(); });
        push(r, "Apply changes", [this] { commit(); });

        rebuildBars(
            qBound(0, args.value(0) == "rules" ? 0 : args.value(1).toInt(), qMax(0, int(profilesList.size()) - 1)));
        connect(bars, &QComboBox::currentIndexChanged, this, [this](int i) {
            store();
            load(i);
        });
        loadStyles(currentStyle(c));
        auto keysPage = page(tabs, "Shortcuts");
        auto inputTabs = new QTabWidget;
        keysPage->addWidget(inputTabs);
        shortcuts.setup(page(inputTabs, "Keys"));
        auto builtins = page(inputTabs, "Built-ins");
        shortcuts.setupDefaults(inputTabs, builtins, c);
        auto devicesPage = page(inputTabs, "Input devices");
        inputPage(devicesPage);
        fileEditor(page(inputTabs, "Mouse buttons"), "mouse",
                   "Use Fluxbox mouse contexts and commands. Mouse4–7 scroll vertically or horizontally. "
                   "Mouse8 and Mouse9 are side buttons.",
                   "OnDesktop Mouse3 :RootMenu\nOnDesktop Mouse4 :PrevWorkspace\nOnDesktop Mouse5 "
                   ":NextWorkspace\nOnTitlebar Double Mouse1 :Shade");
        auto categories = page(inputTabs, "Applications");
        menuIcons->setChecked(c.value("menuIcons").toBool());
        menuPage(categories, c.value("menuLayout"));
        fileEditor(page(inputTabs, "Desktop menu"), "menu",
                   "Custom entries are added above the installed applications. Only import trusted commands "
                   "and includes.",
                   "[submenu] (Tools)\n[exec] (Terminal) {x-terminal-emulator}\n[end]");
        auto clip = page(inputTabs, "Clipboard");
        auto toggle = [this](QVBoxLayout *page, S key, S text, bool def) {
            auto box = new QCheckBox(text);
            box->setChecked(c[key].toBool(def));
            connect(box, &QCheckBox::clicked, this, [=](bool on) { c[key] = on; });
            page->addWidget(box);
            return box;
        };
        auto history = toggle(clip, "clipEnabled", "Remember copied text during this session", false);
        toggle(clip, "clipShortcut", "Enable the built-in Clipboard shortcut", true);
        auto limit = spin(5, 100, c["clipLimit"].toInt(30));
        form(clip)->addRow("Recent entries", limit);
        connect(limit, &QSpinBox::valueChanged, this, [this](int n) { c["clipLimit"] = n; });
        auto notice = new QLabel("History may contain passwords or other private text. Turning it off clears "
                                 "recent entries. Favorites are stored as plain text until removed. To use "
                                 "another shortcut, change Clipboard under Built-ins.");
        notice->setWordWrap(true);
        clip->addWidget(notice);
        push(line(clip), "Open clipboard…", [] { run(exe(), {"clipboard"}); });
        clip->addStretch();
        auto media = page(inputTabs, "Media");
        toggle(media, "mediaKeys", "Use keyboard volume, microphone and playback keys", true);
        toggle(media, "mediaOsd", "Show on-screen feedback", true);
        auto stepSize = spin(1, 20, c["volumeStep"].toInt(5), " %");
        form(media)->addRow("Volume step", stepSize);
        connect(stepSize, &QSpinBox::valueChanged, this, [this](int n) { c["volumeStep"] = n; });
        media->addStretch();
        auto session = page(tabs, "Session");
        session->addWidget(sectionLabel("Displays and power"));
        auto row = line(session);
        push(row, "Configure displays…", [] {
            run(exe(), {"displays"});
        });
        push(row, "Control Center…", [] { run(exe(), {"control"}); });
        push(row, "Lock now", [] { run(exe(), {"lock"}); })->setEnabled(!Auth::locker().isEmpty());
        push(row, "Screenshot…", [] { run(exe(), {"screenshot"}); });
        auto sf = form(session);
        for (auto box : {lockMinutes, blankMinutes, suspendMinutes})
            box->setSpecialValueText("Off");
        lockMinutes->setValue(c["lockMinutes"].toInt());
        blankMinutes->setValue(c["blankMinutes"].toInt());
        suspendMinutes->setValue(c["suspendMinutes"].toInt());
        lockSleep->setChecked(c["lockSleep"].toBool());
        notifications->setChecked(c["notifications"].toBool(true));
        lockMinutes->setEnabled(!Auth::locker().isEmpty());
        auto system = QDBusConnection::systemBus().interface();
        const bool login = system && system->isServiceRegistered("org.freedesktop.login1").value();
        suspendMinutes->setEnabled(login);
        lockSleep->setEnabled(login && lockMinutes->isEnabled());
        suspendMinutes->setToolTip("Requires a login1 power service and permission to suspend.");
        sf->addRow("Lock after inactivity", lockMinutes);
        sf->addRow("Turn off displays after", blankMinutes);
        sf->addRow("Suspend after inactivity", suspendMinutes);
        sf->addRow(lockSleep);
        if (Auth::locker().isEmpty()) {
            auto hint = new QLabel(QFile::exists(base() + "/lock/swaylock")
                ? "Locking needs a system PAM policy for swaylock. Install your distribution’s swaylock package or configure its PAM policy, then sign in again."
                : "Install swaylock to enable screen locking.");
            hint->setWordWrap(true);
            session->addWidget(hint);
        }
        session->addWidget(sectionLabel("Notifications"));
        session->addWidget(notifications);
        session->addWidget(
            new QLabel("Idle changes apply immediately. Notification startup changes apply at next login."));
        session->addWidget(sectionLabel("Session restoration"));
        auto restoreRow = line(session);
        auto restore = combo(words("off previous saved"));
        restore->setItemText(0, "Start empty");
        restore->setItemText(1, "Reopen previous applications");
        restore->setItemText(2, "Reopen saved applications");
        select(restore, c["sessionRestore"].toString());
        restoreRow->addWidget(restore, 1);
        auto describe = new QLabel;
        describe->setTextFormat(Qt::PlainText);
        describe->setWordWrap(true);
        auto summarize = [](J state) {
            L names;
            for (auto id : list(state["apps"]))
                names << lookup(id).name;
            int groups = state["groups"].toArray().size();
            int windows = state["windows"].toArray().size();
            if (windows > 0)
                names << S("%1 window%2").arg(windows).arg(windows == 1 ? "" : "s");
            return names.join(", ") +
                   (groups ? S(" · %1 tab group%2").arg(groups).arg(groups == 1 ? "" : "s") : S());
        };
        auto showSession = [=] {
            auto summary = summarize(savedSession(val(restore) == "saved"));
            describe->setText(
                val(restore) == "off"
                    ? "Autostart still runs. Sessions remember installed apps and their tab groups."
                : summary.isEmpty() ? "No applications saved yet."
                                    : summary);
            describe->setToolTip(describe->text());
        };
        connect(restore, &QComboBox::currentIndexChanged, this, [=] {
            c["sessionRestore"] = val(restore);
            showSession();
        });
        push(restoreRow, "Save open apps…", [=] {
            auto raw = windowSnapshot();
            if (raw.isEmpty())
                return warn(this, "Could not read the open windows.");
            J state = sessionState(raw);
            S summary = summarize(state);
            if (!confirm(this, summary.isEmpty() ? S("Clear the saved application list?")
                                                 : S("Replace the saved session with ") + summary + "?"))
                return;
            if (!saveSession(state, true))
                return warn(this, "Could not save the session.");
            select(restore, "saved");
            showSession();
        });
        describe->setMaximumHeight(fontMetrics().height() * 2 + 4);
        session->addWidget(describe);
        showSession();
        session->addWidget(sectionLabel("Desktop configuration"));
        auto backup = line(session);
        push(backup, "Export settings…", [this] { configBackup(this, false); });
        push(backup, "Restore backup…", [this] { configBackup(this, true); });
        backup->addStretch();
        auto note = new QLabel("Exports saved NeonBox settings, menus, rules, toolbars and shortcuts. "
                               "Optionally include personal themes, wallpaper images and saved sessions.");
        note->setWordWrap(true);
        session->addWidget(note);
        session->addStretch();
        const auto target = args.value(0);
        if (target == "session")
            tabs->setCurrentWidget(session->parentWidget());
        if (target == "media") {
            tabs->setCurrentWidget(keysPage->parentWidget());
            inputTabs->setCurrentWidget(media->parentWidget());
        }
        if (target == "clipboard") {
            tabs->setCurrentWidget(keysPage->parentWidget());
            inputTabs->setCurrentWidget(clip->parentWidget());
        }
        if (target == "applications") {
            tabs->setCurrentWidget(keysPage->parentWidget());
            inputTabs->setCurrentWidget(categories->parentWidget());
        }
        if (target == "gaps") {
            tabs->setCurrentWidget(windowsPage);
            windowTabs->setCurrentWidget(gapPage->parentWidget());
        }
        if (target == "zones") {
            tabs->setCurrentWidget(windowsPage);
            windowTabs->setCurrentWidget(zonePage->parentWidget());
        }
        if (target == "switcher") {
            tabs->setCurrentWidget(windowsPage);
            windowTabs->setCurrentWidget(switchPage->parentWidget());
        }
        if (target == "windowmenu") {
            tabs->setCurrentWidget(windowsPage);
            windowTabs->setCurrentIndex(4);
        }
        if (target == "input") {
            tabs->setCurrentWidget(keysPage->parentWidget());
            inputTabs->setCurrentWidget(devicesPage->parentWidget());
        }
        if (target == "builtins") {
            tabs->setCurrentWidget(keysPage->parentWidget());
            inputTabs->setCurrentWidget(builtins->parentWidget());
        }
        if (target == "keys" || target == "shortcuts")
            tabs->setCurrentWidget(keysPage->parentWidget());
        if (target == "tray")
            toolbarPages->setCurrentWidget(trayPage);
        if (target == "buttons")
            toolbarPages->setCurrentIndex(2);
        if (target == "quick" || target == "tasks")
            toolbarPages->setCurrentWidget(target == "quick" ? quickPage : taskPage);
        if (target == "themes" || target == "opacity") {
            tabs->setCurrentWidget(themesPage);
            if (target == "opacity")
                themePages->setCurrentWidget(opacityPage);
        }
        if (target == "tabs") {
            tabs->setCurrentWidget(windowsPage);
            windowTabs->setCurrentWidget(tabWidget);
        }
        if (target == "rules") {
            tabs->setCurrentWidget(windowsPage);
            windowTabs->setCurrentIndex(2);
            int id = args.value(1).toInt();
            if (id > 0)
                QTimer::singleShot(0, this, [this, id] { inspectWindow(files["apps"], false, id); });
        }
        if (target == "windows")
            tabs->setCurrentWidget(windowsPage);
        if (target == "wallpaper")
            tabs->setCurrentWidget(p->parentWidget());
        if (!QFile::exists(root() + "installed"))
            save("installed", J{});
        auto watcher = new QFileSystemWatcher(this);
        watcher->addPath(root() + "settings.json");
        watcher->addPath(root() + "installed");
        connect(watcher, &QFileSystemWatcher::fileChanged, this, [=](S file) {
            watcher->addPath(file);
            auto next = cfg();
            if (next != c || file.endsWith("installed")) {
                auto info = QJsonDocument::fromJson(readFile(root() + "installed")).object();
                if (file.endsWith("installed") && info["type"] == "removed" && next == c) {
                    int index = themes->findData(info["key"].toString());
                    if (index == themes->currentIndex())
                        loadStyles(currentStyle(c));
                    else if (index >= 0)
                        themes->removeItem(index);
                    return;
                }
                if (menuIcons->isChecked() == c.value("menuIcons").toBool())
                    menuIcons->setChecked(next.value("menuIcons").toBool());
                if (!menuEdited && !menuReset && next.value("menuLayout") != c.value("menuLayout"))
                    reloadFolders(next.value("menuLayout"));
                c = next;
                loadStyles(currentStyle(c));
                if (file.endsWith("installed")) {
                    S type = info["type"].toString(), key = info["key"].toString();
                    if (type == "maker")
                        loadStyles(key);
                    if (type == "qt")
                        select(colors, key);
                    if (type == "gtk")
                        select(gtk, key);
                    if (type == "kv") {
                        if (qt->findData(key) < 0)
                            qt->addItem("Kvantum · " + key.mid(3), key);
                        select(qt, key);
                    }
                }
            }
        });
    }
};
void settings(L args) {
    auto w = new Settings(args);
    w->show();
}
void settingsCheck() {
    Settings s({"themes"});
    if (s.tabs->count() != 7 || !s.tabs->currentWidget()->isAncestorOf(s.themes))
        qFatal("Themes shortcut opened the wrong page");
    Settings tray({"tray", "1"});
    if (tray.idx != 1 || !tray.clockFormat->isVisibleTo(&tray))
        qFatal("Tray shortcut lost its toolbar or clock controls");
    Settings quick({"quick", "1"});
    auto pages = quick.tabs->currentWidget()->findChild<QTabWidget *>();
    if (!pages || pages->tabText(pages->currentIndex()) != "Quicklinks" || quick.idx != 1)
        qFatal("Quicklinks shortcut lost its toolbar");
    auto offline = quick.profilesList.at(1).toObject();
    offline["output"] = "offline-test";
    quick.profilesList[1] = offline;
    quick.load(1);
    quick.store();
    if (quick.profilesList.at(1).toObject()["output"] != "offline-test")
        qFatal("Toolbar moved after a monitor refresh");
    quick.order.load({"menu", "tasks", "clock"});
    quick.addPin("@terminal");
    quick.addPin("@terminal");
    if (quick.order.get() != A{"menu", "quick", "tasks", "clock"})
        qFatal("Pinning did not reveal Quicklinks before tasks");
    quick.order.load({"menu", "tasks"});
    quick.store();
    quick.load(1);
    if (quick.order.get() != A{"menu", "tasks"})
        qFatal("Loading a toolbar revealed explicitly hidden Quicklinks");
    quick.profilesList = A{};
    quick.rebuildBars(-1);
    quick.store();
    if (quick.idx != -1 || quick.bars->count())
        qFatal("Removing the last toolbar failed");
    if (quick.gapScreen->count() > 1) {
        quick.gapScreen->setCurrentIndex(0);
        quick.gaps["left"]->setValue(77);
        quick.gapScreen->setCurrentIndex(1);
        quick.gaps["left"]->setValue(19);
        quick.gapScreen->setCurrentIndex(0);
        if (quick.gaps["left"]->value() != 77)
            qFatal("Edge gaps leaked between screens");
        qInfo() << "Independent screen edge gaps passed";
    }
    S active = currentStyle(cfg()), copy = active + " copy";
    if (s.deleteStyle->isEnabled() || !removableStyle(active).isEmpty() ||
        !removableStyle(assetRoot() + "/styles/Green Screen").isEmpty())
        qFatal("Protected style marked removable");
    select(s.themes, copy);
    if (!s.deleteStyle->isEnabled() || removableStyle(copy) != copy)
        qFatal("Personal copy missing delete option");
    for (auto answer : {QMessageBox::Cancel, QMessageBox::Yes}) {
        QTimer::singleShot(0, [answer] {
            if (auto dialog = qobject_cast<QMessageBox *>(QApplication::activeModalWidget()))
                dialog->button(answer)->click();
        });
        s.deleteStyle->click();
        if (QFile::exists(copy) != (answer == QMessageBox::Cancel) || !QFile::exists(active))
            qFatal("Delete confirmation failed for %d", int(answer));
    }
    qInfo() << "Settings shortcuts, protected themes, cancel and move to Trash passed";
    select(s.themes, assetRoot() + "/styles/Green Screen");
    s.heightBox->setValue(0);
    s.opacity->setValue(0);
    s.alphas["toolbar"]->setValue(67);
    if (!s.heightBox->text().contains("36 px") || !s.opacity->text().contains("67%"))
        qFatal("Inherited toolbar values are missing");
    s.heightBox->setValue(38);
    s.opacity->setValue(85);
    s.alphas["toolbar"]->setValue(75);
    if (s.heightBox->value() != 38 || s.opacity->value() != 85 || !s.opacity->toolTip().contains("75%"))
        qFatal("Theme defaults replaced toolbar overrides");
    qInfo() << "Inherited toolbar height, opacity and custom overrides passed";
    s.clockFormat->setText("HH:mm");
    s.trayOrder.load({"notifiers", "audio"});
    select(s.displayMode, "icons");
    select(s.groupMode, "tabs");
    s.widthBox->setValue(73);
    select(s.unit, "%");
    s.arrows->setChecked(false);
    s.autoHide->setChecked(true);
    if (s.wallScreen->count() > 1) {
        s.wallScreen->setCurrentIndex(1);
        if (s.inherit->isChecked())
            s.inherit->click();
        select(s.kind, "gradient");
        s.wallScreen->setCurrentIndex(0);
        select(s.kind, "solid");
        s.wallScreen->setCurrentIndex(1);
        if (val(s.kind) != "gradient" || s.defaultWall["kind"] != "solid")
            qFatal("Wallpaper override changed the default");
    }
    s.previewDelay->setValue(460);
    s.previewWidth->setValue(210);
    s.taskPreviews->setChecked(false);
    s.task.load({"max", "pin", "close"});
    s.bars->setCurrentIndex(1);
    if (!s.taskPreviews->isChecked() || s.previewDelay->value() != 550 || s.previewWidth->value() != 280)
        qFatal("Preview controls leaked to another toolbar");
    if (s.autoHide->isChecked())
        qFatal("Auto-hide leaked to another toolbar");
    s.widthBox->setValue(820);
    select(s.unit, "px");
    select(s.scope, "all");
    s.bars->setCurrentIndex(0);
    if (s.clockFormat->text() != "HH:mm" || val(s.displayMode) != "icons" || val(s.groupMode) != "tabs" ||
        s.trayOrder.get() != A{"notifiers", "audio"})
        qFatal("Lost toolbar display options");
    if (!s.autoHide->isChecked())
        qFatal("Toolbar lost auto-hide on selection change");
    if (s.perStyleApps->isChecked())
        qFatal("Application themes must default to global");
    if (s.themes->count() > 1) {
        s.themes->setCurrentIndex(1);
        const S originalGtk = val(s.gtk);
        const S alternate = originalGtk == "Adwaita" ? "Adwaita-dark" : "Adwaita";
        setMap(s.c, "gtkMap", s.themes->itemData(0).toString(), alternate);
        select(s.colors, "fluxbox");
        s.themes->setCurrentIndex(0);
        if (val(s.gtk) != originalGtk || val(s.colors) != "fluxbox")
            qFatal("Style selection replaced global application settings");
        s.perStyleApps->setChecked(true);
        if (val(s.gtk) != alternate)
            qFatal("Saved application theme did not return");
        s.perStyleApps->setChecked(false);
        if (val(s.gtk) != originalGtk)
            qFatal("Global application theme did not return");
    }
    select(s.colors, "fluxbox");
    s.themes->setCurrentIndex(0);
    s.windowActions.load({"close", "separator", "monitor", "workspace", "lhalf"});
    auto tree = s.menuTree->invisibleRootItem();
    auto group = new QTreeWidgetItem(tree, {"Test category"});
    if (tree->childCount() > 1)
        group->addChild(tree->takeChild(0));
    select(s.primaryLayout, "us");
    select(s.secondLayout, "de");
    s.pointer->setChecked(true);
    s.pointerSpeed->setValue(-40);
    s.repeatRate->setValue(32);
    s.shortcuts.edit->appendPlainText(
        "None z :Workspace 1\nNone z :Exec printf '%s' 'A&B' > \"$HOME/key-test\"\nControl Mod1 Right "
        ":NextWorkspace\nMod1 F2 :Exec fbrun\nMod4 Shift 2 :SendToWorkspace 2");
    s.shortcuts.defaults["close"]->setText("Super+F8");
    s.shortcuts.defaults["files"]->clear();
    s.shortcuts.key->setText("Mod4 f2");
    select(s.shortcuts.action, "RootMenu");
    s.commit();
    if (!s.shortcuts.key->text().isEmpty() ||
        readFile(root() + "keys").count("Mod4 f2 :RootMenu") != 1)
        qFatal("Apply failed to save the pending shortcut");
    auto menuData = readFile(root() + "menu.xml");
    if (!menuData.contains("id=\"client-menu\"><item label=\"Close\"") ||
        !menuData.contains("id=\"neonbox-monitors\"") || !menuData.contains("label=\"Test category\""))
        qFatal("Menu customization failed");
    QMenu picker;
    S chosen;
    fillApplicationMenu(&picker, cfg()["menuLayout"], [&](App app) { chosen = app.id; });
    QMenu *nested = nullptr;
    for (auto action : picker.actions())
        if (action->text() == "Test category")
            nested = action->menu();
    if (!nested || nested->isEmpty())
        qFatal("Custom category missing from application picker");
    auto leaf = nested->actions().first();
    while (leaf->menu())
        leaf = leaf->menu()->actions().first();
    leaf->trigger();
    if (chosen.isEmpty() || chosen != leaf->data().toString())
        qFatal("Application picker lost desktop ID");
    qInfo() << "Application categories, shared application picker and independent window menu passed";
    auto rc = readFile(root() + "rc.xml");
    if (!rc.contains("<nbLayout>us,de</nbLayout>") || !rc.contains("<pointerSpeed>-0.40</pointerSpeed>") ||
        !rc.contains("<repeatRate>32</repeatRate>"))
        qFatal("Input controls did not round-trip");
    if (rc.count("key=\"z\"") != 1 || !rc.contains("A&amp;B") || !rc.contains("name=\"SendToDesktop\"") ||
        !rc.contains("key=\"A-C-Right\"") || !rc.contains("name=\"GoToDesktop\""))
        qFatal("Fluxbox key translation failed");
    if (!rc.contains("key=\"W-F2\"") || !rc.contains("menu=\"root-menu\"") ||
        !rc.contains("key=\"W-F8\"") || rc.contains("key=\"A-F4\"") ||
        rc.contains("key=\"W-e\"") || rc.contains("key=\"A-Right\"") ||
        cfg()["desktopKeys"].toObject().value("files").toString("missing") != "")
        qFatal("Root menu shortcut or application navigation keys missing");
    J disabled;
    for (auto id : s.shortcuts.defaults.keys())
        disabled[id] = "";
    QByteArray noKeys;
    QXmlStreamWriter noKeyWriter(&noKeys);
    writeDesktopKeys(noKeyWriter, J{{"desktopKeys", disabled}});
    if (noKeys.count("<keybind ") != 1 || !noKeys.contains("name=\"None\""))
        qFatal("Disabling all shortcuts must suppress compositor defaults");
    qInfo() << "Fluxbox keys, pending shortcut, navigation and command quoting passed";
    auto p = profiles();
    auto first = p.at(0).toObject(), second = p.at(1).toObject();
    if (first["taskPreviews"] != false || first["previewDelay"] != 460 || first["previewWidth"] != 210 ||
        second["taskPreviews"] != true)
        qFatal("Per-toolbar preview preferences did not survive save");
    if (first["width"] != 73 || second["width"] != 820 || second["tasks"] != "all" ||
        list(first["taskMenu"]) != L{"max", "pin", "close"} || first["taskArrows"].toBool() ||
        !first["autoHide"].toBool() || second["autoHide"].toBool() || !cfg()["followFluxbox"].toBool())
        qFatal("Settings round trip failed");
    QTemporaryDir gallery;
    if (!gallery.isValid() || !QDir(gallery.path()).mkpath("one/sub") || !QDir(gallery.path()).mkpath("two"))
        qFatal("Cannot set up wallpaper test");
    QTemporaryDir otherDrive("/dev/shm/neonbox-wall-test-XXXXXX");
    S a = gallery.path() + "/one", b = otherDrive.isValid() ? otherDrive.path() : gallery.path() + "/two";
    s.wallScreen->setCurrentIndex(0);
    select(s.kind, "random");
    auto choose = [&](S path) {
        QTimer::singleShot(100, [path] {
            auto dialog = qobject_cast<QFileDialog *>(QApplication::activeModalWidget());
            if (!dialog)
                qFatal("Folder chooser did not open");
            dialog->setDirectory(path);
            static_cast<QDialog *>(dialog)->accept();
        });
        s.chooseFolder();
    };
    choose(a);
    choose(b);
    choose(a);
    if (list(s.defaultWall["folders"]) != L{a, b} || s.folders->count() != 2)
        qFatal("Adding another drive lost or duplicated folders");
    s.wallScreen->setCurrentIndex(1);
    s.wallScreen->setCurrentIndex(0);
    if (s.folders->count() != 2 || s.folders->item(1)->text() != b)
        qFatal("Changing monitors lost a wallpaper folder");
    s.commit();
    auto saved = cfg()["background"].toObject();
    if (list(saved["folders"]) != L{a, b})
        qFatal("Saving lost a wallpaper folder");
    qInfo() << "Sequential wallpaper folders saved from" << QStorageInfo(a).rootPath() << "and"
            << QStorageInfo(b).rootPath();

    QImage test(8, 4, QImage::Format_RGB32);
    test.fill(Qt::red);
    if (!test.save(a + "/sub/red.PNG"))
        qFatal("Cannot write wallpaper");
    test.fill(Qt::blue);
    if (!test.save(b + "/blue.png"))
        qFatal("Cannot write wallpaper");
    writeFile(a + "/bad.png", "broken");
    J opts{{"kind", "random"}, {"folders", A{a, b}}, {"mode", "fit"}};
    auto blue = randomWallpaper(opts, {60, 60}, {});
    if (blue.path != b + "/blue.png" || blue.image.pixelColor(30, 30) != Qt::blue ||
        blue.image.pixelColor(30, 1) != Qt::black)
        qFatal("Wallpaper folder filtering or scaling failed");
    opts["recursive"] = true;
    auto red = randomWallpaper(opts, {60, 60}, blue.path);
    if (red.path != a + "/sub/red.PNG" || red.image.pixelColor(30, 30) != Qt::red ||
        randomWallpaper(opts, {60, 60}, red.path).path != blue.path)
        qFatal("Recursive wallpaper selection or repeat avoidance failed");
    opts["folders"] = A{a + "/missing"};
    if (!randomWallpaper(opts, {60, 60}, {}).image.isNull())
        qFatal("Missing wallpaper folder returned a picture");
    qInfo() << "Random folders, recursion, invalid images, sizing and repeat avoidance passed";
    auto rendered = wallpaper(
        {{"kind", "gradient"}, {"direction", "horizontal"}, {"first", "#123456"}, {"last", "#fedcba"}},
        {320, 100});
    if (rendered.pixelColor(1, 1) == rendered.pixelColor(318, 1))
        qFatal("Gradient test failed");
    qInfo() << "Independent toolbar settings, task menu, Follow Fluxbox and wallpaper passed";
}
