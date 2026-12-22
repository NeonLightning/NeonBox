#include "mixer.h"
#include <pipewire/pipewire.h>
#include <pipewire/extensions/metadata.h>
#include <spa/param/props.h>
#include <spa/pod/builder.h>
#include <spa/pod/iter.h>
#include <cmath>
#include <map>

namespace {
QString field(const spa_dict *dict, const char *name) {
    return dict ? QString::fromUtf8(spa_dict_lookup(dict, name)) : QString();
}
struct PipeMixer final : Mixer {
    struct Node {
        PipeMixer *backend = nullptr;
        Channel channel{};
        pw_node *proxy = nullptr;
        spa_hook listener{};
        bool scalar = false;
        ~Node() {
            if (proxy)
                pw_proxy_destroy(reinterpret_cast<pw_proxy *>(proxy));
        }
    };
    std::map<uint32_t, Node> nodes;
    pw_main_loop *mainLoop = nullptr;
    pw_loop *loop = nullptr;
    pw_context *context = nullptr;
    pw_core *core = nullptr;
    pw_registry *registry = nullptr;
    pw_metadata *metadata = nullptr;
    uint32_t metadataId = SPA_ID_INVALID;
    spa_hook coreHook{}, registryHook{}, metaHook{};
    QSocketNotifier *notifier = nullptr;
    pw_core_events coreEvents{};
    pw_registry_events registryEvents{};
    pw_metadata_events metaEvents{};
    pw_node_events nodeEvents{};

    ~PipeMixer() override {
        delete notifier;
        nodes.clear();
        if (metadata)
            pw_proxy_destroy(reinterpret_cast<pw_proxy *>(metadata));
        if (registry)
            pw_proxy_destroy(reinterpret_cast<pw_proxy *>(registry));
        if (core)
            pw_core_disconnect(core);
        if (context)
            pw_context_destroy(context);
        if (loop)
            pw_loop_leave(loop);
        if (mainLoop)
            pw_main_loop_destroy(mainLoop);
    }
    void bind(uint32_t id, const char *type, uint32_t version, const spa_dict *props) {
        if (!strcmp(type, PW_TYPE_INTERFACE_Metadata) && !metadata &&
            field(props, "metadata.name") == "default") {
            metadata = static_cast<pw_metadata *>(pw_registry_bind(
                registry, id, type, std::min(version, uint32_t(PW_VERSION_METADATA)), 0));
            if (metadata) {
                metadataId = id;
                pw_metadata_add_listener(metadata, &metaHook, &metaEvents, this);
                canChoose = true;
                changed();
            }
            return;
        }
        if (strcmp(type, PW_TYPE_INTERFACE_Node))
            return;
        const auto media = field(props, "media.class");
        Kind kind;
        if (media == "Audio/Sink")
            kind = Output;
        else if (media == "Audio/Source" || media == "Audio/Source/Virtual")
            kind = Input;
        else if (media == "Stream/Output/Audio")
            kind = Playback;
        else if (media == "Stream/Input/Audio")
            kind = Recording;
        else
            return;
        auto &node = nodes[id];
        node.backend = this;
        node.channel.kind = kind;
        node.channel.id = id;
        node.channel.name = field(props, "node.name");
        node.channel.label = field(props, "node.description");
        if (node.channel.label.isEmpty())
            node.channel.label = node.channel.name;
        node.proxy = static_cast<pw_node *>(pw_registry_bind(
            registry, id, type, std::min(version, uint32_t(PW_VERSION_NODE)), 0));
        if (!node.proxy) {
            nodes.erase(id);
            return;
        }
        pw_node_add_listener(node.proxy, &node.listener, &nodeEvents, &node);
        uint32_t params[] = {SPA_PARAM_Props};
        pw_node_subscribe_params(node.proxy, params, 1);
        update(node.channel);
    }
    void remove(uint32_t id) {
        if (metadata && metadataId == id) {
            pw_proxy_destroy(reinterpret_cast<pw_proxy *>(metadata));
            metadata = nullptr;
            canChoose = false;
            defaults[0].clear();
            defaults[1].clear();
            changed();
        }
        auto it = nodes.find(id);
        if (it != nodes.end()) {
            channels.remove(it->second.channel.key());
            nodes.erase(it);
            changed();
        }
    }
    static void params(void *data, int, uint32_t param, uint32_t, uint32_t, const spa_pod *pod) {
        if (param != SPA_PARAM_Props || !pod)
            return;
        auto &node = *static_cast<Node *>(data);
        auto &channel = node.channel;
        const auto mute = spa_pod_find_prop(pod, nullptr, SPA_PROP_mute);
        if (mute && spa_pod_get_bool(&mute->value, &channel.muted) == 0)
            channel.canMute = true;
        float levels[64]{};
        auto array = spa_pod_find_prop(pod, nullptr, SPA_PROP_channelVolumes);
        int count = array ? spa_pod_copy_array(&array->value, SPA_TYPE_Float, levels, 64) : 0;
        // Adapters can publish several Props objects. Prefer the mixer
        // channels over a separate scalar gain on the underlying source.
        if (count > 0) {
            node.scalar = false;
        } else if (channel.gains.isEmpty() || node.scalar) {
            node.scalar = true;
            auto scalar = spa_pod_find_prop(pod, nullptr, SPA_PROP_volume);
            count = scalar && spa_pod_get_float(&scalar->value, levels) == 0 ? 1 : 0;
        }
        if (count > 0)
            channel.gains.clear();
        for (int i = 0; i < count; ++i)
            channel.gains.append(std::cbrt(std::max(0.f, levels[i])));
        node.backend->update(channel);
    }
    bool start() override {
        static const bool initialized = [] {
            const auto base = QCoreApplication::applicationDirPath() + "/..";
            if (QFile::exists(base + "/share/pipewire/client.conf")) {
                qputenv("PIPEWIRE_MODULE_DIR", QFile::encodeName(base + "/lib/pipewire-0.3"));
                qputenv("SPA_PLUGIN_DIR", QFile::encodeName(base + "/lib/spa-0.2"));
                qputenv("PIPEWIRE_CONFIG_DIR", QFile::encodeName(base + "/share/pipewire"));
            }
            pw_init(nullptr, nullptr);
            return true;
        }();
        Q_UNUSED(initialized);
        mainLoop = pw_main_loop_new(nullptr);
        if (!mainLoop)
            return false;
        loop = pw_main_loop_get_loop(mainLoop);
        pw_loop_enter(loop);
        context = pw_context_new(loop, nullptr, 0);
        if (!context || !(core = pw_context_connect(context, nullptr, 0)))
            return false;
        coreEvents.version = PW_VERSION_CORE_EVENTS;
        coreEvents.info = [](void *p, const pw_core_info *) {
            auto self = static_cast<PipeMixer *>(p);
            self->connected = true;
            self->changed();
        };
        coreEvents.error = [](void *p, uint32_t id, int, int code, const char *message) {
            auto self = static_cast<PipeMixer *>(p);
            if (id == PW_ID_CORE || code == -EPIPE)
                self->lost();
            else
                self->error(QString::fromUtf8(message));
        };
        pw_core_add_listener(core, &coreHook, &coreEvents, this);
        registry = pw_core_get_registry(core, PW_VERSION_REGISTRY, 0);
        if (!registry)
            return false;
        nodeEvents.version = PW_VERSION_NODE_EVENTS;
        nodeEvents.param = params;
        nodeEvents.info = [](void *data, const pw_node_info *info) {
            auto &node = *static_cast<Node *>(data);
            if (!info->props)
                return;
            auto label = field(info->props, "application.name");
            if (label.isEmpty())
                label = field(info->props, "node.description");
            if (!label.isEmpty())
                node.channel.label = label;
            auto track = field(info->props, "media.name");
            if (node.channel.kind >= Playback && !track.isEmpty() && !node.channel.label.contains(track))
                node.channel.label += " · " + track;
            node.backend->update(node.channel);
        };
        metaEvents.version = PW_VERSION_METADATA_EVENTS;
        metaEvents.property = [](void *data, uint32_t subject, const char *key, const char *, const char *value) {
            if (subject != PW_ID_CORE)
                return 0;
            auto self = static_cast<PipeMixer *>(data);
            for (auto kind : {Output, Input}) {
                if (key && strcmp(key, kind == Output ? "default.audio.sink" : "default.audio.source"))
                    continue;
                self->defaults[kind] = value ? QJsonDocument::fromJson(value).object()["name"].toString() : QString();
                self->changed();
            }
            return 0;
        };
        registryEvents.version = PW_VERSION_REGISTRY_EVENTS;
        registryEvents.global = [](void *p, uint32_t id, uint32_t, const char *type, uint32_t v,
                                   const spa_dict *props) { static_cast<PipeMixer *>(p)->bind(id, type, v, props); };
        registryEvents.global_remove = [](void *p, uint32_t id) { static_cast<PipeMixer *>(p)->remove(id); };
        pw_registry_add_listener(registry, &registryHook, &registryEvents, this);
        notifier = new QSocketNotifier(pw_loop_get_fd(loop), QSocketNotifier::Read);
        connect(notifier, &QSocketNotifier::activated, this, [this] {
            int rc = pw_loop_iterate(loop, 0);
            if (rc < 0 && rc != -EINTR)
                lost();
        });
        flush();
        return true;
    }
    // Flush requests issued by Qt even when no incoming event wakes the loop.
    void flush() {
        QTimer::singleShot(0, this, [this] { pw_loop_iterate(loop, 0); });
    }
    void write(Node &node, const spa_pod *props) {
        if (!props || pw_node_set_param(node.proxy, SPA_PARAM_Props, 0, props) < 0)
            error("PipeWire rejected the audio setting.");
        flush();
    }
    void volume(const Channel &channel, int level) override {
        auto &node = nodes.at(channel.id);
        auto gains = channel.scaled(level);
        if (gains.isEmpty())
            return;
        for (auto &gain : gains)
            gain = gain * gain * gain;
        uint8_t bytes[1024];
        spa_pod_builder builder = SPA_POD_BUILDER_INIT(bytes, sizeof(bytes));
        auto pod = node.scalar
            ? spa_pod_builder_add_object(&builder, SPA_TYPE_OBJECT_Props, SPA_PARAM_Props,
                                         SPA_PROP_volume, SPA_POD_Float(gains.first()))
            : spa_pod_builder_add_object(&builder, SPA_TYPE_OBJECT_Props, SPA_PARAM_Props,
                                         SPA_PROP_channelVolumes,
                                         SPA_POD_Array(sizeof(float), SPA_TYPE_Float, gains.size(), gains.data()));
        write(node, static_cast<spa_pod *>(pod));
    }
    void mute(const Channel &channel, bool muted) override {
        uint8_t bytes[128];
        spa_pod_builder builder = SPA_POD_BUILDER_INIT(bytes, sizeof(bytes));
        auto pod = spa_pod_builder_add_object(&builder, SPA_TYPE_OBJECT_Props, SPA_PARAM_Props,
                                              SPA_PROP_mute, SPA_POD_Bool(muted));
        write(nodes.at(channel.id), static_cast<spa_pod *>(pod));
    }
    void choose(const Channel &channel) override {
        if (!metadata || channel.kind >= Playback)
            return;
        auto data = QJsonDocument(QJsonObject{{"name", channel.name}}).toJson(QJsonDocument::Compact);
        const char *key = channel.kind == Output ? "default.configured.audio.sink" : "default.configured.audio.source";
        if (pw_metadata_set_property(metadata, PW_ID_CORE, key, "Spa:String:JSON", data.constData()) < 0)
            error("Could not change the PipeWire default.");
        flush();
    }
};
} // namespace
std::unique_ptr<Mixer> pipewireMixer() { return std::make_unique<PipeMixer>(); }
