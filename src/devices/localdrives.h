#pragma once
#include "../common/nb.h"
#include <fcntl.h>
#include <unistd.h>

namespace Removable {
struct LocalVolume {
    S node, id, size, format;
    L points;
};

// mountinfo escapes whitespace and backslashes with octal sequences.
inline S mountName(QByteArray raw) {
    raw.replace("\\040", " ").replace("\\011", "\t").replace("\\012", "\n").replace("\\134", "\\");
    return QFile::decodeName(raw);
}
inline QList<LocalVolume> kernelVolumes(const S &sys = "/sys/class/block",
                                        const S &info = "/proc/self/mountinfo") {
    QMap<QByteArray, LocalVolume> devices;
    QSet<S> partitioned;
    QDir blocks(sys);
    const auto nodes = blocks.entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot);
    for (const auto &node : nodes)
        if (QFile::exists(node.filePath() + "/partition"))
            partitioned.insert(QFileInfo(node.canonicalFilePath()).absolutePath());
    static const QRegularExpression usb("/usb[0-9]+/");
    for (const auto &node : nodes) {
        S path = node.canonicalFilePath();
        if (path.isEmpty() || partitioned.contains(path))
            continue;
        S disk = QFile::exists(path + "/partition") ? QFileInfo(path).absolutePath() : path;
        if ((!disk.contains(usb) && readFile(disk + "/removable").trimmed() != "1") ||
            readFile(disk + "/device/type").trimmed() == "5")
            continue;
        auto id = readFile(path + "/dev").trimmed();
        auto sectors = readFile(path + "/size").trimmed().toLongLong();
        // The legacy floppy driver can report a positive size for an empty slot.
        if (id.isEmpty() || id.startsWith("2:") || sectors <= 0)
            continue;
        devices.insert(id, {node.fileName(), S::fromLatin1(id), QLocale().formattedDataSize(sectors * 512),
                            {}, {}});
    }
    if (devices.isEmpty())
        return {};
    QSet<QByteArray> system;
    for (const auto &line : readFile(info).split('\n')) {
        auto fields = line.split(' ');
        int separator = fields.indexOf("-", 6);
        if (separator < 6 || fields.size() <= separator + 2)
            continue;
        auto id = fields[2];
        auto it = devices.find(id);
        if (it == devices.end())
            continue;
        S point = mountName(fields[4]);
        if (point == "/" || point == "/home" || point == "/usr" || point == "/var" ||
            point == "/boot" || point.startsWith("/boot/") || point == "/efi")
            system.insert(id);
        it->points << point;
        it->format = S::fromLatin1(fields[separator + 1]);
    }
    for (auto id : system)
        devices.remove(id);
    return devices.values();
}

#include "localmount.inc"

// Linux signals mount table changes via POLLPRI. Device node changes cover
// insertion and removal even when no volume is mounted.
inline void watchVolumes(QObject *owner, std::function<void()> refresh) {
    auto timer = new QTimer(owner);
    timer->setSingleShot(true);
    timer->setInterval(180);
    QObject::connect(timer, &QTimer::timeout, owner, refresh);
    auto schedule = [timer] {
        if (!timer->isActive())
            timer->start();
    };
    auto nodes = new QFileSystemWatcher({"/dev"}, owner);
    QObject::connect(nodes, &QFileSystemWatcher::directoryChanged, owner, schedule);
    int fd = ::open("/proc/self/mountinfo", O_RDONLY | O_CLOEXEC);
    if (fd >= 0) {
        auto changes = new QSocketNotifier(fd, QSocketNotifier::Exception, owner);
        QObject::connect(changes, &QObject::destroyed, [fd] { ::close(fd); });
        QObject::connect(changes, &QSocketNotifier::activated, owner, schedule);
    }
}
} // namespace Removable
