#pragma once
#include "../common/nb.h"

// Register only for Pair() initiated by this client. Never claim the default agent.
class BluezAgent : public QObject, public QDBusContext {
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.bluez.Agent1")
    QPointer<QDialog> prompt;
    QWidget *page;
    QLabel *notice;
    bool fromBluez() const {
        auto bus = QDBusConnection::systemBus();
        return calledFromDBus() && bus.interface() && !owner.isEmpty() && message().service() == owner;
    }
    bool acceptRequest(const QDBusObjectPath &path) {
        if (fromBluez() && !device.isEmpty() && device == path.path() && !prompt)
            return true;
        sendErrorReply("org.bluez.Error.Rejected", "No matching pairing request");
        return false;
    }
    void ask(const QDBusObjectPath &path, QString text, bool input = false, bool number = false) {
        if (!acceptRequest(path))
            return;
        setDelayedReply(true);
        auto request = message();
        if (input) {
            auto box = new QInputDialog(page);
            box->setWindowTitle("Bluetooth pairing");
            box->setLabelText(text);
            auto field = box->findChild<QLineEdit *>();
            if (field) {
                field->setMaxLength(number ? 6 : 16);
                if (number)
                    field->setValidator(
                        new QRegularExpressionValidator(QRegularExpression("[0-9]{1,6}"), field));
            }
            prompt = box;
        } else {
            auto box = new QMessageBox(QMessageBox::Question, "Bluetooth pairing", text,
                                       QMessageBox::Yes | QMessageBox::No, page);
            box->setTextFormat(Qt::PlainText);
            box->setDefaultButton(QMessageBox::No);
            prompt = box;
        }
        prompt->setAttribute(Qt::WA_DeleteOnClose);
        connect(prompt, &QDialog::finished, this, [this, request, input, number](int result) {
            QVariantList args;
            bool ok = result == (input ? int(QDialog::Accepted) : int(QMessageBox::Yes));
            if (ok && input) {
                auto code = static_cast<QInputDialog *>(prompt.data())->textValue();
                ok = !code.isEmpty() && code.size() <= 16;
                if (number)
                    ok = QRegularExpression("^[0-9]{1,6}$").match(code).hasMatch();
                args << (number ? QVariant(code.toUInt()) : QVariant(code));
            }
            prompt = nullptr;
            QDBusConnection::systemBus().send(
                ok ? request.createReply(args)
                   : request.createErrorReply("org.bluez.Error.Rejected", "Pairing declined"));
        });
        prompt->open();
    }
    QString digits(uint passkey) { return QString("%1").arg(passkey, 6, 10, QChar('0')); }

  public:
    QString owner, device, label;
    BluezAgent(QWidget *parent, QLabel *status) : page(parent), notice(status) {}
    void clear() {
        if (prompt)
            prompt->reject();
        device.clear();
        label.clear();
    }
  public Q_SLOTS:
    void Release() {
        if (fromBluez()) {
            clear();
            owner.clear();
        }
    }
    void Cancel() {
        if (fromBluez()) {
            clear();
            notice->setText("Pairing canceled.");
        }
    }
    QString RequestPinCode(QDBusObjectPath path) {
        ask(path, "Enter the PIN shown on the device.", true);
        return {};
    }
    uint RequestPasskey(QDBusObjectPath path) {
        ask(path, "Enter the six-digit passkey shown on the device.", true, true);
        return 0;
    }
    void DisplayPinCode(QDBusObjectPath path, QString pin) {
        if (acceptRequest(path))
            notice->setText("Enter " + pin + " on " + label);
    }
    void DisplayPasskey(QDBusObjectPath path, uint passkey, ushort entered) {
        if (acceptRequest(path))
            notice->setText("Enter " + digits(passkey) + " on " + label + " · " + QString::number(entered) +
                            " digits entered");
    }
    void RequestConfirmation(QDBusObjectPath path, uint passkey) {
        ask(path, "Does " + label + " show the code " + digits(passkey) + "?");
    }
    void RequestAuthorization(QDBusObjectPath path) { ask(path, "Allow pairing with " + label + "?"); }
    void AuthorizeService(QDBusObjectPath path, QString uuid) {
        ask(path, "Allow " + label + " to use Bluetooth service " + uuid + "?");
    }
};
