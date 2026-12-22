int deviceChecks() {
    const auto address = qEnvironmentVariable("DBUS_SESSION_BUS_ADDRESS");
    if (address.isEmpty() || address != qEnvironmentVariable("DBUS_SYSTEM_BUS_ADDRESS") ||
        home() != qEnvironmentVariable("XDG_RUNTIME_DIR"))
        return 2;
    initTray();
    Theme style;
    QPixmap image(18, 18);
    image.fill(Qt::green);
    for (bool vertical : {false, true}) {
        QWidget bar;
        bar.setProperty("vertical", vertical);
        bar.setProperty("trayOrder", QStringList{"notifiers"});
        bar.setProperty("trayExtent", 30);
        bar.setFixedSize(vertical ? QSize(30, 800) : QSize(800, 30));
        auto row = new QBoxLayout(vertical ? QBoxLayout::TopToBottom : QBoxLayout::LeftToRight, &bar);
        row->setContentsMargins(0, 0, 0, 0);
        row->setSpacing(0);
        auto tasks = new QWidget;
        row->addWidget(tasks, 1);
        auto icons = tray(&bar, &style, 255);
        row->addWidget(icons);
        bar.show();
        for (int count : {0, 1, 6, 10, 3, 0}) {
            watcher->items.clear();
            for (int i = 0; i < count; ++i)
                watcher->items[S::number(i)].icon = QIcon(image);
            Q_EMIT watcher->changed();
            QEventLoop settle;
            QTimer::singleShot(50, &settle, &QEventLoop::quit);
            settle.exec();
            int extent = vertical ? icons->height() : icons->width();
            if (extent != count * 30 || extent + (vertical ? tasks->height() : tasks->width()) != 800)
                qFatal("Tray used %d pixels for %d icons (vertical=%d)", extent, count, vertical);
        }
    }
    qInfo() << "Horizontal and vertical tray growth and shrinkage passed";
    driveChecks();
    if (Removable::fstabTarget("sdb1", "/dev/sdb1 /mnt/USB\\040Disk auto noauto,user 0 0") != "/mnt/USB Disk" ||
        !Removable::fstabTarget("sdb1", "/dev/sdb1 / auto users 0 0").isEmpty() ||
        !Removable::fstabTarget("sdb1", "/dev/sdb1 /mnt/disk auto defaults 0 0").isEmpty() ||
        !Removable::fstabTarget("sdb1", "/dev/sdb1 /mnt/../etc auto users 0 0").isEmpty())
        qFatal("fstab permission filtering");
    QTemporaryDir tree;
    if (!tree.isValid())
        return 1;
    S sys = tree.path() + "/blocks", info = tree.path() + "/mountinfo";
    S disk = tree.path() + "/usb1/sdb";
    QDir().mkpath(sys);
    QDir().mkpath(disk + "/sdb1");
    QDir().mkpath(sys + "/internal");
    QDir().mkpath(sys + "/fd0");
    writeFile(sys + "/fd0/dev", "2:0");
    writeFile(sys + "/fd0/size", "8");
    writeFile(sys + "/fd0/removable", "1");
    for (auto node : {disk, disk + "/sdb1", sys + "/internal"}) {
        writeFile(node + "/size", "2048");
        writeFile(node + "/dev", node == disk ? "8:16" : node == disk + "/sdb1" ? "8:17" : "8:1");
    }
    writeFile(disk + "/sdb1/partition", "1");
    QFile::link(disk, sys + "/sdb");
    QFile::link(disk + "/sdb1", sys + "/sdb1");
    writeFile(info, "21 1 8:17 / /media/USB\\040Test rw - ext4 /dev/sdb1 rw\n");
    auto inventory = Disks::scan({}, sys, info);
    if (inventory.size() != 3 || inventory.last().parent != "/dev/sdb" ||
        inventory.last().points != L{"/media/USB Test"} || inventory.last().actionable)
        qFatal("Disk inventory or offline protections");
    Objects testDisk{{QDBusObjectPath("/partition"), {{ud + ".Filesystem", {}},
        {ud + ".Block", {{"Device", QByteArray("/dev/sdb1")}, {"HintSystem", true}}}}}};
    if (Disks::scan(testDisk, sys, info).last().actionable)
        qFatal("Protected disk action");
    testDisk.begin().value()[ud + ".Block"]["HintSystem"] = false;
    if (!Disks::scan(testDisk, sys, info).last().actionable)
        qFatal("Eligible disk action");

    auto items = kernelVolumes(sys, info);
    if (items.size() != 1 || items.first().node != "sdb1" || items.first().format != "ext4" ||
        items.first().points != L{"/media/USB Test"})
        qFatal("Linux removable device discovery");
    writeFile(info, "21 1 8:17 / / rw - ext4 /dev/sdb1 rw\n");
    if (!kernelVolumes(sys, info).isEmpty())
        qFatal("System mount offered as removable");
    writeFile(info, "");
    if (kernelVolumes(sys, info).size() != 1 || !kernelVolumes(sys, info).first().points.isEmpty())
        qFatal("Missing unmounted USB partition");

    MockDevices mock;
    auto service = bus();
    if (!service.registerObject("/", &mock, QDBusConnection::ExportAllSlots) ||
        !service.registerObject("/org/freedesktop/UDisks2", &mock, QDBusConnection::ExportAllSlots))
        return 1;
    auto drives = driveFeed();
    auto radio = DeviceFeed::get(bt);
    auto audio = DeviceFeed::get("audio");
    auto wait = [](auto ready, const char *phase) {
        QDeadlineTimer deadline(4500);
        while (!ready() && !deadline.hasExpired()) {
            QCoreApplication::processEvents();
            QThread::msleep(10);
        }
        if (!ready())
            qFatal("Device recovery failed at %s", phase);
    };
    wait([&] { return audio->wireLevel == 42; }, "WirePlumber startup");
    for (int pass = 0; pass < 2; ++pass) {
        if (!service.registerService(bt) || !service.registerService(ud))
            return 1;
        wait([&] { return radio->ready && drives->ready && !radio->objects.isEmpty() &&
                          volumes(drives->objects).size() == 1; }, "service startup");
        service.unregisterService(bt);
        service.unregisterService(ud);
        wait([&] { return !radio->ready && !drives->ready && radio->objects.isEmpty() &&
                          drives->objects.isEmpty(); }, "service removal");
    }
    S socket = home() + "/pulse/native";
    if (!writeFile(socket, "test"))
        return 1;
    wait([&] { return audio->sink == "default" && audio->sinks.size() == 1 && audio->wireLevel < 0; },
         "PulseAudio startup");
    QFile::remove(socket);
    wait([&] { return audio->wireLevel == 42 && audio->sinks.isEmpty(); }, "WirePlumber recovery");
    return 0;
}
