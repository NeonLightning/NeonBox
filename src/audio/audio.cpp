#include <QtCore>
#include <pulse/pulseaudio.h>

// Keep libpulse in a separate process so a missing or wedged server cannot block the shell.
struct Audio {
    pa_mainloop *loop = pa_mainloop_new();
    pa_context *context = pa_context_new(pa_mainloop_get_api(loop), "NeonBox");
    QStringList args;
    QString sink, source;
    QJsonArray sinks;
    pa_cvolume volume{};
    uint32_t index = PA_INVALID_INDEX;
    bool muted = false, success = false;
    ~Audio() {
        pa_context_disconnect(context);
        pa_context_unref(context);
        pa_mainloop_free(loop);
    }
    bool wait(pa_operation *op) {
        if (!op)
            return false;
        while (pa_operation_get_state(op) == PA_OPERATION_RUNNING) {
            if (pa_mainloop_iterate(loop, 1, nullptr) < 0)
                break;
        }
        bool ok = pa_operation_get_state(op) == PA_OPERATION_DONE;
        pa_operation_unref(op);
        return ok;
    }
    static void result(pa_context *, int ok, void *data) { static_cast<Audio *>(data)->success = ok; }
    static void onSink(pa_context *, const pa_sink_info *info, int, void *data) {
        if (!info)
            return;
        auto self = static_cast<Audio *>(data);
        self->sinks.append(QJsonObject{
            {"name", info->name},
            {"description", info->description},
            {"mute", bool(info->mute)},
            {"volume",
             QJsonObject{{"average", QJsonObject{{"value", int(pa_cvolume_avg(&info->volume))}}}}}});
        if (self->sink == info->name) {
            self->index = info->index;
            self->volume = info->volume;
            self->muted = info->mute;
        }
    }
    int run() {
        if (pa_context_connect(context, nullptr, PA_CONTEXT_NOAUTOSPAWN, nullptr) < 0)
            return 1;
        while (pa_context_get_state(context) != PA_CONTEXT_READY) {
            if (!PA_CONTEXT_IS_GOOD(pa_context_get_state(context)) ||
                pa_mainloop_iterate(loop, 1, nullptr) < 0)
                return 1;
        }
        QString op = args.value(0);
        if (op == "subscribe") {
            pa_context_set_subscribe_callback(
                context,
                [](pa_context *, pa_subscription_event_type_t, uint32_t, void *) {
                    puts("change on sink event");
                    fflush(stdout);
                },
                this);
            if (!wait(pa_context_subscribe(context,
                                           pa_subscription_mask_t(PA_SUBSCRIPTION_MASK_SINK |
                                                                  PA_SUBSCRIPTION_MASK_SERVER |
                                                                  PA_SUBSCRIPTION_MASK_CARD),
                                           result, this)) ||
                !success)
                return 1;
            puts("change on server ready");
            fflush(stdout);
            while (pa_context_get_state(context) == PA_CONTEXT_READY &&
                   pa_mainloop_iterate(loop, 1, nullptr) >= 0) {
            }
            return 1;
        }
        if (op == "set-default-sink")
            return !(wait(pa_context_set_default_sink(context, args.value(1).toUtf8().constData(), result,
                                                      this)) &&
                     success);
        if (!wait(pa_context_get_server_info(
                context,
                [](pa_context *, const pa_server_info *s, void *p) {
                    if (s) {
                        auto self = static_cast<Audio *>(p);
                        self->sink = QString::fromUtf8(s->default_sink_name);
                        self->source = QString::fromUtf8(s->default_source_name);
                    }
                },
                this)))
            return 1;
        if (op == "get-default-sink") {
            puts(sink.toUtf8());
            return sink.isEmpty();
        }
        if (op == "-f") {
            if (!wait(pa_context_get_sink_info_list(context, onSink, this)))
                return 1;
            puts(QJsonDocument(sinks).toJson(QJsonDocument::Compact));
            return 0;
        }
        bool mic = op.contains("source");
        if (mic) {
            if (source.isEmpty() || !wait(pa_context_get_source_info_by_name(
                                        context, source.toUtf8().constData(),
                                        [](pa_context *, const pa_source_info *info, int, void *p) {
                                            if (info) {
                                                auto self = static_cast<Audio *>(p);
                                                self->muted = info->mute;
                                                self->index = info->index;
                                            }
                                        },
                                        this)))
                return 1;
        } else if (sink.isEmpty() ||
                   !wait(pa_context_get_sink_info_by_name(context, sink.toUtf8().constData(), onSink, this)))
            return 1;
        if (index == PA_INVALID_INDEX)
            return 1;
        if (op == "get-sink-volume") {
            printf("%d%%\n", qRound(pa_cvolume_avg(&volume) * 100. / PA_VOLUME_NORM));
            return 0;
        }
        if (op == "get-sink-mute" || op == "get-source-mute") {
            puts(muted ? "yes" : "no");
            return 0;
        }
        if (op == "set-sink-mute" || op == "set-source-mute")
            return !(wait(mic ? pa_context_set_source_mute_by_index(context, index, !muted, result, this)
                              : pa_context_set_sink_mute_by_index(context, index, !muted, result, this)) &&
                     success);
        if (op == "set-sink-volume") {
            bool ok = false;
            int level = args.value(2).chopped(1).toInt(&ok);
            if (!ok || level < 0 || level > 100)
                return 2;
            pa_cvolume_scale(&volume, qRound(PA_VOLUME_NORM * level / 100.));
            return !(wait(pa_context_set_sink_volume_by_index(context, index, &volume, result, this)) &&
                     success);
        }
        return 2;
    }
};
int main(int argc, char **argv) {
    QCoreApplication app(argc, argv);
    Audio audio;
    audio.args = app.arguments().mid(1);
    return audio.run();
}
