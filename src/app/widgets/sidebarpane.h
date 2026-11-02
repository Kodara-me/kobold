// SPDX-License-Identifier: MIT

#pragma once

#include <QStandardItemModel>
#include <QWidget>

namespace Ardoise
{
class SearchField;
class TreeView;
}

namespace Kobold
{
class AppController;
}

namespace Kobold::Widgets
{

// Libraries, collections and read lists as sections of a tree (SPEC-APP.md §5).
class SidebarPane : public QWidget
{
    Q_OBJECT

public:
    explicit SidebarPane(AppController *controller, QWidget *parent = nullptr);

private:
    void rebuild();
    void onActivated(const QModelIndex &index);

    AppController *m_controller;
    Ardoise::SearchField *m_search;
    Ardoise::TreeView *m_tree;
    QStandardItemModel m_model;
};

} // namespace Kobold::Widgets
