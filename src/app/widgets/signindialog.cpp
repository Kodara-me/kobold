// SPDX-License-Identifier: MIT

#include "signindialog.h"

#include "appcontroller.h"

#include <Ardoise/PrimaryButton.h>
#include <Ardoise/Theme.h>

#include <KLocalizedString>

#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QVBoxLayout>

namespace Kobold::Widgets
{

SignInDialog::SignInDialog(AppController *controller, QWidget *parent)
    : Ardoise::Dialog(parent)
    , m_controller(controller)
    , m_email(new QLineEdit)
    , m_password(new QLineEdit)
{
    const auto &m = Ardoise::Theme::tokens().metrics;
    setWindowTitle(i18nc("@title:dialog", "Sign In to Komga"));
    setMinimumWidth(420);

    auto *content = new QWidget;
    auto *layout = new QVBoxLayout(content);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(m.spacing8);
    auto *text = new QLabel(i18n("Komga needs your email and password to create the Kobo's key. They are used once and not kept."));
    text->setWordWrap(true);
    layout->addWidget(text);
    layout->addWidget(new QLabel(i18nc("@label:textbox", "Email:")));
    layout->addWidget(m_email);
    layout->addWidget(new QLabel(i18nc("@label:textbox", "Password:")));
    m_password->setEchoMode(QLineEdit::Password);
    layout->addWidget(m_password);
    layout->addSpacing(m.spacing8);

    auto *buttons = new QHBoxLayout;
    buttons->addStretch(1);
    auto *cancel = new QPushButton(i18nc("@action:button", "Cancel"));
    auto *signIn = new Ardoise::PrimaryButton(i18nc("@action:button", "Sign In"));
    signIn->setEnabled(false);
    buttons->addWidget(cancel);
    buttons->addWidget(signIn);
    layout->addLayout(buttons);
    setContentWidget(content);

    const auto update = [this, signIn] {
        signIn->setEnabled(!m_email->text().isEmpty() && !m_password->text().isEmpty());
    };
    connect(m_email, &QLineEdit::textChanged, this, update);
    connect(m_password, &QLineEdit::textChanged, this, update);
    connect(m_email, &QLineEdit::returnPressed, m_password, qOverload<>(&QWidget::setFocus));
    connect(m_password, &QLineEdit::returnPressed, signIn, &QPushButton::click);
    connect(cancel, &QPushButton::clicked, this, &QDialog::reject);
    connect(signIn, &QPushButton::clicked, this, [this] {
        m_controller->provideKomgaCredentials(m_email->text(), m_password->text());
        m_waiting = false;
        accept();
    });

    connect(m_controller, &AppController::komgaCredentialsNeeded, this, [this] {
        if (m_waiting) {
            m_email->setText(m_controller->userEmail());
            open();
            m_email->setFocus();
        }
    });
    connect(m_controller, &AppController::koboSyncChanged, this, [this] {
        if (!m_controller->koboSyncBusy()) {
            m_waiting = false;
        }
    });
}

void SignInDialog::done(int result)
{
    m_password->clear();
    if (result != Accepted && m_waiting) {
        m_waiting = false;
        m_controller->cancelKomgaCredentials();
    }
    Ardoise::Dialog::done(result);
}

} // namespace Kobold::Widgets
