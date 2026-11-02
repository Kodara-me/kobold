// SPDX-License-Identifier: MIT

#include "kobospage.h"

#include "appcontroller.h"
#include "signindialog.h"

#include <Ardoise/Panel.h>
#include <Ardoise/Theme.h>

#include <KLocalizedString>

#include <QCheckBox>
#include <QComboBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPushButton>
#include <QScrollArea>
#include <QSignalBlocker>
#include <QTimer>
#include <QVBoxLayout>

namespace Kobold::Widgets
{

namespace
{
QLabel *note(const QString &text)
{
    auto *label = new QLabel(text);
    label->setWordWrap(true);
    label->setEnabled(false);
    return label;
}

// A line of text that wraps.
QLabel *wrapped(const QString &text)
{
    auto *label = new QLabel(text);
    label->setWordWrap(true);
    return label;
}
}

KobosPage::KobosPage(AppController *controller, SignInDialog *signIn, QWidget *parent)
    : QWidget(parent)
    , m_controller(controller)
    , m_signIn(signIn)
    , m_content(new QWidget)
    , m_list(new QVBoxLayout)
    , m_rebuildTimer(new QTimer(this))
{
    const auto &m = Ardoise::Theme::tokens().metrics;
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);

    auto *area = new QScrollArea;
    area->setWidgetResizable(true);
    area->setFrameShape(QFrame::NoFrame);
    area->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    m_list->setContentsMargins(0, 0, m.spacing8, 0);
    m_list->setSpacing(m.spacing12);
    m_content->setLayout(m_list);
    area->setWidget(m_content);
    layout->addWidget(area);

    m_rebuildTimer->setSingleShot(true);
    m_rebuildTimer->setInterval(0);
    connect(m_rebuildTimer, &QTimer::timeout, this, &KobosPage::rebuild);
    const auto schedule = [this] {
        m_rebuildTimer->start();
    };
    connect(m_controller->kobos(), &QAbstractItemModel::modelReset, this, schedule);
    connect(m_controller, &AppController::koboSyncChanged, this, schedule);
    connect(m_controller, &AppController::komgaChanged, this, schedule);
    rebuild();
}

void KobosPage::runSync(const QString &serial, const QString &action)
{
    m_signIn->setWaiting(true);
    m_lastSerial = serial;
    m_controller->runKoboSync(serial, action);
}

void KobosPage::rebuild()
{
    const auto &m = Ardoise::Theme::tokens().metrics;
    while (QLayoutItem *item = m_list->takeAt(0)) {
        delete item->widget();
        delete item;
    }

    // Settings of every Kobo.
    m_eject = new QCheckBox(i18nc("@option:check", "Eject after sync"));
    m_eject->setChecked(m_controller->ejectAfterSync());
    m_seriesOnConnect = new QCheckBox(i18nc("@option:check", "Set series when a Kobo is connected"));
    m_seriesOnConnect->setChecked(m_controller->seriesOnConnect());
    m_showSteps = new QCheckBox(i18nc("@option:check", "Show the steps to group new books by series"));
    m_showSteps->setChecked(m_controller->showSeriesSteps());
    connect(m_eject, &QCheckBox::clicked, m_controller, &AppController::setEjectAfterSync);
    connect(m_seriesOnConnect, &QCheckBox::clicked, m_controller, qOverload<bool>(&AppController::setSeriesOnConnect));
    connect(m_showSteps, &QCheckBox::clicked, m_controller, &AppController::setShowSeriesSteps);

    auto *general = new QWidget;
    auto *generalLayout = new QVBoxLayout(general);
    generalLayout->setContentsMargins(0, 0, 0, 0);
    generalLayout->setSpacing(m.spacing4);
    generalLayout->addWidget(m_eject);
    generalLayout->addWidget(note(i18n("A sync that changed a Kobo ejects it, so that it indexes its books.")));
    generalLayout->addSpacing(m.spacing8);
    generalLayout->addWidget(m_seriesOnConnect);
    generalLayout->addWidget(note(i18n("The Kobo groups books by series only once it has imported them: Kobold sets their series as soon as the Kobo is connected again, after a backup of its database.")));
    generalLayout->addSpacing(m.spacing8);
    generalLayout->addWidget(m_showSteps);
    generalLayout->addWidget(note(i18n("After a sync that copied books of a series, explains how to reconnect the Kobo so that they are grouped.")));
    m_list->addWidget(general);

    const bool komgaReady = m_controller->komgaState() == QLatin1String("ready");
    for (const QVariantMap &row : m_controller->kobos()->items()) {
        const QString serial = row.value(QStringLiteral("serial")).toString();
        const QString name = row.value(QStringLiteral("name")).toString();
        const bool connected = row.value(QStringLiteral("connected")).toBool();
        const bool koboSync = row.value(QStringLiteral("koboSync")).toBool();
        const bool sideloaded = row.value(QStringLiteral("sideloaded")).toBool();
        const QString syncMessage = row.value(QStringLiteral("koboSyncMessage")).toString();
        const QString profile = row.value(QStringLiteral("profile")).toString();
        const bool canChange = connected && !m_controller->koboSyncBusy() && komgaReady;
        const QString disabledReason = !connected ? i18n("Connect the Kobo first.") : !komgaReady ? i18n("Komga is not ready.") : QString();

        auto *card = new Ardoise::Panel;
        auto *cardLayout = new QVBoxLayout(card);
        cardLayout->setContentsMargins(m.spacing16, m.spacing12, m.spacing16, m.spacing16);
        cardLayout->setSpacing(m.spacing8);

        auto *title = new QLabel(name);
        Ardoise::Theme::applyTypography(title, Ardoise::TextRole::SectionTitle);
        cardLayout->addWidget(title);
        cardLayout->addWidget(note(connected ? i18nc("@info model, serial", "%1 · Serial %2, connected", row.value(QStringLiteral("model")).toString(), serial)
                                              : i18nc("@info model, serial", "%1 · Serial %2, not connected", row.value(QStringLiteral("model")).toString(), serial)));

        // Name.
        auto *nameRow = new QHBoxLayout;
        auto *nameField = new QLineEdit(name);
        auto *rename = new QPushButton(i18nc("@action:button", "Rename"));
        rename->setEnabled(false);
        nameRow->addWidget(new QLabel(i18nc("@label:textbox", "Name:")));
        nameRow->addWidget(nameField, 1);
        nameRow->addWidget(rename);
        cardLayout->addLayout(nameRow);
        auto *renameMessage = new QLabel;
        renameMessage->setWordWrap(true);
        renameMessage->hide();
        QPalette errorPalette = renameMessage->palette();
        errorPalette.setColor(QPalette::WindowText, Ardoise::Theme::tokens().colors.danger);
        renameMessage->setPalette(errorPalette);
        cardLayout->addWidget(renameMessage);
        connect(nameField, &QLineEdit::textChanged, rename, [rename, name](const QString &text) {
            rename->setEnabled(text != name);
        });
        connect(nameField, &QLineEdit::returnPressed, rename, &QPushButton::click);
        connect(rename, &QPushButton::clicked, this, [this, serial, nameField, renameMessage] {
            const QString message = m_controller->renameKobo(serial, nameField->text());
            renameMessage->setText(message);
            renameMessage->setVisible(!message.isEmpty());
        });

        // Comic profile.
        auto *profileRow = new QHBoxLayout;
        auto *profiles = new QComboBox;
        const QStringList known = m_controller->comicProfiles();
        profiles->addItem(i18nc("@item:inlistbox", "Automatic (from the model)"));
        profiles->addItems(known);
        profiles->setCurrentIndex(row.value(QStringLiteral("profileSource")).toString() == QLatin1String("override") ? int(known.indexOf(profile)) + 1 : 0);
        profileRow->addWidget(new QLabel(i18nc("@label:listbox", "Comic profile:")));
        profileRow->addWidget(profiles, 1);
        cardLayout->addLayout(profileRow);
        cardLayout->addWidget(note(profile.isEmpty() ? i18n("No profile: comics are skipped for this Kobo.") : i18n("Comics are converted with the KCC profile %1.", profile)));
        connect(profiles, &QComboBox::activated, this, [this, serial, known](int index) {
            m_controller->setComicProfile(serial, index == 0 ? QString() : known.at(index - 1));
        });

        // The books of the Kobo.
        auto *manage = new QPushButton(i18nc("@action:button", "Manage Books on the Kobo…"));
        manage->setEnabled(connected);
        manage->setObjectName(QStringLiteral("manageBooks"));
        cardLayout->addWidget(manage, 0, Qt::AlignLeft);
        cardLayout->addWidget(note(connected ? i18n("See every book of the Kobo, hide or show them, with a backup and a way to undo.") : i18n("Connect the Kobo first.")));
        connect(manage, &QPushButton::clicked, this, [this, serial] {
            Q_EMIT manageBooksRequested(serial);
        });

        auto *backup = new QCheckBox(i18nc("@option:check", "Back up the database before each sync"));
        backup->setChecked(row.value(QStringLiteral("backupBeforeSync")).toBool());
        cardLayout->addWidget(backup);
        cardLayout->addWidget(note(i18n("Backups older than 90 days are removed; the five most recent are kept.")));
        connect(backup, &QCheckBox::clicked, this, [this, serial](bool checked) {
            m_controller->setBackupBeforeSync(serial, checked);
        });

        // Komga sync belongs to this Kobo.
        auto *line = new QFrame;
        line->setFrameShape(QFrame::HLine);
        cardLayout->addWidget(line);
        auto *state = wrapped(i18nc("@label Komga sync: state", "Komga sync: %1", koboSync ? (!syncMessage.isEmpty() ? syncMessage : i18n("Installed")) : i18n("Not installed")));
        if (!syncMessage.isEmpty()) {
            state->setPalette(errorPalette);
        }
        cardLayout->addWidget(state);
        cardLayout->addWidget(note(i18n("EPUB books come from Komga over Wi-Fi; comics and PDF stay with Kobold. The selection does not apply to EPUB books.")));
        if (!disabledReason.isEmpty()) {
            cardLayout->addWidget(note(disabledReason));
        }

        auto *syncButtons = new QHBoxLayout;
        const auto addButton = [&](const QString &text, bool enabled, std::function<void()> action) {
            auto *button = new QPushButton(text);
            button->setEnabled(enabled);
            connect(button, &QPushButton::clicked, this, [action = std::move(action)] {
                action();
            });
            syncButtons->addWidget(button);
        };
        if (!koboSync) {
            addButton(i18nc("@action:button", "Install"), canChange, [this, serial] {
                runSync(serial, QStringLiteral("install"));
            });
        } else {
            addButton(i18nc("@action:button", "Reinstall"), canChange, [this, serial] {
                runSync(serial, QStringLiteral("reinstall"));
            });
            addButton(i18nc("@action:button", "Uninstall"), canChange, [this, serial] {
                runSync(serial, QStringLiteral("uninstall"));
            });
            const bool canAsk = !m_controller->koboSyncBusy() && komgaReady;
            addButton(i18nc("@action:button", "Change Key…"), canAsk, [this, serial] {
                runSync(serial, QStringLiteral("changeKey"));
            });
            addButton(i18nc("@action:button", "Force Full Sync…"), canAsk, [this, serial, name] {
                QMessageBox box(QMessageBox::Question, i18nc("@title:dialog", "Force Full Sync"), i18n("%1 will download every book again from Komga at its next sync.", name), QMessageBox::NoButton, this);
                auto *force = box.addButton(i18nc("@action:button", "Force Full Sync"), QMessageBox::AcceptRole);
                box.addButton(i18nc("@action:button", "Cancel"), QMessageBox::RejectRole);
                box.exec();
                if (box.clickedButton() == static_cast<QAbstractButton *>(force)) {
                    m_lastSerial = serial;
                    m_controller->runKoboSync(serial, QStringLiteral("reset"));
                }
            });
        }
        syncButtons->addStretch(1);
        cardLayout->addLayout(syncButtons);
        if (koboSync) {
            cardLayout->addWidget(note(i18n("Change Key creates a new Komga key for this Kobo; the former one can then be deleted in Komga.")));
        }

        // Sideload mode and the Komga sync exclude each other.
        auto *sideloadLine = new QFrame;
        sideloadLine->setFrameShape(QFrame::HLine);
        cardLayout->addWidget(sideloadLine);
        cardLayout->addWidget(wrapped(i18nc("@label sideload mode: state", "Sideload mode: %1", sideloaded ? i18nc("@item sideload mode state", "On") : i18nc("@item sideload mode state", "Off"))));
        cardLayout->addWidget(note(i18n("The Kobo reads its own books without a Kobo account; Home becomes My Books and Discover becomes Activity. The Kobo no longer syncs, so it cannot be used with the Komga sync: turning one on turns the other off. The original configuration file is kept in .kobold on the Kobo.")));
        auto *sideloadButtons = new QHBoxLayout;
        auto *sideloadButton = new QPushButton(sideloaded ? i18nc("@action:button", "Turn Off Sideload Mode") : i18nc("@action:button", "Turn On Sideload Mode"));
        sideloadButton->setEnabled(connected && !m_controller->koboSyncBusy());
        connect(sideloadButton, &QPushButton::clicked, this, [this, serial, sideloaded, koboSync, name] {
            if (!sideloaded && koboSync) {
                QMessageBox box(QMessageBox::Question, i18nc("@title:dialog", "Turn On Sideload Mode"), i18n("%1 uses the Komga sync. Sideload mode removes it. Continue?", name), QMessageBox::NoButton, this);
                auto *accept = box.addButton(i18nc("@action:button", "Turn On Sideload Mode"), QMessageBox::AcceptRole);
                box.addButton(i18nc("@action:button", "Cancel"), QMessageBox::RejectRole);
                box.exec();
                if (box.clickedButton() != static_cast<QAbstractButton *>(accept)) {
                    return;
                }
            }
            m_lastSerial = serial;
            m_controller->runKoboSync(serial, sideloaded ? QStringLiteral("sideloadOff") : QStringLiteral("sideloadOn"));
        });
        sideloadButtons->addWidget(sideloadButton);
        sideloadButtons->addStretch(1);
        cardLayout->addLayout(sideloadButtons);

        if (m_lastSerial == serial && (m_controller->koboSyncBusy() || !m_controller->koboSyncResult().isEmpty())) {
            auto *result = wrapped(m_controller->koboSyncBusy() ? i18n("Working…") : m_controller->koboSyncResult());
            if (!m_controller->koboSyncBusy() && !m_controller->koboSyncResultOk()) {
                result->setPalette(errorPalette);
            }
            cardLayout->addWidget(result);
        }
        m_list->addWidget(card);
    }

    if (m_controller->kobos()->items().isEmpty()) {
        m_list->addWidget(wrapped(i18n("No Kobo known yet. Plug one in, then use Look for Kobos in the toolbar.")));
    }
    m_list->addStretch(1);
}

} // namespace Kobold::Widgets
