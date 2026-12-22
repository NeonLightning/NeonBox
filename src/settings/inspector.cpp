#include "../common/ui.h"
#include <LayerShellQt/Window>

namespace {
// Layer-shell receives the entire click. In particular, picking a title-bar
// button must never execute its action on the underlying window.
class Picker : public QWidget {
    S message = "Click a window to inspect it   ·   Right-click or Esc to cancel";
    QEventLoop &loop;
    QByteArray &result;
    void paintEvent(QPaintEvent *) override {
        QPainter p(this);
        p.fillRect(rect(), QColor(0, 0, 0, 24));
        auto bounds = QRect(12, 16, width() - 24, height() - 32);
        auto label = p.boundingRect(bounds, Qt::AlignHCenter | Qt::AlignTop | Qt::TextWordWrap, message);
        p.setPen(palette().windowText().color());
        p.setBrush(palette().window());
        p.drawRoundedRect(label.adjusted(-10, -8, 10, 8), 4, 4);
        p.drawText(label, Qt::AlignCenter | Qt::TextWordWrap, message);
    }
    void keyPressEvent(QKeyEvent *e) override {
        if (e->key() == Qt::Key_Escape)
            loop.quit();
    }
    void mouseReleaseEvent(QMouseEvent *event) override {
        if (event->button() == Qt::RightButton)
            loop.quit();
        if (event->button() != Qt::LeftButton)
            return;
        auto snapshot = windowSnapshot(true);
        if (snapshot.startsWith("P 0\n")) {
            message = "No application here. Click another window or press Esc.";
            update();
            return;
        }
        result = snapshot;
        loop.exit(1);
    }

  public:
    Picker(QScreen *screen, QEventLoop &wait, QByteArray &snapshot)
        : QWidget(nullptr, Qt::FramelessWindowHint), loop(wait), result(snapshot) {
        setScreen(screen);
        setAttribute(Qt::WA_TranslucentBackground);
        setCursor(Qt::CrossCursor);
        resize(screen->size());
        create();
        using Layer = LayerShellQt::Window;
        windowHandle()->setScreen(screen);
        auto layer = Layer::get(windowHandle());
        layer->setScope("neonbox-inspect");
        layer->setLayer(Layer::LayerOverlay);
        layer->setScreenConfiguration(Layer::ScreenFromQWindow);
        layer->setAnchors(Layer::Anchors(Layer::AnchorTop) | Layer::AnchorBottom | Layer::AnchorLeft |
                          Layer::AnchorRight);
        layer->setExclusiveZone(-1);
        layer->setKeyboardInteractivity(Layer::KeyboardInteractivityExclusive);
        show();
    }
};

QByteArray pickSnapshot(QWidget *settings) {
    QByteArray snapshot;
    QEventLoop loop;
    QList<Picker *> screens;
    bool quit = qApp->quitOnLastWindowClosed();
    qApp->setQuitOnLastWindowClosed(false);
    settings->hide();
    for (auto screen : qApp->screens())
        screens << new Picker(screen, loop, snapshot);
    QObject::connect(qApp, &QGuiApplication::screenRemoved, &loop, &QEventLoop::quit);
    QObject::connect(qApp, &QGuiApplication::screenAdded, &loop, &QEventLoop::quit);
    QTimer::singleShot(30000, &loop, &QEventLoop::quit);
    int selected = loop.exec();
    qDeleteAll(screens);
    settings->show();
    qApp->setQuitOnLastWindowClosed(quit);
    if (selected == 1 && !snapshot.startsWith("P ")) {
        warn(settings, "Window picking needs a running NeonBox compositor with picker support.");
        return {};
    }
    return snapshot;
}

struct Client {
    int id = 0, desk = -1, layer = 8;
    S app, title, output;
    QRect current, normal;
    bool sticky = false, maximized = false, fullscreen = false, shaded = false;
    bool hidden = false, skip = false, updateOnClose = false, keepFocus = false;
    bool appCut = false, titleCut = false;
};
struct Snapshot {
    int selected = 0;
    QMap<int, Client> clients;
    QList<int> order;
    L workspaces;
    explicit Snapshot(const QByteArray &raw) {
        for (const auto &record : raw.split('\n')) {
            auto f = record.split(' ');
            auto field = [&](int n) { return S::fromUtf8(QByteArray::fromBase64(f[n])); };
            int id = f.value(1).toInt();
            if (f.size() == 3 && f[0] == "D") {
                workspaces << field(2);
                continue;
            }
            if (f[0] == "P") {
                selected = id;
                continue;
            }
            if (id < 1)
                continue;
            auto &v = clients[id];
            v.id = id;
            if (f.size() == 9 && (f[0] == "W" || f[0] == "O")) {
                v.app = field(7);
                v.title = field(8);
                v.output = f[6];
                if (!v.app.isEmpty())
                    order << id;
            } else if (f.size() == 8 && f[0] == "G") {
                v.layer = f[3].toInt();
                v.current = QRect(f[4].toInt(), f[5].toInt(), f[6].toInt(), f[7].toInt());
            } else if (f.size() == 6 && f[0] == "H") {
                v.hidden = f[2] == "1";
                v.skip = f[3] == "1";
                v.updateOnClose = f[4] == "1";
                v.keepFocus = f[5] == "1";
            } else if (f.size() == 13 && f[0] == "I") {
                v.desk = f[2].toInt();
                v.sticky = f[3] == "1";
                v.maximized = f[4] == "1";
                v.fullscreen = f[5] == "1";
                v.shaded = f[6] == "1";
                v.normal = QRect(f[7].toInt(), f[8].toInt(), f[9].toInt(), f[10].toInt());
                v.appCut = f[11] == "1";
                v.titleCut = f[12] == "1";
            }
        }
    }
};

S literal(S value) {
    return QRegularExpression::escape(value).replace("\\(", "\\x28").replace("\\)", "\\x29");
}

class RuleDialog : public QDialog {
    const Snapshot &snapshot;
    QComboBox *windows = combo(), *output = combo(), *workspace = combo(), *layer = combo();
    QLabel *identity = new QLabel, *geometry = new QLabel;
    QCheckBox *title = new QCheckBox("Also match the exact title"),
              *jump = new QCheckBox("Switch to that workspace on launch"),
              *sizeRule = new QCheckBox("Set size"), *position = new QCheckBox("Set position"),
              *onClose = new QCheckBox("Update selected placement and layer settings on close"),
              *hidden = new QCheckBox("Hide from the taskbar"), *skip = new QCheckBox("Skip in Alt+Tab"),
              *focus = new QCheckBox("Keep focus on the previous window");
    QSpinBox *widthBox = spin(1, 16384, 1, " px"), *heightBox = spin(1, 16384, 1, " px"),
             *x = spin(-32768, 32768, 0, " px"), *y = spin(-32768, 32768, 0, " px");
    QMap<S, QComboBox *> states;
    QPlainTextEdit *preview = new QPlainTextEdit;
    QTabWidget *tabs = new QTabWidget;
    const Client &current() const {
        return snapshot.clients.constFind(windows->currentData().toInt()).value();
    }
    void copyGeometry(const Client &v) {
        QRect rect = v.normal.isValid() ? v.normal : v.current;
        widthBox->setValue(rect.width());
        heightBox->setValue(rect.height());
        x->setValue(rect.x());
        y->setValue(rect.y());
    }
    void reflect() {
        const auto &v = current();
        identity->setText(v.app);
        identity->setToolTip(v.app.toHtmlEscaped());
        geometry->setText(S("%1    ·    %2 × %3    ·    X %4   Y %5")
                              .arg(v.output)
                              .arg(v.current.width())
                              .arg(v.current.height())
                              .arg(v.current.x())
                              .arg(v.current.y()));
        title->setEnabled(!v.title.isEmpty() && !v.titleCut);
        title->setChecked(false);
        output->setCurrentIndex(qMax(0, output->findData(v.output)));
        workspace->setCurrentIndex(0);
        jump->setChecked(false);
        layer->setCurrentIndex(0);
        for (auto box : states)
            box->setCurrentIndex(0);
        position->setChecked(false);
        sizeRule->setChecked(false);
        copyGeometry(v);
        hidden->setChecked(v.hidden);
        skip->setChecked(v.skip);
        onClose->setChecked(v.updateOnClose);
        focus->setChecked(v.keepFocus);
        refresh();
    }
    S text() const {
        const auto &v = current();
        if (v.appCut || v.app.contains(QRegularExpression("[\\r\\n]")) ||
            (title->isChecked() && v.title.contains(QRegularExpression("[\\r\\n]"))))
            throw S("The application ID or title is too long or contains a line break.");
        S rule = "[app] (class=" + literal(v.app) + ")";
        if (title->isChecked())
            rule += " (title=" + literal(v.title) + ")";
        if (rule.toUtf8().size() >= 2047)
            throw S("This match is too long. Clear exact title matching.");
        auto add = [&](S key, S value) { rule += "\n  [" + key + "] {" + value + "}"; };
        if (output->currentIndex() > 0)
            add("Output", val(output));
        if (workspace->currentIndex() > 0) {
            add("Workspace", S::number(workspace->currentIndex() - 1));
            if (jump->isChecked())
                add("Jump", "yes");
        }
        if (sizeRule->isChecked())
            add("Dimensions", S("%1 %2").arg(widthBox->value()).arg(heightBox->value()));
        if (position->isChecked() && position->isEnabled())
            rule += S("\n  [Position] (UPPERLEFT) {%1 %2}").arg(x->value()).arg(y->value());
        if (layer->currentIndex() > 0)
            add("Layer", val(layer));
        for (auto [key, box] : states.asKeyValueRange())
            if (box->currentIndex() > 0)
                add(key, val(box));
        if (onClose->isChecked()) {
            if (title->isChecked() || v.app.contains('(') || v.app.contains(')') ||
                v.app.toUtf8().size() > 512)
                throw S(
                    "Update on close needs a whole application match and a short ID without parentheses.");
            if (!output->currentIndex() && !workspace->currentIndex() && !sizeRule->isChecked() &&
                !layer->currentIndex() && !states["Sticky"]->currentIndex() &&
                !states["Maximized"]->currentIndex())
                throw S(
                    "Choose a monitor, workspace, size, layer, all-workspaces or maximized state to update.");
            add("Close", "yes");
        }
        add("IconHidden", hidden->isChecked() ? "yes" : "no");
        add("FocusHidden", skip->isChecked() ? "yes" : "no");
        add("FocusNew", focus->isChecked() ? "no" : "yes");
        return rule + "\n[end]";
    }
    void refresh() {
        jump->setEnabled(workspace->currentIndex() > 0);
        position->setEnabled(output->currentIndex() > 0 && current().normal.isValid());
        x->setEnabled(position->isEnabled() && position->isChecked());
        y->setEnabled(x->isEnabled());
        widthBox->setEnabled(sizeRule->isChecked());
        heightBox->setEnabled(sizeRule->isChecked());
        if (tabs->currentIndex() == 2) {
            try {
                preview->setPlainText(text());
            } catch (const S &error) {
                preview->setPlainText(error);
            }
        }
    }

  public:
    S resultText;
    RuleDialog(QWidget *owner, const Snapshot &snap, int id) : QDialog(owner), snapshot(snap) {
        setWindowTitle("Create a window rule");
        resize(580, 505);
        auto main = new QVBoxLayout(this);
        auto grid = form(main);
        for (int key : snapshot.order) {
            const auto &v = snapshot.clients.constFind(key).value();
            S name = v.title.isEmpty() ? v.app : v.title;
            windows->addItem(name + "  ·  " + v.output + "  #" + S::number(key), key);
        }
        windows->setCurrentIndex(qMax(0, windows->findData(id)));
        grid->addRow("Open window", windows);
        identity->setTextFormat(Qt::PlainText);
        identity->setTextInteractionFlags(Qt::TextSelectableByMouse);
        identity->setWordWrap(true);
        identity->setMaximumHeight(fontMetrics().height() * 2);
        grid->addRow("Application ID", identity);
        geometry->setTextFormat(Qt::PlainText);
        grid->addRow("Current window", geometry);
        grid->addRow(title);
        main->addWidget(tabs, 1);
        auto placement = page(tabs, "Placement");
        auto pos = form(placement);
        output->addItem("Use normal placement");
        for (auto screen : qApp->screens())
            output->addItem(screen->name(), screen->name());
        pos->addRow("Monitor", output);
        workspace->addItem("Use current workspace");
        workspace->addItems(snapshot.workspaces);
        pos->addRow("Workspace", workspace);
        pos->addRow(jump);
        auto pair = [&](QCheckBox *enable, QSpinBox *first, S label, QSpinBox *second) {
            auto row = new QHBoxLayout;
            row->addWidget(first);
            row->addWidget(new QLabel(label));
            row->addWidget(second);
            pos->addRow(enable, row);
        };
        pair(sizeRule, widthBox, "×", heightBox);
        pair(position, x, "Y", y);
        x->setPrefix("X  ");
        auto hint = new QLabel("Position is relative to the monitor’s usable top-left corner. Maximized "
                               "windows use their restored size and position.");
        hint->setWordWrap(true);
        placement->addWidget(hint);
        placement->addStretch();
        auto behavior = page(tabs, "Behavior");
        auto settings = form(behavior);
        layer->addItem("No override");
        for (auto choice : L{"2 Above dock", "4 Dock", "6 Top", "8 Normal", "10 Bottom", "12 Desktop"})
            layer->addItem(choice.section(' ', 1), choice.section(' ', 0, 0));
        settings->addRow("Layer", layer);
        for (auto key : words("Sticky Maximized Fullscreen Shaded")) {
            auto box = states[key] = combo();
            box->addItem("No override");
            box->addItem("Yes", "yes");
            box->addItem("No", "no");
            settings->addRow(key == "Sticky" ? "All workspaces" : key, box);
        }
        auto borderless = states["BorderlessFullscreen"] = combo();
        borderless->addItem("No override");
        borderless->addItem("Automatic", "auto");
        borderless->addItem("Include maximized windows", "force");
        borderless->addItem("Disabled", "off");
        settings->addRow("Borderless fullscreen", borderless);
        behavior->addWidget(hidden);
        behavior->addWidget(skip);
        behavior->addWidget(focus);
        behavior->addStretch();
        preview->setReadOnly(true);
        preview->setFont(QFontDatabase::systemFont(QFontDatabase::FixedFont));
        page(tabs, "Rule text")->addWidget(preview);
        main->addWidget(onClose);
        onClose->setToolTip("Updates monitor, workspace, size, position, layer, all-workspaces and "
                            "maximized state for this application when selected.");
        auto row = line(main);
        push(row, "Use current properties", [this] {
            const auto &v = current();
            copyGeometry(v);
            output->setCurrentIndex(qMax(0, output->findData(v.output)));
            if (v.desk >= 0 && v.desk + 1 < workspace->count())
                workspace->setCurrentIndex(v.desk + 1);
            sizeRule->setChecked(true);
            position->setChecked(position->isEnabled());
            select(layer, S::number(v.layer));
            states["Sticky"]->setCurrentIndex(v.sticky ? 1 : 2);
            states["Maximized"]->setCurrentIndex(v.maximized ? 1 : 2);
            states["Fullscreen"]->setCurrentIndex(v.fullscreen ? 1 : 2);
            states["Shaded"]->setCurrentIndex(v.shaded ? 1 : 2);
            hidden->setChecked(v.hidden);
            skip->setChecked(v.skip);
            focus->setChecked(v.keepFocus);
            refresh();
        });
        row->addStretch();
        push(row, "Cancel", [this] { reject(); });
        auto insert = push(row, "Insert rule", [this] {
            try {
                resultText = text();
                accept();
            } catch (const S &error) {
                warn(this, error);
            }
        });
        insert->setDefault(true);
        connect(windows, &QComboBox::currentIndexChanged, this, &RuleDialog::reflect);
        connect(tabs, &QTabWidget::currentChanged, this, &RuleDialog::refresh);
        for (auto box : {title, position, sizeRule, onClose})
            connect(box, &QCheckBox::toggled, this, &RuleDialog::refresh);
        for (auto box : {workspace, output})
            connect(box, &QComboBox::currentIndexChanged, this, &RuleDialog::refresh);
        reflect();
    }
};
} // namespace

void inspectWindow(QPlainTextEdit *edit, bool pick, int requested) {
    auto owner = edit->window();
    QByteArray raw = pick ? pickSnapshot(owner) : windowSnapshot();
    if (pick && raw.isEmpty())
        return;
    Snapshot snapshot(raw);
    int id = pick ? snapshot.selected : requested;
    if (id && !snapshot.order.contains(id))
        return warn(owner, "The selected window closed or has no application ID.");
    if (snapshot.order.isEmpty())
        return warn(owner, "No open windows with an application ID were found.");
    RuleDialog dlg(owner, snapshot, id);
    if (dlg.exec() == QDialog::Accepted)
        edit->appendPlainText(dlg.resultText);
}

// Change only the selected block in the unsaved text, preserving unknown
// properties, comments and the exact spelling of every untouched line.
void editWindowRule(QPlainTextEdit *edit) {
    auto cursor = edit->textCursor();
    auto lines = edit->toPlainText().split('\n');
    auto tag = [&](int index, S name) {
        return lines.at(index).trimmed().startsWith("[" + name + "]", Qt::CaseInsensitive);
    };
    int begin = -1, end = -1;
    for (int i = 0; i <= cursor.blockNumber(); ++i) {
        if (tag(i, "group") || (begin < 0 && tag(i, "app")))
            begin = i;
        if (tag(i, "end") && i < cursor.blockNumber())
            begin = -1;
    }
    if (begin >= 0)
        for (int i = begin + 1; i < lines.size(); ++i) {
            if (tag(i, "end")) {
                end = i;
                break;
            }
            if (tag(i, "group") || (tag(i, "app") && !tag(begin, "group")))
                break;
        }
    if (begin < 0 || end < 0)
        return warn(edit, "Click inside a complete [app] or [group] rule first.");
    L block = lines.mid(begin, end - begin + 1);
    QDialog dlg(edit->window());
    dlg.setWindowTitle(tag(begin, "group") ? "Edit window group" : "Edit window rule");
    dlg.resize(550, 465);
    auto v = new QVBoxLayout(&dlg);
    auto tabs = new QTabWidget;
    v->addWidget(tabs, 1);
    auto matches = page(tabs, "Match");
    auto help = new QLabel(
        "Application IDs and titles use regular expressions. Leave the title blank to match all titles.");
    help->setWordWrap(true);
    matches->addWidget(help);
    auto scroller = new QScrollArea;
    scroller->setWidgetResizable(true);
    scroller->setFrameShape(QFrame::NoFrame);
    auto entries = new QWidget;
    auto matchRows = new QVBoxLayout(entries);
    scroller->setWidget(entries);
    matches->addWidget(scroller, 1);
    auto placement = form(page(tabs, "Placement"));
    auto behavior = form(page(tabs, "Behavior"));
    auto visibility = form(page(tabs, "Appearance and focus"));
    struct Match {
        int i;
        QLineEdit *app, *title;
    };
    QList<Match> patterns;
    QMap<S, int> index;
    QMap<S, S> original;
    L keys = words("Output Workspace Jump Dimensions Position Layer Sticky Maximized Fullscreen BorderlessFullscreen Shaded Close "
                   "IconHidden FocusHidden MouseFocus ClickFocus FocusNew FocusNewWindow Hidden Tab Minimized Deco Alpha Head");
    S anchor = "UPPERLEFT";
    QRegularExpression simple(R"(^\s*\[app\]\s*\((?:class|name)=([^()]*)\)(?:\s*\(title=([^()]*)\))?\s*$)",
                              QRegularExpression::CaseInsensitiveOption);
    QRegularExpression property(R"(^\s*\[(\w+)\]\s*(?:\(([^)]*)\))?\s*\{([^{}]*)\})");
    bool remembered = begin > 0 && lines[begin - 1].startsWith("# NeonBox Remember ");
    for (int i = 0; i < block.size() - 1; i++) {
        if (tag(i + begin, "app")) {
            auto match = simple.match(block[i]);
            if (!match.hasMatch() || remembered) {
                auto text = new QLineEdit(block[i].trimmed());
                text->setReadOnly(true);
                matchRows->addWidget(text);
            } else {
                auto f = form(matchRows);
                auto app = new QLineEdit(match.captured(1)), title = new QLineEdit(match.captured(2));
                f->addRow("Application ID", app);
                f->addRow("Window title", title);
                patterns.append({i, app, title});
            }
            continue;
        }
        auto m = property.match(block[i]);
        if (!m.hasMatch())
            continue;
        for (auto k : keys)
            if (k.compare(m.captured(1), Qt::CaseInsensitive) == 0) {
                if (index.contains(k))
                    return warn(edit, "This rule contains more than one [" + k +
                                          "] property. Resolve the duplicate in the text first.");
                index[k] = i;
                original[k] = m.captured(3).trimmed();
                if (k == "Position" && !m.captured(2).isEmpty())
                    anchor = m.captured(2).toUpper();
            }
    }
    matchRows->addStretch();
    QMap<S, QComboBox *> choices;
    QMap<S, QLineEdit *> fields;
    auto choice = [&](QFormLayout *f, S k, S caption, L values) {
        auto box = choices[k] = combo();
        box->setObjectName(k);
        box->addItem("No override", "");
        for (S item : values)
            box->addItem(item.section('|', 1), item.section('|', 0, 0));
        if (box->findData(original[k]) < 0)
            box->addItem(original[k], original[k]);
        select(box, original[k]);
        f->addRow(caption, box);
    };
    auto field = [&](QFormLayout *f, S k, S caption, S sample) {
        auto input = fields[k] = new QLineEdit(original[k]);
        input->setPlaceholderText(sample);
        input->setObjectName(k);
        f->addRow(caption, input);
    };
    L outputs, desks;
    for (auto screen : qApp->screens())
        outputs << screen->name() + "|" + screen->name();
    for (auto name : list(cfg()["desktops"], {"Workspace 1", "Workspace 2", "Workspace 3", "Workspace 4"}))
        desks << S::number(desks.size()) + "|" + name;
    L heads;
    for (int n = 1; n <= QGuiApplication::screens().size(); ++n)
        heads << S::number(n) + "|" + S::number(n);
    choice(placement, "Head", "Monitor number", heads);
    choice(placement, "Output", "Monitor", outputs);
    choice(placement, "Workspace", "Workspace", desks);
    L yesNo = {"yes|Yes", "no|No"};
    choice(placement, "Jump", "Switch on launch", yesNo);
    field(placement, "Dimensions", "Width and height", "800 550  or  70% 60%");
    field(placement, "Position", "X and Y offsets", "40 60  or  10% 15%");
    auto origin = combo(words("UPPERLEFT UPPERRIGHT LOWERLEFT LOWERRIGHT CENTER TOP RIGHT BOTTOM LEFT"));
    L corners = {"Upper left", "Upper right", "Lower left", "Lower right", "Center",
                 "Top",        "Right",       "Bottom",     "Left"};
    for (int i = 0; i < corners.size(); i++)
        origin->setItemText(i, corners[i]);
    if (origin->findData(anchor) < 0)
        origin->addItem(anchor, anchor);
    select(origin, anchor);
    placement->addRow("Position relative to", origin);
    choice(behavior, "Layer", "Layer",
           {"2|Above dock", "4|Dock", "6|Top", "8|Normal", "10|Bottom", "12|Desktop"});
    choice(behavior, "Maximized", "Maximized",
           {"yes|Both axes", "no|No", "horz|Horizontal", "vert|Vertical"});
    for (auto k : words("Sticky Minimized Fullscreen Shaded Close"))
        choice(behavior, k, k == "Sticky" ? "All workspaces" : k == "Close" ? "Update on close" : k, yesNo);
    choice(behavior, "BorderlessFullscreen", "Borderless fullscreen",
           {"auto|Automatic", "force|Include maximized windows", "off|Disabled"});
    choice(visibility, "IconHidden", "Hide from taskbar", yesNo);
    choice(visibility, "MouseFocus", "Focus on pointer entry", yesNo);
    choice(visibility, "ClickFocus", "Focus on click", yesNo);
    choice(visibility, "FocusHidden", "Skip in Alt+Tab", yesNo);
    choice(visibility, index.contains("FocusNewWindow") ? "FocusNewWindow" : "FocusNew", "Focus on launch",
           yesNo);
    choice(visibility, "Hidden", "Hide from tasks and switcher", yesNo);
    choice(visibility, "Tab", "Allow tabs", yesNo);
    choice(visibility, "Deco", "Window decorations",
           {"normal|Show", "none|Hide", "border|Border only", "tiny|Title and minimize", "tool|Title only",
            "tab|Tab", "2|Resize handle only", "6|Border and resize handle",
            "33|Title and close", "57|Title and window controls"});
    field(visibility, "Alpha", "Opacity (1–255)", "Active and inactive, e.g. 255 200");
    auto row = line(v);
    row->addStretch();
    push(row, "Cancel", [&] { dlg.reject(); })->setAutoDefault(false);
    push(row, "Update rule", [&] {
        auto result = block;
        for (auto match : patterns) {
            if (!match.app->isModified() && !match.title->isModified())
                continue;
            auto app = match.app->text(), title = match.title->text();
            for (auto pattern : {app, title})
                if (app.isEmpty() || pattern.contains('(') || pattern.contains(')') ||
                    !QRegularExpression(pattern).isValid())
                    return warn(
                        &dlg, "Enter a valid application ID and optional title pattern without parentheses.");
            auto header = "[app] (class=" + app + ")" + (title.isEmpty() ? S() : " (title=" + title + ")");
            if (header.toUtf8().size() >= 2047)
                return warn(&dlg, "The match is too long.");
            result[match.i] = header;
        }
        QSet<int> remove;
        for (auto key : keys) {
            if (!choices.contains(key) && !fields.contains(key))
                continue;
            auto value = choices.contains(key) ? val(choices[key]) : fields[key]->text().simplified();
            if (value == original[key] && (key != "Position" || val(origin) == anchor))
                continue;
            if (value.isEmpty()) {
                if (index.contains(key))
                    remove.insert(index[key]);
                continue;
            }
            if (fields.contains(key)) {
                auto parts = value.split(' ');
                bool alpha = key == "Alpha";
                bool valid = parts.size() == 2 || (alpha && parts.size() == 1);
                for (auto part : parts) {
                    if (!alpha && part.endsWith('%'))
                        part.chop(1);
                    bool ok = false;
                    int n = part.toInt(&ok);
                    valid &= ok && n >= (key == "Position" ? -32768 : 1) && n <= (alpha ? 255 : 32768);
                }
                if (!valid)
                    return warn(&dlg, "Check " + key +
                                          ". Enter two space-separated values for placement or one or two "
                                          "opacity values from 1 to 255.");
            }
            S suffix = key == "Position" ? " (" + val(origin) + ")" : S();
            S text = "[" + key + "]" + suffix + " {" + value + "}";
            if (index.contains(key)) {
                auto &old = result[index[key]];
                old.replace(old.indexOf('['), old.indexOf('}') - old.indexOf('[') + 1, text);
            } else
                result.insert(result.size() - 1, "  " + text);
        }
        for (int i = block.size() - 1; i >= 0; i--)
            if (remove.contains(i)) {
                auto comment = block[i].mid(block[i].indexOf('}') + 1).trimmed();
                if (comment.isEmpty())
                    result.removeAt(i);
                else
                    result[i] = comment;
            }
        if (result != block) {
            cursor.setPosition(edit->document()->findBlockByNumber(begin).position());
            auto last = edit->document()->findBlockByNumber(end);
            cursor.setPosition(last.position() + last.length() - 1, QTextCursor::KeepAnchor);
            cursor.insertText(result.join('\n'));
            edit->setTextCursor(cursor);
        }
        dlg.accept();
    })->setDefault(true);
    dlg.exec();
}
