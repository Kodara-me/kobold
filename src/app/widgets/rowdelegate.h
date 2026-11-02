// SPDX-License-Identifier: MIT

#pragma once

#include <QByteArray>
#include <QStyledItemDelegate>

class QAbstractItemModel;

namespace Kobold::Widgets
{

// The role of a VariantListModel column by name, or -1 when the model has no such role.
int roleByName(const QAbstractItemModel *model, const QByteArray &name);

// Two-line row: a title and a muted subtitle, with an optional badge at the trailing edge.
class RowDelegate : public QStyledItemDelegate
{
    Q_OBJECT

public:
    RowDelegate(const QByteArray &titleRole, const QByteArray &subtitleRole, const QByteArray &badgeRole, QObject *parent = nullptr);

    void paint(QPainter *painter, const QStyleOptionViewItem &option, const QModelIndex &index) const override;
    QSize sizeHint(const QStyleOptionViewItem &option, const QModelIndex &index) const override;

private:
    QString text(const QModelIndex &index, const QByteArray &name) const;

    QByteArray m_title;
    QByteArray m_subtitle;
    QByteArray m_badge;
};

} // namespace Kobold::Widgets
