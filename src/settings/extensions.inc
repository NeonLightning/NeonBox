// One freedesktop package per user extension. Never edit distribution
// definitions or another application's MIME package.
static S mimeRoot() {
    return QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation) + "/mime";
}
static S extensionName(S value) {
    value = value.trimmed().toLower();
    if (value.startsWith("*."))
        value.remove(0, 2);
    else if (value.startsWith('.'))
        value.remove(0, 1);
    static const QRegularExpression valid("^[a-z0-9][a-z0-9_+-]*(?:[.][a-z0-9][a-z0-9_+-]*)*$");
    return value.size() <= 64 && valid.match(value).hasMatch() ? value : S();
}
static S packagePath(const S &ext) {
    return mimeRoot() + "/packages/neonbox-extension-" + ext + ".xml";
}
static S ownType(const S &ext) {
    return "application/x-neonbox-" + ext;
}
static QMap<S, S> extensions() {
    QMap<S, S> result;
    QDir packages(mimeRoot() + "/packages");
    for (auto file : packages.entryList({"neonbox-extension-*.xml"}, QDir::Files | QDir::NoSymLinks)) {
        auto ext = extensionName(file.mid(18).chopped(4));
        if (ext.isEmpty() || file != QFileInfo(packagePath(ext)).fileName())
            continue;
        QXmlStreamReader reader(readFile(packagePath(ext)));
        if (reader.readNextStartElement() && reader.name() == u"mime-info" &&
            reader.readNextStartElement() && reader.name() == u"mime-type")
            result.insert(ext, reader.attributes().value("type").toString());
    }
    return result;
}
static S updateExtension(const S &ext, const S &mime, const S &desktop = {}) {
    if (ext.isEmpty() || extensionName(ext) != ext)
        return "Invalid file extension.";
    auto tool = QStandardPaths::findExecutable("update-mime-database");
    if (tool.isEmpty())
        return "Install shared-mime-info to register file extensions.";
    auto path = packagePath(ext);
    auto before = readFile(path);
    if (mime.isEmpty()) {
        if (!extensions().contains(ext) || !QFile::remove(path))
            return "Could not remove this extension.";
    } else {
        if (QFileInfo::exists(path) || QFileInfo(path).isSymLink())
            return "This extension is already registered.";
        QByteArray bytes;
        QXmlStreamWriter xml(&bytes);
        xml.writeStartDocument();
        xml.writeStartElement("mime-info");
        xml.writeDefaultNamespace("http://www.freedesktop.org/standards/shared-mime-info");
        xml.writeStartElement("mime-type");
        xml.writeAttribute("type", mime);
        if (mime == ownType(ext))
            xml.writeTextElement("comment", ext.toUpper() + " file");
        xml.writeEmptyElement("glob");
        xml.writeAttribute("pattern", "*." + ext);
        xml.writeEndDocument();
        if (!writeFile(path, bytes))
            return "Could not write the per-user MIME package.";
    }
    auto rebuild = [&] {
        QProcess process;
        process.start(tool, {mimeRoot()});
        return process.waitForFinished(15000) && process.exitStatus() == QProcess::NormalExit &&
               process.exitCode() == 0;
    };
    S error;
    if (!rebuild())
        error = "Could not refresh the per-user file type database.";
    else if (!desktop.isEmpty())
        error = saveDefault({mime}, desktop);
    if (!error.isEmpty()) {
        if (before.isEmpty())
            QFile::remove(path);
        else
            writeFile(path, before);
        rebuild();
    }
    return error;
}

static S addExtension(QWidget *page, S selected, S suggestion) {
    QDialog dialog(page);
    dialog.setWindowTitle("Add file extension");
    auto box = new QVBoxLayout(&dialog);
    auto input = new QLineEdit;
    input->setPlaceholderText("Extension, for example .mydata");
    input->setText(suggestion);
    input->selectAll();
    box->addWidget(input);
    auto mode = new QComboBox;
    mode->addItem("Choose a default app for this extension");
    if (!selected.isEmpty() && !selected.startsWith("inode/") && selected != "application/octet-stream")
        mode->addItem("Use the same app as " + selected, selected);
    box->addWidget(mode);
    auto help = new QLabel;
    help->setWordWrap(true);
    help->setTextFormat(Qt::PlainText);
    box->addWidget(help);
    auto buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    box->addWidget(buttons);
    auto ok = buttons->button(QDialogButtonBox::Ok);
    auto custom = extensions();
    S existing;
    auto update = [&] {
        auto ext = extensionName(input->text());
        existing = custom.value(ext);
        if (!ext.isEmpty() && existing.isEmpty()) {
            auto type = QMimeDatabase().mimeTypeForFile("sample." + ext, QMimeDatabase::MatchExtension);
            if (!type.isDefault())
                existing = type.name();
        }
        mode->setEnabled(existing.isEmpty());
        ok->setEnabled(!ext.isEmpty());
        ok->setText(existing.isEmpty() && mode->currentIndex() ? "Add" : "Choose application…");
        if (ext.isEmpty())
            help->setText("Use letters, numbers, dots, underscores, plus or minus signs.");
        else if (!existing.isEmpty())
            help->setText("Already registered as " + existing + ". Changing its default affects all extensions of this type.");
        else if (mode->currentIndex())
            help->setText("Shares the selected type’s current and future default application.");
        else
            help->setText("Creates a file type for your account. Choose an app to finish adding it.");
    };
    QObject::connect(input, &QLineEdit::textChanged, &dialog, update);
    QObject::connect(mode, &QComboBox::currentIndexChanged, &dialog, update);
    QObject::connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    QObject::connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    update();
    if (dialog.exec() != QDialog::Accepted)
        return {};
    const auto ext = extensionName(input->text());
    if (!existing.isEmpty()) {
        chooseApp(page, "." + ext, {existing});
        return existing;
    }
    auto mime = mode->currentData().toString();
    S desktop;
    if (mime.isEmpty()) {
        mime = ownType(ext);
        desktop = pickApplication(page, "." + ext, {mime});
        if (desktop.isEmpty())
            return {};
    }
    auto error = updateExtension(ext, mime, desktop);
    if (!error.isEmpty()) {
        warn(page, error);
        return {};
    }
    return mime;
}
