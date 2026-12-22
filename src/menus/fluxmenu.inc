// Fluxbox menu fields can contain escaped delimiters and nested command blocks.
namespace {
struct FluxEntry {
    S op, label, value, icon;
};
QList<FluxEntry> fluxEntries(S file) {
    QList<FluxEntry> result;
    QList<QByteArray> encodings{"UTF-8"};
    auto resolve = [&](S name) {
        if (name.startsWith("~/"))
            return home() + name.mid(1);
        return QDir::cleanPath(QFileInfo(file).dir().absoluteFilePath(name));
    };
    for (auto raw : readFile(file).split('\n')) {
        raw = raw.trimmed();
        if (!raw.startsWith('['))
            continue;
        if (raw.toLower().startsWith("[endencoding]")) {
            if (encodings.size() > 1)
                encodings.removeLast();
            continue;
        }
        if (raw.toLower().startsWith("[encoding]")) {
            auto from = raw.indexOf('{'), to = raw.indexOf('}');
            if (from >= 0 && to > from)
                encodings << raw.mid(from + 1, to - from - 1).trimmed();
            continue;
        }
        if (encodings.last().toUpper() != "UTF-8") {
            gsize len = 0;
            auto converted = g_convert(raw.constData(), raw.size(), "UTF-8", encodings.last().constData(),
                                       nullptr, &len, nullptr);
            if (!converted) {
                qWarning() << "Cannot decode menu entry in" << file;
                continue;
            }
            raw = QByteArray(converted, len);
            g_free(converted);
        }
        S line = S::fromUtf8(raw);
        int pos = 0;
        bool valid = true;
        auto field = [&](QChar start, QChar end) {
            S value;
            while (pos < line.size() && line[pos].isSpace())
                ++pos;
            if (pos == line.size() || line[pos] != start)
                return value;
            ++pos;
            int depth = 1;
            while (pos < line.size()) {
                auto ch = line.at(pos++);
                if (ch == '\\' && pos < line.size()) {
                    auto next = line.at(pos++);
                    if (next != start && next != end && next != '\\')
                        value += ch;
                    value += next;
                    continue;
                }
                if (start != '<' && ch == start)
                    ++depth;
                if (ch == end && !--depth)
                    return value;
                value += ch;
            }
            valid = false;
            return value;
        };
        FluxEntry e;
        e.op = field('[', ']').trimmed().toLower();
        e.label = field('(', ')');
        e.value = field('{', '}');
        e.icon = field('<', '>').trimmed();
        if (!valid || e.op.isEmpty())
            continue;
        if (e.icon.size() >= 2 && e.icon.front() == e.icon.back() &&
            (e.icon.front() == '\'' || e.icon.front() == '"'))
            e.icon = e.icon.mid(1, e.icon.size() - 2);
        if (!e.icon.isEmpty() && (e.icon.contains('/') || QFileInfo(resolve(e.icon)).isFile()))
            e.icon = resolve(e.icon);
        if (!e.label.isEmpty() &&
            (e.op == "include" || e.op == "wallpapers" || (e.op == "stylesmenu" && e.value.isEmpty())))
            e.label = resolve(e.label);
        if (!e.value.isEmpty() && words("stylesdir stylesmenu style").contains(e.op))
            e.value = resolve(e.value);
        result << e;
    }
    return result;
}
} // namespace
static S fluxText(const QList<FluxEntry> &entries) {
    auto escape = [](S text, QChar left, QChar right) {
        text.replace("\\", "\\\\");
        text.replace(left, S("\\") + left);
        text.replace(right, S("\\") + right);
        return text;
    };
    L lines;
    for (auto entry : entries) {
        S line = "[" + entry.op + "]";
        if (!entry.label.isEmpty())
            line += " (" + escape(entry.label, '(', ')') + ")";
        if (!entry.value.isEmpty())
            line += " {" + escape(entry.value, '{', '}') + "}";
        if (!entry.icon.isEmpty())
            line += " <" + escape(entry.icon, '<', '>') + ">";
        lines << line;
    }
    return lines.join('\n');
}

S importFluxMenu(S path) {
    return fluxText(fluxEntries(path));
}
