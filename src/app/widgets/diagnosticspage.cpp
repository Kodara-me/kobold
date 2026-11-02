// SPDX-License-Identifier: MIT

#include "diagnosticspage.h"

#include "appcontroller.h"

#include <Ardoise/IconProvider.h>
#include <Ardoise/Theme.h>

#include <KLocalizedString>

#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QScrollArea>
#include <QVBoxLayout>

namespace Kobold::Widgets
{

DiagnosticsPage::DiagnosticsPage(AppController *controller, QWidget *parent)
    : QWidget(parent)
    , m_controller(controller)
    , m_rows(new QVBoxLayout)
    , m_run(new QPushButton)
{
    const auto &m = Ardoise::Theme::tokens().metrics;
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(m.spacing8);

    auto *title = new QLabel(i18nc("@title:group", "Checks"));
    Ardoise::Theme::applyTypography(title, Ardoise::TextRole::SectionTitle);
    layout->addWidget(title);

    auto *area = new QScrollArea;
    area->setWidgetResizable(true);
    area->setFrameShape(QFrame::NoFrame);
    auto *holder = new QWidget;
    m_rows->setContentsMargins(0, 0, m.spacing8, 0);
    m_rows->setSpacing(m.spacing8);
    holder->setLayout(m_rows);
    area->setWidget(holder);
    layout->addWidget(area, 1);
    layout->addWidget(m_run, 0, Qt::AlignLeft);

    connect(m_run, &QPushButton::clicked, m_controller, &AppController::runDiagnostics);
    connect(m_controller, &AppController::diagnosticsChanged, this, &DiagnosticsPage::rebuild);
    rebuild();
}

void DiagnosticsPage::showEvent(QShowEvent *event)
{
    QWidget::showEvent(event);
    // The checks run when the page is first opened.
    if (!m_started) {
        m_started = true;
        m_controller->runDiagnostics();
    }
}

void DiagnosticsPage::rebuild()
{
    const auto &m = Ardoise::Theme::tokens().metrics;
    while (QLayoutItem *item = m_rows->takeAt(0)) {
        delete item->widget();
        delete item;
    }
    for (const QVariantMap &row : m_controller->diagnostics()->items()) {
        const int level = row.value(QStringLiteral("level")).toInt();
        auto *line = new QWidget;
        auto *lineLayout = new QHBoxLayout(line);
        lineLayout->setContentsMargins(0, 0, 0, 0);
        lineLayout->setSpacing(m.spacing8);

        auto *icon = new QLabel;
        // 0 passed, 1 warning, 2 problem.
        const auto tone = level == 0 ? Ardoise::IconTone::Accent : level == 1 ? Ardoise::IconTone::Muted : Ardoise::IconTone::Danger;
        icon->setPixmap(Ardoise::IconProvider::icon(level == 0 ? Ardoise::Icon::Save : Ardoise::Icon::Info, tone).pixmap(m.iconSize, m.iconSize));
        icon->setAlignment(Qt::AlignTop);
        lineLayout->addWidget(icon);

        auto *texts = new QVBoxLayout;
        texts->setSpacing(0);
        auto *message = new QLabel(row.value(QStringLiteral("message")).toString());
        message->setWordWrap(true);
        texts->addWidget(message);
        const QString hint = row.value(QStringLiteral("hint")).toString();
        if (!hint.isEmpty()) {
            auto *hintLabel = new QLabel(hint);
            hintLabel->setWordWrap(true);
            hintLabel->setEnabled(false);
            texts->addWidget(hintLabel);
        }
        lineLayout->addLayout(texts, 1);
        m_rows->addWidget(line);
    }
    m_rows->addStretch(1);
    m_run->setText(m_controller->diagnosticsRunning() ? i18n("Checking…") : i18nc("@action:button", "Run Again"));
    m_run->setEnabled(!m_controller->diagnosticsRunning());
}

} // namespace Kobold::Widgets
