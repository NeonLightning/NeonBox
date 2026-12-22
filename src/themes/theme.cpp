#include "../common/nb.h"
#include <QtConcurrent/QtConcurrentRun>
#include <random>
L installedStyles() {
    L paths;
    for (S root : L{assetRoot() + "/styles", home() + "/.fluxbox/styles",
                    home() + "/fluxstyles/usr/share/fluxbox/styles", "/usr/share/fluxbox/styles"})
        for (auto f : QDir(root).entryInfoList(QDir::AllEntries | QDir::NoDotAndDotDot))
            if (f.isFile() || QFile::exists(f.filePath() + "/theme.cfg"))
                paths << f.filePath();
    for (S root :
         L{dataDir() + "neonbox/openbox", home() + "/.themes", dataDir() + "themes", "/usr/share/themes"})
        for (auto f : QDir(root).entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot)) {
            S p = f.filePath() + "/openbox-3/themerc";
            if (QFile::exists(p))
                paths << p;
        }
    return paths;
}
Theme::Theme(S source, J c) : path(pathFor(source)), dir(QFileInfo(path).absolutePath()) {
    for (auto raw : readFile(path).split('\n')) {
        S line = S::fromUtf8(raw).trimmed();
        if (line.startsWith('#') || line.startsWith('!') || !line.contains(':'))
            continue;
        auto key = line.section(':', 0, 0).trimmed().toLower();
        if (!key.contains("command") && key != "rootcmd")
            keys[key] = line.section(':', 1).trimmed();
    }
    if (path.endsWith("/themerc")) {
        auto copy = [&](S dest, S src) {
            if (!get(src).isEmpty())
                keys[dest] = get(src);
        };
        copy("borderwidth", "border.width");
        copy("bordercolor", "border.color");
        copy("menu.bordercolor", "menu.border.color");
        copy("menu.borderwidth", "menu.border.width");
        copy("window.justify", "window.label.text.justify");
        auto surface = [&](S to, S from, S fallback) {
            S bg = from + ".bg";
            if (get(bg + ".color").isEmpty() || get(bg).toLower() == "parentrelative")
                bg = fallback + ".bg";
            for (S suffix : L{"", ".color", ".colorto"})
                copy(to + suffix, bg + suffix);
            copy(to + ".textcolor", from + ".text.color");
            copy(to + ".piccolor", from + ".image.color");
        };
        for (S k : words("menu.frame:menu.items menu.title:menu.title menu.hilite:menu.items.active "
                         "toolbar:menu.items toolbar.clock:menu.items toolbar.button:menu.items"))
            surface(k.section(':', 0, 0), k.section(':', 1), "menu.items");
        for (bool on : {true, false}) {
            S a = on ? "window.active." : "window.inactive.", b = on ? "focus" : "unfocus";
            for (S part : words("title label button"))
                surface("window." + part + "." + b, a + part + (part == "button" ? ".unpressed" : ""),
                        a + "title");
            surface("toolbar.iconbar." + b + "ed", a + "label", a + "title");
        }
    }
    // Preserve edits from earlier versions of Theme Maker that exposed
    // two rows. An explicit title text color identifies the edited title row.
    for (S state : words("focus unfocus")) {
        S title = "window.title." + state, label = "window.label." + state;
        bool explicitTitle = get("neonbox.splitlabels") != "1" && !keys.value(title + ".textcolor").isEmpty();
        bool inherit = get(label).compare("ParentRelative", Qt::CaseInsensitive) == 0 ||
                       (get(label + ".color").isEmpty() && get(label + ".pixmap").isEmpty());
        if ((explicitTitle || inherit) &&
            (!get(title + ".color").isEmpty() || !get(title + ".pixmap").isEmpty()))
            for (S suffix : L{"", ".color", ".colorto", ".pixmap"})
                keys[label + suffix] = get(title + suffix);
        if (explicitTitle || get(label + ".textcolor").isEmpty())
            keys[label + ".textcolor"] = get(title + ".textcolor");
    }
    J override = c["opacity"].toObject()[source].toObject();
    for (S k : alphaKeys()) {
        int v =
            k == "toolbar" || k == "menu"
                ? num(k + ".alpha", k == "menu" && dir.section('/', -1).startsWith("pebbles-") ? 215 : 255)
                : num("window.alpha", 255);
        alpha[k] = override[k].toInt(num("neonbox." + k + ".alpha", v));
    }
}
S Theme::get(S k, S def) const {
    k = k.toLower();
    if (keys.contains(k))
        return keys[k];
    int best = 0;
    for (auto [key, v] : keys.asKeyValueRange())
        if (key.contains('*') && key.size() > best &&
            QRegularExpression("^" + QRegularExpression::escape(key).replace("\\*", ".*") + "$")
                .match(k)
                .hasMatch()) {
            best = key.size();
            def = v;
        }
    return def;
}
int Theme::num(S k, int fallback, int limit) const {
    bool ok;
    int v = get(k).toInt(&ok);
    return ok ? qBound(0, v, limit) : fallback;
}
QColor Theme::color(S key, QColor fallback) const {
    S v = get(key);
    if (v.startsWith("rgb:")) {
        auto p = v.mid(4).split('/');
        if (p.size() == 3) {
            v = "#";
            for (auto x : p)
                v += x.left(2).leftJustified(2, x.isEmpty() ? '0' : x[0].toLatin1());
        }
    }
    QColor col(v);
    if (col.isValid())
        return col;
    static QMap<S, QColor> names;
    if (names.isEmpty())
        for (auto line : readFile("/usr/share/X11/rgb.txt").split('\n')) {
            auto l = S(line).simplified().split(' ');
            if (l.size() > 3)
                names[l.mid(3).join(' ').toLower()] = QColor(l[0].toInt(), l[1].toInt(), l[2].toInt());
        }
    return names.value(v.toLower(), fallback);
}
QFont Theme::font(S k) const {
    if (k == "menu.hilite" && get(k + ".font").isEmpty())
        return font("menu.frame");
    S spec = get(k + ".font", "Sans-9");
    for (S part = k; !part.isEmpty(); part = part.section('.', 0, -2)) {
        if (keys.contains(part + ".font")) {
            spec = keys[part + ".font"];
            break;
        }
        if (!part.contains('.'))
            break;
    }
    S name = spec.split(QRegularExpression("[:,]")).first();
    int size = 9;
    bool italic =
        spec.contains("italic", Qt::CaseInsensitive) || spec.contains("oblique", Qt::CaseInsensitive);
    auto items = spec.split('-');
    if (spec.startsWith('-') && items.size() > 8) {
        name = items[2];
        size = items[8].toInt() ? items[8].toInt() / 10 : qRound(items[7].toInt() * .75);
        italic = items[4] == "i" || items[4] == "o";
    } else {
        auto match = QRegularExpression("(:pixelsize=|:size=|[- :])([0-9]+)(?=[:,]|$)").match(spec);
        if (match.hasMatch())
            size = qRound(match.captured(2).toInt() * (match.captured(1) == ":pixelsize=" ? .75 : 1));
        name.remove(QRegularExpression("[- ]\\d+$"));
    }
    return QFont(name, qBound(5, size, 32),
                 spec.contains("bold", Qt::CaseInsensitive) ? QFont::Bold : QFont::Normal, italic);
}
QImage Theme::image(S k, QSize size) const {
    S value = get(k + ".pixmap");
    if (value.isEmpty())
        return {};
    for (S sub : L{"/pixmaps/", "/"}) {
        QFileInfo f(dir + sub + QFileInfo(value).fileName());
        if (!f.isFile() || f.isSymLink() || QFileInfo(f.absolutePath()).isSymLink())
            continue;
        QImageReader r(f.filePath());
        if (f.suffix().toLower() == "svg")
            r.setScaledSize(size);
        auto img = r.read();
        if (!img.isNull())
            return img;
    }
    return {};
}
QColor Theme::foreground(S k) const {
    QColor fallback = Qt::white;
    if (k.startsWith("toolbar"))
        fallback = color("toolbar.textcolor", color("toolbar.clock.textcolor", fallback));
    if (k.startsWith("window.button."))
        fallback = color("window.label." + k.section('.', -1) + ".textcolor", fallback);
    return color(k + (k.contains("button") ? ".piccolor" : ".textcolor"), fallback);
}
QColor Theme::background(S k) const {
    QColor fallback = Qt::black;
    if (k.startsWith("toolbar."))
        fallback = color("toolbar.color");
    if (k.startsWith("window.button."))
        fallback = color("window.label." + k.section('.', -1) + ".color");
    return color(k + ".color", fallback);
}
QImage Theme::texture(S k, QSize sz, QColor fallback) const {
    if (k.startsWith("toolbar.") && get(k).trimmed().compare("ParentRelative", Qt::CaseInsensitive) == 0) {
        QImage clear(sz, QImage::Format_ARGB32_Premultiplied);
        clear.fill(Qt::transparent);
        return clear;
    }
    auto img = image(k, sz);
    if (!img.isNull())
        return img.scaled(sz, Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
    QImage result(sz, QImage::Format_ARGB32_Premultiplied);
    auto a = color(k + ".color", fallback), b = color(k + ".colorto", a);
    result.fill(a);
    QPainter p(&result);
    auto type = get(k).toLower();
    const bool ellipse = type.contains("elliptic"), pyramid = type.contains("pyramid"),
               rectangle = type.contains("rectangle");
    if (type.contains("gradient") && (ellipse || rectangle || pyramid || type.contains("pipecross"))) {
        p.end();
        for (int y = 0; y < sz.height(); ++y) {
            const double dy = qAbs((2. * y + 1) / sz.height() - 1);
            auto line = reinterpret_cast<QRgb *>(result.scanLine(y));
            for (int x = 0; x < sz.width(); ++x) {
                const double dx = qAbs((2. * x + 1) / sz.width() - 1);
                const double t = 1. - (ellipse ? qMin(1., std::hypot(dx, dy))
                                       : pyramid ? (dx + dy) / 2
                                       : rectangle ? qMax(dx, dy)
                                                   : qMin(dx, dy));
                auto mix = [t](int first, int last) { return qRound(first * (1 - t) + last * t); };
                line[x] = qRgb(mix(a.red(), b.red()), mix(a.green(), b.green()), mix(a.blue(), b.blue()));
            }
        }
        p.begin(&result);
    } else if (type.contains("gradient")) {
        QPoint end = type.contains("crossdiagonal") ? QPoint(0, sz.height())
                     : type.contains("horizontal")  ? QPoint(sz.width(), 0)
                     : type.contains("diagonal")    ? QPoint(sz.width(), sz.height())
                                                    : QPoint(0, sz.height());
        QLinearGradient g(type.contains("crossdiagonal") ? QPoint(sz.width(), 0) : QPoint(0, 0), end);
        g.setColorAt(0, a);
        g.setColorAt(1, b);
        if (type.contains("pipe")) {
            g.setColorAt(.5, b);
            g.setColorAt(1, a);
        }
        p.fillRect(result.rect(), g);
    }
    if (type.contains("interlaced")) {
        p.setPen(QColor(0, 0, 0, 40));
        for (int y = 1; y < sz.height(); y += 2)
            p.drawLine(0, y, sz.width(), y);
    }
    if (type.contains("raised") || type.contains("sunken")) {
        bool raised = type.contains("raised");
        int w = sz.width() - 1, h = sz.height() - 1;
        int inset = type.contains("bevel2") ? 1 : 0;
        p.translate(inset, inset);
        w -= 2 * inset;
        h -= 2 * inset;
        p.setPen(raised ? a.lighter() : a.darker());
        p.drawLine(0, 0, 0, h);
        p.drawLine(0, 0, w, 0);
        p.setPen(raised ? a.darker() : a.lighter());
        p.drawLine(w, 0, w, h);
        p.drawLine(0, h, w, h);
    }
    return result;
}
S resource(S k, bool on, bool hover) {
    static QMap<S, S> roles = {
        {"max", "maximize"},       {"max_toggled", "maximize.toggled"}, {"desk", "stick"},
        {"desk_toggled", "stuck"}, {"shade_toggled", "unshade"},        {"icon", "menuicon"}};
    return "window." + roles.value(k, k) + (on ? "" : ".unfocus") + (hover ? ".hover" : "");
}
QImage Theme::button(S k, bool active, bool hover, int n) const {
    QSize sz(n, n);
    S state = active ? "focus" : "unfocus";
    S key = "window.button." + state;
    QImage img;
    if (get("neonbox." + key + ".generated") != "1") {
        if (hover && get(resource(k, active, true) + ".pixmap").isEmpty())
            return button(k, active, false, n);
        img = image(resource(k, active, hover), sz);
        if (img.isNull() && k.endsWith("_toggled"))
            img = image(resource(k.section('_', 0, 0), active, hover), sz);
        if (!img.isNull())
            return img.scaled(sz, Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
    }
    auto ink = foreground(key);
    img = texture(key, sz, background(key));
    QPainter p(&img);
    p.setPen(ink);
    int m = qMax(1, n / 4), r = n - 1 - m, c = n / 2;
    QRect box(m, m, r - m + 1, r - m + 1);
    if (path.endsWith("themerc") && QFile::exists(dir + "/" + k + ".xbm")) {
        QBitmap mask(dir + "/" + k + ".xbm");
        p.drawPixmap(box, mask);
    } else if (k == "close") {
        p.drawLine(m, m, r, r);
        p.drawLine(m, r, r, m);
    } else if (k == "iconify")
        p.fillRect(m, r, r - m + 1, 2, ink);
    else if (k.startsWith("desk")) {
        if (k == "desk")
            p.setBrush(ink);
        p.drawEllipse(box);
    } else if (k.startsWith("shade")) {
        p.setBrush(ink);
        p.drawPolygon(
            QPolygon({{m, k == "shade" ? r : m}, {r, k == "shade" ? r : m}, {c, k == "shade" ? m : r}}));
    } else if (k == "menu") {
        for (int y : {m, c, r})
            p.drawLine(m, y, r, y);
    } else {
        p.drawRect(box);
        if (k == "lhalf" || k == "rhalf")
            p.fillRect(k == "lhalf" ? m : c, m, c - m + 1, r - m + 1, ink);
        if (k == "max_toggled")
            p.drawRect(box.translated(2, 2));
    }
    return img;
}
void Theme::frame(QPainter &p, QRect r, S key, int w) const {
    if (!w)
        return;
    auto img = image(key + ".border", {96, 96});
    if (img.isNull()) {
        p.save();
        QColor inherited = color("bordercolor");
        if (key.startsWith("toolbar."))
            inherited = color("toolbar.bordercolor", inherited);
        if (key.startsWith("toolbar.iconbar."))
            inherited = color("toolbar.iconbar.bordercolor", inherited);
        p.setPen(QPen(color(key + ".bordercolor", inherited), w));
        p.setBrush(Qt::NoBrush);
        p.drawRect(r.adjusted(w / 2, w / 2, -(w + 1) / 2, -(w + 1) / 2));
        p.restore();
        return;
    }
    int x[] = {r.left(), r.left() + w, r.right() + 1 - w, r.right() + 1},
        y[] = {r.top(), r.top() + w, r.bottom() + 1 - w, r.bottom() + 1};
    for (int i = 0; i < 3; i++)
        for (int j = 0; j < 3; j++)
            if (i != 1 || j != 1)
                p.drawImage(
                    QRect(x[i], y[j], x[i + 1] - x[i], y[j + 1] - y[j]), img,
                    QRect(i * img.width() / 3, j * img.height() / 3, img.width() / 3, img.height() / 3));
}
static int heightFor(const Theme &t, J c) {
    return c["mode"] == "strip"    ? 3
           : c["mode"] == "custom" ? c["height"].toInt(21)
                                   : qMax(1, t.num("window.title.height", 21, 64));
}
QColor Theme::surfaceColor(S k) const {
    return texture(k, {32, 32}, background(k))
        .scaled(1, 1, Qt::IgnoreAspectRatio, Qt::SmoothTransformation)
        .pixelColor(0, 0);
}
int Theme::partBorder(S key) const {
    int fallback = key.startsWith("toolbar.iconbar.") ? num("toolbar.iconbar.borderwidth", 1, 8) : 0;
    return num(key + ".borderwidth", fallback, 8);
}
void Theme::previewText(QPainter &p, QRect r, S key, S text) const {
    bool menu = key.startsWith("menu.");
    bool task = key.startsWith("toolbar.iconbar.");
    bool title = key == "menu.title";
    bool marker = menu && text.endsWith("   ›");
    if (key.startsWith("toolbar.") && key != "toolbar.iconbar.empty")
        frame(p, r, key, partBorder(key));
    int pad = menu ? num("menu.bevelwidth", 7, 24) : 3;
    r.adjust(pad, 0, -pad, 0);
    if (marker) {
        text.chop(4);
        auto icon = image("menu.submenu", {16, 16});
        S shape = get("menu.bullet", "arrow").toLower();
        QString glyph =
            QMap<S, S>{{"square", "▪"}, {"diamond", "◆"}, {"triangle", "▸"}, {"empty", ""}, {"none", ""}}
                .value(shape, "›");
        if (!icon.isNull() || !glyph.isEmpty()) {
            bool left = get("menu.bullet.position").toLower() == "left";
            int n = qMin(16, r.height());
            QRect box(left ? r.left() : r.right() - n, (r.center().y() - n / 2) + 1, n, n);
            if (!icon.isNull())
                p.drawImage(box, icon);
            else
                p.drawText(box, Qt::AlignCenter, glyph);
            if (left)
                r.adjust(n + 3, 0, 0, 0);
            else
                r.adjust(0, 0, -n - 3, 0);
        }
    }
    S fallback = menu && !title              ? get("menu.frame.justify", "left")
                 : task                      ? get("toolbar.iconbar.justify", "center")
                 : key.startsWith("window.") ? get("window.justify", "center")
                                             : get("toolbar.justify", "center");
    S align = get(key + ".justify", fallback).toLower();
    auto flag = align == "left" ? Qt::AlignLeft : align == "right" ? Qt::AlignRight : Qt::AlignHCenter;
    p.drawText(r, flag | Qt::AlignVCenter,
               p.fontMetrics().elidedText(text, Qt::ElideRight, qMax(0, r.width())));
}
void Theme::compile(J c) const {
    S d = themeDir();
    QDir().mkpath(d);
    S out;
    auto add = [&](S k, QVariant v) { out += k + ": " + v.toString() + "\n"; };
    auto shade = [&](S k, S opacity) {
        return surfaceColor(k).name() + S::number(alpha[opacity].toInt(), 16).rightJustified(2, '0');
    };
    int h = heightFor(*this, c), size = qMax(1, h - 2);
    auto border = color("window.bordercolor", color("bordercolor"));
    add("border.width", num("window.borderwidth", num("borderwidth", 1), 24));
    add("neonbox.handle.height", num("window.handlewidth", num("handlewidth", 0, 32), 32));
    add("window.button.width", size);
    add("window.button.height", h < 10 ? h : size);
    add("window.titlebar.padding.width", num("window.bevelwidth", 1, 12));
    add("window.titlebar.padding.height", 1);
    add("window.button.spacing", num("window.bevelwidth", 1, 12));
    add("window.label.text.justify", get("window.justify", "center"));
    add("neonbox.menu.item.height", qMax(10, num("menu.itemheight", 21, 80)));
    add("neonbox.menu.title.height", qMax(10, num("menu.titleheight", 21, 80)));
    add("osd.bg.color", surfaceColor("menu.frame").name());
    add("osd.label.text.color", foreground("menu.frame").name());
    add("osd.border.color", foreground("menu.frame").name());
    add("menu.width.min", 158);
    add("menu.items.padding.x", num("menu.bevelwidth", 7, 24));
    add("menu.items.padding.y", num("menu.bevelwidth", 2, 12));
    add("neonbox.marker.side", get("menu.bullet.position", "right"));
    add("neonbox.marker.type", get("menu.bullet", "arrow"));
    add("neonbox.menu.normal", get("menu.frame.justify", "left"));
    add("neonbox.menu.active", get("menu.hilite.justify", get("menu.frame.justify", "left")));
    add("neonbox.menu.disabled",
        color("menu.frame.disablecolor", foreground("menu.frame").darker(155)).name());
    auto marker = image("menu.submenu", {32, 32});
    if (marker.isNull())
        QFile::remove(d + "nb-menu-submenu.png");
    else
        marker.save(d + "nb-menu-submenu.png");
    add("menu.border.width", num("menu.borderwidth", num("borderwidth", 1), 24));
    add("menu.border.color", color("menu.bordercolor", border).name());
    add("menu.title.text.justify", get("menu.title.justify", "center"));
    for (S k : words("title:title items:frame items.active:hilite")) {
        S to = "menu." + k.section(':', 0, 0), from = "menu." + k.section(':', 1);
        add(to + ".bg.color", shade(from, "menu"));
        add(to + ".text.color", color(from + ".textcolor", Qt::white).name());
    }
    for (bool on : {true, false}) {
        S state = on ? "active" : "inactive", focus = on ? "focus" : "unfocus",
          prefix = "window." + state + ".";
        add("neonbox." + state + ".handle", color("window.handle." + focus + ".color", border).name());
        add("neonbox." + state + ".grip", color("window.grip." + focus + ".color",
            foreground("window.label." + focus)).name());
        add(prefix + "border.color", color(prefix + "border.color", border).name());
        add(prefix + "title.bg.color", shade("window.label." + focus, on ? "title" : "unfocused"));
        add(prefix + "label.text.color", color("window.label." + focus + ".textcolor", Qt::white).name());
        for (auto k : buttons() + words("max_toggled desk_toggled shade_toggled"))
            for (bool hover : {false, true}) {
                S target = d + k + (hover ? "_hover" : "") + "-" + state + ".png";
                if (hover && get(resource(k, on, true) + ".pixmap").isEmpty())
                    QFile::remove(target);
                else
                    button(k, on, hover, size).save(target);
            }
    }
    for (S k : words("menu.title menu.hilite menu.frame window.title.focus window.title.unfocus "
                     "window.label.focus window.label.unfocus menu.border window.border toolbar.border")) {
        S file = d + "nb-" + S(k).replace('.', '-') + ".png";
        bool surface = !k.endsWith(".border");
        S opacity = k.startsWith("menu.") ? "menu" : k.endsWith(".focus") ? "title" : "unfocused";
        S titleKey = "window.title." + k.section('.', -1);
        bool inheritsTitle = get(titleKey + ".color").isEmpty() && get(titleKey + ".pixmap").isEmpty();
        bool sameTexture = true;
        for (const auto &suffix : L{"", ".color", ".colorto", ".pixmap"})
            sameTexture &= get(titleKey + suffix) == get(k + suffix);
        if (k.startsWith("window.label.") &&
            (inheritsTitle || sameTexture || get(k).compare("ParentRelative", Qt::CaseInsensitive) == 0 ||
             (get(k + ".color").isEmpty() && get(k + ".pixmap").isEmpty()))) {
            QFile::remove(file);
            continue;
        }
        // Resolve inherited titles before rasterizing. A suppressed label
        // must still remove any PNG left by the previous style.
        const bool useLabel = k.startsWith("window.title.") && inheritsTitle;
        auto img = useLabel ? texture("window.label." + k.section('.', -1), {640, 64})
                            : surface ? texture(k, {640, 64}, background(k)) : image(k, {768, 768});
        if (img.isNull()) {
            QFile::remove(file);
            continue;
        }
        if (surface && alpha[opacity].toInt() < 255) {
            img = img.convertToFormat(QImage::Format_ARGB32_Premultiplied);
            QPainter p(&img);
            p.setCompositionMode(QPainter::CompositionMode_DestinationIn);
            p.fillRect(img.rect(), QColor(0, 0, 0, alpha[opacity].toInt()));
        } else if (!surface)
            img = img.scaled(qMax(3, img.width() / 3 * 3), qMax(3, img.height() / 3 * 3));
        img.save(file);
    }
    writeFile(d + "themerc", out.toUtf8());
}
static QImage readImage(const S &path) {
    QImageReader reader(path);
    reader.setAutoTransform(true);
    return reader.read();
}
static QImage renderWallpaper(J o, QSize size, const QImage &source) {
    QImage result(size, QImage::Format_RGB32);
    QColor a(o["first"].toString("#000000"));
    result.fill(a);
    QPainter p(&result);
    S kind = o["kind"].toString(), dir = o["direction"].toString();
    if (kind == "gradient") {
        QLinearGradient g(0, 0, dir == "vertical" ? 0 : size.width(),
                          dir == "horizontal" ? 0 : size.height());
        g.setColorAt(0, a);
        g.setColorAt(1, QColor(o["last"].toString("#00784a")));
        p.fillRect(result.rect(), g);
    }
    if (kind == "image" || kind == "random") {
        QImage img = source;
        S mode = o["mode"].toString();
        if (!img.isNull()) {
            if (mode != "center" && mode != "original")
                img = img.scaled(size,
                                 mode == "stretch" ? Qt::IgnoreAspectRatio
                                 : mode == "fit"   ? Qt::KeepAspectRatio
                                                   : Qt::KeepAspectRatioByExpanding,
                                 Qt::SmoothTransformation);
            p.drawImage((size.width() - img.width()) / 2, (size.height() - img.height()) / 2, img);
        }
    }
    return result;
}
QImage wallpaper(J o, QSize size) {
    return renderWallpaper(o, size, o["kind"] == "image" ? readImage(o["path"].toString()) : QImage());
}
WallpaperPick randomWallpaper(J opts, QSize size, S previous) {
    QSet<S> paths;
    auto flags = opts["recursive"].toBool() ? QDirIterator::Subdirectories : QDirIterator::NoIteratorFlags;
    const auto formats = QImageReader::supportedImageFormats();
    for (const S &folder : list(opts["folders"])) {
        if (!QDir::isAbsolutePath(folder))
            continue;
        QDirIterator it(folder, QDir::Files | QDir::Readable, flags);
        while (it.hasNext()) {
            auto info = it.nextFileInfo();
            if (!formats.contains(info.suffix().toLower().toLatin1()))
                continue;
            auto path = info.canonicalFilePath();
            if (!path.isEmpty())
                paths.insert(path);
        }
    }
    // Try the last image only if every other candidate disappeared or cannot be decoded.
    bool fallback = paths.remove(previous);
    auto choices = paths.values();
    std::shuffle(choices.begin(), choices.end(), *QRandomGenerator::global());
    if (fallback)
        choices << previous;
    for (auto path : choices) {
        auto img = readImage(path);
        if (!img.isNull())
            return {path, renderWallpaper(opts, size, img)};
    }
    return {};
}
void pickWallpaper(QObject *owner, J opts, QSize size, S previous, std::function<void(WallpaperPick)> done) {
    auto watcher = new QFutureWatcher<WallpaperPick>(owner);
    QObject::connect(watcher, &QFutureWatcher<WallpaperPick>::finished, owner, [watcher, done] {
        auto pick = watcher->result();
        watcher->deleteLater();
        done(pick);
    });
    watcher->setFuture(QtConcurrent::run(randomWallpaper, opts, size, previous));
}
QPixmap Theme::preview(J c, QList<QPair<QRect, S>> *targets) const {
    if (targets)
        targets->clear();
    QPixmap img(660, 192);
    img.fill(QColor("#313742"));
    QPainter p(&img);
    auto draw = [&](QRect r, S key, S label, S fontKey, S alphaKey) {
        if (targets)
            targets->append({r, key});
        p.setOpacity(alpha[alphaKey].toInt() / 255.);
        p.drawImage(r, texture(key, r.size(), background(key)));
        p.setOpacity(1);
        p.setFont(font(fontKey));
        p.setPen(foreground(key));
        previewText(p, r, key, label);
    };
    int y = 7, menuRow = 0;
    for (S k : words("title frame hilite frame")) {
        int h = qBound(12, num(k == "title" ? "menu.titleheight" : "menu.itemheight", 21), 31);
        draw({7, y, 175, h}, "menu." + k,
             k == "title"     ? "NeonBox"
             : k == "hilite"  ? "System   ›"
             : menuRow++ == 0 ? "Applications   ›"
                              : "Settings",
             "menu." + k, "menu");
        y += h;
    }
    frame(p, {6, 6, 177, y - 5}, "menu", num("menu.borderwidth", 1));
    int h = qMin(54, heightFor(*this, c));
    for (bool on : {true, false}) {
        S state = on ? "focus" : "unfocus";
        int top = on ? 7 : 73;
        QRect r(199, top, 454, h);
        p.fillRect(199, top, 454, 58, QColor("#232830"));
        S title = "window.title." + state;
        if (!get(title + ".color").isEmpty() || !get(title + ".pixmap").isEmpty()) {
            draw(r, title, "", title, on ? "title" : "unfocused");
            auto layout = list(c["layout"], layoutDefault());
            int divider = layout.indexOf("title");
            if (divider >= 0)
                r.adjust(2 + divider * (qMin(21, h - 2) + 1), 0,
                         -2 - (layout.size() - divider - 1) * (qMin(21, h - 2) + 1), 0);
        }
        draw(r, "window.label." + state,
             h < 10 ? ""
             : on   ? "Active window"
                    : "Inactive window",
             "window.label." + state, on ? "title" : "unfocused");
        frame(p, {198, top - 1, 456, 60}, "window", num("window.borderwidth", num("borderwidth", 1)));
        if (h >= 10) {
            int n = qMin(21, h - 2), x = 201;
            L items = list(c["layout"], layoutDefault());
            for (int i = 0; i < items.size(); ++i) {
                S k = items[i];
                if (k == "title") {
                    x = 651 - (items.size() - 1 - i) * (n + 1);
                    continue;
                }
                if (targets && k != "icon")
                    targets->append({QRect(x, top + (h - n) / 2, n, n), resource(k, on, false)});
                p.drawImage(x, top + (h - n) / 2,
                            k == "icon" ? QIcon::fromTheme("preferences-desktop-display").pixmap(n).toImage()
                                        : button(k, on, false, n));
                x += n + 1;
            }
        }
    }
    int b = qBound(14, num("toolbar.height", 24), 50);
    QRect bar(0, 192 - b, 660, b);
    draw(bar, "toolbar", "", "toolbar", "toolbar");
    int x = 0;
    for (auto pair :
         words("toolbar:☰ toolbar.iconbar.focused:Files toolbar.iconbar.unfocused:Terminal "
               "toolbar.button:◀ toolbar.workspace:Workspace toolbar.button:▶ toolbar.clock:12:34")) {
        auto k = pair.section(':', 0, 0);
        int w = x == 0 ? 40 : k == "toolbar.button" ? 26 : 142;
        draw({x, 192 - b, w, b}, k, pair.section(':', 1), k, "toolbar");
        x += w;
    }
    frame(p, bar, "toolbar", num("toolbar.borderwidth", 1));
    return img;
}
