// SPDX-License-Identifier: MIT

#pragma once

#include <QWidget>

class QCheckBox;
class QLabel;
class QLineEdit;
namespace Ardoise
{
class ListView;
}
class QPushButton;
class QStackedLayout;

namespace Ardoise
{
class InlineMessage;
}

namespace Kobold
{
class AppController;
}

namespace Kobold::Widgets
{

class BookDelegate;
class CoverLoader;
class ShelfEditorDialog;
class ShelfLookupDialog;

// The chosen series, collection or read list and its books (SPEC-APP.md §6).
class ContentPane : public QWidget
{
    Q_OBJECT

public:
    ContentPane(AppController *controller, CoverLoader *covers, ShelfEditorDialog *editor, ShelfLookupDialog *lookup, QWidget *parent = nullptr);

private:
    void refresh();
    void report(const QString &message);
    void updateVolumes();

    AppController *m_controller;
    CoverLoader *m_covers;
    QStackedLayout *m_stack;
    QLabel *m_cover;
    QLabel *m_title;
    QLabel *m_details;
    QCheckBox *m_follow;
    QWidget *m_volumesRow;
    QWidget *m_shelfButtons;
    ShelfEditorDialog *m_shelfEditor;
    ShelfLookupDialog *m_lookup;
    QLineEdit *m_volumes;
    QPushButton *m_apply;
    Ardoise::InlineMessage *m_error;
    QLabel *m_placeholder;
    Ardoise::ListView *m_books;
    BookDelegate *m_delegate;
    QString m_coverAddress;
};

} // namespace Kobold::Widgets
