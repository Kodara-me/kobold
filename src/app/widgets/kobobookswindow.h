// SPDX-License-Identifier: MIT

#pragma once

#include <Ardoise/MainWindow.h>

#include <QHash>
#include <QPixmap>
#include <QSet>

class QLabel;
class QPushButton;
class QTabWidget;
class QTimer;
class QVBoxLayout;
class QWidget;

namespace Ardoise
{
class InlineMessage;
class ListView;
class SearchField;
}

namespace Kobold
{
class AppController;
class KoboBooksController;
}

namespace Kobold::Widgets
{

class ThumbnailLoader;

// Every book a Kobo knows, to hide, show or mark them, with the history of changes and the
// backups of its database (SPEC-KOBO-BOOKS.md §6).
class KoboBooksWindow : public Ardoise::MainWindow
{
    Q_OBJECT

public:
    explicit KoboBooksWindow(AppController *controller, QWidget *parent = nullptr);

    // Loads the books of this connected Kobo and shows the window.
    void openKobo(const QString &serial);

private:
    void refreshTitle();
    void refreshState();
    void refreshMessage();
    void rebuildHistory();
    void rebuildBackups();
    void confirm(const QString &action, const QString &label);
    void restore(const QString &path, const QString &date);

    AppController *m_controller;
    KoboBooksController *m_books;
    ThumbnailLoader *m_thumbnails;
    QTabWidget *m_tabs;
    QLabel *m_busy;
    Ardoise::InlineMessage *m_message;
    Ardoise::SearchField *m_search;
    Ardoise::ListView *m_list;
    QLabel *m_summary;
    QPushButton *m_checkAll;
    QPushButton *m_uncheck;
    QList<QPair<QString, QPushButton *>> m_actions;
    QLabel *m_noBooks;
    QWidget *m_historyContent;
    QVBoxLayout *m_historyList;
    QWidget *m_backupsContent;
    QVBoxLayout *m_backupsList;
    QTimer *m_rebuildTimer;
};

} // namespace Kobold::Widgets
