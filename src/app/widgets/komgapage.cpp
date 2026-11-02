// SPDX-License-Identifier: MIT

#include "komgapage.h"

#include "appcontroller.h"

#include <Ardoise/PrimaryButton.h>
#include <Ardoise/Theme.h>

#include <KLocalizedString>

#include <QLabel>
#include <QLineEdit>
#include <QVBoxLayout>

namespace Kobold::Widgets
{

namespace
{
QLabel *heading(const QString &text, QWidget *parent)
{
    auto *label = new QLabel(text, parent);
    Ardoise::Theme::applyTypography(label, Ardoise::TextRole::SectionTitle);
    return label;
}

QLabel *message(QWidget *parent)
{
    auto *label = new QLabel(parent);
    label->setWordWrap(true);
    label->hide();
    return label;
}

QLabel *hint(const QString &text, QWidget *parent)
{
    auto *label = new QLabel(text, parent);
    label->setWordWrap(true);
    label->setEnabled(false);
    return label;
}

void showMessage(QLabel *label, const QString &text, bool error)
{
    const auto &c = Ardoise::Theme::tokens().colors;
    QPalette palette = label->palette();
    palette.setColor(QPalette::WindowText, error ? c.danger : c.success);
    label->setPalette(palette);
    label->setText(text);
    label->setVisible(!text.isEmpty());
}
}

KomgaPage::KomgaPage(AppController *controller, QWidget *parent)
    : QWidget(parent)
    , m_controller(controller)
    , m_url(new QLineEdit)
    , m_saveUrl(new QPushButton(i18nc("@action:button", "Save URL")))
    , m_urlMessage(message(this))
    , m_status(new QLabel)
    , m_key(new QLineEdit)
    , m_saveKey(new Ardoise::PrimaryButton(i18nc("@action:button", "Check and Save")))
    , m_keyMessage(message(this))
{
    const auto &m = Ardoise::Theme::tokens().metrics;
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(m.spacing8);

    layout->addWidget(heading(i18nc("@title:group", "Server"), this));
    layout->addWidget(new QLabel(i18nc("@label:textbox", "Server URL:")));
    layout->addWidget(m_url);
    layout->addWidget(hint(i18n("For example %1", QStringLiteral("https://komga.example.com")), this));
    layout->addWidget(m_saveUrl, 0, Qt::AlignLeft);
    layout->addWidget(m_urlMessage);
    layout->addSpacing(m.spacing16);

    layout->addWidget(heading(i18nc("@title:group", "API Key"), this));
    layout->addWidget(m_status);
    layout->addWidget(new QLabel(i18nc("@label:textbox", "New API key:")));
    m_key->setEchoMode(QLineEdit::Password);
    layout->addWidget(m_key);
    layout->addWidget(hint(i18n("Create one in Komga under My Account, API Keys"), this));
    layout->addWidget(m_saveKey, 0, Qt::AlignLeft);
    layout->addWidget(m_keyMessage);
    layout->addStretch(1);

    m_url->setText(m_controller->komgaUrl());
    m_saveUrl->setEnabled(false);
    m_saveKey->setEnabled(false);

    connect(m_url, &QLineEdit::textChanged, this, [this](const QString &text) {
        m_saveUrl->setEnabled(text != m_controller->komgaUrl());
    });
    connect(m_url, &QLineEdit::returnPressed, m_saveUrl, &QPushButton::click);
    connect(m_saveUrl, &QPushButton::clicked, this, &KomgaPage::saveUrl);
    connect(m_key, &QLineEdit::textChanged, this, [this](const QString &text) {
        m_saveKey->setEnabled(!text.isEmpty());
    });
    connect(m_key, &QLineEdit::returnPressed, m_saveKey, &QPushButton::click);
    connect(m_saveKey, &QPushButton::clicked, this, &KomgaPage::checkKey);
    connect(m_controller, &AppController::komgaChanged, this, &KomgaPage::updateStatus);
    connect(m_controller, &AppController::apiKeyResult, this, [this](bool ok, const QString &text) {
        showMessage(m_keyMessage, text, !ok);
        if (ok) {
            m_key->clear();
        }
    });
    updateStatus();
}

void KomgaPage::updateStatus()
{
    m_status->setText(m_controller->komgaState() == QLatin1String("ready") ? i18n("Connected as %1", m_controller->userEmail()) : m_controller->komgaMessage());
    m_saveUrl->setEnabled(m_url->text() != m_controller->komgaUrl());
}

void KomgaPage::saveUrl()
{
    showMessage(m_urlMessage, m_controller->setKomgaUrl(m_url->text()), true);
}

void KomgaPage::checkKey()
{
    showMessage(m_keyMessage, i18n("Checking the key with Komga…"), false);
    m_controller->checkAndSaveApiKey(m_key->text());
}

} // namespace Kobold::Widgets
