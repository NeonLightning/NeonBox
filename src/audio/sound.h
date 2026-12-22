#pragma once
#include "../common/nb.h"

inline S audioProgram() {
    if (qEnvironmentVariable("WLR_BACKENDS") == "headless" && home().startsWith("/tmp/") &&
        QFileInfo(home() + "/.local/bin/neonbox-audio").isExecutable())
        return home() + "/.local/bin/neonbox-audio";
    return QCoreApplication::applicationDirPath() + "/neonbox-audio";
}
inline bool wirePlumberOnly() {
#ifdef NB_PIPEWIRE_AUDIO
    if (!qEnvironmentVariableIsEmpty("PIPEWIRE_REMOTE") ||
        QFile::exists(qEnvironmentVariable("XDG_RUNTIME_DIR") + "/pipewire-0"))
        return false;
#endif
    return qEnvironmentVariableIsEmpty("PULSE_SERVER") &&
           !QFile::exists(qEnvironmentVariable("XDG_RUNTIME_DIR") + "/pulse/native") &&
           !QStandardPaths::findExecutable("wpctl").isEmpty() &&
           !audioProgram().startsWith(home() + "/.local/bin/");
}
inline int wireVolume(S response) {
    static const QRegularExpression volume(R"(Volume:\s*([0-9]+(?:\.[0-9]+)?))");
    auto match = volume.match(response);
    return match.hasMatch() ? qRound(100 * match.captured(1).toDouble()) : -1;
}
