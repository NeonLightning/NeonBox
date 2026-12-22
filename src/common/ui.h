#pragma once
#include "nb.h"
using Fn = std::function<void()>;
inline QPushButton *push(QLayout *l, S name, Fn fn) {
    auto b = new QPushButton(name);
    l->addWidget(b);
    QObject::connect(b, &QPushButton::clicked, b, fn);
    return b;
}
inline QSpinBox *spin(int min, int max, int value, S suffix = {}) {
    auto s = new QSpinBox;
    s->setRange(min, max);
    s->setValue(value);
    s->setSuffix(suffix);
    return s;
}
inline QComboBox *combo(L items = {}) {
    auto b = new QComboBox;
    b->setMaxVisibleItems(18);
    b->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    b->setMinimumContentsLength(10);
    for (auto k : items)
        b->addItem(titleCase(k), k);
    return b;
}
inline void select(QComboBox *b, S value) {
    b->setCurrentIndex(qMax(0, b->findData(value)));
}
inline S val(QComboBox *b) {
    return b->currentData().toString();
}
inline QHBoxLayout *line(QBoxLayout *l) {
    auto r = new QHBoxLayout;
    l->addLayout(r);
    return r;
}
inline QVBoxLayout *page(QTabWidget *t, S name) {
    auto w = new QWidget;
    t->addTab(w, name);
    return new QVBoxLayout(w);
}
inline QFormLayout *form(QBoxLayout *l) {
    auto f = new QFormLayout;
    f->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
    l->addLayout(f);
    return f;
}
inline void swatch(QPushButton *b, QColor color) {
    b->setText(color.name());
    b->setStyleSheet("QPushButton {padding: 4px; border: 1px solid palette(mid); background-color:" +
                     color.name() + ";color:" + S(qGray(color.rgb()) > 135 ? "black" : "white") +
                     ";} QPushButton:hover, QPushButton:focus {border: 1px solid palette(highlight);}");
}
inline QPushButton *colorBtn(QColor color, std::function<void(QColor)> fn) {
    auto b = new QPushButton;
    swatch(b, color);
    QObject::connect(b, &QPushButton::clicked, b, [=] {
        auto c = QColorDialog::getColor(QColor(b->text()), b);
        if (c.isValid()) {
            swatch(b, c);
            fn(c);
        }
    });
    return b;
}
inline void warn(QWidget *w, S msg) {
    QMessageBox::warning(w, "NeonBox", msg);
}
inline bool confirm(QWidget *w, S msg) {
    return QMessageBox::question(w, "NeonBox", msg) == QMessageBox::Yes;
}
inline S paletteLabel(S k) {
    return k == "gtk" ? "Follow GTK" : k == "fluxbox" ? "Follow Fluxbox" : S(k).remove("qt6ct/");
}
inline void fillPalettes(QComboBox *b) {
    b->clear();
    for (auto k : L{"gtk", "fluxbox"} + palettes().keys())
        b->addItem(paletteLabel(k), k);
}
inline void gtkPreview(S theme, S version, S dir = {}) {
    QProcess p;
    auto env = QProcessEnvironment::systemEnvironment();
    env.insert("GTK_THEME", theme);
    if (!dir.isEmpty())
        env.insert("XDG_DATA_HOME", dir);
    p.setProcessEnvironment(env);
    p.setProgram(exe());
    p.setArguments({"gtk-helper", "preview", version});
    p.startDetached();
}

inline S styleLabel(S path) {
    if (path.startsWith(assetRoot() + "/styles/"))
        return labelFor(path) + " · Bundled";
    if (path.startsWith(home() + "/."))
        return labelFor(path) + " · Personal";
    return labelFor(path) + " · System";
}
inline void styleChoice(QComboBox *box, const S &path) {
    box->addItem(styleLabel(path), path);
    box->setItemData(box->count() - 1, path, Qt::ToolTipRole);
}
inline QLabel *sectionLabel(S text) {
    auto label = new QLabel(text);
    auto font = label->font();
    font.setBold(true);
    label->setFont(font);
    return label;
}

S removableStyle(S path);
bool trashStyle(QWidget *owner, S path);

S importMouse(S text, L *errors);
void writeDesktopKeys(QXmlStreamWriter &xml, const J &c);
struct Shortcuts {
    QMap<S, QLineEdit *> defaults;
    void setupDefaults(QTabWidget *tabs, QVBoxLayout *page, J &config);
    bool saveDefaults(J &config);
    QByteArray original;
    QPlainTextEdit *edit = nullptr;
    QLineEdit *key = nullptr, *argument = nullptr;
    QComboBox *action = nullptr;
    bool appendEntry();
    void setup(QVBoxLayout *page);
    bool commit();
};
