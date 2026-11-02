// SPDX-License-Identifier: MIT

#include "aboutpage.h"

#include "appcontroller.h"

#include <Ardoise/Theme.h>

#include <KLocalizedString>

#include <QCoreApplication>
#include <QHBoxLayout>
#include <QIcon>
#include <QLabel>
#include <QVBoxLayout>

namespace Kobold::Widgets
{

AboutPage::AboutPage(AppController *controller, QWidget *parent)
    : QWidget(parent)
{
    const auto &m = Ardoise::Theme::tokens().metrics;
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(m.spacing8);

    // The icon the user picked; it follows the choice.
    auto *logo = new QLabel;
    logo->setFixedSize(96, 96);
    const auto refreshLogo = [logo, controller] {
        logo->setPixmap(QIcon(controller->appIconUrl(controller->appIcon()).mid(3)).pixmap(96, 96));
    };
    refreshLogo();
    connect(controller, &AppController::appIconChanged, logo, refreshLogo);

    auto *name = new QLabel(i18n("Kobold"));
    Ardoise::Theme::applyTypography(name, Ardoise::TextRole::PageTitle);
    auto *version = new QLabel(i18nc("@info version", "Version %1", QCoreApplication::applicationVersion()));
    version->setEnabled(false);
    auto *description = new QLabel(i18n("Synchronize Komga books with a Kobo e-reader"));
    description->setWordWrap(true);

    auto *header = new QHBoxLayout;
    header->setSpacing(m.spacing16);
    header->addWidget(logo, 0, Qt::AlignTop);
    auto *titles = new QVBoxLayout;
    titles->addWidget(name);
    titles->addWidget(version);
    titles->addWidget(description);
    titles->addStretch(1);
    header->addLayout(titles, 1);
    layout->addLayout(header);
    layout->addSpacing(m.spacing12);

    const auto section = [&](const QString &title, const QString &text) {
        auto *heading = new QLabel(title);
        Ardoise::Theme::applyTypography(heading, Ardoise::TextRole::BodyStrong);
        auto *body = new QLabel(text);
        body->setWordWrap(true);
        body->setOpenExternalLinks(true);
        body->setTextInteractionFlags(Qt::TextBrowserInteraction);
        layout->addWidget(heading);
        layout->addWidget(body);
    };
    section(i18nc("@title:group", "Author"), i18nc("@info:credit", "Jonathan St-Michel — Author and maintainer"));
    section(i18nc("@title:group", "Credits"), i18nc("@info:credit", "Kira — AI pair programmer: specifications and code"));
    section(i18nc("@title:group", "License"), i18n("MIT"));
    section(i18nc("@title:group", "Project"), QStringLiteral("<a href=\"https://github.com/jstmichel/kobold\">github.com/jstmichel/kobold</a>"));
    layout->addStretch(1);
}

} // namespace Kobold::Widgets
