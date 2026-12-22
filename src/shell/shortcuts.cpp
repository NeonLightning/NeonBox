#include "../common/ui.h"
#include "../common/auth.h"
#include "zones.h"
#include <xkbcommon/xkbcommon.h>

QMap<S, S> customMenus;
namespace {
struct Binding {
    S key, action;
    QMap<S, S> args;
    L keys;
    S mode, next, context, event, returnKey;
    QList<Binding> macro;
    S condition;
    int delay = 0;
    bool cycle = false, each = false;
};
const QMap<S, S> direct = {{"close", "Close"},
                           {"kill", "Kill"},
                           {"minimize", "Iconify"},
                           {"iconify", "Iconify"},
                           {"maximize", "ToggleMaximize"},
                           {"maximizewindow", "ToggleMaximize"},
                           {"fullscreen", "ToggleFullscreen"},
                           {"shade", "ToggleShade"},
                           {"shadewindow", "ToggleShade"},
                           {"stick", "ToggleOmnipresent"},
                           {"stickwindow", "ToggleOmnipresent"},
                           {"toggledecor", "ToggleDecorations"},
                           {"raise", "Raise"},
                           {"lower", "Lower"},
                           {"nextwindow", "NextWindow"},
                           {"prevwindow", "PreviousWindow"},
                           {"reconfigure", "Reconfigure"},
                           {"exit", "Exit"},
                           {"startmoving", "Move"},
                           {"startresizing", "Resize"}};
S quoted(S s) {
    return "'" + s.replace("'", "'\\''") + "'";
}
S chord(S input) {
    static const QMap<S, S> mods{{"shift", "S"}, {"control", "C"}, {"ctrl", "C"},  {"mod1", "A"},
                                 {"alt", "A"},   {"mod4", "W"},    {"super", "W"}, {"mod3", "H"},
                                 {"mod5", "M"},  {"none", ""}};
    if (input.contains('+')) {
        if (input.startsWith('+') || input.endsWith('+') || input.contains("++"))
            return {};
        input.replace('+', ' ');
    }
    auto tokens = input.simplified().split(' ', Qt::SkipEmptyParts);
    if (tokens.isEmpty())
        return {};
    S key = tokens.takeLast();
    bool code = key.size() > 1 && key.at(0).isDigit();
    if (key.contains('-') || (code && (key.toInt() < 8 || key.toInt() > 767)))
        return {};
    auto sym = xkb_keysym_from_name(key.toUtf8().constData(), XKB_KEYSYM_CASE_INSENSITIVE);
    char name[128]{};
    if (!code && (!sym || xkb_keysym_get_name(xkb_keysym_to_lower(sym), name, sizeof name) <= 0))
        return {};
    L prefix;
    for (S token : tokens) {
        token = token.toLower();
        if (!mods.contains(token) || (token == "none" && tokens.size() != 1))
            return {};
        if (!mods[token].isEmpty())
            prefix << mods[token];
    }
    prefix.removeDuplicates();
    prefix.sort();
    // Uppercase single letters can be interpreted as modifier names by labwc.
    prefix << (code ? "XkbCode" + S::number(key.toInt()) : S::fromLatin1(name));
    return prefix.join('-');
}
bool validPattern(S pattern) {
    static const L fields = words(
        "class name title role screen urgent workspace workspacename head output layer transient stuck "
        "shaded minimized iconic "
        "maximized maximizedhorizontal maximizedvertical fullscreen focushidden iconhidden grouped focused "
        "appid visible decorated floating tiled");
    int at = 0;
    while (at < pattern.size()) {
        if (pattern[at].isSpace()) {
            ++at;
            continue;
        }
        if (pattern[at++] != '(')
            return false;
        int start = at, depth = 1;
        bool bracket = false;
        for (; at < pattern.size(); ++at) {
            auto c = pattern.at(at);
            if (c == '\\') {
                ++at;
                continue;
            }
            if (c == '[')
                bracket = true;
            if (c == ']')
                bracket = false;
            if (bracket)
                continue;
            if (c == '(')
                ++depth;
            if (c == ')' && !--depth)
                break;
        }
        if (depth)
            return false;
        S term = pattern.mid(start, at - start).trimmed();
        ++at;
        auto eq = term.indexOf('=');
        if (eq >= 0) {
            auto name = term.left(eq).toLower();
            if (name.endsWith('!'))
                name.chop(1);
            name = name.trimmed();
            if (!fields.contains(name) && !(name.startsWith('@') && name.size() > 1 &&
                                            name.toUtf8().size() <= 256))
                return false;
            term = term.mid(eq + 1).trimmed();
        }
        if (term.isEmpty() || !QRegularExpression(term).isValid())
            return false;
    }
    return !pattern.trimmed().isEmpty();
}
void native(Binding &b, S kind, int number, int flags = 0, S pattern = {}) {
    b.action = "NeonBox";
    b.args["command"] =
        kind + " " + S::number(number) + " " + S::number(flags) + (pattern.isEmpty() ? S() : " " + pattern);
}
S readBlocks(S arg, L &blocks, S &tail) {
    int pos = 0;
    while (pos < arg.size()) {
        if (arg[pos].isSpace()) {
            ++pos;
            continue;
        }
        if (arg[pos] != '{')
            break;
        int start = ++pos, level = 1;
        QChar quote;
        for (; pos < arg.size(); ++pos) {
            auto ch = arg[pos];
            if (ch == '\\' && quote != '\'') {
                ++pos;
                continue;
            }
            if (!quote.isNull()) {
                if (ch == quote)
                    quote = QChar();
                continue;
            }
            if (ch == '\'' || ch == '"') {
                quote = ch;
                continue;
            }
            if (ch == '{')
                ++level;
            if (ch == '}' && --level == 0)
                break;
        }
        if (level || pos >= arg.size())
            return "Unbalanced action block";
        blocks << arg.mid(start, pos - start).trimmed();
        ++pos;
    }
    tail = arg.mid(pos).trimmed();
    return {};
}
// Prefix encoding keeps regex punctuation separate from boolean operators.
S conditionCode(S text, int depth = 0, bool quantified = false) {
    if (depth > 12)
        return {};
    text = text.trimmed();
    int space = text.indexOf(QRegularExpression("\\s"));
    if (space < 0)
        return {};
    auto op = text.left(space).toLower(), arg = text.mid(space).trimmed();
    if (op == "matches" && validPattern(arg))
        return "m" + S::fromLatin1(arg.toUtf8().toBase64());
    L children;
    S tail;
    if (arg.startsWith('{')) {
        if (!readBlocks(arg, children, tail).isEmpty() || !tail.isEmpty())
            return {};
    } else
        children << arg;
    bool quant = op == "some" || op == "every";
    if ((quant && quantified) || !words("and or xor not some every").contains(op))
        return {};
    if (quant || op == "not") {
        if (children.size() != 1)
            return {};
    } else if (children.size() < 2)
        return {};
    L output{op.left(1) + S::number(children.size())};
    for (auto child : children) {
        auto code = conditionCode(child, depth + 1, quantified || quant);
        if (code.isEmpty())
            return {};
        output << code;
    }
    return output.join(' ');
}
S parse(S line, Binding &b, int depth = 0) {
    if (depth > 12 || line.size() > 16384)
        return "Command nesting or length limit exceeded";
    auto modeEnd = line.indexOf(":");
    if (modeEnd > 0 && !line.left(modeEnd).contains(QRegularExpression("\\s")) &&
        line.mid(modeEnd + 1).contains(QRegularExpression("\\s:"))) {
        b.mode = line.left(modeEnd).toLower();
        line = line.mid(modeEnd + 1).trimmed();
    }
    int split = line.indexOf(':');
    if (split < 1)
        return "Missing action";
    L tokens = words(line.left(split).simplified());
    static const QMap<S, S> contexts{{"ondesktop", "Root"},
                                     {"onwindow", "Frame"},
                                     {"ontitlebar", "Titlebar"},
                                     {"onwindowborder", "Border"},
                                     {"ontab", "NeonTab"},
                                     {"ontoolbar", "NeonToolbar"},
                                     {"onleftgrip", "BLCorner"},
                                     {"onrightgrip", "BRCorner"},
                                     {"onclosebutton", "Close"},
                                     {"onmaximizebutton", "Maximize"},
                                     {"onminimizebutton", "Iconify"},
                                     {"onwindowicon", "Icon"}};
    L combination;
    for (S t : tokens) {
        S token = t.toLower();
        if (contexts.contains(token)) {
            b.context = contexts[token];
            continue;
        }
        if (token == "double") {
            b.event = "DoubleClick";
            continue;
        }
        if (token == "changeworkspace" && tokens.size() == 1 && b.mode.isEmpty()) {
            b.mode = "@workspace";
            b.keys << "F1";
            continue;
        }
        bool click = token.startsWith("click");
        if (click || token.startsWith("mouse") || token.startsWith("move")) {
            int i = token.mid(token.startsWith("move") ? 4 : 5).toInt();
            if (i < 1 || i > 9 ||
                (i >= 4 && i <= 7 && (click || token.startsWith("move") || !b.event.isEmpty())))
                return "Unsupported mouse button";
            if (b.context.isEmpty())
                b.context = "Root";
            if (i >= 4 && i <= 7)
                b.event = "Scroll";
            if (b.event.isEmpty())
                b.event = token.startsWith("move") ? "Drag" : click ? "Click" : "Press";
            S modifiers = chord((combination + L{"F1"}).join(' '));
            if (modifiers.isEmpty())
                return "Unknown mouse modifiers";
            b.key = modifiers.chopped(2) +
                    L{"Left", "Middle", "Right", "Up", "Down", "Left", "Right", "Side", "Extra"}[i - 1];
            combination.clear();
            continue;
        }
        combination << t;
        if (words("control ctrl shift mod1 mod3 mod4 mod5 super alt none").contains(token))
            continue;
        auto key = chord(combination.join(' '));
        if (key.isEmpty())
            return "Expected named key";
        b.keys << key;
        combination.clear();
    }
    if (!combination.isEmpty() || (b.keys.isEmpty() && b.key.isEmpty()))
        return "Incomplete shortcut";
    if (b.context.isEmpty())
        b.key = b.keys.join(' ');
    else if (!b.keys.isEmpty() || b.key.isEmpty() || !b.mode.isEmpty())
        return "Expected one mouse button";
    S rhs = line.mid(split + 1).trimmed();
    int space = rhs.indexOf(QRegularExpression("\\s"));
    S cmd = rhs.left(space).toLower(), arg = space < 0 ? S() : rhs.mid(space + 1).trimmed();
    auto execute = [&](S command) {
        b.action = "Execute";
        b.args["command"] = command;
    };
    if (cmd == "quit")
        cmd = "exit";
    if (cmd == "reconfig")
        cmd = "reconfigure";
    if (cmd == "saverc" && arg.isEmpty()) {
        execute(quoted(exe()) + " generate");
        return {};
    }
    if (cmd == "settitle") {
        if (arg.toUtf8().size() >= 512 || arg.contains(QChar::Null))
            return "Window titles must fit in 511 UTF-8 bytes";
        native(b, "settitle", 0, 0, arg);
        return {};
    }
    if ((cmd == "restart" && arg == "neonbox") || (cmd == "replacecompositor" && arg.isEmpty())) {
        execute(quoted(exe()) + " replace-compositor");
        return {};
    }
    if (cmd == "restart") {
        if (!arg.isEmpty())
            return "Replacing the Wayland compositor would close running applications";
        execute(quoted(exe()) + " restart");
        return {};
    }
    if (cmd == "closeallwindows" && arg.isEmpty()) {
        native(b, "closeall", 0);
        return {};
    }
    if (cmd == "setdecor") {
        bool ok = false;
        auto mask = arg.toInt(&ok, 0);
        if (!words("normal none tiny tool tab border").contains(arg.toLower()) &&
            (!ok || mask < 0 || mask > 2047))
            return "Unknown decoration preset or mask";
        native(b, "decor", 0, 0, arg);
        return {};
    }
    if (cmd == "setenv" || cmd == "export") {
        int split = arg.indexOf(cmd == "export" ? '=' : ' ');
        if (split < 1 || !QRegularExpression("^[A-Za-z_][A-Za-z0-9_]*$").match(arg.left(split)).hasMatch())
            return "Use SetEnv NAME value or Export NAME=value";
        native(b, "env", 0, 0, arg.left(split) + "=" + arg.mid(split + 1));
        return {};
    }
    if (cmd == "bindkey" || cmd == "setresourcevalue") {
        if (arg.isEmpty())
            return "Missing value";
        if (cmd == "bindkey") {
            Binding test;
            if (!parse(arg, test, depth + 1).isEmpty())
                return "Invalid binding";
        }
        execute(quoted(exe()) + " flux " + cmd + " " + quoted(arg));
        return {};
    }
    if (cmd == "commanddialog" && arg.isEmpty()) {
        native(b, "prompt", 0, 0, exe());
        return {};
    }
    if (cmd == "setresourcevaluedialog" && arg.isEmpty()) {
        execute(quoted(exe()) + " flux " + cmd);
        return {};
    }
    if (words("addworkspace removelastworkspace setworkspacenamedialog reloadstyle").contains(cmd) &&
        arg.isEmpty()) {
        execute(quoted(exe()) + " flux " + cmd);
        return {};
    }
    if (words("setworkspacename setstyle").contains(cmd) && !arg.isEmpty()) {
        execute(quoted(exe()) + " flux " + cmd + " " + quoted(arg));
        return {};
    }
    if (cmd == "clientmenu") {
        if (!arg.isEmpty() && !validPattern(arg))
            return "Invalid client pattern";
        native(b, "clients", 0, 0, arg);
        return {};
    }
    if (cmd == "custommenu" && !arg.isEmpty()) {
        auto path = arg.startsWith("~/") ? home() + arg.mid(1) : arg;
        path = QFileInfo(path).absoluteFilePath();
        if (!QFileInfo(path).isFile())
            return "Menu file not found";
        S id = "apps-custom-" + S::fromLatin1(path.toUtf8().toHex());
        customMenus[id] = path;
        b.action = "ShowMenu";
        b.args["menu"] = id;
        return {};
    }
    if (cmd == "hidemenus" && arg.isEmpty()) {
        native(b, "hide", 0);
        return {};
    }
    if (cmd == "settitledialog" && arg.isEmpty()) {
        native(b, "title", 0, 0, exe());
        return {};
    }
    if (cmd == "starttabbing" || cmd == "activatetab") {
        if (!arg.isEmpty() || (cmd == "starttabbing" && !words("Press Drag").contains(b.event)))
            return "Bind StartTabbing to MouseN or MoveN";
        native(b, cmd,
               b.key.endsWith("Left")     ? 272
               : b.key.endsWith("Right")  ? 273
               : b.key.endsWith("Middle") ? 274
               : b.key.endsWith("Side")   ? 275
                                          : 276);
        return {};
    }
    if (cmd == "startresizing" && !arg.isEmpty()) {
        auto edge = words("nearestcorner nearestedge nearestcorneroredge center topleft top topright left "
                          "right bottomleft bottom bottomright")
                        .indexOf(arg.toLower());
        if (edge < 0)
            return "Unknown resize anchor";
        native(b, "resizeedge", edge);
        return {};
    }
    if (cmd == "minimizewindow")
        cmd = "minimize";
    if (cmd == "killwindow")
        cmd = "kill";
    if (cmd == "closewindow")
        cmd = "close";
    static const QMap<S, S> groups{{"nexttab", "next"},
                                   {"prevtab", "previous"},
                                   {"detachclient", "detach"},
                                   {"mark", "mark"},
                                   {"join", "join"}};
    if (cmd == "deiconify" && !arg.isEmpty()) {
        auto values = words(arg.toLower().simplified());
        int mode = words("lastworkspace allworkspace last all").indexOf(values.value(0));
        int dest = words("current originquiet origin").indexOf(values.value(1, "current"));
        if (mode < 0 || dest < 0 || values.size() > 2)
            return "Use Deiconify All|AllWorkspace|Last|LastWorkspace [Current|Origin|OriginQuiet]";
        native(b, "restore", mode, dest);
        return {};
    }
    if (cmd == "setlayer") {
        int i = words("abovedock dock top normal bottom desktop").indexOf(arg.toLower());
        if (i < 0)
            return "Expected AboveDock, Dock, Top, Normal, Bottom or Desktop";
        native(b, "layer", 2 * (i + 1));
        return {};
    }
    if (words("raiselayer lowerlayer sethead sendtonexthead sendtoprevhead").contains(cmd)) {
        int n = arg.isEmpty() && cmd != "sethead" ? 1 : arg.toInt();
        if (n < 1 || n > 4096)
            return "Expected a positive step or monitor number";
        if (cmd.endsWith("layer"))
            native(b, "layer", cmd == "raiselayer" ? -n : n, 1);
        else
            native(b, "head", cmd == "sendtoprevhead" ? -n : n, cmd == "sethead");
        return {};
    }
    if (cmd == "setalpha") {
        L parts = arg.isEmpty() ? L{} : words(arg.simplified());
        if (parts.size() > 2)
            return "SetAlpha accepts one or two opacity values";
        if (parts.size() == 1)
            parts << parts.front();
        L modes;
        for (auto v : parts) {
            bool ok = false;
            int n = v.toInt(&ok);
            if (!ok || n < -255 || n > 255)
                return "Expected 0 to 255 or a signed change";
            modes << ((v.startsWith('+') || v.startsWith('-')) ? "2" : "1");
        }
        native(b, "alpha", modes.value(0).toInt(), modes.value(1).toInt(),
               parts.isEmpty() ? "0 0" : parts.join(' '));
        return {};
    }
    if ((cmd == "shadeon" || cmd == "shadeoff") && arg.isEmpty()) {
        native(b, "shade", cmd == "shadeon");
        return {};
    }
    if (cmd == "resizehorizontal" || cmd == "resizevertical") {
        if (words(arg.simplified()).size() != 1)
            return "Expected one size change";
        arg = cmd == "resizehorizontal" ? arg + " 0" : "0 " + arg;
        cmd = "resize";
    }
    if (words("moveto resize resizeto").contains(cmd) &&
        (arg.contains('%') || arg.contains('*') || words(arg.simplified()).size() == 3)) {
        auto values = words(arg.simplified());
        bool move = cmd == "moveto";
        if (values.size() != 2 && !(move && values.size() == 3))
            return "Expected two coordinates or sizes";
        int anchor = words("topleft top topright left center right bottomleft bottom bottomright")
                         .indexOf(values.value(2, "topleft").toLower());
        if (anchor < 0)
            return "Unknown MoveTo anchor";
        for (auto value : values.mid(0, 2)) {
            if (value == "*")
                continue;
            if (value.endsWith('%'))
                value.chop(1);
            bool ok = false;
            int n = value.toInt(&ok);
            if (!ok || n < -32768 || n > 32767 || (cmd == "resizeto" && n < 1))
                return "Invalid size or coordinate";
        }
        native(b, "geometry", move ? 0 : cmd == "resizeto" ? 1 : 2, anchor, values.mid(0, 2).join(' '));
        return {};
    }
    if (!arg.isEmpty()) {
        for (int i = 1; i < arrangementCommands.size(); ++i)
            if (arrangementCommands[i].toLower() == cmd) {
                if (!validPattern(arg))
                    return "Invalid arrangement pattern";
                native(b, "arrange", i, 0, arg);
                return {};
            }
    }
    if (words("nextgroup prevgroup gotowindow activate attach").contains(cmd) ||
        (!arg.isEmpty() && words("nextwindow prevwindow focus").contains(cmd))) {
        int index = cmd.startsWith("prev") ? -1 : 1;
        bool cycle = cmd.startsWith("prev") || cmd.startsWith("next");
        if (cmd == "gotowindow") {
            auto match = QRegularExpression(R"(^(-?\d+)(?:\s+|$))").match(arg);
            index = match.captured(1).toInt();
            if (!index || index > 100000 || index < -100000)
                return "Expected a nonzero window number";
            arg = arg.mid(match.capturedEnd()).trimmed();
        }
        int flags = cmd.endsWith("group") ? 1 : 0;
        if (arg.startsWith('{')) {
            auto close = arg.indexOf('}');
            if (close < 0 || (!cycle && cmd != "gotowindow"))
                return "Expected a window pattern";
            for (auto option : words(arg.mid(1, close - 1).simplified().toLower())) {
                if (option == "static")
                    flags |= 2;
                else if (option == "groups")
                    flags |= 1;
                else
                    return "Use {groups static} before a pattern";
            }
            arg = arg.mid(close + 1).trimmed();
        }
        if ((arg.isEmpty() && cmd == "attach") || (!arg.isEmpty() && !validPattern(arg)))
            return "Invalid window pattern";
        if (cmd == "activate" && arg.isEmpty()) {
            b.action = "Focus";
            return {};
        }
        native(b, cycle ? "cycle" : cmd == "attach" ? "attach" : "goto", index, flags, arg);
        return {};
    }
    if (arg.isEmpty()) {
        for (const auto &name : arrangementCommands + desktopCommands)
            if (name.toLower() == cmd) {
                execute(quoted(exe()) + " remote " + name);
                return {};
            }
        if (cmd == "movetableft" || cmd == "movetabright" || cmd == "groupapp") {
            execute(quoted(exe()) + " remote " + cmd);
            return {};
        }
    }
    if (words("move moveright moveleft moveup movedown moveto resize resizeto").contains(cmd)) {
        auto values = words(arg.simplified());
        bool one = cmd.startsWith("move") && cmd != "move" && cmd != "moveto";
        if (one && values.isEmpty())
            values << "1";
        if (values.size() != (one ? 1 : 2))
            return "Expected pixel distances";
        for (auto v : values) {
            bool ok = false;
            int n = v.toInt(&ok);
            if (!ok || n < -32768 || n > 32767 || (cmd == "resizeto" && n < 1))
                return "Invalid pixel distance";
        }
        int x = values.first().toInt(), y = values.value(1).toInt();
        if (cmd == "moveup" || cmd == "moveleft")
            x = -x;
        if (cmd == "moveup" || cmd == "movedown") {
            y = x;
            x = 0;
        }
        bool resize = cmd.startsWith("resize"), absolute = cmd.endsWith("to");
        b.action =
            resize ? (absolute ? "ResizeTo" : "ResizeRelative") : (absolute ? "MoveTo" : "MoveRelative");
        b.args[resize ? (absolute ? "width" : "right") : "x"] = S::number(x);
        b.args[resize ? (absolute ? "height" : "bottom") : "y"] = S::number(y);
        return {};
    }
    if (words("macrocmd togglecmd delay if cond foreach map").contains(cmd)) {
        L blocks;
        S tail;
        if (auto error = readBlocks(arg, blocks, tail); !error.isEmpty())
            return error;
        if (cmd == "delay") {
            bool ok = false;
            auto us = tail.isEmpty() ? 200000 : tail.toLongLong(&ok);
            if (blocks.size() != 1 || (!tail.isEmpty() && !ok) || us < 1 || us > 3600000000LL)
                return "Use Delay {action} microseconds, up to one hour";
            b.delay = int((us + 999) / 1000);
        } else if (!tail.isEmpty() || blocks.isEmpty())
            return "Use {action} blocks";
        if (cmd == "togglecmd") {
            if (blocks.size() < 2)
                return "ToggleCmd needs at least two actions";
            b.cycle = true;
        }
        if (cmd == "if" || cmd == "cond") {
            if (blocks.size() < 2 || blocks.size() > 3)
                return "Use If {Matches (class=pattern)} {then} {else}";
            b.condition = conditionCode(blocks.takeFirst());
            if (b.condition.isEmpty())
                return "Invalid condition";
        }
        if (cmd == "foreach" || cmd == "map") {
            if (blocks.size() > 2)
                return "Use ForEach {command} [{condition}]";
            b.each = true;
            b.condition = blocks.size() == 1 ? "true" : conditionCode(blocks.takeLast());
            if (b.condition.isEmpty())
                return "Invalid filter";
        }
        for (auto action : blocks) {
            Binding child;
            auto error = parse("F1 :" + action, child, depth + 1);
            if (!error.isEmpty() || !child.next.isEmpty() ||
                (child.action.isEmpty() && child.macro.isEmpty()))
                return "Unsupported command in action block";
            b.macro << child;
        }
    } else if (cmd == "clipboard" && arg.isEmpty()) {
        execute(quoted(exe()) + " clipboard");
    } else if (cmd == "snaptozone" && arg.toInt() >= 1 && arg.toInt() <= 4) {
        b.action = "SnapToRegion";
        b.args["region"] = "zone" + S::number(arg.toInt());
    } else if (cmd == "keymode" && !arg.isEmpty() && b.context.isEmpty()) {
        b.next = arg.section(' ', 0, 0).toLower();
        if (!QRegularExpression("^[a-z0-9_-]+$").match(b.next).hasMatch())
            return "Invalid key mode";
        if (arg.contains(' ')) {
            b.returnKey = chord(arg.section(' ', 1));
            if (b.returnKey.isEmpty() || b.next == "default")
                return "Invalid return shortcut";
        }
    } else if (cmd == "tab" && arg.toInt() != 0) {
        execute(quoted(exe()) + " tab " + S::number(arg.toInt()));
    } else if (cmd == "focus" && arg.isEmpty())
        b.action = "Focus";
    else if (cmd == "exec" || cmd == "execcommand" || cmd == "execute") {
        if (arg.isEmpty())
            return "Missing shell command";
        if (arg == "fbrun")
            execute(quoted(exe()) + " run");
        else
            execute("/bin/sh -c " + quoted(arg));
    } else if (cmd == "launch" && !arg.isEmpty()) {
        execute(quoted(exe()) + " launch " + quoted(arg));
    } else if (direct.contains(cmd) && arg.isEmpty())
        b.action = direct[cmd];
    else if (groups.contains(cmd) && arg.isEmpty())
        execute(quoted(exe()) + " " + groups[cmd]);
    else if ((cmd == "rootmenu" || cmd == "windowmenu" || cmd == "workspacemenu") && arg.isEmpty()) {
        b.action = "ShowMenu";
        b.args["menu"] = cmd == "rootmenu"     ? "root-menu"
                         : cmd == "windowmenu" ? "client-menu"
                                               : "client-list-combined-menu";
    } else if ((cmd == "maximizevertical" || cmd == "maximizehorizontal") && arg.isEmpty()) {
        b.action = "ToggleMaximize";
        b.args["direction"] = cmd.mid(8);
    } else {
        static const QRegularExpression ws("^(sendto|taketo)?(next|prev|right|left)?workspace$");
        auto m = ws.match(cmd);
        if (!m.hasMatch())
            return "Unsupported action or arguments";
        S direction = m.captured(2);
        b.action = m.captured(1).isEmpty() ? "GoToDesktop" : "SendToDesktop";
        if (b.action == "SendToDesktop")
            b.args["follow"] = m.captured(1) == "taketo" ? "yes" : "no";
        if (direction.isEmpty()) {
            if (arg.toInt() < 1)
                return "Expected workspace number starting at 1";
            b.args["to"] = S::number(arg.toInt());
        } else {
            if (!arg.isEmpty() && arg != "1") {
                int count = arg.toInt();
                if (count < 1 || count > 4096)
                    return "Expected a workspace offset from 1 to 4096";
                int flags = (direction == "next" || direction == "prev" ? 1 : 0) |
                            (!m.captured(1).isEmpty() ? 2 : 0) | (m.captured(1) == "taketo" ? 4 : 0);
                b.args.clear();
                native(b, "step", (direction == "next" || direction == "right") ? count : -count, flags);
                return {};
            }
            b.args["to"] = direction == "next" || direction == "right" ? "right" : "left";
            b.args["wrap"] = direction == "next" || direction == "prev" ? "yes" : "no";
        }
    }
    return {};
}
struct Parsed {
    QMap<S, Binding> bindings;
    L accepted, errors;
};
Parsed parseFile(S text) {
    Parsed result;
    int n = 0;
    for (S line : text.split('\n')) {
        ++n;
        line = line.trimmed();
        if (line.isEmpty() || line.startsWith('#') || line.startsWith('!'))
            continue;
        Binding b;
        S error = parse(line, b);
        if (!error.isEmpty())
            result.errors << S("Line %1 · %2 · %3").arg(n).arg(error, line);
        else {
            result.bindings[b.context + "/" + b.event + "/" + b.mode + "/" + b.key] = b;
            if (!b.returnKey.isEmpty()) {
                Binding back;
                back.key = b.returnKey;
                back.keys << back.key;
                back.mode = b.next;
                back.next = "default";
                result.bindings["//" + back.mode + "/" + back.key] = back;
            }
            result.accepted << line;
        }
    }
    return result;
}
} // namespace
static S actionPlan(const Binding &root);
static void writeActions(QXmlStreamWriter &xml, const Binding &b, S plan = {}) {
    if (!b.macro.isEmpty()) {
        for (auto &action : b.macro) {
            writeActions(xml, action, plan);
            plan.clear();
        }
        return;
    }
    xml.writeEmptyElement("action");
    xml.writeAttribute("name", b.action.isEmpty() ? "Raise" : b.action);
    if (!plan.isEmpty())
        xml.writeAttribute("nbplan", plan);
    for (auto [k, v] : b.args.asKeyValueRange())
        xml.writeAttribute(k, v);
}
// Preorder control flow references the ordinary labwc action list by
// index. Command text is kept in the XML action elements.
static S actionPlan(const Binding &root) {
    L tokens;
    int leaf = 0;
    std::function<void(const Binding &)> visit = [&](const Binding &b) {
        S code = b.macro.isEmpty()       ? "a"
                 : b.each                ? "f"
                 : b.cycle               ? "t"
                 : b.delay               ? "d"
                 : b.condition.isEmpty() ? "m"
                                         : "i";
        S value = (code == "i" || code == "f") ? S::fromLatin1(b.condition.toUtf8().toBase64())
                                               : S::number(code == "a" ? leaf++ : b.delay);
        tokens << code + ":" + S::number(b.macro.size()) + ":" + value;
        for (const auto &a : b.macro)
            visit(a);
    };
    visit(root);
    return tokens.join(',');
}
bool writeFluxMenuAction(QXmlStreamWriter &xml, S label, S command, S icon) {
    Binding action;
    if (!parse("F1 :" + command, action).isEmpty() || (action.action.isEmpty() && action.macro.isEmpty()))
        return false;
    xml.writeStartElement("item");
    xml.writeAttribute("label", label);
    if (!icon.isEmpty())
        xml.writeAttribute("icon", icon);
    writeActions(xml, action, action.macro.isEmpty() ? S() : actionPlan(action));
    xml.writeEndElement();
    return true;
}
bool validShortcut(S text) {
    Binding b;
    return !text.contains('\n') && parse(text, b).isEmpty();
}
void scanMenuShortcuts() {
    customMenus.clear();
    parseFile(S::fromUtf8(readFile(root() + "keys")) + "\n" + S::fromUtf8(readFile(root() + "mouse")));
}
void writeShortcuts(QXmlStreamWriter &xml, bool mouse) {
    auto data = parseFile(S::fromUtf8(readFile(root() + "keys")) +
                          (mouse ? "\n" + S::fromUtf8(readFile(root() + "mouse")) : S()));
    for (auto error : data.errors)
        qWarning().noquote() << error;
    QMap<S, int> modes{{"", 0}, {"default", 0}}, chains;
    auto mode = [&](S key) {
        if (!modes.contains(key))
            modes[key] = modes.size();
        return modes[key];
    };
    for (const auto &b : data.bindings) {
        if (!b.context.isEmpty()) {
            if (!mouse)
                continue;
            xml.writeStartElement("context");
            xml.writeAttribute("name", b.context);
            // A stock press opens the root menu before a click or drag can finish.
            if (b.context == "Root" && b.event != "Press" && b.event != "Scroll" &&
                !data.bindings.contains("Root/Press//" + b.key)) {
                xml.writeEmptyElement("mousebind");
                xml.writeAttribute("button", b.key);
                xml.writeAttribute("action", "Press");
            }
            xml.writeStartElement("mousebind");
            xml.writeAttribute(b.event == "Scroll" ? "direction" : "button", b.key);
            xml.writeAttribute("action", b.event);
            writeActions(xml, b, b.macro.isEmpty() ? S() : actionPlan(b));
            xml.writeEndElement();
            xml.writeEndElement();
            continue;
        }
        if (mouse)
            continue;
        int current = b.mode == "@workspace" ? 9999 : mode(b.mode);
        S prefix = b.mode;
        for (int i = 0; i < b.keys.size(); ++i) {
            bool last = i == b.keys.size() - 1;
            prefix += " " + b.keys[i];
            if (!last && !chains.contains(prefix))
                chains[prefix] = 10000 + chains.size();
            int next = last ? mode(b.next.isEmpty() ? b.mode : b.next) : chains[prefix];
            xml.writeStartElement("keybind");
            xml.writeAttribute("key", b.keys[i]);
            if (b.args.value("command") == "hide 0 0")
                xml.writeAttribute("nbhide", "yes");
            if (current)
                xml.writeAttribute("nbmode", S::number(current));
            if (next)
                xml.writeAttribute("nbnext", S::number(next));
            bool transition = !last || !b.next.isEmpty();
            if (transition)
                xml.writeAttribute("nbswitch", "yes");
            if (!transition && !b.macro.isEmpty())
                xml.writeAttribute("nbplan", actionPlan(b));
            writeActions(xml, transition ? Binding{} : b);
            xml.writeEndElement();
            current = next;
        }
    }
}
S importMouse(S text, L *errors) {
    L output;
    int n = 0;
    for (auto line : text.split('\n')) {
        ++n;
        auto entry = line.trimmed();
        if (entry.isEmpty() || entry.startsWith('#') || entry.startsWith('!'))
            continue;
        Binding b;
        auto reason = parse(entry, b);
        if (reason.isEmpty() && b.context.isEmpty())
            reason = "Keyboard binding";
        if (reason.isEmpty())
            output.append(line);
        else
            errors->append(S("Line %1 · %2 · %3").arg(n).arg(reason, line));
    }
    return output.join('\n');
}
#include "builtin-keys.inc"
void Shortcuts::setup(QVBoxLayout *p) {
    original = readFile(root() + "keys");
    edit = new QPlainTextEdit(S::fromUtf8(original));
    edit->setFont(QFontDatabase::systemFont(QFontDatabase::FixedFont));
    edit->setLineWrapMode(QPlainTextEdit::NoWrap);
    edit->setPlaceholderText(
        "Mod4 e :Exec dolphin\nControl Mod1 Right :NextWorkspace\nMod4 F1 :SendToWorkspace 1");
    auto r = line(p);
    r->addWidget(sectionLabel("Keyboard shortcuts"), 1);
    push(r, "Import Fluxbox keys…", [this] {
        S file = QFileDialog::getOpenFileName(edit, "Import Fluxbox shortcuts", home() + "/.fluxbox/keys");
        if (file.isEmpty())
            return;
        auto data = parseFile(S::fromUtf8(readFile(file)));
        QMessageBox dlg(QMessageBox::Information, "Import shortcuts",
                        S("%1 bindings ready to append. %2 unsupported lines skipped.\nReview commands "
                          "before applying. Later bindings override earlier ones.")
                            .arg(data.accepted.size())
                            .arg(data.errors.size()),
                        QMessageBox::Cancel, edit);
        if (!data.accepted.isEmpty())
            dlg.addButton("Append", QMessageBox::AcceptRole);
        dlg.setDetailedText((data.errors + data.accepted).join('\n'));
        dlg.exec();
        if (dlg.clickedButton() && dlg.buttonRole(dlg.clickedButton()) == QMessageBox::AcceptRole)
            edit->appendPlainText(data.accepted.join('\n'));
    });
    push(r, "Export…", [this] {
        S file = QFileDialog::getSaveFileName(edit, "Export shortcuts", home() + "/keys");
        if (!file.isEmpty() &&
            (QFileInfo(file) == QFileInfo(root() + "keys") || !writeFile(file, edit->toPlainText().toUtf8())))
            warn(edit, "Choose a different writable file. Use Apply changes for the active shortcuts.");
    });
    p->addWidget(new QLabel("Mod4 = Super    ·    Mod1 = Alt    ·    Control    ·    Shift    ·    Use a key "
                            "name such as Return or F4"));
    r = line(p);
    key = new QLineEdit;
    argument = new QLineEdit;
    key->setPlaceholderText("Mod4 e");
    action = combo(
        words("Exec Clipboard SnapToZone Move MoveTo MoveLeft MoveRight MoveUp MoveDown Resize ResizeTo "
              "ResizeHorizontal ResizeVertical SetAlpha SetHead SetLayer RaiseLayer LowerLayer ShadeOn "
              "ShadeOff "
              "ToggleCmd Delay If MacroCmd ForEach Map ClientMenu CustomMenu HideMenus RootMenu WindowMenu "
              "WorkspaceMenu NextWindow PrevWindow NextGroup "
              "PrevGroup GoToWindow Focus Activate Attach "
              "NextTab PrevTab MoveTabLeft "
              "MoveTabRight GroupApp Tab DetachClient "
              "Mark Join Workspace NextWorkspace PrevWorkspace LeftWorkspace RightWorkspace SendToWorkspace "
              "TakeToWorkspace SendToNextWorkspace SendToPrevWorkspace TakeToNextWorkspace "
              "TakeToPrevWorkspace Close Minimize Maximize MaximizeHorizontal MaximizeVertical Fullscreen "
              "Shade Stick Raise Lower ToggleDecor SetDecor StartMoving StartResizing ActivateTab "
              "SaveRc Reconfigure Restart ReplaceCompositor Exit Kill "
              "AddWorkspace RemoveLastWorkspace SetWorkspaceName SetWorkspaceNameDialog CloseAllWindows "
              "SetStyle ReloadStyle BindKey KeyMode SetEnv Export SetResourceValue SetResourceValueDialog "
              "CommandDialog SetTitle SetTitleDialog") +
        arrangementCommands + desktopCommands);
    action->setMinimumContentsLength(20);
    for (int i = 0; i < action->count(); ++i)
        action->setItemText(i, action->itemData(i).toString());
    r->addWidget(key, 2);
    r->addWidget(action);
    r->addWidget(argument, 3);
    auto fields = [=] {
        S cmd = val(action);
        bool number = words("Workspace SendToWorkspace TakeToWorkspace Tab").contains(cmd);
        static const QMap<S, S> examples{{"ToggleCmd", "{Maximize} {Shade}"},
                                         {"Delay", "{Exec fbrun} 500000"},
                                         {"If", "{Matches (class=org.kde.kate)} {Shade} {Raise}"},
                                         {"ForEach", "{Shade} {Matches (class=org.kde.kate)}"},
                                         {"Map", "{Raise} {Matches (workspace=[current])}"},
                                         {"ClientMenu", "(workspace=[current])"},
                                         {"CustomMenu", "~/.fluxbox/menu"},
                                         {"StartResizing", "NearestCorner"},
                                         {"SetDecor", "NORMAL"},
                                         {"SetTitle", "Window title"},
                                         {"SetStyle", "Path to a style"},
                                         {"SetWorkspaceName", "Work"},
                                         {"BindKey", "Mod4 t :Exec konsole"},
                                         {"KeyMode", "mode Escape"},
                                         {"SetEnv", "NAME value"},
                                         {"Export", "NAME=value"},
                                         {"SetResourceValue", "session.screen0.workspacewarping true"},
                                         {"MacroCmd", "{Raise} {Maximize}"}};
        bool filter = words("NextWindow PrevWindow NextGroup PrevGroup GoToWindow Attach Focus Activate")
                          .contains(cmd) ||
                      arrangementCommands.indexOf(cmd) > 0;
        bool step = (cmd.endsWith("Workspace") && !number) || cmd.endsWith("Head") || cmd.endsWith("Layer");
        bool size = cmd.startsWith("Resize") || (cmd.startsWith("Move") && !cmd.startsWith("MoveTab")) ||
                    cmd == "SnapToZone" || cmd == "SetAlpha" || cmd == "Deiconify";
        argument->setEnabled(size || step || filter || number || cmd == "Exec" || examples.contains(cmd));
        argument->setToolTip(examples.value(cmd));
        argument->clear();
        argument->setPlaceholderText(examples.contains(cmd) ? examples.value(cmd)
                                     : cmd == "SetLayer"    ? "Top"
                                     : cmd == "SetAlpha"    ? "255 200"
                                     : cmd == "MoveTo"      ? "0 0 Center"
                                     : cmd == "ResizeTo"    ? "60% 75%"
                                     : cmd == "Deiconify"   ? "LastWorkspace"
                                     : step                 ? "Number"
                                     : cmd == "GoToWindow"  ? "2 {static} (workspace=[current])"
                                     : filter               ? "(class=org.kde.kate)"
                                     : cmd == "Tab"         ? "Tab number"
                                     : number               ? "Workspace number"
                                     : cmd == "Exec"        ? "Command"
                                                            : "");
    };
    fields();
    QObject::connect(action, &QComboBox::currentIndexChanged, edit, fields);
    push(r, "Add", [this] { appendEntry(); });
    key->setToolTip("Apply changes also saves a shortcut entered here.");
    p->addWidget(edit, 1);
    auto status = new QLabel;
    status->setWordWrap(true);
    p->addWidget(status);
    auto feedback = [=] {
        auto data = parseFile(edit->toPlainText());
        status->setText(
            data.errors.isEmpty()
                ? S("%1 custom shortcuts · Last binding wins. Remove a line to restore the default.")
                      .arg(data.bindings.size())
                : data.errors.first().left(100));
    };
    status->setTextFormat(Qt::PlainText);
    QObject::connect(edit, &QPlainTextEdit::textChanged, edit, feedback);
    feedback();
    p->addWidget(new QLabel(
        "Use Built-ins to change desktop shortcuts. Apply also saves a filled shortcut row."));
}
bool Shortcuts::appendEntry() {
    S entry = key->text().simplified() + " :" + val(action);
    if (argument->isEnabled() && !argument->text().trimmed().isEmpty())
        entry += " " + argument->text().trimmed();
    Binding binding;
    S error = parse(entry, binding);
    if (!error.isEmpty()) {
        warn(edit, error);
        return false;
    }
    edit->appendPlainText(entry);
    key->clear();
    return true;
}
bool Shortcuts::commit() {
    if (!key->text().trimmed().isEmpty() && !appendEntry())
        return false;
    if (!edit->document()->isModified())
        return true;
    auto data = parseFile(edit->toPlainText());
    if (!data.errors.isEmpty()) {
        warn(edit, data.errors.first());
        return false;
    }
    if (original != readFile(root() + "keys") &&
        !confirm(edit, "Shortcuts changed in another window. Replace those changes?"))
        return false;
    auto bytes = edit->toPlainText().toUtf8();
    if (!writeFile(root() + "keys", bytes)) {
        warn(edit, "Could not save shortcuts.");
        return false;
    }
    original = bytes;
    edit->document()->setModified(false);
    return true;
}
