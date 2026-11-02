// SPDX-License-Identifier: MIT

#pragma once

#include <Ardoise/Dialog.h>

class QProgressBar;
class QPushButton;

namespace Kobold
{
class AppController;
}

namespace Kobold::Widgets
{

class ElidedLabel;

// Blocks the window while a sync, a preview or a progress transfer runs, on a few lines: the
// progress, the book being handled, the step and what was done just before (SPEC-APP.md §7). It
// closes when the operation ends; the result dialog then shows how it went.
class SyncProgressDialog : public Ardoise::Dialog
{
    Q_OBJECT

public:
    explicit SyncProgressDialog(AppController *controller, QWidget *parent = nullptr);

    void reject() override;

private:
    void onBusyChanged();
    void refresh();

    AppController *m_controller;
    QProgressBar *m_bar;
    ElidedLabel *m_book;
    ElidedLabel *m_phase;
    ElidedLabel *m_done;
    QPushButton *m_close;
    // What is shown now, to know what was done when it changes.
    QString m_shownPhase;
    QString m_shownBook;
};

} // namespace Kobold::Widgets
