// SPDX-License-Identifier: MIT

#pragma once

#include <Ardoise/Dialog.h>

class QLabel;
class QLineEdit;
class QPushButton;

namespace Kobold
{
class AppController;
}

namespace Kobold::Widgets
{

// Asks for the parental PIN (SPEC-PARENTAL.md §3, §4): to unlock, to turn parental control on
// (typed twice) or off.
class ParentalPinDialog : public Ardoise::Dialog
{
    Q_OBJECT

public:
    enum class Mode {
        Unlock,
        Enable,
        Disable,
    };

    explicit ParentalPinDialog(AppController *controller, QWidget *parent = nullptr);

    void ask(Mode mode);

    void done(int result) override;

private:
    void submit();
    void updateButtons();

    AppController *m_controller;
    Mode m_mode = Mode::Unlock;
    bool m_waiting = false;
    QLabel *m_text;
    QLineEdit *m_pin;
    QLineEdit *m_confirmation;
    QLabel *m_message;
    QPushButton *m_ok;
};

} // namespace Kobold::Widgets
