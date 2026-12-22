#pragma once
#include "../common/ui.h"
struct ApplicationFolders {
    QCheckBox *menuIcons = new QCheckBox("Show application icons in the desktop menu");
    QTreeWidget *menuTree = new QTreeWidget;
    bool menuEdited = false, menuReset = false;
    void populateMenu(QTreeWidgetItem *parent, A nodes) {
        for (QJsonValue node : nodes) {
            auto item = new QTreeWidgetItem(parent, {node["name"].toString()});
            if (node["separator"].toBool()) {
                item->setText(0, "────────");
                item->setFlags(item->flags() & ~Qt::ItemIsDropEnabled);
                item->setData(0, Qt::UserRole + 1, true);
            } else if (node["children"].isArray()) {
                item->setIcon(0, QIcon::fromTheme("folder"));
                populateMenu(item, node["children"].toArray());
            } else {
                item->setFlags(item->flags() & ~Qt::ItemIsDropEnabled);
                item->setData(0, Qt::UserRole, node["id"].toString());
                item->setToolTip(0, node["id"].toString());
                item->setCheckState(0, node["hidden"].toBool() ? Qt::Unchecked : Qt::Checked);
                item->setIcon(0, QIcon::fromTheme(node["icon"].toString()));
            }
        }
    }
    A readMenu(QTreeWidgetItem *parent, int depth = 0) {
        A out;
        if (depth > 48)
            throw S("The menu has too many nested folders.");
        for (int i = 0; i < parent->childCount(); ++i) {
            auto item = parent->child(i);
            auto id = item->data(0, Qt::UserRole).toString();
            if (item->data(0, Qt::UserRole + 1).toBool())
                out.append(J{{"separator", true}});
            else if (id.isEmpty())
                out.append(J{{"name", item->text(0)}, {"children", readMenu(item, depth + 1)}});
            else {
                J entry{{"id", id}};
                if (item->checkState(0) == Qt::Unchecked)
                    entry["hidden"] = true;
                out.append(entry);
            }
        }
        return out;
    }
    void reloadFolders(QJsonValue layout) {
        menuTree->clear();
        populateMenu(menuTree->invisibleRootItem(), applicationMenu(layout, nullptr, true));
        menuReset = menuEdited = false;
    }
    void menuPage(QVBoxLayout *p, QJsonValue layout) {
        auto hint = new QLabel("Drag to rearrange. Uncheck apps to hide them. Removing a folder moves its "
                               "contents up one level.");
        hint->setWordWrap(true);
        p->addWidget(hint);
        p->addWidget(menuIcons);
        menuTree->setHeaderHidden(true);
        menuTree->setDragDropMode(QAbstractItemView::InternalMove);
        menuTree->setDefaultDropAction(Qt::MoveAction);
        menuTree->setSelectionMode(QAbstractItemView::SingleSelection);
        menuTree->setUniformRowHeights(true);
        p->addWidget(menuTree, 1);
        auto rootItem = menuTree->invisibleRootItem();
        populateMenu(rootItem, applicationMenu(layout, nullptr, true));
        auto mark = [this] {
            menuEdited = true;
            menuReset = false;
        };
        auto model = menuTree->model();
        QObject::connect(model, &QAbstractItemModel::rowsInserted, menuTree, mark);
        QObject::connect(model, &QAbstractItemModel::rowsMoved, menuTree, mark);
        QObject::connect(model, &QAbstractItemModel::rowsRemoved, menuTree, mark);
        QObject::connect(menuTree, &QTreeWidget::itemChanged, menuTree, mark);
        auto row = line(p);
        auto selectedFolder = [this] {
            auto item = menuTree->currentItem();
            return item && item->flags().testFlag(Qt::ItemIsDropEnabled) ? item : nullptr;
        };
        auto add = [=](QTreeWidgetItem *parent) {
            auto name = QInputDialog::getText(menuTree, "New category", "Name").trimmed();
            if (name.isEmpty())
                return;
            auto item = new QTreeWidgetItem(parent, {name});
            item->setIcon(0, QIcon::fromTheme("folder"));
            parent->setExpanded(true);
            menuTree->setCurrentItem(item);
            menuTree->scrollToItem(item);
        };
        push(row, "New category…", [=] { add(rootItem); });
        auto sub = push(row, "Subfolder…", [=] {
            if (auto item = selectedFolder())
                add(item);
        });
        auto rename = push(row, "Rename…", [=] {
            auto item = selectedFolder();
            if (!item)
                return;
            auto name =
                QInputDialog::getText(menuTree, "Rename category", "Name", QLineEdit::Normal, item->text(0))
                    .trimmed();
            if (!name.isEmpty()) {
                item->setText(0, name);
                mark();
            }
        });
        auto removable = [=] {
            auto item = menuTree->currentItem();
            return item && item->data(0, Qt::UserRole + 1).toBool() ? item : selectedFolder();
        };
        auto remove = push(row, "Remove", [=] {
            auto item = removable();
            if (!item)
                return;
            auto parent = item->parent() ? item->parent() : rootItem;
            int i = parent->indexOfChild(item);
            auto children = item->takeChildren();
            delete parent->takeChild(i);
            parent->insertChildren(i, children);
        });
        auto enable = [=] {
            remove->setEnabled(removable() != nullptr);
            for (auto b : {sub, rename})
                b->setEnabled(selectedFolder() != nullptr);
        };
        QObject::connect(menuTree, &QTreeWidget::currentItemChanged, menuTree, enable);
        enable();
        row->addStretch();
        push(row, "System layout", [=] {
            if (!confirm(menuTree, "Reset category edits to the installed applications menu?"))
                return;
            menuTree->clear();
            populateMenu(rootItem, applicationMenu({}));
            menuEdited = false;
            menuReset = true;
        });
    }
};
