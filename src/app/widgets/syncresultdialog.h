// SPDX-License-Identifier: MIT

#pragma once

#include <Ardoise/Dialog.h>

class QLabel;
class QPushButton;
class QVBoxLayout;

namespace Ardoise
{
class InlineMessage;
class ListView;
}

namespace Kobold
{
class AppController;
}

namespace Kobold::Widgets
{

// How a sync, a preview or a progress transfer ended (SPEC-APP.md §7): the errors with what to do
// about them, a preview's list of changes, and after a sync that copied books of a series, the
// steps that group them on the Kobo (SPEC-KOBO-BOOKS.md §3.2).
class SyncResultDialog : public Ardoise::Dialog
{
    Q_OBJECT

public:
    explicit SyncResultDialog(AppController *controller, QWidget *parent = nullptr);

private:
    void show();
    void addProcedure(const QString &title, const QString &text);

    AppController *m_controller;
    QLabel *m_title;
    Ardoise::InlineMessage *m_message;
    QVBoxLayout *m_procedures;
    QLabel *m_logTitle;
    Ardoise::ListView *m_log;
    QPushButton *m_ejectNow;
    QPushButton *m_close;
};

} // namespace Kobold::Widgets
