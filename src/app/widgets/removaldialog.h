// SPDX-License-Identifier: MIT

#pragma once

#include <Ardoise/Dialog.h>

#include <QVariantList>
#include <QVariantMap>

#include <optional>

class QCheckBox;
class QLabel;

namespace Kobold
{
class AppController;
}

namespace Kobold::Widgets
{

// Asks, book by book, before the sync removes anything from the Kobo (SPEC-UNSYNC.md §3).
// One case at a time: books that left the selection, then books their library no longer has.
class RemovalDialog : public Ardoise::Dialog
{
    Q_OBJECT

public:
    explicit RemovalDialog(AppController *controller, QWidget *parent = nullptr);

    void reject() override;

private:
    void start();
    void answer(bool remove);
    void show(int index);
    void finish(bool cancelled);
    int caseCount() const;
    bool goneFromKomga() const;

    AppController *m_controller;
    QVariantList m_questions;
    int m_index = 0;
    QVariantMap m_answers;
    // The answer given with "Apply to All" for the rest of the current case.
    std::optional<bool> m_answerForCase;
    QLabel *m_explanation;
    QLabel *m_book;
    QLabel *m_position;
    QCheckBox *m_applyToAll;
};

} // namespace Kobold::Widgets
