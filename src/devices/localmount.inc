// Use unprivileged mount(8) only for explicit user entries. Never edit fstab.
inline S fstabTarget(const S &node, const QByteArray &table) {
    for (auto raw : table.split('\n')) {
        auto fields = raw.split('#').first().simplified().split(' ');
        if (fields.size() < 4) continue;
        auto source = mountName(fields[0]);
        for (const S &tag : L{"UUID", "LABEL", "PARTUUID", "PARTLABEL"})
            if (source.startsWith(tag + "="))
                source = "/dev/disk/by-" + tag.toLower() + "/" + source.mid(tag.size() + 1);
        if (source != "/dev/" + node && QFileInfo(source).canonicalFilePath() != "/dev/" + node) continue;
        auto target = QDir::cleanPath(mountName(fields[1]));
        auto flags = fields[3].split(',');
        if ((!flags.contains("user") && !flags.contains("users")) ||
            flags.contains("nouser") || flags.contains("bind") || flags.contains("rbind") ||
            fields[2] == "swap" || fields[2] == "none") continue;
        if (target.startsWith("/mnt/") || target.startsWith("/media/") || target.startsWith("/run/media/"))
            return target;
    }
    return {};
}

inline L localCommand(const LocalVolume &volume) {
    if (volume.points.size() > 1) return {};
    bool mounted = !volume.points.isEmpty();
    S target = fstabTarget(volume.node, readFile("/etc/fstab"));
    S tool;
    if (!target.isEmpty()) {
        if (mounted && volume.points.first() != target) return {};
        tool = mounted ? "umount" : "mount";
    } else {
        if (mounted && !volume.points.first().startsWith("/media/")) return {};
        tool = mounted ? "pumount" : "pmount";
        target = "/dev/" + volume.node;
    }
    auto path = QStandardPaths::findExecutable(tool, {"/usr/bin", "/bin", "/usr/local/bin"});
    return path.isEmpty() ? L{} : L{path, target};
}

inline L localAction(const S &node, const S &id, const L &points) {
    for (const auto &volume : kernelVolumes())
        if (volume.node == node && volume.id == id && volume.points == points)
            return localCommand(volume);
    return {};
}

inline void changeLocal(QWidget *parent, const S &node, const S &id, const L &points) {
    if (QMessageBox::question(parent, "Removable drive",
            S(points.isEmpty() ? "Mount " : "Unmount ") + "/dev/" + node + "?") != QMessageBox::Yes) return;
    auto args = localAction(node, id, points);
    if (args.isEmpty()) {
        QMessageBox::warning(parent, "Removable drive", "Device or mount permissions changed. Refresh the list.");
        return;
    }
    auto process = new QProcess(qApp);
    auto program = args.takeFirst();
    QObject::connect(process, &QProcess::finished, process, [process](int code, QProcess::ExitStatus status) {
        process->deleteLater();
        if (code || status != QProcess::NormalExit) {
            QMessageBox box(QMessageBox::Warning, "Removable drive", "The operation failed.");
            box.setDetailedText(S::fromLocal8Bit(process->readAllStandardError()));
            box.exec();
        }
    });
    QObject::connect(process, &QProcess::errorOccurred, process, [process](auto error) {
        if (error == QProcess::FailedToStart) {
            process->deleteLater();
            QMessageBox::warning(nullptr, "Removable drive", process->errorString());
        }
    });
    process->start(program, args);
}
