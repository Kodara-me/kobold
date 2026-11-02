// SPDX-License-Identifier: MIT

#pragma once

#include <QWidget>

class QLabel;
class QLineEdit;
class QPushButton;
class QSpinBox;
class QVBoxLayout;

namespace Kobold
{
class AppController;
}

namespace Kobold::Widgets
{

class ParentalPinDialog;

// Settings: parental control (SPEC-PARENTAL.md §2–§4).
class ParentalPage : public QWidget
{
    Q_OBJECT

public:
    ParentalPage(AppController *controller, ParentalPinDialog *pin, QWidget *parent = nullptr);

protected:
    void showEvent(QShowEvent *event) override;

private:
    void refresh();
    void applyRules();

    AppController *m_controller;
    ParentalPinDialog *m_pin;
    QLabel *m_state;
    QPushButton *m_turnOn;
    QPushButton *m_unlock;
    QPushButton *m_lock;
    QPushButton *m_turnOff;
    QWidget *m_rules;
    QSpinBox *m_age;
    QLineEdit *m_keywords;
    QLabel *m_rulesMessage;
    QSpinBox *m_autoLock;
    QWidget *m_genresBox;
    QVBoxLayout *m_genres;
};

} // namespace Kobold::Widgets
