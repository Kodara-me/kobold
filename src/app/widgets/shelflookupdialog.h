// SPDX-License-Identifier: MIT

#pragma once

#include <Ardoise/Dialog.h>

#include <QHash>

class QCheckBox;
class QLabel;
class QListWidget;
class QNetworkAccessManager;
class QPushButton;
class QStackedWidget;

namespace Ardoise
{
class InlineMessage;
class SearchField;
}

namespace Kobold
{
class AppController;
class ShelfEditController;
}

namespace Kobold::Widgets
{

// Finds metadata online for a shelf book or series (SPEC-SHELF.md §4.3): the results with their
// cover, then each field side by side; only the checked fields are applied.
class ShelfLookupDialog : public Ardoise::Dialog
{
    Q_OBJECT

public:
    explicit ShelfLookupDialog(AppController *controller, QWidget *parent = nullptr);

    void start();

private:
    void showStep(bool compare);
    void rebuildResults();
    void rebuildComparison();
    void refresh();

    AppController *m_controller;
    ShelfEditController *m_editor;
    QNetworkAccessManager *m_network;
    Ardoise::SearchField *m_query;
    QPushButton *m_search;
    Ardoise::InlineMessage *m_error;
    QLabel *m_busy;
    QStackedWidget *m_steps;
    QListWidget *m_results;
    QListWidget *m_comparison;
    QCheckBox *m_copyToVolumes;
    QPushButton *m_back;
    QPushButton *m_apply;
    bool m_compare = false;
    QHash<QString, QIcon> m_covers;
};

} // namespace Kobold::Widgets
