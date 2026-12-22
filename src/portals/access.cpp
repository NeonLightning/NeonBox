#include <QtDBus>
#include <QtWidgets>
#include "../common/nb.h"

void linkPortalWindow(QDialog *, QString, QString);
bool requestPortalToken(QDialog *);
namespace {
const QString broker = "org.freedesktop.portal.Desktop";
bool authorized(const QString &caller) {
    auto bus = QDBusConnection::sessionBus().interface();
    return bus && !caller.isEmpty() && bus->serviceOwner(broker).value() == caller;
}
class AccessRequest : public QObject, protected QDBusContext {
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.freedesktop.impl.portal.Request")
  public:
    QDialog *dialog = nullptr;
  public Q_SLOTS:
    void Close() {
        if (calledFromDBus() && authorized(message().service()))
            dialog->reject();
    }
};
class Access : public QObject, protected QDBusContext {
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.freedesktop.impl.portal.Access")
    bool busy = false;
  public:
    bool trusted() const { return calledFromDBus() && authorized(message().service()); }
    bool begin(const QDBusObjectPath &handle, QDialog *dialog, const QString &parentId, const QVariantMap &options,
               std::function<QVariantMap()> result) {
        if (!trusted() || !handle.path().startsWith("/org/freedesktop/portal/desktop/request/"))
            return false;
        auto bus = QDBusConnection::sessionBus();
        auto request = new AccessRequest;
        request->dialog = dialog;
        if (!bus.registerObject(handle.path(), request, QDBusConnection::ExportAllSlots)) {
            delete request;
            return false;
        }
        request->setParent(dialog);
        const auto call = message();
        setDelayedReply(true);
        auto watcher = new QDBusServiceWatcher(broker, bus, QDBusServiceWatcher::WatchForOwnerChange, dialog);
        connect(watcher, &QDBusServiceWatcher::serviceOwnerChanged, dialog, &QDialog::reject);
        connect(dialog, &QDialog::finished, request, [=](int code) mutable {
            bus.unregisterObject(handle.path());
            bool ok = code == QDialog::Accepted && authorized(call.service());
            auto values = ok ? result() : QVariantMap{};
            uint status = ok ? (values.isEmpty() ? 2u : 0u) : 1u;
            bus.send(call.createReply(QVariantList{status, values}));
            dialog->deleteLater();
        });
        dialog->setModal(options.value("modal", true).toBool());
        dialog->show();
        linkPortalWindow(dialog, parentId, options.value("activation_token").toString());
        return true;
    }
  public Q_SLOTS:
    uint AccessDialog(const QDBusObjectPath &handle, const QString &app, const QString &parentId,
                      const QString &title, const QString &subtitle, const QString &body,
                      const QVariantMap &options, QVariantMap &results) {
        results.clear();
        if (!calledFromDBus() || !authorized(message().service()) || busy ||
            !handle.path().startsWith("/org/freedesktop/portal/desktop/request/"))
            return 2;
        // A choice can change the scope of consent. Decline requests we cannot fully represent.
        if (options.contains("choices") || title.trimmed().isEmpty())
            return 2;
        QScopedValueRollback<bool> guard(busy, true);
        AccessRequest request;
        auto bus = QDBusConnection::sessionBus();
        if (!bus.registerObject(handle.path(), &request, QDBusConnection::ExportAllSlots))
            return 2;
        QMessageBox box;
        request.dialog = &box;
        box.setWindowTitle("NeonBox Permissions");
        box.setIcon(QMessageBox::Question);
        box.setTextFormat(Qt::PlainText);
        box.setText(title);
        QStringList details;
        if (!app.isEmpty())
            details << app;
        if (!subtitle.isEmpty())
            details << subtitle;
        if (!body.isEmpty())
            details << body;
        box.setInformativeText(details.join("\n\n"));
        auto deny = box.addButton("Deny", QMessageBox::RejectRole);
        auto allow = box.addButton("Allow", QMessageBox::AcceptRole);
        box.setEscapeButton(deny);
        box.setDefaultButton(deny);
        QDBusServiceWatcher watcher(broker, bus, QDBusServiceWatcher::WatchForOwnerChange);
        connect(&watcher, &QDBusServiceWatcher::serviceOwnerChanged, &box, &QDialog::reject);
        QTimer::singleShot(60000, &box, &QDialog::reject);
        box.show();
        linkPortalWindow(&box, parentId, {});
        box.exec();
        bus.unregisterObject(handle.path());
        return box.clickedButton() == allow ? 0 : 1;
    }
};
#include "choosers.inc"
class FilePortal : public QDBusAbstractAdaptor {
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.freedesktop.impl.portal.FileChooser")
  public:
    explicit FilePortal(Access *owner) : QDBusAbstractAdaptor(owner) {}
  public Q_SLOTS:
    uint OpenFile(const QDBusObjectPath &path, const QString &app, const QString &parentId, const QString &title,
                  const QVariantMap &options, QVariantMap &) {
        return files(static_cast<Access *>(parent()), path, app, parentId, title, options, Open);
    }
    uint SaveFile(const QDBusObjectPath &path, const QString &app, const QString &parentId, const QString &title,
                  const QVariantMap &options, QVariantMap &) {
        return files(static_cast<Access *>(parent()), path, app, parentId, title, options, Save);
    }
    uint SaveFiles(const QDBusObjectPath &path, const QString &app, const QString &parentId, const QString &title,
                   const QVariantMap &options, QVariantMap &) {
        return files(static_cast<Access *>(parent()), path, app, parentId, title, options, Batch);
    }
};
class AppPortal : public QDBusAbstractAdaptor {
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.freedesktop.impl.portal.AppChooser")
    QHash<QString, QPointer<AppPicker>> pending;
  public:
    explicit AppPortal(Access *owner) : QDBusAbstractAdaptor(owner) {}
  public Q_SLOTS:
    uint ChooseApplication(const QDBusObjectPath &path, const QString &app, const QString &parentId,
                           const QStringList &ids, const QVariantMap &options, QVariantMap &) {
        auto owner = static_cast<Access *>(parent());
        if (!owner->trusted())
            return 2;
        auto picker = new AppPicker(app, ids, options);
        if (!owner->begin(path, picker, parentId, options, [picker] { return picker->resultMap(); })) {
            delete picker;
            return 2;
        }
        pending.insert(path.path(), picker);
        connect(picker, &QDialog::finished, this, [this, path] { pending.remove(path.path()); });
        return 0;
    }
    void UpdateChoices(const QDBusObjectPath &path, const QStringList &ids) {
        if (static_cast<Access *>(parent())->trusted())
            if (auto picker = pending.value(path.path()))
                picker->populate(ids);
    }
};
} // namespace
int accessPortal() {
    qApp->setQuitOnLastWindowClosed(false);
    auto bus = QDBusConnection::sessionBus();
    qDBusRegisterMetaType<FilterRule>();
    qDBusRegisterMetaType<FilterRules>();
    qDBusRegisterMetaType<FileFilter>();
    qDBusRegisterMetaType<ChoicePair>();
    qDBusRegisterMetaType<ChoicePairs>();
    Access access;
    new FilePortal(&access);
    new AppPortal(&access);
    if (!bus.registerObject("/org/freedesktop/portal/desktop", &access, QDBusConnection::ExportAllSlots | QDBusConnection::ExportAdaptors) ||
        !bus.registerService("org.freedesktop.impl.portal.desktop.neonbox"))
        return 1;
    return qApp->exec();
}
#include "access.moc"
