// Integration checks run with an isolated HOME and a private session bus.
static void check(bool condition, const char *label) {
    if (!condition)
        qFatal("Check failed: %s", label);
}
void editorChecks() {
    L skipped;
    auto mouse = importMouse(
        "OnWindow Mouse8 :Raise\nNone x :Close\nOnTitlebar Mouse6 :NextTab\nOnDesktop Mouse11 :Exit",
        &skipped);
    check(skipped.size() == 2 && mouse.contains("Mouse8") && mouse.contains("Mouse6"),
          "selective Fluxbox mouse import");
    Theme surface;
    surface.keys["toolbar.button"] = "ParentRelative";
    check(surface.texture("toolbar.button", {24, 24}).pixelColor(1, 1).alpha() == 0, "parent relative");
    surface.keys["toolbar.button"] = "Raised Bevel2";
    surface.keys["toolbar.button.color"] = "#666666";
    auto bevel = surface.texture("toolbar.button", {24, 24});
    check(bevel.pixelColor(0, 0) == QColor("#666666") && bevel.pixelColor(1, 1) != bevel.pixelColor(0, 0),
          "bevel inset");
    QPlainTextEdit rules;
    const S sample = "# before\n[app] (class=test)\n [Sticky] {yes} # keep\n [Extra] {custom}\n[end]\n[app] "
                     "(class=other)\n[end]\n";
    rules.setPlainText(sample);
    rules.moveCursor(QTextCursor::Down);
    QTimer::singleShot(0, [&] {
        auto d = QApplication::activeModalWidget();
        check(d && d->findChild<QComboBox *>("Sticky"), "edit rule dialog");
        select(d->findChild<QComboBox *>("Sticky"), "no");
        d->findChild<QLineEdit *>("Dimensions")->setText("60% 550");
        for (auto b : d->findChildren<QPushButton *>())
            if (b->text() == "Update rule") {
                b->click();
                return;
            }
        qFatal("Missing rule update action");
    });
    editWindowRule(&rules);
    check(rules.toPlainText() ==
              S(sample)
                  .replace("{yes}", "{no}")
                  .replace("[Extra] {custom}", "[Extra] {custom}\n  [Dimensions] {60% 550}"),
          "graphical rule round trip");
    rules.undo();
    check(rules.toPlainText() == sample, "rule edit undo");
    {
        J legacy{{"style", "first"}, {"gtkMap", J{{"first", "Breeze-Dark"}, {"other", "Adwaita"}}},
                 {"qtMap", J{{"first", J{{"style", "Windows"}, {"colors", "gtk"}}}}}};
        initApplicationThemes(legacy);
        legacy["style"] = "other";
        check(gtkName(legacy) == "Breeze-Dark" && qtPrefs(legacy)["style"] == "Windows",
              "active legacy choices become global before switching");
        legacy["perStyleApps"] = true;
        check(gtkName(legacy) == "Adwaita", "legacy association kept");
        saveApplicationThemes(legacy, "Adwaita", J{{"style", "Fusion"}, {"colors", "fluxbox"}});
        legacy["style"] = "unmapped";
        check(gtkName(legacy) == "Breeze-Dark" && qtPrefs(legacy)["colors"] == "gtk",
              "unmapped styles inherit globals");
        legacy["style"] = "other";
        check(qtPrefs(legacy)["colors"] == "fluxbox", "per-style follow mode restored");
        legacy["perStyleApps"] = false;
        check(qtPrefs(legacy)["style"] == "Windows" && qtPrefs(legacy)["colors"] == "gtk",
              "per-style edits preserve globals");
        qInfo() << "Application theme migration and independent scopes passed";
    }
    auto c = cfg();
    c["style"] = assetRoot() + "/styles/Signal Green";
    saveApplicationThemes(c, gtkName(c), J{{"colors", "fluxbox"}});
    save("settings.json", c);
    for (auto kind : words("maker qt gtk")) {
        S name = "NeonBox Test " + kind;
        Editor e({kind});
        e.name->setText(name);
        e.activate->setChecked(true);
        if (kind == "maker") {
            auto marker = e.findChild<QComboBox *>("menu.bullet");
            check(marker, "marker control");
            select(marker, "diamond");
            select(e.findChild<QComboBox *>("menu.bullet.position"), "left");
            select(e.findChild<QComboBox *>("menu.frame.justify"), "right");
            e.theme.keys["toolbar.iconbar.focused.borderwidth"] = "3";
            e.theme.keys["menu.frame.disablecolor"] = "#445566";
            e.theme.keys["menu.hilite.font"] = "DejaVu Sans-11:bold";
            e.theme.keys["menu.itemheight"] = "28";
            e.theme.keys["menu.frame.font"] = "DejaVu Sans-12:bold:italic";
            QImage original(16, 16, QImage::Format_ARGB32);
            original.fill(QColor("#990099"));
            QDir().mkpath(e.theme.dir + "/pixmaps");
            check(original.save(e.theme.dir + "/pixmaps/custom.png"), "test icon");
            e.theme.keys["menu.submenu.pixmap"] = "custom.png";
            e.theme.keys["window.close.pixmap"] = "custom.png";
            e.theme.keys["menu.frame.pixmap"] = "custom.png";
            e.theme.keys["window.inactive.border.color"] = "#990099";
            e.setSurfaceColor("menu.frame", ".color", QColor("#123456"));
            e.setSurfaceColor("window.label.focus", ".color", QColor("#5500ff"));
            e.setSurfaceColor("window.label.focus", ".textcolor", QColor("#111111"));
            e.setSurfaceColor("window.label.unfocus", ".color", QColor("#331144"));
            e.setSurfaceColor("window.button.focus", ".color", QColor("#344556"));
            e.setSurfaceColor("window.button.focus", ".piccolor", QColor("#dd88ee"));
            e.setBorderColor("window", QColor("#116622"));
            e.setSurfaceColor("toolbar.clock", ".color", QColor("#000000"));
            e.setSurfaceColor("toolbar.clock", ".colorto", QColor("#ffffff"));
            check(val(e.fills["toolbar.clock"]) == "vertical", "gradient enabled");
            e.setSurfaceColor("toolbar.button", ".color", QColor("#665544"));
            auto after = e.theme.keys;
            e.undo->click();
            check(e.theme.keys != after && e.redo->isEnabled(), "theme undo");
            e.redo->click();
            check(e.theme.keys == after && !e.redo->isEnabled(), "theme redo");
            DesktopSample demo(e.theme, &e);
            S element;
            demo.editTarget = [&](S key) {
                element = key;
                e.focusElement(key);
            };
            demo.resize(760, 460);
            auto image = demo.grab().toImage();
            check(image.pixelColor(420, 138) == QColor("#5500ff"), "live desktop title");
            QMouseEvent click(QEvent::MouseButtonPress, QPointF(90, 450), QPointF(90, 450), Qt::LeftButton,
                              Qt::LeftButton, Qt::NoModifier);
            QApplication::sendEvent(&demo, &click);
            check(demo.grab().toImage().pixelColor(420, 138) != QColor("#5500ff"),
                  "task switches focus in desktop preview");
            QMouseEvent release(QEvent::MouseButtonRelease, QPointF(90, 450), QPointF(90, 450),
                                Qt::LeftButton, Qt::NoButton, Qt::NoModifier);
            QApplication::sendEvent(&demo, &release);
            check(element == "toolbar.iconbar.unfocused" && e.tabs->currentIndex() == 0,
                  "edit task through preview");
            e.preview->resize(800, 210);
            QPointF label(70 + 60, 9 + 12);
            QMouseEvent selectItem(QEvent::MouseButtonPress, label, label, Qt::LeftButton, Qt::LeftButton,
                                   Qt::NoModifier);
            QApplication::sendEvent(e.preview, &selectItem);
            check(e.tabs->currentIndex() == 1, "edit inline menu preview");
            auto preview = e.theme.preview({}).toImage();
            check(preview.pixelColor(320, 12) == QColor("#5500ff") &&
                      preview.pixelColor(330, 182) == QColor("#665544"),
                  "title and arrow preview");
        } else if (kind == "qt")
            e.palette.setColor(QPalette::Disabled, QPalette::Text, QColor("#123456"));
        else
            e.padding->setValue(9);
        e.install->click();
        qApp->processEvents();
        c = cfg();
        if (kind == "maker") {
            check(currentStyle(c) == styleRoot() + name, "style applied");
            auto out = readFile(themeDir() + "themerc");
            for (auto line :
                 {"window.active.title.bg.color: #5500ff", "window.active.label.text.color: #111111",
                  "window.inactive.title.bg.color: #331144", "window.inactive.border.color: #116622",
                  "menu.items.bg.color: #123456"})
                check(out.contains(line), line);
            QImage icon(themeDir() + "close-active.png");
            check(icon.pixelColor(0, 0) == QColor("#344556") &&
                      icon.pixelColor(icon.width() / 4, icon.width() / 4) == QColor("#dd88ee"),
                  "generated button colors");
            Theme t(currentStyle(c));
            check(t.font("menu.hilite").pointSize() == 11 && t.get("menu.bullet") == "diamond" &&
                      t.partBorder("toolbar.iconbar.focused") == 3 &&
                      out.contains("neonbox.marker.side: left") &&
                      out.contains("neonbox.menu.normal: right") &&
                      out.contains("neonbox.menu.disabled: #445566") &&
                      !QImage(themeDir() + "nb-menu-submenu.png").isNull(),
                  "theme details installed and compiled");
            // Overwriting the current theme must refresh the compositor even with
            // "Apply after install" off. Exercise both directions of the switch.
            e.activate->setChecked(false);
            auto overwriteActive = [&] {
                QTimer::singleShot(0, [] {
                    if (auto dlg = qobject_cast<QMessageBox *>(QApplication::activeModalWidget()))
                        dlg->button(QMessageBox::Yes)->click();
                });
                e.overwrite->click();
                check(cfg() == c && e.note->text().startsWith("Installed and applied"),
                      "refresh active style without changing settings");
            };
            e.generated["window.button.focus"]->click();
            e.setGenerated("window.button.unfocus", false);
            e.theme.keys["window.maximize.toggled.hover.pixmap"] = "";
            for (auto key : words("window.close.hover window.close.unfocus window.close.unfocus.hover "
                                  "window.maximize.toggled"))
                e.theme.keys[key + ".pixmap"] = "custom.png";
            overwriteActive();
            Theme reopened(currentStyle(c));
            for (auto file : words("close-active close_hover-active close-inactive close_hover-inactive "
                                   "max_toggled-active"))
                check(QImage(themeDir() + file + ".png").pixelColor(0, 0) == QColor("#990099"),
                      "compiled button image after overwrite");
            check(reopened.get("neonbox.window.button.focus.generated") == "0" &&
                      reopened.button("max_toggled", true, true, 16).pixelColor(0, 0) == QColor("#990099"),
                  "saved toggle icon and hover fallback");
            e.generated["window.button.focus"]->click();
            e.generated["window.button.unfocus"]->click();
            overwriteActive();
            check(QImage(themeDir() + "close-active.png").pixelColor(0, 0) == QColor("#344556") &&
                      Theme(currentStyle(c)).get("neonbox.window.button.unfocus.generated") == "1",
                  "generated icons restored on overwrite");
            qInfo() << "Active theme button icons, hover, toggles and generated states passed";
            e.activate->setChecked(true);
            t.keys["neonbox.window.button.focus.generated"] = "0";
            check(t.button("close", true, false, 16).pixelColor(0, 0) == QColor("#990099"),
                  "restore custom icon");
            auto clock = t.texture("toolbar.clock", {20, 20});
            check(clock.pixelColor(1, 1) != clock.pixelColor(1, 18), "saved gradient");
            check(t.font("menu.frame").bold() && t.font("menu.frame").italic() &&
                      t.font("menu.frame").pointSize() == 12,
                  "font reload");
            check(readFile(themeDir() + "themerc").contains("neonbox.menu.item.height: 28"), "menu height");
            check(readFile(root() + "rc.xml").contains("DejaVu Sans"), "font in compositor");
            check(qtPrefs(c)["colors"] == "fluxbox", "Follow Fluxbox");
            check(installedStyles().contains(currentStyle(c)), "style rediscovered");
        } else if (kind == "qt") {
            check(qtPrefs(c)["colors"] == "qt6ct/" + name, "Qt applied");
            check(scheme("qt6ct/" + name, c).color(QPalette::Disabled, QPalette::Text) == QColor("#123456"),
                  "Qt palette round trip");
        } else {
            check(gtkName(c) == name, "GTK applied");
            for (auto v : words("3 4"))
                check(readFile(gtkDir(name) + "/gtk-" + v + ".0/gtk.css").contains("padding:9px"), "GTK CSS");
        }
        e.activate->setChecked(false);
        e.name->setText(name + " copy");
        e.install->click();
        check(cfg() == c, "install only preserves active theme");
        check(e.source.endsWith(" copy"), "install only selects copy");
        QTimer::singleShot(0, [] {
            if (auto dlg = qobject_cast<QMessageBox *>(QApplication::activeModalWidget()))
                dlg->button(QMessageBox::Yes)->click();
        });
        e.note->clear();
        e.overwrite->click();
        check(e.note->text().startsWith("Installed"), "overwrite");
        qInfo() << kind << "install, activation, install only and overwrite passed";
    }
    {
        Editor maker({"maker"});
        auto path = home() + "/bundle.zip";
        check(maker.exportBundle("Bundle test", path), "export theme bundle");
        auto key = readBundle(path, "Bundle test", true);
        auto active = cfg();
        check(currentStyle(active) == key && gtkName(active) == "Bundle test" &&
                  qtPrefs(active)["colors"] == "qt6ct/Bundle test" && installedStyles().contains(key) &&
                  !Theme(key).image("window.close", {16, 16}).isNull() &&
                  readFile(gtkDir("Bundle test") + "/gtk-4.0/gtk.css").contains("padding:9px"),
              "bundle associations and assets");
        try {
            readBundle(path, "Bundle test", false);
            qFatal("Duplicate bundle installed");
        } catch (const S &) {
        }
        apply(c, profiles());
        qInfo() << "Theme history, preview editing, GTK and Qt bundle round trip passed";
    }
    QTemporaryDir d;
    check(d.isValid(), "scratch directory");
    writeFile(d.filePath("a/one"), "data");
    S path = home() + "/theme.zip";
    check(zip(d.path(), path), "export ZIP");
    check(unpack(path, home() + "/out") && readFile(home() + "/out/a/one") == "data", "import ZIP");
    check(!installCopy(d.filePath("a"), home() + "/out/a", false), "reject duplicate");
    auto p = profiles();
    profiles();
    check(!p.isEmpty(), "panels");
    S dir = d.filePath("desktop"), archive = d.filePath("desktop.zip");
    writeFile(dir + "/settings.json", "{\"height\":23}");
    writeFile(dir + "/panels.json", "[{}]");
    writeFile(dir + "/keys", "Mod4 t :Exec terminal");
    writeFile(dir + "/palettes/a", "data");
    writeFile(dir + "/panel.pid", "1");
    check(exportConfig(dir, archive), "export desktop");
    writeFile(dir + "/panel.pid", "2");
    writeFile(dir + "/keys", "changed");
    try {
        restoreConfig(path, dir);
        qFatal("Accepted a theme as desktop configuration");
    } catch (const S &) {
    }
    S prior = restoreConfig(archive, dir);
    check(readFile(dir + "/keys") == "Mod4 t :Exec terminal" && readFile(prior + "/keys") == "changed" &&
              readFile(dir + "/panel.pid") == "2" && readFile(dir + "/palettes/a") == "data",
          "restore desktop");
    qInfo() << "Configuration backup, invalid archive and rollback copy passed";
    qInfo() << "ZIP export, import and duplicate protection passed";
    QImage picture(20, 20, QImage::Format_RGB32);
    picture.fill(Qt::red);
    for (auto folder : words("one two/sub")) {
        auto path = d.filePath(folder);
        QDir().mkpath(path);
        check(picture.save(path + "/img.png"), "portable wallpaper fixture");
    }
    J wall{{"kind", "image"}, {"path", d.filePath("one/img.png")}};
    J random{{"kind", "random"}, {"folders", A{d.filePath("one"), d.filePath("two")}}, {"recursive", true}};
    J portable = c;
    portable["background"] = wall;
    portable["backgrounds"] = J{{"TV-5", random}};
    portable["style"] = NeonPaths::data() + "/themes/Theme/theme.cfg";
    portable["sessionRestore"] = "previous";
    auto session = NeonPaths::state() + sessionFolder + "previous.json";
    const auto saved = QJsonDocument(J{{"apps", A{"org.kde.kate.desktop"}}}).toJson();
    check(writeFile(dir + "/settings.json", QJsonDocument(portable).toJson()) && writeFile(session, saved),
          "backup fixtures");
    check(exportConfig(dir, archive, {true, true, true}), "portable export");
    auto themeFile = styleRoot() + "Bundle test/theme.cfg";
    auto originalTheme = readFile(themeFile);
    check(writeFile(themeFile, "changed") && writeFile(session, "[]"), "update original resources");
    QFile::remove(d.filePath("one/img.png"));
    auto oldData = qgetenv("XDG_DATA_HOME");
    qputenv("XDG_DATA_HOME", d.filePath("other data").toUtf8());
    restoreConfig(archive, dir);
    const auto result = QJsonDocument::fromJson(readFile(dir + "/settings.json")).object();
    check(result["style"].toString() == NeonPaths::data() + "/themes/Theme/theme.cfg", "restore across XDG data homes");
    if (oldData.isNull()) qunsetenv("XDG_DATA_HOME");
    else qputenv("XDG_DATA_HOME", oldData);
    auto folders = list(result["backgrounds"]["TV-5"]["folders"]);
    check(folders.size() == 2 && QFile::exists(folders.at(1) + "/sub/img.png") &&
              !QImage(result["background"]["path"].toString()).isNull() &&
              readFile(themeFile) == originalTheme && readFile(session) == saved &&
              readFile(NeonPaths::state() + sessionFolder + "restore-once.json") == saved,
          "restore theme, per-screen wallpaper folders and session");
    QTemporaryDir broken;
    check(broken.isValid() && unpack(archive, broken.path(), true), "unpack portable backup");
    check(writeFile(broken.filePath("sessions/previous.json"), "invalid") &&
              zip(broken.path(), archive, true) && writeFile(themeFile, "preserve"),
          "bad session fixture");
    try {
        restoreConfig(archive, dir);
        qFatal("Accepted a broken portable backup");
    } catch (const S &) {
    }
    check(readFile(themeFile) == "preserve" && readFile(session) == saved, "rollback after failed restore");
    writeFile(themeFile, originalTheme);
    qInfo() << "Portable themes, multiple wallpaper folders, saved session and rollback passed";
}
