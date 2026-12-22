// XDG portal variants use nested structures, not arrays of QVariant.
using FilterRule = QPair<uint, QString>;
using FilterRules = QList<FilterRule>;
using FileFilter = QPair<QString, FilterRules>;
using ChoicePair = QPair<QString, QString>;
using ChoicePairs = QList<ChoicePair>;
enum PickerMode { Open, Save, Batch };

static QString localPath(const QVariant &value) {
    auto bytes = value.toByteArray();
    if (bytes.endsWith('\0'))
        bytes.chop(1);
    return bytes.contains('\0') ? QString() : QFile::decodeName(bytes);
}
static bool basenameOnly(const QString &name) {
    return !name.isEmpty() && name != "." && name != ".." && !name.contains('/') &&
           !name.contains(QChar::Null);
}
static QLabel *plainLabel(const QString &text) {
    auto label = new QLabel(text);
    label->setTextFormat(Qt::PlainText);
    label->setWordWrap(true);
    return label;
}

struct FilePicker : QFileDialog {
    QMap<QString, FileFilter> filters;
    QList<std::function<ChoicePair()>> choices;
    QStringList names;
    QListWidget *basket = nullptr;
    PickerMode mode;
    bool folders;
    FilePicker(PickerMode kind, const QString &app, const QString &title, const QVariantMap &opts)
        : mode(kind), folders(kind == Batch || (kind == Open && opts.value("directory").toBool())) {
        // Avoid recursing through the platform portal.
        setOption(DontUseNativeDialog);
        setSupportedSchemes({"file"});
        setWindowTitle(app.isEmpty() ? title : app + " — " + title);
        setAcceptMode(kind == Save ? AcceptSave : AcceptOpen);
        setFileMode(folders ? Directory : kind == Save ? AnyFile :
                    opts.value("multiple").toBool() ? ExistingFiles : ExistingFile);
        setOption(ShowDirsOnly, folders);
        QString folder = localPath(opts.value("current_folder"));
        if (QDir::isAbsolutePath(folder) && QFileInfo(folder).isDir())
            setDirectory(folder);
        if (kind == Save) {
            auto file = localPath(opts.value("current_file"));
            auto name = opts.value("current_name").toString();
            if (QDir::isAbsolutePath(file))
                selectFile(file);
            else if (basenameOnly(name))
                selectFile(name);
        }
        auto accept = opts.value("accept_label").toString();
        if (!accept.isEmpty())
            setLabelText(Accept, accept.replace('&', "&&").replace('_', '&'));
        if (!folders) {
            auto available = qdbus_cast<QList<FileFilter>>(opts.value("filters"));
            auto selected = qdbus_cast<FileFilter>(opts.value("current_filter"));
            if (available.isEmpty() && !selected.second.isEmpty())
                available << selected;
            QStringList labels;
            QString active;
            QMimeDatabase mime;
            for (const auto &filter : std::as_const(available)) {
                QStringList globs;
                for (const auto &rule : filter.second) {
                    if (rule.first == 0)
                        globs << rule.second;
                    else if (rule.first == 1)
                        globs << mime.mimeTypeForName(rule.second).globPatterns();
                }
                globs.removeDuplicates();
                QString label = filter.first + " (" + (globs.isEmpty() ? "*" : globs.join(' ')) + ")";
                if (selected == filter)
                    active = label;
                filters.insert(label, filter);
                labels << label;
            }
            if (!labels.isEmpty())
                setNameFilters(labels);
            if (!active.isEmpty())
                selectNameFilter(active);
        }
        auto grid = qobject_cast<QGridLayout *>(layout());
        if (grid && kind == Open && folders && opts.value("multiple").toBool()) {
            basket = new QListWidget;
            basket->setMaximumHeight(94);
            basket->setAccessibleName("Folders to open");
            auto add = new QPushButton("&Add folder");
            add->setShortcut(QKeySequence("Alt+A"));
            add->setToolTip("Add the current folder to the list (Alt+A)");
            auto remove = new QPushButton("Remove");
            add->setAutoDefault(false);
            remove->setAutoDefault(false);
            int row = grid->rowCount();
            grid->addWidget(add, row, 0);
            grid->addWidget(remove, row + 1, 0);
            grid->addWidget(basket, row, 1, 2, grid->columnCount() - 1);
            connect(add, &QPushButton::clicked, this, [this] {
                auto folder = selectedFiles().value(0, directory().absolutePath());
                if (QFileInfo(folder).isDir() && basket->findItems(folder, Qt::MatchExactly).isEmpty())
                    basket->addItem(folder);
            });
            connect(remove, &QPushButton::clicked, this, [this] { delete basket->takeItem(basket->currentRow()); });
        }
        if (opts.contains("choices") && grid) {
            const auto data = opts.value("choices").value<QDBusArgument>();
            data.beginArray();
            while (!data.atEnd()) {
                QString id, label, initial;
                ChoicePairs pairs;
                data.beginStructure();
                data >> id >> label >> pairs >> initial;
                data.endStructure();
                int row = grid->rowCount();
                if (pairs.isEmpty()) {
                    auto box = new QCheckBox(label);
                    box->setChecked(initial == "true");
                    grid->addWidget(box, row, 0, 1, grid->columnCount());
                    choices.append([=] { return ChoicePair{id, box->isChecked() ? "true" : "false"}; });
                } else {
                    auto box = new QComboBox;
                    for (const auto &pair : std::as_const(pairs))
                        box->addItem(pair.second, pair.first);
                    box->setCurrentIndex(qMax(0, box->findData(initial)));
                    grid->addWidget(plainLabel(label), row, 0);
                    grid->addWidget(box, row, 1);
                    choices.append([=] { return ChoicePair{id, box->currentData().toString()}; });
                }
            }
            data.endArray();
        }
    }
    QVariantMap resultMap() const {
        auto paths = selectedFiles();
        if (basket && basket->count()) {
            paths.clear();
            for (int i = 0; i < basket->count(); ++i)
                paths << basket->item(i)->text();
        }
        if (paths.isEmpty())
            return {};
        if (mode == Batch) {
            QDir dir(paths.first());
            if (!dir.exists())
                return {};
            paths.clear();
            for (const auto &name : names) {
                QFileInfo info(name);
                QString suffix = info.suffix().isEmpty() ? QString() : "." + info.suffix();
                QString path = dir.filePath(name);
                for (int i = 1; QFileInfo::exists(path) || QFileInfo(path).isSymLink() || paths.contains(path); ++i)
                    path = dir.filePath(info.completeBaseName() + QString(" (%1)").arg(i) + suffix);
                paths << path;
            }
        }
        QStringList uris;
        for (const auto &path : std::as_const(paths)) {
            if (!QDir::isAbsolutePath(path) || (mode == Open &&
                !(folders ? QFileInfo(path).isDir() : QFileInfo(path).isFile())))
                return {};
            uris << QUrl::fromLocalFile(path).toString(QUrl::FullyEncoded);
        }
        QVariantMap out{{"uris", uris}};
        if (filters.contains(selectedNameFilter()))
            out["current_filter"] = QVariant::fromValue(filters.value(selectedNameFilter()));
        if (!choices.isEmpty()) {
            ChoicePairs answers;
            for (const auto &choice : choices)
                answers << choice();
            out["choices"] = QVariant::fromValue(answers);
        }
        return out;
    }
};

static uint files(Access *owner, const QDBusObjectPath &path, const QString &app, const QString &parentId,
                  const QString &title, const QVariantMap &opts, PickerMode mode) {
    if (!owner->trusted())
        return 2;
    if (opts.contains("choices") && opts.value("choices").value<QDBusArgument>().currentSignature() != "a(ssa(ss)s)")
        return 2;
    auto picker = std::make_unique<FilePicker>(mode, app, title, opts);
    if (mode == Batch) {
        for (const auto &bytes : qdbus_cast<QList<QByteArray>>(opts.value("files"))) {
            auto name = localPath(bytes);
            if (!basenameOnly(name))
                return 2;
            picker->names.append(name);
        }
        if (picker->names.isEmpty())
            return 2;
        picker->layout()->addWidget(plainLabel("Save these files in the selected folder:\n" +
                                              picker->names.join(", ")));
    }
    auto dialog = picker.get();
    if (!owner->begin(path, dialog, parentId, opts, [dialog] { return dialog->resultMap(); }))
        return 2;
    picker.release();
    return 0;
}

struct AppPicker : QDialog {
    QListWidget *list = new QListWidget;
    QLineEdit *search = new QLineEdit;
    QPushButton *open;
    QString last;
    AppPicker(QString app, const QStringList &ids, const QVariantMap &options)
        : last(options.value("last_choice").toString()) {
        setWindowTitle(app.isEmpty() ? "Open with" : app + " — Open with");
        resize(450, 460);
        auto layout = new QVBoxLayout(this);
        QString target = options.value("filename").toString();
        if (target.isEmpty())
            target = QUrl(options.value("uri").toString()).fileName();
        if (target.isEmpty())
            target = options.value("content_type").toString();
        layout->addWidget(plainLabel(target.isEmpty() ? "Choose an application" : "Open " + target + " with"));
        search->setPlaceholderText("Search applications");
        layout->addWidget(search);
        layout->addWidget(list);
        auto buttons = new QDialogButtonBox(QDialogButtonBox::Open | QDialogButtonBox::Cancel);
        layout->addWidget(buttons);
        open = buttons->button(QDialogButtonBox::Open);
        connect(buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
        connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
        connect(list, &QListWidget::itemActivated, this, &QDialog::accept);
        connect(search, &QLineEdit::textChanged, this, [this] { filter(); });
        populate(ids);
    }
    void accept() override {
        if (open->isEnabled() && !requestPortalToken(this))
            QDialog::accept();
    }
    void filter() {
        QListWidgetItem *first = nullptr;
        for (int i = 0; i < list->count(); ++i) {
            auto item = list->item(i);
            item->setHidden(!item->text().contains(search->text(), Qt::CaseInsensitive) &&
                            !item->toolTip().contains(search->text(), Qt::CaseInsensitive));
            if (!item->isHidden() && (!first || item->isSelected()))
                first = item;
        }
        list->setCurrentItem(first);
        open->setEnabled(first != nullptr);
    }
    void populate(QStringList ids) {
        if (auto item = list->currentItem())
            last = item->data(Qt::UserRole).toString();
        list->clear();
        if (ids.isEmpty()) {
            std::function<void(A)> visit = [&](A entries) {
                for (QJsonValue item : entries) {
                    auto id = item["id"].toString();
                    if (id.endsWith(".desktop"))
                        ids << id.chopped(8);
                    else if (item["children"].isArray())
                        visit(item["children"].toArray());
                }
            };
            visit(applicationMenu(cfg()["menuLayout"]));
        }
        ids.removeDuplicates();
        for (const auto &id : std::as_const(ids)) {
            if (id.isEmpty() || id.contains('/'))
                continue;
            auto entry = lookup(id.endsWith(".desktop") ? id : id + ".desktop");
            auto item = new QListWidgetItem(QIcon::fromTheme(entry.icon), entry.name, list);
            item->setData(Qt::UserRole, id);
            item->setToolTip(id);
            if (id == last)
                list->setCurrentItem(item);
        }
        filter();
    }
    QVariantMap resultMap() const {
        auto item = list->currentItem();
        if (!item || item->isHidden())
            return {};
        QVariantMap result{{"choice", item->data(Qt::UserRole)}};
        auto token = property("portalToken").toString();
        if (!token.isEmpty())
            result["activation_token"] = token;
        return result;
    }
};
