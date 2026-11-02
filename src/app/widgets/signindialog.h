// SPDX-License-Identifier: MIT

#pragma once

#include <Ardoise/Dialog.h>

class QLineEdit;

namespace Kobold
{
class AppController;
}

namespace Kobold::Widgets
{

// Asks once for the Komga email and password when the API key cannot create the Kobo's key
// (SPEC-KOBO-SYNC.md §4.2, §8). Nothing typed here is kept.
class SignInDialog : public Ardoise::Dialog
{
    Q_OBJECT

public:
    explicit SignInDialog(AppController *controller, QWidget *parent = nullptr);

    // Set by the action that started the request, so that only it is answered.
    void setWaiting(bool waiting)
    {
        m_waiting = waiting;
    }

    void done(int result) override;

private:
    AppController *m_controller;
    QLineEdit *m_email;
    QLineEdit *m_password;
    bool m_waiting = false;
};

} // namespace Kobold::Widgets
