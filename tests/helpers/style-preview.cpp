// Render each bundled Qt style with the actual palette loader, without a running session.
#include "../../src/common/qtpalette.h"
#include <QtWidgets>

int main(int argc, char **argv) {
    QApplication app(argc, argv);
    if (argc != 3 && argc != 4)
        return 2;
    app.setFont(QFont("DejaVu Sans Mono", 10));
    QImage sheet(820, 686, QImage::Format_RGB32);
    sheet.fill(QColor("#151917"));
    const QStringList names = argc == 4 ? QStringList{"Green Screen", "Red Screen", "Blue Screen"}
                                        : QStringList{"Green Screen", "P1 Phosphor", "VT Mint"};
    int x = 10;
    for (QString style : {"Neon Console", "Neon Wire"}) {
        if (!app.setStyle(style))
            return 3;
        int y = 10;
        for (const auto &name : names) {
            QTemporaryDir dir;
            if (!dir.isValid())
                return 4;
            QSettings settings(dir.filePath("qt.conf"), QSettings::IniFormat);
            settings.setValue("Appearance/color_scheme_path", QDir(argv[1]).filePath(name + ".conf"));
            std::optional<QPalette> pal;
            loadNeonBoxPalette(settings, pal);
            if (!pal || pal->highlight().color() == pal->highlightedText().color())
                return 5;
            app.setPalette(*pal);
            QWidget w;
            w.resize(395, 215);
            auto layout = new QVBoxLayout(&w);
            auto title = new QLabel("> " + style + "  /  " + name);
            auto font = title->font();
            font.setBold(true);
            title->setFont(font);
            layout->addWidget(title);
            auto tabs = new QTabBar;
            tabs->addTab("Terminal");
            tabs->addTab("Files");
            tabs->addTab("Tasks");
            layout->addWidget(tabs);
            auto row = new QHBoxLayout;
            auto cmd = new QLineEdit("neonbox-control");
            row->addWidget(cmd);
            auto pick = new QComboBox;
            pick->addItem("Workspace 1");
            row->addWidget(pick);
            layout->addLayout(row);
            auto bar = new QProgressBar;
            bar->setValue(67);
            layout->addWidget(bar);
            auto bottom = new QHBoxLayout;
            auto box = new QCheckBox("Autostart");
            box->setChecked(true);
            bottom->addWidget(box);
            bottom->addStretch();
            bottom->addWidget(new QPushButton("Cancel"));
            bottom->addWidget(new QPushButton("Apply"));
            layout->addLayout(bottom);
            w.show();
            w.activateWindow();
            cmd->setFocus();
            cmd->selectAll();
            app.processEvents();
            if (w.size() != QSize(395,215))
                return 6;
            QPainter painter(&sheet);
            w.render(&painter, QPoint(x, y));
            y += 225;
        }
        x += 405;
    }
    return sheet.save(argv[2]) ? 0 : 7;
}
