#include "../common/themeenv.h"
#include <QtWidgets>
#include <QDBusConnection>
#define POLKIT_AGENT_I_KNOW_API_IS_SUBJECT_TO_CHANGE
#include <polkitagent/polkitagent.h>
#include <pwd.h>
#include <unistd.h>

struct Listener {
    PolkitAgentListener parent;
};
using ListenerClass = PolkitAgentListenerClass;
G_DEFINE_TYPE(Listener, listener, POLKIT_AGENT_TYPE_LISTENER)
static void listener_init(Listener *) {}

class Prompt : public QDialog {
  public:
    QComboBox users;
    QLabel status, prompt;
    QLineEdit answer;
    QDialogButtonBox buttons{QDialogButtonBox::Ok | QDialogButtonBox::Cancel};
    PolkitAgentSession *session = nullptr;
    GTask *job = nullptr;
    QByteArray token;
    QList<PolkitIdentity *> identities;
    Prompt(QString message, QString action) {
        setWindowTitle("NeonBox Authentication");
        setMinimumWidth(420);
        auto layout = new QVBoxLayout(this);
        for (auto text : {message, action}) {
            auto label = new QLabel(text);
            label->setTextFormat(Qt::PlainText);
            label->setWordWrap(true);
            layout->addWidget(label);
        }
        layout->addWidget(&users);
        for (auto label : {&status, &prompt}) {
            label->setTextFormat(Qt::PlainText);
            label->setWordWrap(true);
            layout->addWidget(label);
        }
        layout->addWidget(&answer);
        layout->addWidget(&buttons);
        answer.setEchoMode(QLineEdit::Password);
        answer.setEnabled(false);
        buttons.button(QDialogButtonBox::Ok)->setEnabled(false);
        connect(&buttons, &QDialogButtonBox::rejected, this, &Prompt::reject);
        connect(&buttons, &QDialogButtonBox::accepted, this, [this] {
            if (!session || !answer.isEnabled())
                return;
            auto reply = answer.text().toUtf8();
            answer.clear();
            answer.setEnabled(false);
            buttons.button(QDialogButtonBox::Ok)->setEnabled(false);
            polkit_agent_session_response(session, reply.constData());
            reply.fill(0);
        });
        connect(&users, &QComboBox::activated, this, [this] { begin(); });
    }
    void stop() {
        if (!session)
            return;
        g_signal_handlers_disconnect_by_data(session, this);
        polkit_agent_session_cancel(session);
        g_clear_object(&session);
    }
    void begin() {
        stop();
        answer.clear();
        answer.setEnabled(false);
        status.clear();
        session = polkit_agent_session_new(identities.at(users.currentIndex()), token.constData());
        g_signal_connect(session, "request",
                         G_CALLBACK(+[](PolkitAgentSession *, const char *label, gboolean echo, Prompt *p) {
                             p->prompt.setText(QString::fromUtf8(label));
                             p->answer.setEchoMode(echo ? QLineEdit::Normal : QLineEdit::Password);
                             p->answer.setEnabled(true);
                             p->answer.setFocus();
                             p->buttons.button(QDialogButtonBox::Ok)->setEnabled(true);
                         }),
                         this);
        for (auto event : {"show-info", "show-error"})
            g_signal_connect(session, event,
                             G_CALLBACK(+[](PolkitAgentSession *, const char *message, Prompt *p) {
                                 p->status.setText(QString::fromUtf8(message));
                             }),
                             this);
        g_signal_connect(session, "completed", G_CALLBACK(+[](PolkitAgentSession *, gboolean, Prompt *p) {
                             g_clear_object(&p->session);
                             p->finish(false);
                         }),
                         this);
        polkit_agent_session_initiate(session);
    }
    void reject() override { finish(true); }
    void finish(bool cancel) {
        if (!job)
            return;
        stop();
        answer.clear();
        hide();
        if (cancel)
            g_task_return_new_error(job, POLKIT_ERROR, POLKIT_ERROR_CANCELLED, "Authentication cancelled");
        else
            g_task_return_boolean(job, TRUE);
        g_clear_object(&job);
        deleteLater();
    }
    ~Prompt() {
        stop();
        for (auto id : identities)
            g_object_unref(id);
    }
};
static void listener_class_init(ListenerClass *c) {
    c->initiate_authentication = [](PolkitAgentListener *listener, const gchar *action, const gchar *message,
                                    const gchar *, PolkitDetails *, const gchar *cookie, GList *users,
                                    GCancellable *cancel, GAsyncReadyCallback done, gpointer data) {
        auto p = new Prompt(QString::fromUtf8(message), QString::fromUtf8(action));
        p->job = g_task_new(listener, cancel, done, data);
        p->token = cookie;
        for (auto item = users; item; item = item->next) {
            if (!POLKIT_IS_UNIX_USER(item->data))
                continue;
            auto id = POLKIT_IDENTITY(item->data);
            auto uid = polkit_unix_user_get_uid(POLKIT_UNIX_USER(id));
            auto pwd = getpwuid(uid);
            p->users.addItem(pwd ? QString::fromLocal8Bit(pwd->pw_name) : QString::number(uid));
            p->identities.append(POLKIT_IDENTITY(g_object_ref(id)));
            if (uid == getuid())
                p->users.setCurrentIndex(p->users.count() - 1);
        }
        if (p->identities.isEmpty()) {
            p->finish(true);
            return;
        }
        p->users.setEnabled(p->users.count() > 1);
        if (cancel) {
            auto timer = new QTimer(p);
            QObject::connect(timer, &QTimer::timeout, p, [p, cancel] {
                if (p->job && g_cancellable_is_cancelled(cancel))
                    p->reject();
            });
            timer->start(100);
        }
        p->show();
        p->begin();
    };
    c->initiate_authentication_finish = [](PolkitAgentListener *, GAsyncResult *result, GError **error) {
        return g_task_propagate_boolean(G_TASK(result), error);
    };
}
int main(int argc, char **argv) {
    ThemeEnvironment environment;
    QApplication app(argc, argv);
    environment.restore();
    app.setQuitOnLastWindowClosed(false);
    if (app.arguments().contains("--check")) {
        Prompt p("Test", "org.neonbox.test");
        return p.answer.echoMode() != QLineEdit::Password;
    }
    GError *error = nullptr;
    auto subject = polkit_unix_session_new_for_process_sync(getpid(), nullptr, &error);
    auto agent = POLKIT_AGENT_LISTENER(g_object_new(listener_get_type(), nullptr));
    auto handle = subject ? polkit_agent_listener_register(agent, POLKIT_AGENT_REGISTER_FLAGS_NONE, subject,
                                                           nullptr, nullptr, &error)
                          : nullptr;
    if (!handle) {
        qWarning() << (error ? error->message : "No Polkit session available");
        g_clear_error(&error);
        g_object_unref(agent);
        if (subject)
            g_object_unref(subject);
        return 1;
    }
    QDBusConnection::sessionBus().registerService("org.neonlightning.NeonBox.Authentication");
    int result = app.exec();
    polkit_agent_listener_unregister(handle);
    g_object_unref(agent);
    g_object_unref(subject);
    return result;
}
