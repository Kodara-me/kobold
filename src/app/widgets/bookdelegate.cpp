// SPDX-License-Identifier: MIT

#include "bookdelegate.h"

#include "coverloader.h"
#include "rowdelegate.h"

#include <Ardoise/IconProvider.h>
#include <Ardoise/Theme.h>

#include <QApplication>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QStyleOptionButton>

namespace Kobold::Widgets
{

namespace
{
constexpr int CoverHeight = 56;
constexpr int CoverWidth = 40;
constexpr int EditWidth = 36;

QString field(const QModelIndex &index, const char *name)
{
    const int role = roleByName(index.model(), name);
    return role < 0 ? QString() : index.data(role).toString();
}

// A book of a shelf can be edited.
bool isShelfBook(const QModelIndex &index)
{
    return field(index, "id").startsWith(QLatin1String("shelf:"));
}
}

BookDelegate::BookDelegate(CoverLoader *covers, QObject *parent)
    : QStyledItemDelegate(parent)
    , m_covers(covers)
{
}

QSize BookDelegate::sizeHint(const QStyleOptionViewItem &, const QModelIndex &) const
{
    return {0, CoverHeight + Ardoise::Theme::tokens().metrics.spacing12};
}

void BookDelegate::paint(QPainter *painter, const QStyleOptionViewItem &option, const QModelIndex &index) const
{
    const auto &t = Ardoise::Theme::tokens();
    const QString selection = field(index, "selection");
    const bool checked = selection != QLatin1String("none") && !selection.isEmpty();
    // A book selected through its series, collection or read list cannot be toggled alone.
    const bool enabled = m_selectable && selection != QLatin1String("group");
    const bool hovered = option.state & QStyle::State_MouseOver;

    painter->save();
    painter->setRenderHint(QPainter::Antialiasing);
    const QRectF box = QRectF(option.rect).adjusted(t.metrics.spacing4, 1, -t.metrics.spacing4, -1);
    if (hovered && enabled) {
        painter->setPen(Qt::NoPen);
        painter->setBrush(t.colors.panelBackgroundHover);
        painter->drawRoundedRect(box, t.metrics.radiusSmall, t.metrics.radiusSmall);
    }

    // Check box.
    QStyleOptionButton check;
    check.state = QStyle::State_Active | (enabled ? QStyle::State_Enabled : QStyle::State_None) | (checked ? QStyle::State_On : QStyle::State_Off);
    const QSize indicator = QSize(18, 18);
    check.rect = QRect(QPoint(int(box.left()) + t.metrics.spacing8, int(box.center().y()) - indicator.height() / 2), indicator);
    QApplication::style()->drawPrimitive(QStyle::PE_IndicatorCheckBox, &check, painter, option.widget);

    // Cover.
    const QRectF coverBox(check.rect.right() + t.metrics.spacing12, box.center().y() - CoverHeight / 2.0, CoverWidth, CoverHeight);
    const QPixmap cover = m_covers->cover(QStringLiteral("book/") + field(index, "id"));
    painter->setPen(Qt::NoPen);
    painter->setBrush(t.colors.backgroundElevated);
    painter->drawRoundedRect(coverBox, t.metrics.radiusSmall, t.metrics.radiusSmall);
    if (!cover.isNull()) {
        QPainterPath clip;
        clip.addRoundedRect(coverBox, t.metrics.radiusSmall, t.metrics.radiusSmall);
        painter->setClipPath(clip);
        const QSizeF fitted = QSizeF(cover.size()).scaled(coverBox.size(), Qt::KeepAspectRatio);
        painter->drawPixmap(QRectF(QPointF(coverBox.center().x() - fitted.width() / 2, coverBox.center().y() - fitted.height() / 2), fitted), cover, QRectF(cover.rect()));
        painter->setClipping(false);
    }

    // Texts.
    const qreal textLeft = coverBox.right() + t.metrics.spacing12;
    qreal textRight = box.right() - t.metrics.spacing8;
    if (isShelfBook(index)) {
        const QRectF editRect(box.right() - EditWidth, box.center().y() - 14, 28, 28);
        painter->drawPixmap(editRect.toRect(), Ardoise::IconProvider::icon(Ardoise::Icon::IdentityEdit, Ardoise::IconTone::Muted).pixmap(20, 20));
        textRight = editRect.left() - t.metrics.spacing4;
    }
    const QString format = field(index, "format");
    if (!format.isEmpty()) {
        const QFont badgeFont = Ardoise::Theme::font(Ardoise::TextRole::Caption);
        painter->setFont(badgeFont);
        const QFontMetrics fm(badgeFont);
        const qreal width = fm.horizontalAdvance(format) + t.metrics.spacing12;
        const QRectF pill(textRight - width, box.center().y() - (fm.height() + 4) / 2.0, width, fm.height() + 4);
        painter->setPen(Qt::NoPen);
        painter->setBrush(t.colors.accentMuted);
        painter->drawRoundedRect(pill, pill.height() / 2, pill.height() / 2);
        painter->setPen(t.colors.textPrimary);
        painter->drawText(pill, Qt::AlignCenter, format);
        textRight = pill.left() - t.metrics.spacing8;
    }

    const QString title = field(index, "title");
    const QString subtitle = field(index, "subtitle");
    const QFont titleFont = Ardoise::Theme::font(Ardoise::TextRole::Body);
    painter->setFont(titleFont);
    painter->setPen(enabled || checked ? t.colors.textPrimary : t.colors.textDisabled);
    const QRectF titleRect(textLeft, box.top() + 4, textRight - textLeft, box.height() / 2 - 4);
    painter->drawText(titleRect, Qt::AlignVCenter | Qt::AlignLeft, QFontMetrics(titleFont).elidedText(title, Qt::ElideRight, int(titleRect.width())));
    if (!subtitle.isEmpty()) {
        const QFont subFont = Ardoise::Theme::font(Ardoise::TextRole::Caption);
        painter->setFont(subFont);
        painter->setPen(t.colors.textMuted);
        const QRectF subRect(textLeft, box.center().y(), textRight - textLeft, box.height() / 2 - 4);
        painter->drawText(subRect, Qt::AlignVCenter | Qt::AlignLeft, QFontMetrics(subFont).elidedText(subtitle, Qt::ElideRight, int(subRect.width())));
    }
    painter->restore();
}

bool BookDelegate::editorEvent(QEvent *event, QAbstractItemModel *model, const QStyleOptionViewItem &option, const QModelIndex &index)
{
    Q_UNUSED(model)
    if (event->type() != QEvent::MouseButtonRelease || static_cast<QMouseEvent *>(event)->button() != Qt::LeftButton) {
        return false;
    }
    // The edit button of a shelf book, at the right of the row.
    if (isShelfBook(index) && static_cast<QMouseEvent *>(event)->position().x() >= option.rect.right() - EditWidth - 8) {
        Q_EMIT editRequested(field(index, "id"));
        return true;
    }
    const QString selection = field(index, "selection");
    if (!m_selectable || selection == QLatin1String("group")) {
        return false;
    }
    Q_EMIT toggleRequested(field(index, "id"), selection == QLatin1String("none") || selection.isEmpty());
    return true;
}

} // namespace Kobold::Widgets
