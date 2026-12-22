#include "../common/themeenv.h"
#include <sys/socket.h>
#include <NetworkManager.h>
#include <QtWidgets>

namespace {
using S = QString;
void report(GError *e) {
    if (e) {
        QMessageBox::warning(nullptr, "Network connections", S::fromUtf8(e->message));
        g_error_free(e);
    }
}
struct Editor : QDialog {
    QLineEdit name, ssid, password, address, gateway, dns;
    QCheckBox automatic{"Connect automatically"};
    QComboBox method, security;
    QFormLayout form{this};
    NMConnection *copy;
    bool wifi;
    Editor(NMConnection *original, bool wireless) : wifi(wireless) {
        setWindowTitle("NeonBox Connection");
        setMinimumWidth(420);
        copy = original ? nm_simple_connection_new_clone(original) : nm_simple_connection_new();
        if (!original) {
            auto id = QUuid::createUuid().toString(QUuid::WithoutBraces).toUtf8();
            auto general = nm_setting_connection_new();
            g_object_set(general, "uuid", id.constData(), "type",
                         wifi ? NM_SETTING_WIRELESS_SETTING_NAME : NM_SETTING_WIRED_SETTING_NAME, nullptr);
            nm_connection_add_setting(copy, general);
            nm_connection_add_setting(copy, wifi ? nm_setting_wireless_new() : nm_setting_wired_new());
            for (auto ip : {nm_setting_ip4_config_new(), nm_setting_ip6_config_new()}) {
                g_object_set(ip, "method", "auto", nullptr);
                nm_connection_add_setting(copy, ip);
            }
        }
        auto general = nm_connection_get_setting_connection(copy);
        name.setText(original ? S::fromUtf8(nm_connection_get_id(copy)) : wifi ? "Wi-Fi" : "Ethernet");
        automatic.setChecked(nm_setting_connection_get_autoconnect(general));
        form.addRow("Profile", &name);
        form.addRow(&automatic);
        if (wifi) {
            if (auto bytes = nm_setting_wireless_get_ssid(nm_connection_get_setting_wireless(copy))) {
                gsize size = 0;
                auto data = static_cast<const char *>(g_bytes_get_data(bytes, &size));
                ssid.setText(S::fromUtf8(data, size));
                ssid.setReadOnly(true);
            }
            form.addRow("Network name", &ssid);
            security.addItems({"Open", "WPA Personal", "WPA3 Personal"});
            auto sec = nm_connection_get_setting_wireless_security(copy);
            auto type = sec ? S::fromUtf8(nm_setting_wireless_security_get_key_mgmt(sec)) : S();
            security.setCurrentIndex(sec ? (type == "sae" ? 2 : 1) : original ? 0 : 1);
            if (sec && type != "sae" && type != "wpa-psk") {
                security.addItem(type);
                security.setCurrentIndex(3);
            }
            security.setEnabled(!original);
            form.addRow("Security", &security);
            password.setEchoMode(QLineEdit::Password);
            if (original)
                password.setPlaceholderText("Leave blank to keep the saved password");
            form.addRow("Password", &password);
            auto toggle = [this] {
                password.setEnabled(security.currentIndex() == 1 || security.currentIndex() == 2);
            };
            connect(&security, &QComboBox::currentIndexChanged, this, toggle);
            toggle();
        }
        method.addItems({"Keep existing settings", "Automatic (DHCP)", "Manual", "Disabled"});
        if (!original)
            method.setCurrentIndex(1);
        auto ip = nm_connection_get_setting_ip4_config(copy);
        if (ip) {
            if (nm_setting_ip_config_get_num_addresses(ip)) {
                auto a = nm_setting_ip_config_get_address(ip, 0);
                address.setText(S::fromUtf8(nm_ip_address_get_address(a)) + "/" +
                                S::number(nm_ip_address_get_prefix(a)));
            }
            gateway.setText(S::fromUtf8(nm_setting_ip_config_get_gateway(ip)));
            QStringList servers;
            for (unsigned i = 0; i < nm_setting_ip_config_get_num_dns(ip); i++)
                servers << S::fromUtf8(nm_setting_ip_config_get_dns(ip, i));
            dns.setText(servers.join(", "));
            if (original)
                method.setItemText(0, "Keep existing (" + S::fromUtf8(nm_setting_ip_config_get_method(ip)) +
                                          ")");
        }
        address.setPlaceholderText("192.168.1.20/24");
        form.addRow("IPv4", &method);
        form.addRow("Address / prefix", &address);
        form.addRow("Gateway", &gateway);
        form.addRow("DNS servers", &dns);
        auto toggle = [this] {
            address.setEnabled(method.currentIndex() == 2);
            gateway.setEnabled(address.isEnabled());
            dns.setEnabled(address.isEnabled() || method.currentIndex() == 1);
        };
        connect(&method, &QComboBox::currentIndexChanged, this, toggle);
        toggle();
        auto buttons = new QDialogButtonBox(QDialogButtonBox::Save | QDialogButtonBox::Cancel);
        form.addRow(buttons);
        connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
        connect(buttons, &QDialogButtonBox::accepted, this, [this] {
            auto error = apply();
            if (error.isEmpty())
                accept();
            else
                QMessageBox::warning(this, "Check settings", error);
        });
    }
    ~Editor() { g_object_unref(copy); }
    S apply() {
        if (name.text().trimmed().isEmpty())
            return "Enter a profile name.";
        g_object_set(nm_connection_get_setting_connection(copy), "id",
                     name.text().trimmed().toUtf8().constData(), "autoconnect", int(automatic.isChecked()),
                     nullptr);
        if (wifi) {
            if (!ssid.isReadOnly()) {
                auto data = ssid.text().toUtf8();
                auto bytes = g_bytes_new(data.constData(), data.size());
                g_object_set(nm_connection_get_setting_wireless(copy), "ssid", bytes, nullptr);
                g_bytes_unref(bytes);
                nm_connection_remove_setting(copy, NM_TYPE_SETTING_WIRELESS_SECURITY);
                if (password.isEnabled()) {
                    if (password.text().isEmpty())
                        return "Enter a Wi-Fi password.";
                    auto sec = nm_setting_wireless_security_new();
                    g_object_set(sec, "key-mgmt", security.currentIndex() == 2 ? "sae" : "wpa-psk", nullptr);
                    nm_connection_add_setting(copy, sec);
                }
            }
            if (password.isEnabled() && !password.text().isEmpty())
                g_object_set(nm_connection_get_setting_wireless_security(copy), "psk",
                             password.text().toUtf8().constData(), nullptr);
        }
        if (method.currentIndex()) {
            auto ip = nm_connection_get_setting_ip4_config(copy);
            if (!ip) {
                nm_connection_add_setting(copy, nm_setting_ip4_config_new());
                ip = nm_connection_get_setting_ip4_config(copy);
            }
            nm_setting_ip_config_clear_addresses(ip);
            nm_setting_ip_config_clear_dns(ip);
            g_object_set(ip, "gateway", nullptr, "method",
                         method.currentIndex() == 2   ? "manual"
                         : method.currentIndex() == 3 ? "disabled"
                                                      : "auto",
                         nullptr);
            if (address.isEnabled()) {
                auto parts = address.text().trimmed().split('/');
                bool ok = false;
                auto prefix = parts.value(1).toUInt(&ok);
                if (!ok || parts.size() != 2 || prefix > 32)
                    return "Enter an IPv4 address with a prefix length.";
                auto a = nm_ip_address_new(AF_INET, parts.first().toLatin1().constData(), prefix, nullptr);
                if (!a)
                    return "Invalid IPv4 address.";
                nm_setting_ip_config_add_address(ip, a);
                nm_ip_address_unref(a);
                if (!gateway.text().trimmed().isEmpty())
                    g_object_set(ip, "gateway", gateway.text().trimmed().toLatin1().constData(), nullptr);
            }
            if (dns.isEnabled())
                for (auto server : dns.text().split(',', Qt::SkipEmptyParts))
                    if (!nm_setting_ip_config_add_dns(ip, server.trimmed().toLatin1().constData()))
                        return "Check the DNS addresses.";
            g_object_set(ip, "ignore-auto-dns", int(nm_setting_ip_config_get_num_dns(ip) > 0), nullptr);
        }
        GError *error = nullptr;
        if (!nm_connection_verify(copy, &error) || !nm_connection_verify_secrets(copy, &error)) {
            S why = S::fromUtf8(error->message);
            g_error_free(error);
            return why;
        }
        return {};
    }
};
struct Connections : QDialog {
    NMClient *client;
    QTreeWidget profiles;
    QLabel adapters;
    QList<QPushButton *> actions;
    Connections(NMClient *c) : client(c) {
        setWindowTitle("NeonBox Network Connections");
        resize(650, 390);
        auto layout = new QVBoxLayout(this);
        profiles.setHeaderLabels({"Profile", "Type", "Device", "Automatic"});
        profiles.setRootIsDecorated(false);
        profiles.header()->setSectionResizeMode(0, QHeaderView::Stretch);
        adapters.setWordWrap(true);
        adapters.setTextFormat(Qt::PlainText);
        auto summary = new QHBoxLayout;
        layout->addLayout(summary);
        summary->addWidget(&adapters, 1);
        const auto shell = QCoreApplication::applicationDirPath() + "/neonbox-qt";
        if (QFileInfo(shell).isExecutable()) {
            auto links = new QPushButton("Network interfaces…");
            summary->addWidget(links);
            connect(links, &QPushButton::clicked, this, [this, shell] {
                if (!QProcess::startDetached(shell, {"network", "--links"}))
                    QMessageBox::warning(this, "Network connections", "Could not open network interfaces.");
            });
        }
        layout->addWidget(&profiles);
        auto row = new QHBoxLayout;
        layout->addLayout(row);
        auto button = [&](S name, auto fn) {
            auto b = new QPushButton(name);
            if (name == "Edit" || name == "Activate" || name == "Delete")
                actions.append(b);
            row->addWidget(b);
            connect(b, &QPushButton::clicked, this, fn);
        };
        button("Add Ethernet", [this] { edit(nullptr, false); });
        button("Add Wi-Fi", [this] { edit(nullptr, true); });
        auto change = [this] {
            if (auto entry = selected()) {
                auto con = NM_CONNECTION(entry);
                if (nm_connection_get_setting_wireless(con) || nm_connection_get_setting_wired(con))
                    edit(entry, nm_connection_get_setting_wireless(con));
                else if (tunnel(con)) editTunnel(entry);
                else QMessageBox::information(this, "Network", "This profile type requires its own editor.");
            }
        };
        auto vpn = new QPushButton("Import VPN…");
        summary->addWidget(vpn);
        vpn->setEnabled(!QStandardPaths::findExecutable("nmcli").isEmpty());
        vpn->setToolTip("Import WireGuard, OpenVPN or another installed NetworkManager VPN type using nmcli.");
        connect(vpn, &QPushButton::clicked, this, [this] {
            auto file = QFileDialog::getOpenFileName(this, "Import VPN", {}, "VPN profiles (*.ovpn *.conf *.pcf);;All files (*)");
            if (file.isEmpty()) return;
            bool ok = false;
            auto kind = QInputDialog::getItem(this, "VPN type", "NetworkManager plugin",
                {"openvpn", "wireguard", "vpnc", "openconnect", "strongswan"},
                file.endsWith(".conf") ? 1 : 0, false, &ok);
            if (!ok || kind.isEmpty()) return;
            if (QMessageBox::question(this, "Import VPN",
                  "Import this trusted file and its credentials into NetworkManager?") == QMessageBox::Yes)
                nmcli({"connection", "import", "type", kind, "file", file});
        });
        button("Edit", change);
        connect(&profiles, &QTreeWidget::itemDoubleClicked, this, change);
        button("Activate", [this] {
            if (auto entry = selected())
                nm_client_activate_connection_async(
                    client, NM_CONNECTION(entry), nullptr, nullptr, nullptr,
                    [](GObject *o, GAsyncResult *r, gpointer) {
                        GError *e = nullptr;
                        auto active = nm_client_activate_connection_finish(NM_CLIENT(o), r, &e);
                        if (active)
                            g_object_unref(active);
                        report(e);
                    },
                    nullptr);
        });
        button("Disconnect", [this] {
            auto entry = selected();
            if (!entry) return;
            auto con = NM_CONNECTION(entry);
            if (!tunnel(con)) {
                QMessageBox::information(this, "Disconnect", "Select an active VPN or WireGuard profile.");
                return;
            }
            auto active = nm_client_get_active_connections(client);
            for (unsigned i = 0; i < active->len; ++i) {
                auto handle = NM_ACTIVE_CONNECTION(active->pdata[i]);
                if (nm_active_connection_get_connection(handle) != entry) continue;
                nm_client_deactivate_connection_async(client, handle, nullptr,
                    [](GObject *obj, GAsyncResult *r, gpointer) {
                        GError *error = nullptr;
                        nm_client_deactivate_connection_finish(NM_CLIENT(obj), r, &error);
                        report(error);
                    }, nullptr);
                return;
            }
        });
        button("Delete", [this] {
            auto entry = selected();
            if (!entry)
                return;
            g_object_ref(entry);
            if (QMessageBox::question(
                    this, "Delete profile", "Delete " + profiles.currentItem()->text(0) + "?",
                    QMessageBox::Yes | QMessageBox::No, QMessageBox::No) == QMessageBox::Yes)
                nm_remote_connection_delete_async(
                    entry, nullptr,
                    [](GObject *o, GAsyncResult *r, gpointer) {
                        GError *e = nullptr;
                        nm_remote_connection_delete_finish(NM_REMOTE_CONNECTION(o), r, &e);
                        report(e);
                    },
                    nullptr);
            g_object_unref(entry);
        });
        button("Refresh", [this] { refresh(); });
        connect(&profiles, &QTreeWidget::currentItemChanged, this, [this] {
            for (auto action : actions)
                action->setEnabled(selected() != nullptr);
        });
        for (auto signal : {"notify::connections", "notify::active-connections", "notify::devices"})
            g_signal_connect(client, signal, G_CALLBACK(+[](GObject *, GParamSpec *, gpointer p) {
                                 static_cast<Connections *>(p)->refresh();
                             }),
                             this);
        refresh();
    }
    ~Connections() { g_signal_handlers_disconnect_by_data(client, this); }
    NMRemoteConnection *selected() {
        auto item = profiles.currentItem();
        return item ? nm_client_get_connection_by_uuid(
                          client, item->data(0, Qt::UserRole).toString().toUtf8().constData())
                    : nullptr;
    }
    void refresh() {
        auto id = profiles.currentItem() ? profiles.currentItem()->data(0, Qt::UserRole) : QVariant();
        profiles.clear();
        QStringList managed, external;
        auto devices = nm_client_get_devices(client);
        for (unsigned i = 0; i < devices->len; ++i) {
            auto dev = NM_DEVICE(devices->pdata[i]);
            S name = S::fromUtf8(nm_device_get_iface(dev));
            if (name.isEmpty() || name == "lo")
                continue;
            auto connection = nm_device_get_active_connection(dev);
            if (connection)
                name += " (" + S::fromUtf8(nm_active_connection_get_id(connection)) + ")";
            (nm_device_get_managed(dev) ? managed : external).append(name);
        }
        QStringList summary;
        if (!managed.isEmpty())
            summary << "NetworkManager devices  ·  " + managed.join(", ");
        if (!external.isEmpty())
            summary << external.join(", ") + " — outside NetworkManager. Only NetworkManager profiles appear below.";
        if (summary.isEmpty())
            summary << "No network adapters detected. You can create profiles for later use.";
        adapters.setText(summary.join("\n"));
        auto all = nm_client_get_connections(client);
        for (unsigned i = 0; i < all->len; i++) {
            auto c = NM_CONNECTION(all->pdata[i]);
            auto general = nm_connection_get_setting_connection(c);
            auto item = new QTreeWidgetItem(&profiles,
                                            {S::fromUtf8(nm_connection_get_id(c)),
                                             S::fromUtf8(nm_connection_get_connection_type(c)),
                                             S::fromUtf8(nm_connection_get_interface_name(c)),
                                             nm_setting_connection_get_autoconnect(general) ? "Yes" : "No"});
            item->setData(0, Qt::UserRole, S::fromUtf8(nm_connection_get_uuid(c)));
            if (item->data(0, Qt::UserRole) == id)
                profiles.setCurrentItem(item);
            auto active = nm_client_get_active_connections(client);
            for (unsigned j = 0; j < active->len; j++)
                if (nm_active_connection_get_connection(NM_ACTIVE_CONNECTION(active->pdata[j])) ==
                    NM_REMOTE_CONNECTION(c))
                    item->setIcon(0, QIcon::fromTheme("emblem-default"));
        }
        if (!profiles.currentItem())
            profiles.setCurrentItem(profiles.topLevelItem(0));
        for (auto action : actions)
            action->setEnabled(selected() != nullptr);
    }
    static bool tunnel(NMConnection *c) {
        return nm_connection_is_type(c, "vpn") || nm_connection_is_type(c, "wireguard");
    }
    void nmcli(QStringList args) {
        auto process = new QProcess(this);
        connect(process, &QProcess::finished, this, [=](int code) {
            if (code) QMessageBox::warning(this, "VPN", S::fromUtf8(process->readAllStandardError()));
            process->deleteLater();
            refresh();
        });
        connect(process, &QProcess::errorOccurred, this, [=](auto e) {
            if (e == QProcess::FailedToStart) {
                QMessageBox::warning(this, "VPN", "Install nmcli to import or modify VPN profiles.");
                process->deleteLater();
            }
        });
        process->start("nmcli", args);
        process->closeWriteChannel();
    }
    void editTunnel(NMRemoteConnection *entry) {
        auto c = NM_CONNECTION(entry);
        S uuid = nm_connection_get_uuid(c);
        QDialog dialog(this);
        dialog.setWindowTitle("VPN preferences");
        QFormLayout form(&dialog);
        QLineEdit label(S::fromUtf8(nm_connection_get_id(c)));
        QCheckBox routes("Use only for routes on this VPN");
        auto v4 = nm_connection_get_setting_ip4_config(c);
        auto v6 = nm_connection_get_setting_ip6_config(c);
        routes.setTristate(true);
        bool a = v4 && nm_setting_ip_config_get_never_default(v4);
        bool b = v6 && nm_setting_ip_config_get_never_default(v6);
        routes.setCheckState(a != b ? Qt::PartiallyChecked : a ? Qt::Checked : Qt::Unchecked);
        form.addRow("Name", &label);
        form.addRow(&routes);
        QDialogButtonBox buttons(QDialogButtonBox::Save | QDialogButtonBox::Cancel);
        form.addRow(&buttons);
        connect(&buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
        connect(&buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
        if (!dialog.exec() || label.text().trimmed().isEmpty()) return;
        QStringList args{"connection", "modify", "uuid", uuid, "connection.id", label.text().trimmed()};
        if (routes.checkState() != Qt::PartiallyChecked) {
            S choice = routes.isChecked() ? "yes" : "no";
            args << "ipv4.never-default" << choice << "ipv6.never-default" << choice;
        }
        nmcli(args);
    }
    void edit(NMRemoteConnection *entry, bool wifi) {
        if (entry)
            g_object_ref(entry);
        Editor dlg(entry ? NM_CONNECTION(entry) : nullptr, wifi);
        if (dlg.exec()) {
            if (entry) {
                auto settings = nm_connection_to_dbus(dlg.copy, NM_CONNECTION_SERIALIZE_ALL);
                nm_remote_connection_update2(
                    entry, settings, NM_SETTINGS_UPDATE2_FLAG_TO_DISK, nullptr, nullptr,
                    [](GObject *o, GAsyncResult *r, gpointer data) {
                        GError *e = nullptr;
                        auto v = nm_remote_connection_update2_finish(NM_REMOTE_CONNECTION(o), r, &e);
                        if (v)
                            g_variant_unref(v);
                        report(e);
                        static_cast<Connections *>(data)->refresh();
                    },
                    this);
            } else
                nm_client_add_connection_async(
                    client, dlg.copy, true, nullptr,
                    [](GObject *o, GAsyncResult *r, gpointer) {
                        GError *e = nullptr;
                        auto c = nm_client_add_connection_finish(NM_CLIENT(o), r, &e);
                        if (c)
                            g_object_unref(c);
                        report(e);
                    },
                    nullptr);
        }
        if (entry)
            g_object_unref(entry);
    }
};
} // namespace
int main(int argc, char **argv) {
    ThemeEnvironment environment;
    QApplication app(argc, argv);
    environment.restore();
    if (app.arguments().contains("--check")) {
        Editor wired(nullptr, false), wifi(nullptr, true);
        wifi.ssid.setText("NeonBox test");
        wifi.password.setText("sample-password");
        wired.method.setCurrentIndex(2);
        wired.address.setText("192.0.2.2/24");
        if (!wired.apply().isEmpty() || !wifi.apply().isEmpty())
            return 1;
        wired.address.setText("invalid");
        return wired.apply().isEmpty();
    }
    GError *error = nullptr;
    auto client = nm_client_new(nullptr, &error);
    if (!client || !nm_client_get_nm_running(client)) {
        if (error)
            report(error);
        else
            QMessageBox::warning(nullptr, "Network", "NetworkManager is unavailable.");
        return 1;
    }
    {
        Connections dialog(client);
        dialog.exec();
    }
    g_object_unref(client);
    return 0;
}
