#include "mixer.h"
#include <pulse/pulseaudio.h>

namespace {
struct PulseMixer final : Mixer {
    pa_threaded_mainloop *loop = pa_threaded_mainloop_new();
    pa_context *context = nullptr;
    bool running = false;
    ~PulseMixer() override {
        if (running)
            pa_threaded_mainloop_stop(loop);
        if (context) {
            pa_context_disconnect(context);
            pa_context_unref(context);
        }
        if (loop)
            pa_threaded_mainloop_free(loop);
    }
    // Pulse callbacks run on the audio thread. Only immutable copies reach Qt.
    template<class F> void post(F fn) { QMetaObject::invokeMethod(this, fn, Qt::QueuedConnection); }
    static void release(pa_operation *op) {
        if (op)
            pa_operation_unref(op);
    }
    static void result(pa_context *ctx, int ok, void *p) {
        if (!ok) {
            auto self = static_cast<PulseMixer *>(p);
            QString reason = QString::fromUtf8(pa_strerror(pa_context_errno(ctx)));
            self->post([=] { self->error(reason); });
        }
    }
    static void server(pa_context *, const pa_server_info *info, void *p) {
        if (!info)
            return;
        auto self = static_cast<PulseMixer *>(p);
        auto output = QString::fromUtf8(info->default_sink_name);
        auto input = QString::fromUtf8(info->default_source_name);
        self->post([=] {
            self->defaults[Output] = output;
            self->defaults[Input] = input;
            self->connected = self->canChoose = true;
            self->changed();
        });
    }
    template<Kind kind, class Info> static void receive(pa_context *, const Info *info, int, void *p) {
        if (!info)
            return;
        Channel channel{kind, info->index, QString::fromUtf8(info->name), {}};
        bool writable = true;
        if constexpr (kind == Output || kind == Input) {
            channel.label = QString::fromUtf8(info->description);
        } else {
            writable = info->has_volume && info->volume_writable;
            channel.label = QString::fromUtf8(pa_proplist_gets(info->proplist, PA_PROP_APPLICATION_NAME));
            if (!channel.label.isEmpty() && !channel.name.isEmpty() && channel.label != channel.name)
                channel.label += " · " + channel.name;
        }
        if (channel.label.isEmpty())
            channel.label = channel.name;
        channel.muted = info->mute;
        channel.canMute = true;
        if (writable)
            for (int i = 0; i < info->volume.channels; ++i)
                channel.gains.append(float(info->volume.values[i]) / PA_VOLUME_NORM);
        auto self = static_cast<PulseMixer *>(p);
        self->post([=] { self->update(channel); });
    }
    static void event(pa_context *ctx, pa_subscription_event_type_t type, uint32_t id, void *p) {
        auto facility = type & PA_SUBSCRIPTION_EVENT_FACILITY_MASK;
        if (facility == PA_SUBSCRIPTION_EVENT_SERVER) {
            release(pa_context_get_server_info(ctx, server, p));
            return;
        }
        if ((type & PA_SUBSCRIPTION_EVENT_TYPE_MASK) == PA_SUBSCRIPTION_EVENT_REMOVE) {
            auto self = static_cast<PulseMixer *>(p);
            Kind kind = facility == PA_SUBSCRIPTION_EVENT_SINK ? Output
                      : facility == PA_SUBSCRIPTION_EVENT_SOURCE ? Input
                      : facility == PA_SUBSCRIPTION_EVENT_SINK_INPUT ? Playback : Recording;
            self->post([=] {
                self->channels.remove(Channel{kind, id}.key());
                self->changed();
            });
            return;
        }
        switch (facility) {
        case PA_SUBSCRIPTION_EVENT_SINK:
            release(pa_context_get_sink_info_by_index(ctx, id, receive<Output>, p)); break;
        case PA_SUBSCRIPTION_EVENT_SOURCE:
            release(pa_context_get_source_info_by_index(ctx, id, receive<Input>, p)); break;
        case PA_SUBSCRIPTION_EVENT_SINK_INPUT:
            release(pa_context_get_sink_input_info(ctx, id, receive<Playback>, p)); break;
        case PA_SUBSCRIPTION_EVENT_SOURCE_OUTPUT:
            release(pa_context_get_source_output_info(ctx, id, receive<Recording>, p)); break;
        }
    }
    static void state(pa_context *ctx, void *p) {
        auto self = static_cast<PulseMixer *>(p);
        auto status = pa_context_get_state(ctx);
        if (!PA_CONTEXT_IS_GOOD(status))
            self->post([=] { self->lost(); });
        if (status != PA_CONTEXT_READY)
            return;
        auto mask = pa_subscription_mask_t(PA_SUBSCRIPTION_MASK_SERVER | PA_SUBSCRIPTION_MASK_SINK |
            PA_SUBSCRIPTION_MASK_SOURCE | PA_SUBSCRIPTION_MASK_SINK_INPUT | PA_SUBSCRIPTION_MASK_SOURCE_OUTPUT);
        pa_context_set_subscribe_callback(ctx, event, p);
        release(pa_context_subscribe(ctx, mask, result, p));
        release(pa_context_get_server_info(ctx, server, p));
        release(pa_context_get_sink_info_list(ctx, receive<Output>, p));
        release(pa_context_get_source_info_list(ctx, receive<Input>, p));
        release(pa_context_get_sink_input_info_list(ctx, receive<Playback>, p));
        release(pa_context_get_source_output_info_list(ctx, receive<Recording>, p));
    }
    bool start() override {
        if (!loop || !(context = pa_context_new(pa_threaded_mainloop_get_api(loop), "NeonBox Mixer")))
            return false;
        pa_context_set_state_callback(context, state, this);
        if (pa_context_connect(context, nullptr, PA_CONTEXT_NOAUTOSPAWN, nullptr) < 0)
            return false;
        running = pa_threaded_mainloop_start(loop) == 0;
        return running;
    }
    template<class F> void command(F fn) {
        pa_threaded_mainloop_lock(loop);
        auto op = pa_context_get_state(context) == PA_CONTEXT_READY ? fn() : nullptr;
        release(op);
        pa_threaded_mainloop_unlock(loop);
        if (!op)
            error("PulseAudio could not apply the change.");
    }
    void volume(const Channel &channel, int percent) override {
        auto values = channel.scaled(percent);
        if (values.isEmpty() || values.size() > PA_CHANNELS_MAX)
            return;
        pa_cvolume v{};
        v.channels = values.size();
        for (int i = 0; i < values.size(); ++i)
            v.values[i] = qRound(values[i] * PA_VOLUME_NORM);
        command([&] {
            auto id = channel.id;
            switch (channel.kind) {
            case Output: return pa_context_set_sink_volume_by_index(context, id, &v, result, this);
            case Input: return pa_context_set_source_volume_by_index(context, id, &v, result, this);
            case Playback: return pa_context_set_sink_input_volume(context, id, &v, result, this);
            default: return pa_context_set_source_output_volume(context, id, &v, result, this);
            }
        });
    }
    void mute(const Channel &channel, bool value) override {
        command([&] {
            auto id = channel.id;
            switch (channel.kind) {
            case Output: return pa_context_set_sink_mute_by_index(context, id, value, result, this);
            case Input: return pa_context_set_source_mute_by_index(context, id, value, result, this);
            case Playback: return pa_context_set_sink_input_mute(context, id, value, result, this);
            default: return pa_context_set_source_output_mute(context, id, value, result, this);
            }
        });
    }
    void choose(const Channel &channel) override {
        auto name = channel.name.toUtf8();
        command([&] {
            return channel.kind == Output ? pa_context_set_default_sink(context, name.constData(), result, this)
                                          : pa_context_set_default_source(context, name.constData(), result, this);
        });
    }
};
} // namespace
std::unique_ptr<Mixer> pulseMixer() { return std::make_unique<PulseMixer>(); }
