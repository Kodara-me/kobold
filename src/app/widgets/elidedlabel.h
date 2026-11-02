// SPDX-License-Identifier: MIT

#pragma once

#include <QLabel>
#include <QPainter>

namespace Kobold::Widgets
{

// A label that elides its text instead of widening what holds it.
class ElidedLabel : public QLabel
{
public:
    explicit ElidedLabel(const QString &text = QString(), QWidget *parent = nullptr)
        : QLabel(text, parent)
    {
        setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
        setTextInteractionFlags(Qt::NoTextInteraction);
        setMinimumWidth(0);
    }

    QSize minimumSizeHint() const override
    {
        return {0, QLabel::minimumSizeHint().height()};
    }

    QSize sizeHint() const override
    {
        return {0, QLabel::sizeHint().height()};
    }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter painter(this);
        painter.setPen(palette().color(isEnabled() ? QPalette::Active : QPalette::Disabled, QPalette::WindowText));
        painter.setFont(font());
        painter.drawText(contentsRect(), Qt::AlignVCenter | Qt::AlignLeft, fontMetrics().elidedText(text(), Qt::ElideMiddle, contentsRect().width()));
    }
};

} // namespace Kobold::Widgets
