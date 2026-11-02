// SPDX-License-Identifier: MIT

#pragma once

#include <QStyledItemDelegate>

namespace Kobold::Widgets
{

class CoverLoader;

// A book row: a check box, its cover, title, subtitle and format. The row toggles the
// selection when it is clicked (SPEC-APP.md §6).
class BookDelegate : public QStyledItemDelegate
{
    Q_OBJECT

public:
    BookDelegate(CoverLoader *covers, QObject *parent = nullptr);

    // Whether the rows can be toggled (a Kobo is chosen).
    void setSelectable(bool selectable)
    {
        m_selectable = selectable;
    }

    void paint(QPainter *painter, const QStyleOptionViewItem &option, const QModelIndex &index) const override;
    QSize sizeHint(const QStyleOptionViewItem &option, const QModelIndex &index) const override;
    bool editorEvent(QEvent *event, QAbstractItemModel *model, const QStyleOptionViewItem &option, const QModelIndex &index) override;

Q_SIGNALS:
    void toggleRequested(const QString &bookId, bool selected);
    // The edit button of a shelf book (SPEC-SHELF.md section 4.4).
    void editRequested(const QString &bookId);

private:
    CoverLoader *m_covers;
    bool m_selectable = false;
};

} // namespace Kobold::Widgets
