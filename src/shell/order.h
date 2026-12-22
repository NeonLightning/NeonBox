#pragma once
#include "../common/ui.h"
static const QMap<S, S> labels = {{"menu", "Menu"},
                                  {"alpha", "Opacity"},
                                  {"settitledialog", "Rename window…"},
                                  {"kill", "Force quit"},
                                  {"extramenus", "More actions"},
                                  {"quick", "Quicklinks"},
                                  {"load", "System load (1 min)"},
                                  {"memory", "Memory usage"},
                                  {"uptime", "System uptime"},
                                  {"tasks", "Tasklist"},
                                  {"workspace", "Workspace"},
                                  {"monitor", "Send to monitor"},
                                  {"rule", "Create window rule…"},
                                  {"tray", "System tray"},
                                  {"clock", "Clock"},
                                  {"audio", "Volume"},
                                  {"bluetooth", "Bluetooth"},
                                  {"usb", "USB drives"},
                                  {"notifiers", "Application icons"},
                                  {"network", "Network"},
                                  {"pin", "Pin to Quicklinks"},
                                  {"groupapp", "Group windows of this app"},
                                  {"movetableft", "Move tab earlier"},
                                  {"movetabright", "Move tab later"},
                                  {"min", "Minimize / Restore"},
                                  {"max", "Maximize / Restore"},
                                  {"full", "Fullscreen"},
                                  {"controls", "Window controls"},
                                  {"icon", "Application icon"},
                                  {"desk", "Stick"},
                                  {"lhalf", "Left half"},
                                  {"rhalf", "Right half"},
                                  {"iconify", "Minimize"},
                                  {"above", "Always on top"},
                                  {"below", "Always on bottom"},
                                  {"stick", "All workspaces"},
                                  {"title", "Window title"}};
static void entry(QListWidget *w, S key, S label = {}) {
    auto it = new QListWidgetItem(label.isEmpty() ? labels.value(key, titleCase(key)) : label, w);
    it->setData(Qt::UserRole, key);
}
static S selected(QListWidget *w) {
    return w->currentItem() ? w->currentItem()->data(Qt::UserRole).toString() : S();
}
static L values(QListWidget *w) {
    L result;
    for (int i = 0; i < w->count(); i++)
        result << w->item(i)->data(Qt::UserRole).toString();
    return result;
}
struct Order {
    QListWidget *all = new QListWidget, *used = new QListWidget;
    L choices;
    void setup(QVBoxLayout *l, L keys, S caption) {
        choices = keys;
        auto h = line(l);
        auto col = new QVBoxLayout;
        auto side = [&](QListWidget *items, S heading) {
            auto column = new QVBoxLayout;
            column->addWidget(sectionLabel(heading));
            column->addWidget(items, 1);
            h->addLayout(column, 1);
        };
        side(all, "Available");
        h->addLayout(col);
        side(used, caption + " · drag to reorder");
        for (auto w : {all, used}) {
            w->setDragDropMode(QAbstractItemView::InternalMove);
            w->setMinimumHeight(88);
        }
        auto move = [](QListWidget *from, QListWidget *to) {
            if (from->currentItem())
                to->addItem(from->takeItem(from->currentRow()));
        };
        col->addStretch();
        push(col, "Add →", [=] { move(all, used); });
        push(col, "← Remove", [=] { move(used, all); });
        col->addStretch();
    }
    void load(L items) {
        used->clear();
        all->clear();
        for (auto k : items)
            entry(used, k);
        for (auto k : choices)
            if (!items.contains(k))
                entry(all, k);
    }
    A get() { return A::fromStringList(values(used)); }
};
