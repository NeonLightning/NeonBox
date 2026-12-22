#pragma once
#include "xdgpaths.h"
#include <QtDBus>
#include <QtWidgets>
using S = QString;
using L = QStringList;
using J = QJsonObject;
using A = QJsonArray;
inline S home() {
    return QDir::homePath();
}
inline S base() {
    return QFileInfo(QCoreApplication::applicationDirPath() + "/..").canonicalFilePath();
}
// Private installs keep the historical flat asset layout.
inline S assetRoot() {
    static const S path = QFileInfo::exists(base() + "/assets/panels.json") ? base() + "/assets" : base();
    return path;
}
inline S root() {
    return NeonPaths::config() + "/neonbox/";
}
inline S dataDir() {
    return NeonPaths::data() + "/";
}
inline S exe() {
    return QCoreApplication::applicationFilePath();
}
inline S themeDir() {
    return dataDir() + "themes/NeonBox/labwc/";
}
inline S currentStyle(J c) {
    if (c["style"].isString())
        return c["style"].toString();
    static const S fallback = QFileInfo::exists(assetRoot() + "/styles/monochrome-green")
                                  ? assetRoot() + "/styles/monochrome-green"
                                  : assetRoot() + "/styles/Signal Green";
    return fallback;
}
inline L words(S s) {
    return s.split(' ', Qt::SkipEmptyParts);
}
inline L list(QJsonValue v, L fallback = {}) {
    return v.isArray() ? v.toVariant().toStringList() : fallback;
}
inline L parts() {
    return words("menu quick tasks workspace tray clock");
}
inline L withQuicklinks(L order) {
    if (!order.contains("quick")) {
        auto pos = order.indexOf("tasks");
        order.insert(pos < 0 ? order.size() : pos, "quick");
    }
    return order;
}
inline L buttons() {
    return words("icon menu desk shade lhalf rhalf iconify max close");
}
inline L layoutDefault() {
    return words("icon desk title lhalf rhalf shade iconify max close");
}
inline const L desktopCommands = words(
    "FocusLeft FocusRight FocusUp FocusDown SendToNextHead SendToPrevHead ShowDesktop Deiconify RestoreAll");
inline const L arrangementCommands{"UndoArrange",
                                   "ArrangeWindows",
                                   "ArrangeWindowsVertical",
                                   "ArrangeWindowsHorizontal",
                                   "CascadeWindows",
                                   "ArrangeWindowsStackLeft",
                                   "ArrangeWindowsStackRight",
                                   "ArrangeWindowsStackTop",
                                   "ArrangeWindowsStackBottom"};
inline const L arrangementLabels{"Undo arrangement", "Grid",          "Side by side",   "Rows",
                                 "Cascade",          "Stack on left", "Stack on right", "Stack above",
                                 "Stack below"};
inline L actions() {
    return words("pin activate min max move resize left right shade stick above below full workspace monitor "
                 "remember rule layer mark join groupapp movetableft movetabright detach controls close");
}
inline L alphaKeys() {
    return words("toolbar menu active inactive title unfocused");
}
inline S pathFor(S path) {
    return QFileInfo(path).isDir() ? path + "/theme.cfg" : path;
}
inline S labelFor(S path) {
    QFileInfo i(path);
    return i.fileName() == "themerc" ? i.dir().dirName() == "openbox-3"
                                           ? QDir(i.absolutePath() + "/..").dirName() + " · Openbox"
                                           : i.fileName()
                                     : i.fileName();
}
QByteArray readFile(S f);
bool writeFile(S f, QByteArray bytes);
J cfg();
A profiles();
void save(S file, QJsonDocument doc);
inline void save(S f, A a) {
    save(f, QJsonDocument(a));
}
inline void save(S f, J j) {
    save(f, QJsonDocument(j));
}
void run(S cmd, L args = {});
bool sendCmd(S action, int id = 0, int n = 0, int fd = -1);
void generate(J c);
void refreshDesktopStyle(J c);
void apply(J c, A p);
struct App {
    S id, name, icon;
};
using Apps = QMap<S, QList<App>>;
A applicationMenu(QJsonValue layout, QList<App> *utilities = nullptr, bool includeHidden = false);
extern QMap<S, S> customMenus;
bool validShortcut(S);
void scanMenuShortcuts();
inline const L normalWindowMenu =
    words("iconify maximize fullscreen shade decorations above workspace monitor close");
inline const L windowMenuChoices =
    normalWindowMenu + words("alpha layer kill settitledialog extramenus below stick raise lower lhalf rhalf "
                             "move resize separator");
void configBackup(QWidget *owner, bool restore);
void fillApplicationMenu(QMenu *, QJsonValue layout, std::function<void(App)> choose, S exclude = {});
void launch(S id);
S appId(S app);
App lookup(S id);
struct Theme {
    S path, dir;
    QMap<S, S> keys;
    J alpha;
    Theme(S source = {}, J c = {});
    S get(S key, S def = {}) const;
    int num(S k, int fallback, int limit = 255) const;
    QColor color(S k, QColor def = Qt::black) const;
    QColor foreground(S key) const;
    QColor background(S key) const;
    QColor surfaceColor(S key) const;
    QFont font(S key) const;
    QImage image(S key, QSize size) const;
    QImage texture(S key, QSize size, QColor fallback = Qt::black) const;
    QImage button(S key, bool active, bool hover, int size) const;
    void frame(QPainter &, QRect, S key, int thickness) const;
    void previewText(QPainter &, QRect, S key, S label) const;
    int partBorder(S key) const;
    void compile(J c) const;
    QPixmap preview(J c, QList<QPair<QRect, S>> *targets = nullptr) const;
};
S resource(S key, bool active, bool hover);
QImage wallpaper(J opts, QSize size);
struct WallpaperPick {
    S path;
    QImage image;
};
WallpaperPick randomWallpaper(J opts, QSize size, S previous);
void pickWallpaper(QObject *owner, J opts, QSize size, S previous, std::function<void(WallpaperPick)> done);
L installedStyles();
QMap<S, S> palettes();
L gtkThemes();
void initApplicationThemes(J &c);
void saveApplicationThemes(J &c, S gtk, J qt);
S gtkName(J c);
J qtPrefs(J c);
void appearance(J c);
QPalette scheme(S key, J c);
QByteArray paletteBytes(QPalette p);
int gtkHelper(L args);
void panel();
QWidget *tray(QWidget *, const Theme *, int opacity);
void initTray();
void settings(L args);
void editor(L args);
void installTheme(QWidget *, S type);
void openEditor(QWidget *, L args);
inline S uid() {
    return QUuid::createUuid().toString(QUuid::Id128);
}
inline S titleCase(S s) {
    if (!s.isEmpty())
        s[0] = s[0].toUpper();
    return s;
}
inline void setMap(J &c, S map, S key, QJsonValue value) {
    auto a = c[map].toObject();
    a[key] = value;
    c[map] = a;
}
inline S styleName(J c) {
    return labelFor(currentStyle(c));
}

S importFluxMenu(S path);
bool writeFluxMenuAction(QXmlStreamWriter &, S, S, S icon = {});
void writeShortcuts(QXmlStreamWriter &xml, bool mouse = false);
int utility(S mode, L args);

int autostart(bool login);
J sessionState(const QByteArray &snapshot);
bool saveSession(const J &state, bool manual);
J savedSession(bool manual);
J restoreSession(bool manual);
bool regroupSession(const J &, const QByteArray &, bool final);
QList<L> sessionPrograms();

int screenshot();
void startMedia(QObject *);
int mediaControl(S);
int clipboardDialog();
void configureClipboard(QObject *, J);
int notificationCenter();

int displayLayout();
int restoreDisplays(bool automatic = false);
void watchDisplays(QObject *owner);
QByteArray windowSnapshot(bool pick = false);
void editWindowRule(QPlainTextEdit *edit);
void inspectWindow(QPlainTextEdit *edit, bool pick = false, int id = 0);
inline void monitorMenu(QMenu *menu, int id, S current) {
    auto sub = menu->addMenu("Send to monitor");
    for (auto screen : QGuiApplication::screens()) {
        S name = screen->name();
        auto action = sub->addAction(name, sub, [=] { sendCmd("output:" + name, id); });
        action->setCheckable(true);
        action->setChecked(name == current);
        action->setEnabled(name != current);
    }
}
void drawDial(QPainter &, QRect, QTime, QColor, bool);

int outputReport(bool verify);
int notificationServer();
QImage desktopImage(S mode);
int captureCommand(L args);
int accessPortal();
