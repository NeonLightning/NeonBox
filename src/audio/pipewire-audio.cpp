#include "mixer.h"

// Use the same native PipeWire nodes and metadata as the mixer. Keep the
// helper protocol stable for the tray, volume keys and remote controls.
int main(int argc, char **argv) {
    QCoreApplication app(argc, argv);
    auto args = app.arguments().mid(1);
    QString op = args.value(0);
    bool subscribe = op == "subscribe";
    auto mixer = pipewireMixer();
    QTextStream out(stdout);
    QTimer settle;
    settle.setSingleShot(true);
    mixer->changed = [&] { settle.start(45); };
    mixer->lost = [] { QCoreApplication::exit(1); };
    mixer->error = [](const QString &error) { qWarning() << error; };
    bool sent = false;
    QObject::connect(&settle, &QTimer::timeout, [&] {
        if (subscribe) {
            out << "change on sink event" << Qt::endl;
            return;
        }
        if (sent || !mixer->connected) return;
        auto kind = op.contains("source") ? Input : Output;
        auto target = op == "set-default-sink" ? args.value(1) : mixer->defaults[kind];
        const Channel *current = nullptr;
        QJsonArray sinks;
        for (auto it = mixer->channels.cbegin(); it != mixer->channels.cend(); ++it) {
            const auto &ch = it.value();
            if (ch.kind == kind && (ch.name == target || (!current && target.isEmpty()))) current = &ch;
            if (ch.kind != Output) continue;
            QJsonObject volume{{"mono", QJsonObject{{"value", qRound(ch.peak() * 65536)}}}};
            sinks.append(QJsonObject{{"name", ch.name}, {"description", ch.label}, {"mute", ch.muted},
                                     {"volume", volume}});
        }
        if (args == QStringList{"-f", "json", "list", "sinks"}) {
            out << QJsonDocument(sinks).toJson(QJsonDocument::Compact) << Qt::endl;
            return app.exit(0);
        }
        if (!current) return;
        auto &ch = *current;
        if (op == "get-default-sink") out << ch.name << Qt::endl;
        else if (op == "get-sink-volume") out << qRound(ch.peak() * 100) << "%" << Qt::endl;
        else if (op == "get-sink-mute" || op == "get-source-mute")
            out << (ch.muted ? "yes" : "no") << Qt::endl;
        else {
            sent = true;
            if (op == "set-default-sink" && mixer->canChoose) mixer->choose(ch);
            else if (op == "set-sink-volume" && !ch.gains.isEmpty()) {
                auto value = args.value(2);
                bool ok = false;
                int level = value.chopped(1).toInt(&ok);
                if (!ok || !value.endsWith('%') || level < 0 || level > 100) return app.exit(2);
                mixer->volume(ch, level);
            } else if ((op == "set-sink-mute" || op == "set-source-mute") &&
                       args.value(2) == "toggle" && ch.canMute) mixer->mute(ch, !ch.muted);
            else return app.exit(2);
            QTimer::singleShot(100, &app, &QCoreApplication::quit);
            return;
        }
        app.exit(0);
    });
    if (!mixer->start()) return 1;
    if (!subscribe) QTimer::singleShot(1800, &app, [&] { app.exit(1); });
    return app.exec();
}
