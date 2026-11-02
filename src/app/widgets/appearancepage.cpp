// SPDX-License-Identifier: MIT

#include "appearancepage.h"

#include "appcontroller.h"

#include <Ardoise/Theme.h>

#include <KLocalizedString>

#include <QButtonGroup>
#include <QHBoxLayout>
#include <QIcon>
#include <QLabel>
#include <QToolButton>
#include <QVBoxLayout>

namespace Kobold::Widgets
{

AppearancePage::AppearancePage(AppController *controller, QWidget *parent)
    : QWidget(parent)
    , m_controller(controller)
{
    const auto &m = Ardoise::Theme::tokens().metrics;
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(m.spacing8);

    auto *title = new QLabel(i18nc("@title:group", "Application Icon"));
    Ardoise::Theme::applyTypography(title, Ardoise::TextRole::SectionTitle);
    layout->addWidget(title);

    const QList<QPair<QString, QString>> icons{
        {QStringLiteral("peek"), i18nc("@item:inlistbox application icon", "Peeking Kobold")},
        {QStringLiteral("sync"), i18nc("@item:inlistbox application icon", "Sync")},
        {QStringLiteral("face"), i18nc("@item:inlistbox application icon", "Kobold")},
    };
    auto *row = new QHBoxLayout;
    row->setSpacing(m.spacing12);
    auto *group = new QButtonGroup(this);
    group->setExclusive(true);
    for (const auto &[id, label] : icons) {
        auto *button = new QToolButton;
        button->setCheckable(true);
        button->setToolButtonStyle(Qt::ToolButtonTextUnderIcon);
        button->setText(label);
        button->setAccessibleName(label);
        button->setIconSize(QSize(72, 72));
        // The controller gives the address as a QML url ("qrc:/..."); a QIcon wants ":/...".
        button->setIcon(QIcon(m_controller->appIconUrl(id).mid(3)));
        button->setMinimumSize(150, 130);
        group->addButton(button);
        row->addWidget(button);
        m_choices.append({id, button});
        connect(button, &QToolButton::clicked, this, [this, id = id] {
            m_controller->setAppIcon(id);
        });
    }
    row->addStretch(1);
    layout->addLayout(row);

    auto *note = new QLabel(i18n("The window and the About page change at once. The launcher and the task manager may need a moment, or a new session."));
    note->setWordWrap(true);
    note->setEnabled(false);
    layout->addWidget(note);
    layout->addStretch(1);

    connect(m_controller, &AppController::appIconChanged, this, &AppearancePage::refresh);
    refresh();
}

void AppearancePage::refresh()
{
    for (const auto &[id, button] : std::as_const(m_choices)) {
        button->setChecked(id == m_controller->appIcon());
    }
}

} // namespace Kobold::Widgets
