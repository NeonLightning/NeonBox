// Keep accessibility preferences independent of the selected color scheme.
static QWidget *accessibilityPage() {
    auto page = new QWidget;
    auto box = new QVBoxLayout(page);
    box->setContentsMargins(0, 0, 0, 0);
    auto prefs = new QSettings(root() + "qt.conf", QSettings::IniFormat, page);
    auto scale = new QSpinBox;
    scale->setRange(100, 200);
    scale->setSingleStep(10);
    scale->setSuffix("%");
    auto contrast = new QCheckBox("Use high &contrast");
    auto blink = new QCheckBox("Disable text cursor &blinking");
    auto form = new QFormLayout;
    form->addRow("&Text size", scale);
    box->addLayout(form);
    box->addWidget(contrast);
    box->addWidget(blink);
    auto preview = new QLabel("Sample text  ·  Aa  0123");
    preview->setAlignment(Qt::AlignCenter);
    preview->setMargin(12);
    box->addWidget(preview);
    auto sample = [=] {
        QFont font;
        if (!font.fromString(prefs->value("Fonts/general").toString()))
            font = QFont("Sans Serif", 10);
        if (font.pointSizeF() > 0)
            font.setPointSizeF(font.pointSizeF() * scale->value() / 100.);
        preview->setFont(font);
        preview->setStyleSheet(contrast->isChecked() ? "background:black;color:white;border:2px solid yellow" : "");
    };
    scale->setValue(prefs->value("Accessibility/scale", 100).toInt());
    contrast->setChecked(prefs->value("Accessibility/contrast").toBool());
    blink->setChecked(prefs->value("Accessibility/noBlink").toBool());
    QObject::connect(scale, &QSpinBox::valueChanged, page, sample);
    QObject::connect(contrast, &QCheckBox::toggled, page, sample);
    sample();
    auto row = line(box);
    push(row, "Defaults", [=] {
        scale->setValue(100);
        contrast->setChecked(false);
        blink->setChecked(false);
    });
    row->addStretch();
    auto status = new QLabel;
    status->setWordWrap(true);
    push(row, "Apply", [=] {
        prefs->setValue("Accessibility/scale", scale->value());
        prefs->setValue("Accessibility/contrast", contrast->isChecked());
        prefs->setValue("Accessibility/noBlink", blink->isChecked());
        prefs->sync();
        status->setText(prefs->status() == QSettings::NoError
            ? "Saved for apps using the NeonBox Qt theme. Reopen apps that keep their own settings."
            : "Could not save accessibility settings.");
    });
    box->addWidget(status);
    box->addWidget(sectionLabel("Screen magnifier"));
    auto help = new QLabel("Super+Alt+M enlarges a snapshot of the desktop. Use + and − or the wheel to zoom, "
                            "arrow keys or dragging to move, and Escape to close. No image is saved.");
    help->setWordWrap(true);
    box->addWidget(help);
    push(line(box), "Open &magnifier", [] { run(exe(), {"magnify"}); });
    box->addStretch();
    return page;
}
