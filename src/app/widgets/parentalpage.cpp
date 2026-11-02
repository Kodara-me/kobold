// SPDX-License-Identifier: MIT

#include "parentalpage.h"

#include "appcontroller.h"
#include "parentalpindialog.h"

#include <Ardoise/Theme.h>

#include <KLocalizedString>

#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QScrollArea>
#include <QSignalBlocker>
#include <QSpinBox>
#include <QVBoxLayout>

namespace Kobold::Widgets
{

namespace
{
QLabel *heading(const QString &text)
{
    auto *label = new QLabel(text);
    Ardoise::Theme::applyTypography(label, Ardoise::TextRole::SectionTitle);
    return label;
}

QLabel *note(const QString &text)
{
    auto *label = new QLabel(text);
    label->setWordWrap(true);
    label->setEnabled(false);
    return label;
}
}

ParentalPage::ParentalPage(AppController *controller, ParentalPinDialog *pin, QWidget *parent)
    : QWidget(parent)
    , m_controller(controller)
    , m_pin(pin)
    , m_state(new QLabel)
    , m_turnOn(new QPushButton(i18nc("@action:button", "Turn On…")))
    , m_unlock(new QPushButton(i18nc("@action:button", "Unlock…")))
    , m_lock(new QPushButton(i18nc("@action:button", "Lock Now")))
    , m_turnOff(new QPushButton(i18nc("@action:button", "Turn Off…")))
    , m_rules(new QWidget)
    , m_age(new QSpinBox)
    , m_keywords(new QLineEdit)
    , m_rulesMessage(new QLabel)
    , m_autoLock(new QSpinBox)
    , m_genresBox(new QWidget)
    , m_genres(new QVBoxLayout)
{
    const auto &m = Ardoise::Theme::tokens().metrics;
    auto *outer = new QVBoxLayout(this);
    outer->setContentsMargins(0, 0, 0, 0);
    auto *area = new QScrollArea;
    area->setWidgetResizable(true);
    area->setFrameShape(QFrame::NoFrame);
    area->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    auto *content = new QWidget;
    auto *layout = new QVBoxLayout(content);
    layout->setContentsMargins(0, 0, m.spacing8, 0);
    layout->setSpacing(m.spacing8);
    area->setWidget(content);
    outer->addWidget(area);

    layout->addWidget(heading(i18nc("@title", "Parental Control")));
    layout->addWidget(m_state);
    layout->addWidget(note(i18n("Adult series are hidden in Kobold until the PIN is entered. Nothing changes on the Kobos: hidden books stay in the selections and keep syncing. This is not a security barrier; to really restrict content, give the person a Komga account with an age restriction.")));
    auto *buttons = new QHBoxLayout;
    buttons->addWidget(m_turnOn);
    buttons->addWidget(m_unlock);
    buttons->addWidget(m_lock);
    buttons->addWidget(m_turnOff);
    buttons->addStretch(1);
    layout->addLayout(buttons);

    // The rules, while parental control is on (and unlocked).
    auto *rulesLayout = new QVBoxLayout(m_rules);
    rulesLayout->setContentsMargins(0, m.spacing12, 0, 0);
    rulesLayout->setSpacing(m.spacing8);
    rulesLayout->addWidget(heading(i18nc("@title:group", "Adult Content")));
    m_age->setRange(0, 21);
    m_age->setSpecialValueText(i18nc("@item:inrange age rule off", "Off"));
    auto *ageRow = new QHBoxLayout;
    ageRow->addWidget(new QLabel(i18nc("@label:spinbox", "Age rating from:")));
    ageRow->addWidget(m_age);
    ageRow->addStretch(1);
    rulesLayout->addLayout(ageRow);
    rulesLayout->addWidget(new QLabel(i18nc("@label:textbox", "Genres containing (separated by commas):")));
    rulesLayout->addWidget(m_keywords);
    QPalette errorPalette = m_rulesMessage->palette();
    errorPalette.setColor(QPalette::WindowText, Ardoise::Theme::tokens().colors.danger);
    m_rulesMessage->setPalette(errorPalette);
    m_rulesMessage->setWordWrap(true);
    m_rulesMessage->hide();
    rulesLayout->addWidget(m_rulesMessage);
    m_autoLock->setRange(0, 240);
    m_autoLock->setSpecialValueText(i18nc("@item:inrange lock only on quit", "Only when quitting"));
    auto *lockRow = new QHBoxLayout;
    lockRow->addWidget(new QLabel(i18nc("@label:spinbox", "Lock again after (minutes):")));
    lockRow->addWidget(m_autoLock);
    lockRow->addStretch(1);
    rulesLayout->addLayout(lockRow);
    layout->addWidget(m_rules);

    auto *genresLayout = new QVBoxLayout(m_genresBox);
    genresLayout->setContentsMargins(0, m.spacing12, 0, 0);
    genresLayout->addWidget(heading(i18nc("@title:group", "Komga Genres")));
    m_genres->setSpacing(m.spacing4);
    genresLayout->addLayout(m_genres);
    layout->addWidget(m_genresBox);
    layout->addStretch(1);

    connect(m_turnOn, &QPushButton::clicked, this, [this] {
        m_pin->ask(ParentalPinDialog::Mode::Enable);
    });
    connect(m_unlock, &QPushButton::clicked, this, [this] {
        m_pin->ask(ParentalPinDialog::Mode::Unlock);
    });
    connect(m_lock, &QPushButton::clicked, m_controller, &AppController::lockParental);
    connect(m_turnOff, &QPushButton::clicked, this, [this] {
        m_pin->ask(ParentalPinDialog::Mode::Disable);
    });
    connect(m_age, &QSpinBox::editingFinished, this, &ParentalPage::applyRules);
    connect(m_keywords, &QLineEdit::editingFinished, this, &ParentalPage::applyRules);
    connect(m_autoLock, &QSpinBox::editingFinished, this, [this] {
        m_controller->setParentalAutoLockMinutes(m_autoLock->value());
    });
    connect(m_controller, &AppController::parentalChanged, this, &ParentalPage::refresh);
    refresh();
}

void ParentalPage::showEvent(QShowEvent *event)
{
    QWidget::showEvent(event);
    m_controller->loadKomgaGenres();
}

void ParentalPage::applyRules()
{
    QStringList words;
    for (const QString &word : m_keywords->text().split(QLatin1Char(','))) {
        if (!word.trimmed().isEmpty()) {
            words << word.trimmed();
        }
    }
    const QString error = m_controller->setParentalRules(m_age->value(), words);
    m_rulesMessage->setText(error);
    m_rulesMessage->setVisible(!error.isEmpty());
}

void ParentalPage::refresh()
{
    const bool enabled = m_controller->parentalEnabled();
    const bool locked = m_controller->parentalLocked();
    m_state->setText(!enabled ? i18n("Parental control is off") : locked ? i18n("Adult content is hidden") : i18n("Adult content is shown until Kobold is locked again"));
    m_turnOn->setVisible(!enabled);
    m_unlock->setVisible(enabled && locked);
    m_lock->setVisible(enabled && !locked);
    m_turnOff->setVisible(enabled);

    m_rules->setVisible(enabled);
    m_rules->setEnabled(!locked);
    {
        const QSignalBlocker age(m_age);
        const QSignalBlocker keywords(m_keywords);
        const QSignalBlocker autoLock(m_autoLock);
        if (!m_age->hasFocus()) {
            m_age->setValue(m_controller->parentalAgeLimit());
        }
        if (!m_keywords->hasFocus()) {
            m_keywords->setText(m_controller->parentalKeywords().join(QStringLiteral(", ")));
        }
        if (!m_autoLock->hasFocus()) {
            m_autoLock->setValue(m_controller->parentalAutoLockMinutes());
        }
    }

    while (QLayoutItem *item = m_genres->takeAt(0)) {
        delete item->widget();
        delete item;
    }
    const QVariantList genres = m_controller->komgaGenres();
    for (const QVariant &genre : genres) {
        const QVariantMap map = genre.toMap();
        const bool adult = map.value(QStringLiteral("adult")).toBool();
        auto *label = new QLabel(map.value(QStringLiteral("name")).toString() + (adult ? QStringLiteral("  —  ") + i18n("Adult: hidden while locked") : QString()));
        label->setEnabled(adult);
        m_genres->addWidget(label);
    }
    m_genresBox->setVisible(enabled && !genres.isEmpty());
}

} // namespace Kobold::Widgets
