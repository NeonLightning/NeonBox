// The inventory works without a desktop storage service. Only UDisks can
// authorize operations, and system volumes are always inspection-only here.
namespace Disks {
struct Node {
    S device, parent, size, model, format, label, uuid, bus, path, id;
    L points;
    bool readOnly = false, actionable = false;
    S key() const { return device + "|" + id + "|" + uuid; }
};
static bool userMount(const S &path) {
    return path.startsWith("/media/") || path.startsWith("/run/media/") || path.startsWith("/mnt/");
}
static QList<Node> scan(const Objects &objects, const S &sys = "/sys/class/block",
                        const S &mountinfo = "/proc/self/mountinfo") {
    QMap<S, Node> nodes;
    for (const auto &entry : QDir(sys).entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot)) {
        auto path = entry.canonicalFilePath();
        auto name = entry.fileName();
        auto sectors = readFile(path + "/size").trimmed().toLongLong();
        if (sectors <= 0 || name.startsWith("loop") || name.startsWith("ram") || name.startsWith("zram"))
            continue;
        Node n;
        n.device = "/dev/" + name;
        n.id = readFile(path + "/dev").trimmed();
        if (n.id.isEmpty() || n.id.startsWith("2:"))
            continue;
        if (QFile::exists(path + "/partition"))
            n.parent = "/dev/" + QFileInfo(QFileInfo(path).absolutePath()).fileName();
        n.size = QLocale().formattedDataSize(sectors * 512);
        n.model = S::fromUtf8(readFile(path + "/device/model")).trimmed();
        n.readOnly = readFile(path + "/ro").trimmed() == "1";
        nodes.insert(n.id, n);
    }
    for (const auto &line : readFile(mountinfo).split('\n')) {
        auto fields = line.split(' ');
        int separator = fields.indexOf("-", 6);
        if (separator < 6 || fields.size() <= separator + 2)
            continue;
        auto it = nodes.find(S::fromLatin1(fields[2]));
        if (it == nodes.end())
            continue;
        it->points << Removable::mountName(fields[4]);
        it->format = S::fromLatin1(fields[separator + 1]);
    }
    for (auto [key, obj] : objects.asKeyValueRange()) {
        auto block = obj.value(ud + ".Block");
        if (block.isEmpty())
            continue;
        auto device = QFile::decodeName(block["Device"].toByteArray().constData());
        for (auto &n : nodes) {
            if (n.device != device)
                continue;
            n.path = key.path();
            n.uuid = block["IdUUID"].toString();
            n.label = block["IdLabel"].toString();
            if (!block["IdType"].toString().isEmpty())
                n.format = block["IdType"].toString();
            auto drive = objects.value(block["Drive"].value<QDBusObjectPath>()).value(ud + ".Drive");
            n.bus = drive["ConnectionBus"].toString();
            if (!drive["Model"].toString().isEmpty())
                n.model = drive["Model"].toString();
            for (const auto &point : mounts(obj))
                n.points << QFile::decodeName(point.constData());
            n.points.removeDuplicates();
            n.actionable = obj.contains(ud + ".Filesystem") && !block["HintIgnore"].toBool() &&
                           !block["HintSystem"].toBool() && n.points.size() <= 1 &&
                           (n.points.isEmpty() || userMount(n.points.first()));
            break;
        }
    }
    return nodes.values();
}
} // namespace Disks

QWidget *diskPage() {
    auto page = new QWidget;
    auto layout = new QVBoxLayout(page);
    layout->setContentsMargins(0, 0, 0, 0);
    auto table = new QTreeWidget;
    table->setHeaderLabels({"Disk or partition", "Capacity", "Format", "Label / model"});
    table->header()->setSectionResizeMode(QHeaderView::ResizeToContents);
    table->header()->setStretchLastSection(true);
    layout->addWidget(table, 1);
    auto details = new QLabel;
    details->setWordWrap(true);
    details->setTextFormat(Qt::PlainText);
    details->setTextInteractionFlags(Qt::TextSelectableByMouse | Qt::TextSelectableByKeyboard);
    layout->addWidget(details);
    auto row = line(layout);
    auto feed = driveFeed();
    auto records = std::make_shared<QMap<S, Disks::Node>>();
    auto current = [=] {
        auto item = table->currentItem();
        return item ? records->value(item->data(0, Qt::UserRole).toString()) : Disks::Node{};
    };
    auto open = push(row, "Open", [=] {
        auto n = current();
        if (!n.points.isEmpty())
            run(exe(), {"open", n.points.first()});
    });
    auto mount = push(row, "Mount", [] {});
    auto ro = new QCheckBox("Read only");
    row->addWidget(ro);
    row->addStretch();
    auto selected = [=] {
        auto n = current();
        bool mounted = !n.points.isEmpty();
        open->setEnabled(mounted);
        mount->setEnabled(feed->ready ? n.actionable :
            !Removable::localAction(QFileInfo(n.device).fileName(), n.id, n.points).isEmpty());
        mount->setText(mounted ? "Unmount" : "Mount");
        ro->setEnabled(feed->ready && mount->isEnabled() && !mounted && !n.readOnly);
        ro->setChecked(n.readOnly);
        L lines;
        if (!n.model.isEmpty())
            lines << n.model + (n.bus.isEmpty() ? S() : " · " + n.bus);
        if (!n.uuid.isEmpty())
            lines << "UUID  " + n.uuid;
        if (mounted)
            lines << n.points.join(", ");
        if (!feed->ready)
            lines << "Without UDisks2, removable drives use fstab user permissions or pmount.";
        else if (!n.actionable)
            lines << "Inspection only · Select an eligible filesystem to mount or unmount.";
        details->setText(lines.join('\n'));
    };
    auto refresh = [=] {
        auto previous = current().key();
        QSignalBlocker block(table);
        table->clear();
        records->clear();
        QMap<S, QTreeWidgetItem *> rows;
        for (const auto &n : Disks::scan(feed->ready ? feed->objects : Objects{})) {
            records->insert(n.key(), n);
            auto item = new QTreeWidgetItem({n.device, n.size, n.format, n.label.isEmpty() ? n.model : n.label});
            item->setData(0, Qt::UserRole, n.key());
            item->setIcon(0, controlIcon(n.parent.isEmpty() ? "drive-harddisk" : "drive-partition"));
            rows.insert(n.device, item);
        }
        for (auto [device, item] : rows.asKeyValueRange()) {
            auto parent = records->value(item->data(0, Qt::UserRole).toString()).parent;
            if (rows.contains(parent))
                rows.value(parent)->addChild(item);
            else
                table->addTopLevelItem(item);
        }
        table->expandAll();
        if (records->contains(previous))
            table->setCurrentItem(rows.value(records->value(previous).device));
        else
            table->setCurrentItem(table->topLevelItem(0));
        selected();
    };
    QObject::connect(mount, &QPushButton::clicked, page, [=] {
        const auto target = current();
        if (!feed->ready)
            return Removable::changeLocal(page, QFileInfo(target.device).fileName(), target.id, target.points);
        if (!target.actionable)
            return;
        for (auto n : Disks::scan(feed->objects)) {
            if (n.key() != target.key() || n.path != target.path || !n.actionable || n.points != target.points)
                continue;
            QVariantMap options;
            if (n.points.isEmpty() && ro->isChecked())
                options["options"] = "ro";
            auto msg = call(ud, n.path, ud + ".Filesystem", n.points.isEmpty() ? "Mount" : "Unmount", {options});
            msg.setInteractiveAuthorizationAllowed(true);
            page->setEnabled(false);
            auto job = new QDBusPendingCallWatcher(systemBus().asyncCall(msg, 120000), page);
            QObject::connect(job, &QDBusPendingCallWatcher::finished, page, [=] {
                page->setEnabled(true);
                job->deleteLater();
                feed->schedule();
                if (job->isError())
                    warn(page, job->error().message());
            });
            return;
        }
        refresh();
    });
    push(row, "Refresh", [=] { feed->schedule(); refresh(); });
    QObject::connect(table, &QTreeWidget::currentItemChanged, page, selected);
    QObject::connect(table, &QTreeWidget::itemActivated, open, &QPushButton::click);
    QObject::connect(feed.data(), &DeviceFeed::changed, page, refresh);
    refresh();
    return page;
}
