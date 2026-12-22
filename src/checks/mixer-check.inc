// Exercise the same controls as a mouse click, only against test-named nodes
// on a disposable server. No changes to the live desktop are needed.
int checkMixer() {
    const auto home = QDir::homePath();
    if (!home.startsWith("/tmp/") || home != qEnvironmentVariable("XDG_RUNTIME_DIR") ||
        !QFile::exists(home + "/.neonbox-mixer-test"))
        return 2;
    auto wait = [&](auto done, const QString &step) {
        QDeadlineTimer deadline(4500);
        while (!done() && !deadline.hasExpired()) {
            QCoreApplication::processEvents();
            QThread::msleep(10);
        }
        if (!done()) {
            QTextStream log(stderr);
            log << "Failed " << step << " on " << status->text() << '\n';
            for (auto r : rows)
                log << r->current.name << " " << r->percent->text() << " " << r->choose->text() << '\n';
            return false;
        }
        return true;
    };
    auto find = [&](const QString &name, Kind kind) -> Row * {
        for (auto r : rows)
            if (r->current.name == name && r->current.kind == kind)
                return r;
        return nullptr;
    };
    if (!wait([&] { return backend && backend->connected && backend->canChoose && rows.size() >= 4; },
              "audio discovery"))
        return 1;
    if (wire != qEnvironmentVariableIsEmpty("PULSE_SERVER"))
        return 1;
    for (auto kind : {Output, Input}) {
        tabs->setCurrentIndex(kind);
        for (QString suffix : {"a", "b", "a"}) {
            auto name = "neonbox.test." + (kind == Input ? "mic" + suffix : suffix);
            if (!wait([&] { return find(name, kind) != nullptr; }, name))
                return 1;
            QPointer<Row> row = find(name, kind);
            if (backend->defaults[kind] != name)
                row->choose->click();
            if (!wait([&] { return row && backend->defaults[kind] == name && !row->choose->isEnabled(); },
                      "change default to " + name))
                return 1;
            if (suffix == "b") {
                row->slider->setValue(37);
                if (!wait([&] { return row && qRound(row->current.peak() * 100) == 37; }, "volume " + name))
                    return 1;
                for (bool muted : {true, false}) {
                    row->mute->click();
                    if (!wait([&] { return row && row->current.muted == muted; }, "mute " + name))
                        return 1;
                }
            }
        }
    }
    QTextStream(stdout) << (wire ? "PipeWire" : "PulseAudio")
                        << " input/output defaults, volume and mute passed\n";
    return 0;
}
