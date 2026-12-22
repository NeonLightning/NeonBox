#pragma once
#include <QtCore>
#include <algorithm>
#include <memory>

enum Kind { Output, Input, Playback, Recording };
struct Channel {
    Kind kind;
    quint32 id;
    QString name, label;
    QVector<float> gains;
    bool muted = false, canMute = false;
    QString key() const { return QString::number(kind) + "/" + QString::number(id); }
    float peak() const { return gains.isEmpty() ? 0.f : *std::max_element(gains.begin(), gains.end()); }
    // Preserve relative channel balance when moving a single volume fader.
    QVector<float> scaled(int percent) const {
        auto result = gains;
        float previous = peak(), next = qBound(0, percent, 100) / 100.f;
        for (auto &gain : result)
            gain = previous > 0 ? gain * next / previous : next;
        return result;
    }
};

struct Mixer : QObject {
    QMap<QString, Channel> channels;
    QString defaults[2];
    bool connected = false, canChoose = false;
    std::function<void()> changed, lost;
    std::function<void(QString)> error;
    virtual bool start() = 0;
    virtual void volume(const Channel &, int) = 0;
    virtual void mute(const Channel &, bool) = 0;
    virtual void choose(const Channel &) = 0;
    void update(const Channel &channel) {
        channels.insert(channel.key(), channel);
        changed();
    }
};
std::unique_ptr<Mixer> pulseMixer();
#ifdef HAVE_PIPEWIRE
std::unique_ptr<Mixer> pipewireMixer();
#endif
