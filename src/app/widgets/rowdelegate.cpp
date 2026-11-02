// SPDX-License-Identifier: MIT

#include "rowdelegate.h"

#include <Ardoise/Theme.h>

#include <QAbstractItemModel>
#include <QPainter>

namespace Kobold::Widgets
{

int roleByName(const QAbstractItemModel *model, const QByteArray &name)
{
    const QHash<int, QByteArray> names = model->roleNames();
    for (auto it = names.cbegin(); it != names.cend(); ++it) {
        if (it.value() == name) {
            return it.key();
        }
    }
    return -1;
}

RowDelegate::RowDelegate(const QByteArray &titleRole, const QByteArray &subtitleRole, const QByteArray &badgeRole, QObject *parent)
    : QStyledItemDelegate(parent)
    , m_title(titleRole)
    , m_subtitle(subtitleRole)
    , m_badge(badgeRole)
{
}

QString RowDelegate::text(const QModelIndex &index, const QByteArray &name) const
{
    if (name.isEmpty()) {
        return {};
    }
    const int role = roleByName(index.model(), name);
    return role < 0 ? QString() : index.data(role).toString();
}

QSize RowDelegate::sizeHint(const QStyleOptionViewItem &, const QModelIndex &) const
{
    const auto &m = Ardoise::Theme::tokens().metrics;
    // A row with one line of text (a log) is lower than one with a subtitle.
    return {0, m_subtitle.isEmpty() ? m.controlHeight : m.controlHeightLarge + m.spacing4};
}

void RowDelegate::paint(QPainter *painter, const QStyleOptionViewItem &option, const QModelIndex &index) const
{
    const auto &t = Ardoise::Theme::tokens();
    painter->save();
    painter->setRenderHint(QPainter::Antialiasing);

    const QRectF box = QRectF(option.rect).adjusted(t.metrics.spacing4, 1, -t.metrics.spacing4, -1);
    const bool selected = option.state & QStyle::State_Selected;
    const bool hovered = option.state & QStyle::State_MouseOver;
    if (selected || hovered) {
        painter->setPen(Qt::NoPen);
        painter->setBrush(selected ? t.colors.panelBackgroundSelected : t.colors.panelBackgroundHover);
        painter->drawRoundedRect(box, t.metrics.radiusSmall, t.metrics.radiusSmall);
    }

    const QRectF inner = box.adjusted(t.metrics.spacing8, t.metrics.spacing4, -t.metrics.spacing8, -t.metrics.spacing4);
    const QString badge = text(index, m_badge);
    qreal textRight = inner.right();
    if (!badge.isEmpty()) {
        QFont badgeFont = Ardoise::Theme::font(Ardoise::TextRole::Caption);
        painter->setFont(badgeFont);
        const QFontMetrics fm(badgeFont);
        const qreal width = fm.horizontalAdvance(badge) + t.metrics.spacing12;
        const QRectF pill(inner.right() - width, inner.top() + (inner.height() - fm.height() - 4) / 2, width, fm.height() + 4);
        painter->setPen(Qt::NoPen);
        painter->setBrush(t.colors.accentMuted);
        painter->drawRoundedRect(pill, pill.height() / 2, pill.height() / 2);
        painter->setPen(t.colors.textPrimary);
        painter->drawText(pill, Qt::AlignCenter, badge);
        textRight = pill.left() - t.metrics.spacing8;
    }

    QFont titleFont = Ardoise::Theme::font(Ardoise::TextRole::Body);
    painter->setFont(titleFont);
    painter->setPen(selected ? t.colors.selectionText : t.colors.textPrimary);
    const QFontMetrics titleMetrics(titleFont);
    const QString title = text(index, m_title);
    const QString subtitle = text(index, m_subtitle);
    const QRectF titleRect(inner.left(), inner.top(), textRight - inner.left(), subtitle.isEmpty() ? inner.height() : inner.height() / 2);
    painter->drawText(titleRect, Qt::AlignVCenter | Qt::AlignLeft, titleMetrics.elidedText(title, Qt::ElideRight, int(titleRect.width())));

    if (!subtitle.isEmpty()) {
        QFont subFont = Ardoise::Theme::font(Ardoise::TextRole::Caption);
        painter->setFont(subFont);
        painter->setPen(selected ? t.colors.textSecondary : t.colors.textMuted);
        const QRectF subRect(inner.left(), inner.center().y(), textRight - inner.left(), inner.height() / 2);
        painter->drawText(subRect, Qt::AlignVCenter | Qt::AlignLeft, QFontMetrics(subFont).elidedText(subtitle, Qt::ElideRight, int(subRect.width())));
    }
    painter->restore();
}

} // namespace Kobold::Widgets
