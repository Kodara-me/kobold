// SPDX-License-Identifier: MIT

#include "cachepage.h"

#include "appcontroller.h"

#include <Ardoise/Theme.h>

#include <KLocalizedString>

#include <QLabel>
#include <QLocale>
#include <QPushButton>
#include <QVBoxLayout>

namespace Kobold::Widgets
{

CachePage::CachePage(AppController *controller, QWidget *parent)
    : QWidget(parent)
    , m_controller(controller)
    , m_size(new QLabel)
{
    const auto &m = Ardoise::Theme::tokens().metrics;
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(m.spacing8);

    auto *title = new QLabel(i18nc("@title:group", "Covers"));
    Ardoise::Theme::applyTypography(title, Ardoise::TextRole::SectionTitle);
    layout->addWidget(title);
    layout->addWidget(new QLabel(i18n("Size on disk")));
    layout->addWidget(m_size);

    auto *clear = new QPushButton(i18nc("@action:button", "Clear Cover Cache"));
    layout->addWidget(clear, 0, Qt::AlignLeft);
    auto *hint = new QLabel(i18n("Covers are downloaded again from Komga when needed."));
    hint->setWordWrap(true);
    hint->setEnabled(false);
    layout->addWidget(hint);
    layout->addStretch(1);

    connect(clear, &QPushButton::clicked, m_controller, &AppController::clearCoverCache);
    connect(m_controller, &AppController::coverCacheChanged, this, &CachePage::refresh);
    refresh();
}

void CachePage::refresh()
{
    m_size->setText(QLocale().formattedDataSize(m_controller->coverCacheSize(), 1));
}

} // namespace Kobold::Widgets
