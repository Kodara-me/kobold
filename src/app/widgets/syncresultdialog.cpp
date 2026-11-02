// SPDX-License-Identifier: MIT

#include "syncresultdialog.h"

#include "appcontroller.h"
#include "rowdelegate.h"

#include <Ardoise/InlineMessage.h>
#include <Ardoise/ListView.h>
#include <Ardoise/PrimaryButton.h>
#include <Ardoise/Theme.h>

#include <KLocalizedString>

#include <QCheckBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QVBoxLayout>

namespace Kobold::Widgets
{

SyncResultDialog::SyncResultDialog(AppController *controller, QWidget *parent)
    : Ardoise::Dialog(parent)
    , m_controller(controller)
    , m_title(new QLabel)
    , m_message(new Ardoise::InlineMessage)
    , m_procedures(new QVBoxLayout)
    , m_logTitle(new QLabel)
    , m_log(new Ardoise::ListView)
    , m_ejectNow(new QPushButton(i18nc("@action:button", "Eject Now")))
    , m_close(new Ardoise::PrimaryButton(i18nc("@action:button", "Close")))
{
    const auto &m = Ardoise::Theme::tokens().metrics;
    setObjectName(QStringLiteral("syncResultDialog"));
    setMinimumWidth(620);

    auto *content = new QWidget;
    auto *layout = new QVBoxLayout(content);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(m.spacing8);

    Ardoise::Theme::applyTypography(m_title, Ardoise::TextRole::SectionTitle);
    m_title->setWordWrap(true);
    layout->addWidget(m_title);
    layout->addWidget(m_message);
    m_procedures->setSpacing(m.spacing8);
    layout->addLayout(m_procedures);

    // The lines of the operation: the changes of a preview, or what led to a failure.
    Ardoise::Theme::applyTypography(m_logTitle, Ardoise::TextRole::BodyStrong);
    m_logTitle->setText(i18nc("@title:group", "Details"));
    layout->addWidget(m_logTitle);
    m_log->setModel(m_controller->log());
    m_log->setItemDelegate(new RowDelegate("message", "", "", m_log));
    m_log->setSelectionMode(QAbstractItemView::NoSelection);
    m_log->setMinimumHeight(220);
    layout->addWidget(m_log, 1);

    auto *buttons = new QHBoxLayout;
    buttons->addWidget(m_ejectNow);
    buttons->addStretch(1);
    buttons->addWidget(m_close);
    layout->addLayout(buttons);
    setContentWidget(content);

    connect(m_close, &QPushButton::clicked, this, &QDialog::accept);
    connect(m_ejectNow, &QPushButton::clicked, this, [this] {
        m_controller->ejectCurrentKobo();
        m_ejectNow->setEnabled(false);
    });
    connect(m_controller, &AppController::busyChanged, this, [this] {
        if (!m_controller->busy()) {
            show();
        }
    });
}

void SyncResultDialog::addProcedure(const QString &title, const QString &text)
{
    auto *heading = new QLabel(title);
    heading->setWordWrap(true);
    Ardoise::Theme::applyTypography(heading, Ardoise::TextRole::BodyStrong);
    auto *body = new QLabel(text);
    body->setWordWrap(true);
    body->setEnabled(false);
    m_procedures->addWidget(heading);
    m_procedures->addWidget(body);
}

void SyncResultDialog::show()
{
    const QStringList failures = m_controller->failures();
    const bool dryRun = m_controller->lastDryRun();
    const bool succeeded = failures.isEmpty() && m_controller->lastExitCode() == 0;
    const bool eject = m_controller->ejectAfterSync();
    const bool seriesSteps = !dryRun && succeeded && m_controller->lastSeriesPending() > 0 && m_controller->showSeriesSteps();

    while (QLayoutItem *item = m_procedures->takeAt(0)) {
        delete item->widget();
        delete item;
    }

    setWindowTitle(m_controller->operationTitle());
    m_title->setText(succeeded ? (dryRun ? i18n("Preview finished") : i18n("Finished")) : i18n("The operation did not finish"));

    // The errors, then what to do about them.
    if (!succeeded) {
        m_message->setTone(Ardoise::MessageTone::Error);
        m_message->setText(failures.isEmpty() ? i18n("The operation failed (exit code %1).", m_controller->lastExitCode()) : failures.join(QLatin1Char('\n')));
        addProcedure(i18n("What to do"),
                     i18n("Fix the problem above, then start the operation again. The details below show what happened before it stopped."));
    } else if (dryRun) {
        m_message->setTone(Ardoise::MessageTone::Success);
        m_message->setText(i18n("Preview finished. Nothing was changed on the Kobo."));
    } else {
        m_message->setTone(Ardoise::MessageTone::Success);
        m_message->setText(m_controller->lastSyncWrote() && !eject ? i18n("Sync finished.") : i18n("Finished."));
        // After a sync that changed the Kobo, it must be ejected to index the changes.
        if (m_controller->lastSyncWrote() && !eject) {
            addProcedure(i18n("Eject the Kobo"), i18n("Eject the Kobo so that it indexes the changes."));
        }
    }

    // The Kobo groups books by series only once it has imported them, after the eject.
    if (seriesSteps) {
        addProcedure(i18n("One more step to group the new books by series"),
                     i18n("The Kobo sorts books into series only after adding them to its library, which it does once ejected.")
                         + QStringLiteral("\n")
                         + (eject ? i18n("1. Kobold ejects the Kobo. It adds the new books to its library.") : i18n("1. Eject the Kobo. It adds the new books to its library."))
                         + QStringLiteral("\n") + i18n("2. When it has finished, connect it again.") + QStringLiteral("\n")
                         + (m_controller->seriesOnConnect() ? i18n("3. Kobold then sets their series by itself. Eject the Kobo once more: the series are grouped.")
                                                           : i18n("3. Sync it again, then eject it once more: the series are grouped.")));
    }

    // The details: a preview is its list of changes, a failure needs its lines.
    const bool showLog = (dryRun || !succeeded) && m_controller->log()->rowCount() > 0;
    m_logTitle->setVisible(showLog);
    m_log->setVisible(showLog);
    m_ejectNow->setVisible(m_controller->lastSyncWrote() && !eject && !dryRun);
    m_ejectNow->setEnabled(true);
    if (showLog) {
        m_log->scrollToTop();
    }
    resize(width(), 10);
    adjustSize();
    open();
}

} // namespace Kobold::Widgets
