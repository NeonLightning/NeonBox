#include "mixer.h"
#include "../common/themeenv.h"
#include <QtWidgets>

namespace {
struct Row : QGroupBox {
    QLabel *label = new QLabel;
    QLabel *percent = new QLabel;
    QSlider *slider = new QSlider(Qt::Horizontal);
    QPushButton *mute = new QPushButton;
    QPushButton *choose = new QPushButton;
    QTimer throttle;
    Channel current;

    Row(Mixer *backend, const Channel &channel) {
        auto layout = new QGridLayout(this);
        label->setTextFormat(Qt::PlainText);
        label->setWordWrap(true);
        label->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
        auto bold = label->font();
        bold.setBold(true);
        label->setFont(bold);
        percent->setMinimumWidth(fontMetrics().horizontalAdvance("150%") + 8);
        slider->setRange(0, 100);
        mute->setCheckable(true);
        layout->addWidget(label, 0, 0, 1, 2);
        layout->addWidget(choose, 0, 2);
        layout->addWidget(slider, 1, 0);
        layout->addWidget(percent, 1, 1);
        layout->addWidget(mute, 1, 2);
        layout->setColumnStretch(0, 1);
        throttle.setSingleShot(true);
        throttle.setInterval(45);
        connect(slider, &QSlider::valueChanged, this, [this](int value) {
            percent->setText(QString::number(value) + "%");
            if (!throttle.isActive())
                throttle.start();
        });
        connect(&throttle, &QTimer::timeout, backend, [=] {
            if (valid(backend))
                backend->volume(current, slider->value());
        });
        connect(mute, &QPushButton::clicked, backend, [=](bool on) {
            if (valid(backend))
                backend->mute(current, on);
        });
        connect(choose, &QPushButton::clicked, backend, [=] {
            if (valid(backend))
                backend->choose(current);
        });
        refresh(backend, channel);
    }
    bool valid(Mixer *backend) const {
        const auto it = backend->channels.constFind(current.key());
        return it != backend->channels.cend() && it->name == current.name;
    }
    void refresh(Mixer *backend, const Channel &channel) {
        current = channel;
        label->setText(channel.label);
        label->setToolTip(channel.name);
        slider->setAccessibleName(channel.label);
        slider->setEnabled(!channel.gains.isEmpty());
        if (!slider->isSliderDown() && !throttle.isActive()) {
            QSignalBlocker guard(slider);
            int level = qRound(channel.peak() * 100);
            slider->setValue(level);
            percent->setText(channel.gains.isEmpty() ? "—" : QString::number(level) + "%");
        }
        mute->setEnabled(channel.canMute);
        mute->setChecked(channel.muted);
        mute->setText(channel.muted ? "Unmute" : "Mute");
        if (channel.kind < Playback) {
            bool selected = !channel.name.isEmpty() && backend->defaults[channel.kind] == channel.name;
            choose->setText(selected ? "✓ Default" : "Make default");
            choose->setEnabled(!selected && backend->canChoose && !channel.name.isEmpty());
            choose->setToolTip(backend->canChoose ? "Use for new applications" :
                               "Default selection requires a session manager such as WirePlumber.");
        } else {
            choose->hide();
        }
    }
};

class MixerWindow : public QWidget {
    QComboBox *driver = new QComboBox;
    QLabel *status = new QLabel;
    QTabWidget *tabs = new QTabWidget;
    QVBoxLayout *groups[4];
    QLabel *empty[4];
    QMap<QString, Row *> rows;
    QTimer batch, reconnect, timeout;
    std::unique_ptr<Mixer> backend;
    bool wire = false, fallback = false;
    int delay = 600;
    QString warning;

    void refresh() {
        if (!backend)
            return;
        if (backend->connected) {
            timeout.stop();
            delay = 600;
            status->setText(warning.isEmpty() ? (wire ? "PipeWire" : "PulseAudio") : warning);
        }
        for (auto key : rows.keys()) {
            if (!rows[key]->valid(backend.get()))
                delete rows.take(key);
        }
        for (const auto &item : std::as_const(backend->channels)) {
            auto &row = rows[item.key()];
            if (!row) {
                row = new Row(backend.get(), item);
                auto group = groups[item.kind];
                group->insertWidget(group->count() - 1, row);
            } else
                row->refresh(backend.get(), item);
        }
        for (int i = 0; i < 4; ++i)
            empty[i]->setVisible(groups[i]->count() == 2);
    }
    void disconnectBackend() {
        timeout.stop();
        batch.stop();
        qDeleteAll(rows);
        rows.clear();
        backend.reset();
        for (auto label : empty)
            label->show();
    }
    void failed() {
        // Defer destruction until the backend has returned from its callback.
        if (reconnect.isActive())
            return;
        timeout.stop();
        tabs->setEnabled(false);
        fallback = wire && driver->currentIndex() == 0 && driver->findData("pulse") >= 0;
        status->setText(fallback ? "Trying PulseAudio…" : "Audio service unavailable. Retrying…");
        reconnect.start(fallback ? 0 : delay);
        if (!fallback)
            delay = qMin(10000, delay * 2);
    }
    void openBackend() {
        disconnectBackend();
        reconnect.stop();
        warning.clear();
        tabs->setEnabled(true);
        wire = false;
#ifdef HAVE_PIPEWIRE
        wire = driver->findData("pulse") < 0 || driver->currentData() == "pipewire" ||
               (driver->currentIndex() == 0 && !fallback && qEnvironmentVariableIsEmpty("PULSE_SERVER"));
        if (wire)
            backend = pipewireMixer();
#endif
#ifdef HAVE_PULSE
        if (!backend) backend = pulseMixer();
#endif
        status->setText(wire ? "Connecting to PipeWire…" : "Connecting to PulseAudio…");
        backend->changed = [this] {
            if (!batch.isActive())
                batch.start();
        };
        backend->lost = [this] { failed(); };
        backend->error = [this](QString message) {
            warning = message;
            status->setText(message);
        };
        timeout.start(3000);
        if (!backend->start())
            failed();
    }

  public:
    MixerWindow() {
        setWindowTitle("NeonBox Audio Mixer");
        resize(680, 500);
        auto box = new QVBoxLayout(this);
        auto bar = new QHBoxLayout;
        box->addLayout(bar);
        status->setTextFormat(Qt::PlainText);
        status->setWordWrap(true);
        bar->addWidget(status, 1);
        driver->addItem("Automatic", "auto");
#ifdef HAVE_PIPEWIRE
        driver->addItem("PipeWire", "pipewire");
#endif
#ifdef HAVE_PULSE
        driver->addItem("PulseAudio", "pulse");
#endif
        bar->addWidget(driver);
        auto retry = new QPushButton("Reconnect");
        bar->addWidget(retry);
        box->addWidget(tabs);
        QStringList titles{"Outputs", "Inputs", "Playback", "Recording"};
        QStringList hints{"No output devices", "No input devices", "No apps playing audio", "No apps recording audio"};
        for (int i = 0; i < 4; ++i) {
            auto area = new QScrollArea;
            area->setWidgetResizable(true);
            area->setFrameShape(QFrame::NoFrame);
            auto page = new QWidget;
            area->setWidget(page);
            groups[i] = new QVBoxLayout(page);
            empty[i] = new QLabel(hints[i]);
            groups[i]->addWidget(empty[i]);
            groups[i]->addStretch();
            tabs->addTab(area, titles[i]);
        }
        batch.setSingleShot(true);
        batch.setInterval(35);
        reconnect.setSingleShot(true);
        timeout.setSingleShot(true);
        connect(&batch, &QTimer::timeout, this, &MixerWindow::refresh);
        connect(&timeout, &QTimer::timeout, this, &MixerWindow::failed);
        connect(&reconnect, &QTimer::timeout, this, &MixerWindow::openBackend);
        auto restart = [this] {
            fallback = false;
            delay = 600;
            openBackend();
        };
        connect(retry, &QPushButton::clicked, this, restart);
        connect(driver, &QComboBox::currentIndexChanged, this, restart);
        openBackend();
    }
#include "../checks/mixer-check.inc"
    ~MixerWindow() override { disconnectBackend(); }
};
} // namespace

int main(int argc, char **argv) {
    ThemeEnvironment environment;
    QApplication app(argc, argv);
    environment.restore();
    app.setApplicationName("NeonBox Audio Mixer");
    app.setDesktopFileName("org.neonlightning.neonbox.mixer");
    MixerWindow window;
    window.show();
    if (app.arguments().contains("--check-mixer"))
        return window.checkMixer();
    return app.exec();
}
