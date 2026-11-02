// SPDX-License-Identifier: MIT

#include "parentalpindialog.h"

#include "appcontroller.h"

#include <Ardoise/PrimaryButton.h>
#include <Ardoise/Theme.h>

#include <KLocalizedString>

#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QRegularExpressionValidator>
#include <QVBoxLayout>

namespace Kobold::Widgets
{

ParentalPinDialog::ParentalPinDialog(AppController *controller, QWidget *parent)
    : Ardoise::Dialog(parent)
    , m_controller(controller)
    , m_text(new QLabel)
    , m_pin(new QLineEdit)
    , m_confirmation(new QLineEdit)
    , m_message(new QLabel)
    , m_ok(new Ardoise::PrimaryButton(QString()))
{
    const auto &m = Ardoise::Theme::tokens().metrics;
    setObjectName(QStringLiteral("parentalPinDialog"));
    setMinimumWidth(400);

    auto *content = new QWidget;
    auto *layout = new QVBoxLayout(content);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(m.spacing8);

    m_text->setWordWrap(true);
    layout->addWidget(m_text);
    for (QLineEdit *field : {m_pin, m_confirmation}) {
        field->setEchoMode(QLineEdit::Password);
        field->setInputMethodHints(Qt::ImhDigitsOnly);
        field->setValidator(new QRegularExpressionValidator(QRegularExpression(QStringLiteral("[0-9]{0,8}")), field));
        layout->addWidget(field);
    }
    m_pin->setPlaceholderText(i18nc("@info:placeholder", "PIN"));
    m_confirmation->setPlaceholderText(i18nc("@info:placeholder", "PIN again"));

    QPalette errorPalette = m_message->palette();
    errorPalette.setColor(QPalette::WindowText, Ardoise::Theme::tokens().colors.danger);
    m_message->setPalette(errorPalette);
    m_message->setWordWrap(true);
    m_message->hide();
    layout->addWidget(m_message);
    layout->addSpacing(m.spacing8);

    auto *buttons = new QHBoxLayout;
    auto *cancel = new QPushButton(i18nc("@action:button", "Cancel"));
    buttons->addStretch(1);
    buttons->addWidget(cancel);
    buttons->addWidget(m_ok);
    layout->addLayout(buttons);
    setContentWidget(content);

    connect(cancel, &QPushButton::clicked, this, &QDialog::reject);
    connect(m_ok, &QPushButton::clicked, this, &ParentalPinDialog::submit);
    connect(m_pin, &QLineEdit::textChanged, this, &ParentalPinDialog::updateButtons);
    connect(m_pin, &QLineEdit::returnPressed, this, [this] {
        if (m_mode == Mode::Enable) {
            m_confirmation->setFocus();
        } else {
            submit();
        }
    });
    connect(m_confirmation, &QLineEdit::returnPressed, this, &ParentalPinDialog::submit);
    connect(m_controller, &AppController::parentalResult, this, [this](bool ok, const QString &text) {
        if (!m_waiting) {
            return;
        }
        m_waiting = false;
        if (ok) {
            accept();
        } else {
            m_message->setText(text);
            m_message->show();
            m_pin->clear();
            m_pin->setFocus();
        }
        updateButtons();
    });
}

void ParentalPinDialog::ask(Mode mode)
{
    m_mode = mode;
    m_pin->clear();
    m_confirmation->clear();
    m_message->hide();
    m_waiting = false;
    m_confirmation->setVisible(mode == Mode::Enable);
    setWindowTitle(mode == Mode::Enable    ? i18nc("@title:dialog", "Choose a Parental PIN")
                       : mode == Mode::Disable ? i18nc("@title:dialog", "Turn Off Parental Control")
                                               : i18nc("@title:dialog", "Unlock Adult Content"));
    m_text->setText(mode == Mode::Enable ? i18n("The PIN has 4 to 8 digits. It is needed to show adult content and to change these settings.") : i18n("Enter the parental PIN."));
    m_ok->setText(mode == Mode::Enable    ? i18nc("@action:button", "Turn On")
                      : mode == Mode::Disable ? i18nc("@action:button", "Turn Off")
                                              : i18nc("@action:button", "Unlock"));
    updateButtons();
    open();
    m_pin->setFocus();
}

void ParentalPinDialog::updateButtons()
{
    m_ok->setEnabled(!m_waiting && m_pin->text().size() >= 4);
}

void ParentalPinDialog::submit()
{
    if (m_waiting || m_pin->text().size() < 4) {
        return;
    }
    if (m_mode == Mode::Enable && m_pin->text() != m_confirmation->text()) {
        m_message->setText(i18n("The two PINs differ."));
        m_message->show();
        return;
    }
    m_waiting = true;
    updateButtons();
    switch (m_mode) {
    case Mode::Unlock:
        m_controller->unlockParental(m_pin->text());
        break;
    case Mode::Enable:
        m_controller->enableParental(m_pin->text());
        break;
    case Mode::Disable:
        m_controller->disableParental(m_pin->text());
        break;
    }
}

void ParentalPinDialog::done(int result)
{
    m_pin->clear();
    m_confirmation->clear();
    Ardoise::Dialog::done(result);
}

} // namespace Kobold::Widgets
