// SPDX-License-Identifier: MIT

#include "syncprogressdialog.h"

#include "appcontroller.h"
#include "elidedlabel.h"

#include <Ardoise/Theme.h>

#include <KLocalizedString>

#include <QHBoxLayout>
#include <QProgressBar>
#include <QPushButton>
#include <QVBoxLayout>

namespace Kobold::Widgets
{

SyncProgressDialog::SyncProgressDialog(AppController *controller, QWidget *parent)
    : Ardoise::Dialog(parent)
    , m_controller(controller)
    , m_bar(new QProgressBar)
    , m_book(new ElidedLabel)
    , m_phase(new ElidedLabel)
    , m_done(new ElidedLabel)
    , m_close(new QPushButton(i18nc("@action:button", "Close")))
{
    const auto &m = Ardoise::Theme::tokens().metrics;
    setObjectName(QStringLiteral("syncProgressDialog"));
    setMinimumWidth(760);

    auto *content = new QWidget;
    auto *layout = new QVBoxLayout(content);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(m.spacing8);

    // The progress, the book, the step, and what was done just before.
    m_bar->setTextVisible(true);
    m_bar->setAlignment(Qt::AlignCenter);
    Ardoise::Theme::applyTypography(m_book, Ardoise::TextRole::BodyStrong);
    m_done->setEnabled(false);
    Ardoise::Theme::applyTypography(m_done, Ardoise::TextRole::Caption);
    layout->addWidget(m_bar);
    layout->addWidget(m_book);
    layout->addWidget(m_phase);
    layout->addWidget(m_done);
    layout->addSpacing(m.spacing4);

    auto *buttons = new QHBoxLayout;
    buttons->addStretch(1);
    buttons->addWidget(m_close);
    layout->addLayout(buttons);
    setContentWidget(content);

    connect(m_close, &QPushButton::clicked, this, &QDialog::reject);
    connect(m_controller, &AppController::busyChanged, this, &SyncProgressDialog::onBusyChanged);
    connect(m_controller, &AppController::progressChanged, this, &SyncProgressDialog::refresh);
    refresh();
}

void SyncProgressDialog::onBusyChanged()
{
    if (m_controller->busy()) {
        m_shownPhase.clear();
        m_shownBook.clear();
        m_done->clear();
        refresh();
        open();
    } else {
        // The result dialog takes over.
        QDialog::done(Accepted);
    }
}

void SyncProgressDialog::refresh()
{
    const int total = m_controller->progressTotal();
    const int done = m_controller->progressDone();
    setWindowTitle(m_controller->operationTitle());

    m_bar->setRange(0, total == 0 ? 0 : total);
    m_bar->setValue(done);
    m_bar->setFormat(total > 0 ? i18nc("@info progress", "Step %1 of %2", qMin(done + 1, total), total) : i18n("Starting…"));

    // When the operation does not name a book, the last line of its output is the step.
    const QString book = m_controller->currentBook();
    const QString phase = m_controller->currentPhase();
    if (phase != m_shownPhase || book != m_shownBook) {
        // What was shown until now is done.
        if (!m_shownPhase.isEmpty()) {
            m_done->setText(i18nc("@info:progress what was done: step, book", "Done: %1 — %2", m_shownPhase, m_shownBook));
        }
        m_shownPhase = phase;
        m_shownBook = book;
    }
    m_book->setText(book.isEmpty() ? (phase.isEmpty() ? m_controller->currentStep() : QString()) : book);
    m_phase->setText(phase);
    m_close->setEnabled(!m_controller->busy());
}

void SyncProgressDialog::reject()
{
    // The window cannot be dismissed while an operation runs.
    if (!m_controller->busy()) {
        Ardoise::Dialog::reject();
    }
}

} // namespace Kobold::Widgets
