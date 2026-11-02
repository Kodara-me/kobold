// SPDX-License-Identifier: MIT

#pragma once

#include <QWidget>

class QLabel;
class QLineEdit;
class QPushButton;
class QTimer;
class QVBoxLayout;

namespace Kobold
{
class AppController;
}

namespace Kobold::Widgets
{

// Settings: shelves, folders of books outside Komga (SPEC-SHELF.md §2, §3), with the edits and the
// ComicVine key (§4.3, §5).
class ShelvesPage : public QWidget
{
    Q_OBJECT

public:
    explicit ShelvesPage(AppController *controller, QWidget *parent = nullptr);

protected:
    void showEvent(QShowEvent *event) override;

private:
    void rebuild();
    void addShelf();
    void exportEdits();
    void importEdits();

    AppController *m_controller;
    QWidget *m_content;
    QVBoxLayout *m_list;
    QTimer *m_rebuildTimer;
    QLineEdit *m_name = nullptr;
    QLabel *m_addMessage = nullptr;
    QLabel *m_editsMessage = nullptr;
    QLineEdit *m_comicVineKey = nullptr;
};

} // namespace Kobold::Widgets
