#include "iwdagent.h"
#include "links.h"
#include <linux/rtnetlink.h>
#include <sys/socket.h>
#include <unistd.h>

S LocalLink::label() const {
    S text = name;
    if (!addresses.isEmpty())
        text += " · " + addresses;
    if (!active)
        text += " · disconnected";
    return text;
}

QList<LocalLink> localLinks() {
    QList<LocalLink> links;
    for (const auto &iface : QNetworkInterface::allInterfaces()) {
        const auto flags = iface.flags();
        if (flags.testFlag(QNetworkInterface::IsLoopBack) || iface.index() <= 0)
            continue;
        L ips;
        for (const auto &entry : iface.addressEntries()) {
            const auto ip = entry.ip();
            if (!ip.isNull() && !ip.isLoopback())
                ips << ip.toString();
        }
        links.append({iface.name(), ips.join(", "), iface.index(),
                      flags.testFlag(QNetworkInterface::IsUp) && flags.testFlag(QNetworkInterface::IsRunning),
                      iface.type() == QNetworkInterface::Wifi});
    }
    return links;
}

// Subscribe to the kernel independently of whichever daemon manages the link.
void watchLinks(QObject *owner, std::function<void()> changed) {
    int fd = socket(AF_NETLINK, SOCK_RAW | SOCK_NONBLOCK | SOCK_CLOEXEC, NETLINK_ROUTE);
    if (fd < 0)
        return;
    sockaddr_nl address{};
    address.nl_family = AF_NETLINK;
    address.nl_groups = RTMGRP_LINK | RTMGRP_IPV4_IFADDR | RTMGRP_IPV6_IFADDR;
    if (::bind(fd, reinterpret_cast<sockaddr *>(&address), sizeof(address)) < 0) {
        close(fd);
        return;
    }
    auto notifier = new QSocketNotifier(fd, QSocketNotifier::Read, owner);
    QObject::connect(notifier, &QObject::destroyed, [fd] { close(fd); });
    QObject::connect(notifier, &QSocketNotifier::activated, owner, [fd, changed] {
        // Only the change notification matters. Read the current interfaces after the burst.
        char byte;
        while (recv(fd, &byte, 1, MSG_DONTWAIT | MSG_TRUNC) > 0) {}
        changed();
    });
}

namespace {
const S networkd = "org.freedesktop.network1";
const S manager = "org.freedesktop.NetworkManager";

QDBusMessage request(S path, S iface, S method) {
    auto msg = QDBusMessage::createMethodCall(networkd, path, iface, method);
    msg.setAutoStartService(false);
    return msg;
}

bool registered(S service) {
    auto bus = QDBusConnection::systemBus().interface();
    return bus && bus->isServiceRegistered(service).value();
}

S editorPath() {
    S program = QCoreApplication::applicationDirPath() + "/neonbox-network";
    return QFileInfo(program).isExecutable() && registered(manager) ? program : S();
}

#include "network-profile.inc"
#include "wireless.inc"
#include "iwd.inc"

class LinkWindow : public QDialog {
    QTreeWidget *links = new QTreeWidget;
    QLabel *status = new QLabel;
    QPushButton *renew = new QPushButton("Renew lease");
    QPushButton *apply = new QPushButton("Reapply configuration");
    QPushButton *profiles = new QPushButton("Edit profiles…");
    QPushButton *persistent = new QPushButton("Persistent IP…");
    QPushButton *wifi = new QPushButton("Wi-Fi…");
    QTimer batch;
    QDBusServiceWatcher owners;
    bool pending = false;
    int generation = 0;

    void selection() {
        auto item = links->currentItem();
        bool managed = item && !item->data(0, Qt::UserRole).toString().isEmpty();
        wifi->setEnabled(item && !pending && item->data(0, Qt::UserRole + 1).toBool());
        renew->setEnabled(!pending && managed);
        apply->setEnabled(!pending && managed);
        persistent->setEnabled(!pending && item &&
            QNetworkInterface::interfaceFromName(item->text(0)).type() == QNetworkInterface::Ethernet);
    }
    void inspect(QTreeWidgetItem *item, LocalLink link) {
        auto query = request("/org/freedesktop/network1", networkd + ".Manager", "GetLinkByName");
        query << link.name;
        auto bus = QDBusConnection::systemBus();
        int current = generation;
        auto lookup = new QDBusPendingCallWatcher(bus.asyncCall(query, 1500), this);
        connect(lookup, &QDBusPendingCallWatcher::finished, this, [=] {
            QDBusPendingReply<int, QDBusObjectPath> reply = *lookup;
            lookup->deleteLater();
            if (current != generation || !reply.isValid() || reply.argumentAt<0>() != link.index)
                return;
            S path = reply.argumentAt<1>().path();
            auto get = request(path, "org.freedesktop.DBus.Properties", "GetAll");
            get << networkd + ".Link";
            auto props = new QDBusPendingCallWatcher(bus.asyncCall(get, 1500), this);
            connect(props, &QDBusPendingCallWatcher::finished, this, [=] {
                QDBusPendingReply<QVariantMap> result = *props;
                props->deleteLater();
                if (current != generation || !result.isValid())
                    return;
                S state = result.value().value("AdministrativeState").toString();
                if (state != "configured" && state != "configuring" && state != "failed")
                    return;
                item->setText(2, "systemd-networkd · " + state);
                item->setData(0, Qt::UserRole, path);
                selection();
            });
        });
    }
    void refresh() {
        ++generation;
        S selected = links->currentItem() ? links->currentItem()->text(0) : S();
        links->clear();
        profiles->setVisible(!editorPath().isEmpty());
        bool available = registered(networkd);
        wifi->setVisible((registered(iwd) || registered(supplicant)) && !registered(manager));
        for (const auto &link : localLinks()) {
            auto item = new QTreeWidgetItem(links, {link.name, link.active ? "Up" : "Down", "Kernel",
                                                    link.addresses});
            item->setData(0, Qt::UserRole + 1, link.wireless);
            item->setToolTip(3, link.addresses);
            if (link.name == selected)
                links->setCurrentItem(item);
            if (available)
                inspect(item, link);
        }
        if (!links->currentItem() && links->topLevelItemCount())
            links->setCurrentItem(links->topLevelItem(0));
        if (!pending)
            status->setText(!links->topLevelItemCount() ? "No network interfaces detected."
                            : available ? "Select a systemd-networkd link to renew or reapply its settings."
                                        : "Showing live Linux interface information.");
        selection();
    }
    void operate(S method) {
        auto item = links->currentItem();
        if (!item || pending)
            return;
        S path = item->data(0, Qt::UserRole).toString();
        if (path.isEmpty())
            return;
        S name = item->text(0);
        if (QMessageBox::question(this, "Network connections",
                                  "This may briefly disconnect " + name + ". Continue?",
                                  QMessageBox::Yes | QMessageBox::No, QMessageBox::No) != QMessageBox::Yes)
            return;
        if (!links->currentItem() || links->currentItem()->text(0) != name ||
            links->currentItem()->data(0, Qt::UserRole).toString() != path)
            return;
        auto msg = request(path, networkd + ".Link", method);
        msg.setInteractiveAuthorizationAllowed(true);
        pending = true;
        selection();
        status->setText("Waiting for systemd-networkd…");
        auto call = new QDBusPendingCallWatcher(QDBusConnection::systemBus().asyncCall(msg, 60000), this);
        connect(call, &QDBusPendingCallWatcher::finished, this, [=] {
            pending = false;
            status->setText(call->isError() ? call->error().message() : "Request accepted for " + name);
            call->deleteLater();
            selection();
        });
    }

  public:
    LinkWindow() {
        setWindowTitle("NeonBox Network Connections");
        resize(790, 340);
        auto layout = new QVBoxLayout(this);
        links->setHeaderLabels({"Interface", "Link", "Status source", "Addresses"});
        links->setRootIsDecorated(false);
        links->header()->setSectionResizeMode(2, QHeaderView::ResizeToContents);
        layout->addWidget(links);
        status->setWordWrap(true);
        status->setTextFormat(Qt::PlainText);
        layout->addWidget(status);
        auto buttons = new QHBoxLayout;
        layout->addLayout(buttons);
        buttons->addWidget(renew);
        buttons->addWidget(apply);
        buttons->addWidget(persistent);
        connect(persistent, &QPushButton::clicked, this, [this] {
            if (auto item = links->currentItem())
                editLinkProfile(this, item->text(0), !item->data(0, Qt::UserRole).toString().isEmpty());
        });
        buttons->addWidget(wifi);
        connect(wifi, &QPushButton::clicked, this, [this] {
            if (auto item = links->currentItem()) {
                if (registered(manager)) return;
                if (registered(iwd) && !wifiPath(item->text(0)).size()) iwdDialog(this, item->text(0));
                else wirelessDialog(this, item->text(0));
            }
        });
        buttons->addWidget(profiles);
        buttons->addStretch();
        auto reload = new QPushButton("Refresh");
        buttons->addWidget(reload);
        connect(links, &QTreeWidget::itemSelectionChanged, this, [this] { selection(); });
        connect(reload, &QPushButton::clicked, this, [this] { refresh(); });
        connect(profiles, &QPushButton::clicked, this, [] {
            auto path = editorPath();
            if (!path.isEmpty())
                QProcess::startDetached(path, {});
        });
        connect(renew, &QPushButton::clicked, this, [this] { operate("Renew"); });
        connect(apply, &QPushButton::clicked, this, [this] { operate("Reconfigure"); });
        batch.setSingleShot(true);
        batch.setInterval(150);
        connect(&batch, &QTimer::timeout, this, [this] { refresh(); });
        auto schedule = [this] { if (!batch.isActive()) batch.start(); };
        watchLinks(this, schedule);
        owners.setConnection(QDBusConnection::systemBus());
        owners.setWatchedServices({manager, networkd, supplicant, iwd});
        connect(&owners, &QDBusServiceWatcher::serviceOwnerChanged, this, schedule);
        QDBusConnection::systemBus().connect(networkd, {}, "org.freedesktop.DBus.Properties",
            "PropertiesChanged", {networkd + ".Link"}, {}, &batch, SLOT(start()));
        refresh();
    }
    int report() {
        QTextStream output(stdout);
        if (wifiConfig("test", "WPA-PSK", "short").size() ||
            wifiConfig("test", "WPA-PSK", "test-password").value("ssid").toByteArray() != "test" ||
            wifiConfig("open", "NONE", "ignored").contains("psk")) return 1;
        if (registered(iwd) && !registered(manager)) {
            auto tree = iwdDevices(iwd);
            for (const auto &link : localLinks())
                if (!iwdStation(tree, link.name).isEmpty()) output << "iwd station " << link.name << '\n';
        }
        output << "Standalone Wi-Fi " << (wifi->isHidden() ? "unavailable" : "available") << '\n';
        output << "Profile editor " << (profiles->isHidden() ? "unavailable" : "available") << '\n';
        for (int i = 0; i < links->topLevelItemCount(); ++i) {
            auto item = links->topLevelItem(i);
            links->setCurrentItem(item);
            bool managed = item->text(2).startsWith("systemd-networkd");
            if (renew->isEnabled() != managed || apply->isEnabled() != managed)
                return 1;
            output << item->text(0) << ' ' << item->text(1) << ' ' << item->text(2) << '\n';
        }
        return links->topLevelItemCount() == localLinks().size() ? 0 : 1;
    }
};
} // namespace

int networkWindow(bool details, bool check) {
    if (!details && !check) {
        auto path = editorPath();
        if (!path.isEmpty() && QProcess::startDetached(path, {}))
            return 0;
    }
    LinkWindow window;
    if (check) {
        QEventLoop loop;
        QTimer::singleShot(500, &loop, &QEventLoop::quit);
        loop.exec();
        return window.report();
    }
    window.exec();
    return 0;
}
