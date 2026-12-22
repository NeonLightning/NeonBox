#pragma once
#include "nb.h"

namespace Auth {
inline bool authenticationRules(QIODevice &source) {
    static const QRegularExpression auth(R"(^(?:-?auth[ \t]+\S+|@include[ \t]+\S+))");
    while (!source.atEnd()) {
        auto line = S::fromUtf8(source.readLine()).section('#', 0, 0).trimmed();
        if (auth.match(line).hasMatch()) return true;
    }
    return false;
}
inline S pamPolicy() {
    for (const auto &dir : {"/etc/pam.d/", "/usr/lib/pam.d/", "/usr/etc/pam.d/"}) {
        QFileInfo file(S(dir) + "swaylock");
        if (file.exists() || file.isSymLink()) {
            QFile rules(file.filePath());
            if (!file.isFile() || file.size() > 1024 * 1024 || !rules.open(QIODevice::ReadOnly) ||
                !authenticationRules(rules)) return {};
            return file.absoluteFilePath();
        }
    }
    return {};
}
inline S locker() {
    if (pamPolicy().isEmpty())
        return {};
    auto installed = QStandardPaths::findExecutable("swaylock");
    if (!installed.isEmpty())
        return installed;
    auto local = base() + "/lock/swaylock";
    return QFileInfo(local).isExecutable() ? local : S();
}
inline S agent() {
    // The authority decides which agent can register for the login session.
    L candidates{QCoreApplication::applicationDirPath() + "/neonbox-polkit",
                       "/usr/libexec/polkit-gnome-authentication-agent-1",
                       "/usr/lib/polkit-gnome/polkit-gnome-authentication-agent-1",
                       "/usr/libexec/polkit-kde-authentication-agent-1",
                       "/usr/lib/polkit-kde-authentication-agent-1",
                       "/usr/bin/lxqt-policykit-agent", "/usr/bin/mate-polkit"};
    for (auto name : {"lxqt-policykit-agent", "mate-polkit", "polkit-gnome-authentication-agent-1",
                      "polkit-kde-authentication-agent-1", "hyprpolkitagent"}) {
        auto path = QStandardPaths::findExecutable(name);
        if (!path.isEmpty()) candidates.append(path);
    }
    for (const auto &path : candidates)
        if (QFileInfo(path).isFile() && QFileInfo(path).isExecutable())
            return path;
    return {};
}
inline bool authorityAvailable() {
    auto bus = QDBusConnection::systemBus();
    auto iface = bus.interface();
    if (!iface)
        return false;
    const S name = "org.freedesktop.PolicyKit1";
    if (iface->isServiceRegistered(name).value())
        return true;
    QDBusReply<L> available = iface->call("ListActivatableNames");
    return available.value().contains(name);
}
} // namespace Auth
