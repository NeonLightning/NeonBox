#pragma once
#include <QDir>
namespace NeonPaths {
inline QString directory(const char *variable, const QString &suffix) {
    auto value = qEnvironmentVariable(variable);
    return QDir::cleanPath(value.startsWith('/') ? value : QDir::homePath() + suffix);
}
inline QString config() { return directory("XDG_CONFIG_HOME", "/.config"); }
inline QString data() { return directory("XDG_DATA_HOME", "/.local/share"); }
inline QString state() { return directory("XDG_STATE_HOME", "/.local/state"); }
inline QString cache() { return directory("XDG_CACHE_HOME", "/.cache"); }
}
