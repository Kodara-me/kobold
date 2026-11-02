// SPDX-License-Identifier: MIT

#include "removaldialog.h"

#include "appcontroller.h"

#include <Ardoise/PrimaryButton.h>
#include <Ardoise/Theme.h>

#include <KLocalizedString>

#include <QCheckBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QVBoxLayout>

#include <optional>

namespace Kobold::Widgets
{

RemovalDialog::RemovalDialog(AppController *controller, QWidget *parent)
    : Ardoise::Dialog(parent)
    , m_controller(controller)
    , m_explanation(new QLabel)
    , m_book(new QLabel)
    , m_position(new QLabel)
    , m_applyToAll(new QCheckBox)
{
    const auto &m = Ardoise::Theme::tokens().metrics;
    setMinimumWidth(480);

    auto *content = new QWidget;
    auto *layout = new QVBoxLayout(content);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(m.spacing8);
    m_explanation->setWordWrap(true);
    m_book->setWordWrap(true);
    Ardoise::Theme::applyTypography(m_book, Ardoise::TextRole::BodyStrong);
    m_position->setEnabled(false);
    layout->addWidget(m_explanation);
    layout->addSpacing(m.spacing4);
    layout->addWidget(m_book);
    layout->addWidget(m_position);
    layout->addWidget(m_applyToAll);
    layout->addSpacing(m.spacing8);

    auto *buttons = new QHBoxLayout;
    auto *cancel = new QPushButton(i18nc("@action:button", "Cancel Sync"));
    auto *keep = new QPushButton(i18nc("@action:button", "Keep on the Kobo"));
    auto *remove = new Ardoise::PrimaryButton(i18nc("@action:button", "Remove"));
    buttons->addWidget(cancel);
    buttons->addStretch(1);
    buttons->addWidget(keep);
    buttons->addWidget(remove);
    layout->addLayout(buttons);
    setContentWidget(content);

    connect(remove, &QPushButton::clicked, this, [this] {
        answer(true);
    });
    connect(keep, &QPushButton::clicked, this, [this] {
        answer(false);
    });
    connect(cancel, &QPushButton::clicked, this, &QDialog::reject);
    connect(m_controller, &AppController::removalsToConfirm, this, &RemovalDialog::start);
}

bool RemovalDialog::goneFromKomga() const
{
    return m_index < m_questions.size() && m_questions.at(m_index).toMap().value(QStringLiteral("kind")).toInt() == 3;
}

// The questions of the current case still to come, the current one included.
int RemovalDialog::caseCount() const
{
    if (m_index >= m_questions.size()) {
        return 0;
    }
    const int kind = m_questions.at(m_index).toMap().value(QStringLiteral("kind")).toInt();
    int count = 0;
    for (const QVariant &question : m_questions) {
        if (question.toMap().value(QStringLiteral("kind")).toInt() == kind) {
            ++count;
        }
    }
    return count;
}

void RemovalDialog::start()
{
    m_questions = m_controller->removalQuestions();
    m_index = 0;
    m_answers.clear();
    m_answerForCase.reset();
    m_applyToAll->setChecked(false);
    if (m_questions.isEmpty()) {
        return;
    }
    show(0);
    open();
}

void RemovalDialog::show(int index)
{
    m_index = index;
    const QVariantMap question = m_questions.at(index).toMap();
    const bool gone = goneFromKomga();
    setWindowTitle(gone ? i18nc("@title:dialog", "Books No Longer in Their Library") : i18nc("@title:dialog", "Remove Books from the Kobo?"));
    m_explanation->setText(gone ? i18n("Their library (Komga or a shelf) no longer has these books. The copy on the Kobo is the only one left.")
                                : i18n("These books left the selection. Komga still has them."));
    m_book->setText(question.value(QStringLiteral("label")).toString());
    m_position->setText(i18nc("@info book size · position", "%1 · %2 of %3", question.value(QStringLiteral("size")).toString(), index + 1, m_questions.size()));
    m_applyToAll->setVisible(caseCount() > 1);
    m_applyToAll->setText(gone ? i18nc("@option:check", "Apply to all books no longer in their library") : i18nc("@option:check", "Apply to all books that left the selection"));
}

void RemovalDialog::answer(bool remove)
{
    if (m_index >= m_questions.size()) {
        return;
    }
    const int kind = m_questions.at(m_index).toMap().value(QStringLiteral("kind")).toInt();
    m_answers.insert(m_questions.at(m_index).toMap().value(QStringLiteral("bookId")).toString(), remove);
    if (m_applyToAll->isChecked()) {
        m_answerForCase = remove;
    }
    ++m_index;
    // Answer the rest of the case at once, then move to the next case.
    while (m_index < m_questions.size() && m_answerForCase && m_questions.at(m_index).toMap().value(QStringLiteral("kind")).toInt() == kind) {
        m_answers.insert(m_questions.at(m_index).toMap().value(QStringLiteral("bookId")).toString(), *m_answerForCase);
        ++m_index;
    }
    if (m_index < m_questions.size() && m_questions.at(m_index).toMap().value(QStringLiteral("kind")).toInt() != kind) {
        m_answerForCase.reset();
        m_applyToAll->setChecked(false);
    }
    if (m_index >= m_questions.size()) {
        finish(false);
        return;
    }
    show(m_index);
}

void RemovalDialog::finish(bool cancelled)
{
    m_questions.clear();
    QDialog::done(cancelled ? Rejected : Accepted);
    if (cancelled) {
        m_controller->cancelRemovals();
    } else {
        m_controller->answerRemovals(m_answers);
    }
}

void RemovalDialog::reject()
{
    // Closing the window, or Escape, cancels the sync: nothing is removed without an answer.
    if (!m_questions.isEmpty()) {
        finish(true);
    } else {
        QDialog::reject();
    }
}

} // namespace Kobold::Widgets
