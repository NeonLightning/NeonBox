#pragma once
#include "../common/nb.h"
#include <QNetworkInterface>

struct LocalLink {
    S name, addresses;
    int index;
    bool active, wireless;
    S label() const;
};
QList<LocalLink> localLinks();
void watchLinks(QObject *owner, std::function<void()> changed);
int networkWindow(bool details, bool check);
