#pragma once
#include "../common/nb.h"

// Accept only the daemon's request for the network chosen in this dialog.
class IwdAgent final : public QObject, protected QDBusContext {
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "net.connman.iwd.Agent")
  public:
    S owner, target, secret;
    void clear() { secret.fill(QChar(0)); secret.clear(); target.clear(); }
  public Q_SLOTS:
    QString RequestPassphrase(QDBusObjectPath path) {
        if (message().service() != owner || target != path.path() || secret.isEmpty()) {
            sendErrorReply("net.connman.iwd.Agent.Error.Canceled", "No matching request");
            return {};
        }
        S result = secret;
        clear();
        return result;
    }
    void Cancel(QString) { if (message().service() == owner) clear(); }
    void Release() { if (message().service() == owner) clear(); }
};
