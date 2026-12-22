#include "../common/ui.h"
#include <signal.h>
#include <fcntl.h>
#include <unistd.h>
#include "../common/wayclient.h"
#include "data-control.h"
static const S clipService = "org.neonlightning.NeonBox.Clipboard";
static const S clipPath = "/Clipboard";
static constexpr int clipBytes = 65536;
static S favoritesFile() {
    return NeonPaths::state() + "/neonbox/clipboard-favorites.json";
}
#include "selection.inc"
class ClipboardService : public QObject {
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.neonlightning.NeonBox.Clipboard")
    std::unique_ptr<Selection> watcher, writer;
    L recent, favorites;
    bool enabled = false;
    int limit = 30;
  public:
    explicit ClipboardService(QObject *owner) : QObject(owner) {
        favorites = list(QJsonDocument::fromJson(readFile(favoritesFile())).array()).mid(0, 100);
        auto bus = QDBusConnection::sessionBus();
        bus.registerObject(clipPath, this, QDBusConnection::ExportAllSlots);
        bus.registerService(clipService);
    }
    void configure(J c) {
        limit = qBound(5, c["clipLimit"].toInt(30), 100);
        recent = recent.mid(0, limit);
        enabled = c["clipEnabled"].toBool();
        if (!enabled) {
            watcher.reset();
            recent.clear();
        } else if (!watcher || watcher->stale) {
            try {
                watcher = std::make_unique<Selection>();
                watcher->start([this](S text) { add(text); });
            } catch (const S &why) {
                watcher.reset();
                qWarning() << why;
            }
        }
    }
  public Q_SLOTS:
    bool publish(const QString &text, bool sensitive) {
        try {
            if (!writer || writer->stale) {
                writer = std::make_unique<Selection>();
                writer->start({});
            }
            return writer->publish(text.toUtf8(), sensitive);
        } catch (const S &why) {
            writer.reset();
            qWarning() << why;
            return false;
        }
    }
    void add(const QString &value) {
        if (!enabled || value.trimmed().isEmpty() || value.contains(QChar::Null) ||
            value.toUtf8().size() > clipBytes)
            return;
        recent.removeAll(value);
        recent.prepend(value);
        if (recent.size() > limit)
            recent.removeLast();
    }
    QStringList history() { return recent; }
    QStringList pinned() { return favorites; }
    bool change(const QString &op, const QString &value) {
        if (op == "clear") {
            recent.clear();
            return true;
        }
        auto next = favorites;
        if (op == "remove" || op == "unpin")
            next.removeAll(value);
        else if (op == "pin" && recent.contains(value) && !next.contains(value) && next.size() < 100)
            next.prepend(value);
        else
            return false;
        if (next != favorites) {
            QDir().mkpath(QFileInfo(favoritesFile()).absolutePath());
            QSaveFile file(favoritesFile());
            auto bytes = QJsonDocument(A::fromStringList(next)).toJson();
            if (!file.open(QIODevice::WriteOnly) ||
                !file.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner) ||
                file.write(bytes) != bytes.size() || !file.commit())
                return false;
            favorites = next;
        }
        if (op == "remove")
            recent.removeAll(value);
        return true;
    }
};
#include "clipboard.moc"
void configureClipboard(QObject *owner, J config) {
    static QPointer<ClipboardService> service;
    if (!service)
        service = new ClipboardService(owner);
    service->configure(config);
}
int clipboardDialog() {
    QDBusInterface remote(clipService, clipPath, clipService);
    if (!remote.isValid())
        return 1;
    QDialog dialog;
    dialog.setWindowTitle("NeonBox Clipboard");
    dialog.resize(520, 410);
    QVBoxLayout box(&dialog);
    QLineEdit search;
    search.setPlaceholderText("Search copied text and favorites");
    box.addWidget(&search);
    QListWidget items;
    box.addWidget(&items, 1);
    auto row = line(&box);
    auto selected = [&] {
        return items.currentItem() ? items.currentItem()->data(Qt::UserRole).toString() : S();
    };
    L pinned;
    auto refresh = [&] {
        auto current = selected();
        items.clear();
        QDBusReply<QStringList> pins = remote.call("pinned"), recent = remote.call("history");
        pinned = pins.value();
        auto all = pinned + recent.value();
        all.removeDuplicates();
        for (auto text : all) {
            if (!text.contains(search.text(), Qt::CaseInsensitive))
                continue;
            auto item = new QListWidgetItem(
                (pinned.contains(text) ? "★  " : "    ") + text.simplified().left(300), &items);
            item->setData(Qt::UserRole, text);
            if (text == current)
                items.setCurrentItem(item);
        }
        if (!items.currentItem() && items.count())
            items.setCurrentRow(0);
    };
    auto change = [&](S op) {
        QDBusReply<bool> ok = remote.call("change", op, selected());
        if (!ok.value())
            warn(&dialog, "Cannot update history. Up to 100 favorites can be saved.");
        refresh();
    };
    auto copy = [&] {
        if (selected().isEmpty())
            return;
        QDBusReply<bool> result = remote.call("publish", selected(), false);
        if (!result.value())
            return warn(&dialog, "Cannot copy this item through Wayland data control.");
        dialog.accept();
    };
    auto pin = push(row, "Favorite", [&] { change(pinned.contains(selected()) ? "unpin" : "pin"); });
    auto remove = push(row, "Remove", [&] { change("remove"); });
    push(row, "Clear recent", [&] { change("clear"); });
    row->addStretch();
    auto use = push(row, "Copy", copy);
    use->setDefault(true);
    auto update = [&] {
        pin->setText(pinned.contains(selected()) ? "Unfavorite" : "Favorite");
        for (auto b : {pin, remove, use})
            b->setEnabled(items.currentItem());
    };
    QObject::connect(&items, &QListWidget::currentRowChanged, &dialog, update);
    QObject::connect(&search, &QLineEdit::textChanged, &dialog, refresh);
    QObject::connect(&items, &QListWidget::itemActivated, &dialog, copy);
    auto help = line(&box);
    help->addWidget(
        new QLabel(cfg()["clipEnabled"].toBool() ? "Only favorites are saved to disk." : "History is off."));
    help->addStretch();
    push(help, "Settings…", [&] {
        run(exe(), {"settings", "clipboard"});
        dialog.reject();
    });
    refresh();
    update();
    dialog.exec();
    return 0;
}
