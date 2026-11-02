// SPDX-License-Identifier: MIT

#include "mainwindow.h"

#include "appcontroller.h"
#include "contentpane.h"
#include "coverloader.h"
#include "kobobookswindow.h"
#include "kobopane.h"
#include "parentalpindialog.h"
#include "shelfeditordialog.h"
#include "shelflookupdialog.h"
#include "removaldialog.h"
#include "settingsdialog.h"
#include "sidebarpane.h"
#include "signindialog.h"
#include "syncprogressdialog.h"
#include "syncresultdialog.h"

#include <Ardoise/IconButton.h>
#include <Ardoise/InlineMessage.h>
#include <Ardoise/Panel.h>
#include <Ardoise/PrimaryButton.h>
#include <Ardoise/Theme.h>

#include <KLocalizedString>

#include <QCloseEvent>
#include <QComboBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QMessageBox>
#include <QPushButton>
#include <QSignalBlocker>
#include <QSplitter>
#include <QVBoxLayout>

namespace Kobold::Widgets
{

MainWindow::MainWindow(AppController *controller)
    : m_controller(controller)
    , m_kobos(new QComboBox)
    , m_koboStatus(new QLabel)
    , m_mount(new QPushButton(i18nc("@action:button", "Mount")))
    , m_eject(new QPushButton(i18nc("@action:button", "Eject")))
    , m_sync(new Ardoise::PrimaryButton(i18nc("@action:button", "Sync")))
    , m_preview(new QPushButton(i18nc("@action:button", "Preview")))
    , m_lock(new QPushButton)
    , m_komgaMessage(new Ardoise::InlineMessage)
    , m_koboSyncMessage(new Ardoise::InlineMessage)
    , m_split(new QSplitter(Qt::Horizontal))
    , m_signIn(new SignInDialog(controller, this))
{
    m_pin = new ParentalPinDialog(controller, this);
    new SyncProgressDialog(controller, this);
    new SyncResultDialog(controller, this);
    new RemovalDialog(controller, this);
    const auto &m = Ardoise::Theme::tokens().metrics;
    setWindowTitle(i18n("Kobold"));
    resize(1180, 720);
    setMinimumSize(640, 420);

    auto *root = new QWidget;
    auto *rootLayout = new QVBoxLayout(root);
    rootLayout->setContentsMargins(m.spacing12, m.spacing12, m.spacing12, m.spacing12);
    rootLayout->setSpacing(m.spacing8);

    // Toolbar.
    auto *bar = new QHBoxLayout;
    bar->setSpacing(m.spacing8);
    m_kobos->setMinimumWidth(240);
    m_kobos->setAccessibleName(i18n("Current Kobo"));
    m_kobos->setToolTip(i18n("The Kobo whose selection is shown and synced"));
    auto *refresh = new Ardoise::IconButton(Ardoise::Icon::Refresh, i18nc("@action:button", "Look for Kobos"));
    // Every control of the bar has the height of the icon buttons.
    for (QWidget *control : {static_cast<QWidget *>(m_kobos), static_cast<QWidget *>(m_mount), static_cast<QWidget *>(m_eject), static_cast<QWidget *>(m_sync), static_cast<QWidget *>(m_preview)}) {
        control->setFixedHeight(m.controlHeight);
    }
    bar->addWidget(m_kobos);
    bar->addWidget(refresh);
    bar->addWidget(m_koboStatus);
    bar->addWidget(m_mount);
    bar->addWidget(m_eject);
    bar->addStretch(1);
    // Parental control, once turned on (SPEC-PARENTAL.md section 4).
    m_lock->setFixedHeight(m.controlHeight);
    bar->addWidget(m_lock);
    bar->addWidget(m_preview);
    bar->addWidget(m_sync);
    auto *settings = new Ardoise::IconButton(Ardoise::Icon::Settings, i18nc("@action:button", "Settings"));
    bar->addWidget(settings);
    rootLayout->addLayout(bar);

    m_komgaMessage->setCloseButtonVisible(false);
    m_koboSyncMessage->setTone(Ardoise::MessageTone::Warning);
    m_koboSyncMessage->setCloseButtonVisible(true);
    rootLayout->addWidget(m_komgaMessage);
    rootLayout->addWidget(m_koboSyncMessage);

    // Three panes, each on its own panel.
    const auto panel = [&](QWidget *content) {
        auto *p = new Ardoise::Panel;
        auto *l = new QVBoxLayout(p);
        l->setContentsMargins(0, 0, 0, 0);
        l->addWidget(content);
        return p;
    };
    m_split->setChildrenCollapsible(false);
    m_split->addWidget(panel(new SidebarPane(m_controller)));
    auto *covers = new CoverLoader(m_controller->thumbnails(), this);
    m_shelfEditor = new ShelfEditorDialog(m_controller, covers, this);
    m_lookup = new ShelfLookupDialog(m_controller, this);
    connect(m_shelfEditor, &ShelfEditorDialog::findMetadata, m_lookup, &ShelfLookupDialog::start);
    m_split->addWidget(panel(new ContentPane(m_controller, covers, m_shelfEditor, m_lookup)));
    m_split->addWidget(panel(new KoboPane(m_controller, covers)));
    m_split->setStretchFactor(1, 1);
    m_split->setSizes({m.sidebarWidthDefault, 520, m.inspectorWidthDefault});
    rootLayout->addWidget(m_split, 1);

    setContentWidget(root);

    connect(m_kobos, &QComboBox::activated, this, [this](int index) {
        m_controller->setCurrentKobo(m_kobos->itemData(index).toString());
    });
    connect(refresh, &QToolButton::clicked, m_controller, &AppController::reloadKobos);
    connect(m_mount, &QPushButton::clicked, this, [this] {
        m_controller->mountKobo(m_controller->currentKoboMountable() ? m_controller->currentKobo() : QString());
    });
    connect(m_eject, &QPushButton::clicked, m_controller, &AppController::ejectCurrentKobo);
    connect(m_sync, &QPushButton::clicked, this, [this] {
        m_controller->sync(false);
    });
    connect(m_preview, &QPushButton::clicked, this, [this] {
        m_controller->sync(true);
    });
    connect(settings, &QToolButton::clicked, this, [this] {
        openSettings();
    });
    connect(m_komgaMessage, &Ardoise::InlineMessage::actionTriggered, this, [this] {
        openSettings(QStringLiteral("komga"));
    });
    connect(m_koboSyncMessage, &Ardoise::InlineMessage::actionTriggered, this, [this] {
        m_signIn->setWaiting(true);
        m_controller->runKoboSync(m_controller->currentKobo(), m_controller->currentKoboSyncFix());
    });

    connect(m_lock, &QPushButton::clicked, this, [this] {
        if (m_controller->parentalLocked()) {
            m_pin->ask(ParentalPinDialog::Mode::Unlock);
        } else {
            m_controller->lockParental();
        }
    });
    connect(m_controller, &AppController::parentalChanged, this, &MainWindow::updateLock);
    connect(m_controller->kobos(), &QAbstractItemModel::modelReset, this, &MainWindow::rebuildKobos);
    connect(m_controller, &AppController::currentKoboChanged, this, &MainWindow::updateKoboState);
    connect(m_controller, &AppController::koboSyncChanged, this, &MainWindow::updateMessages);
    // Sync needs Komga ready as well as a connected Kobo.
    connect(m_controller, &AppController::komgaChanged, this, &MainWindow::updateKoboState);
    connect(m_controller, &AppController::busyChanged, this, &MainWindow::updateKoboState);
    // Series set in the Kobo's library when it is connected again (SPEC-KOBO-BOOKS.md §3.2).
    connect(m_controller, &AppController::seriesSetOnConnect, this, [this](bool ok, const QString &message) {
        m_komgaMessage->setActions({});
        m_komgaMessage->setTone(ok ? Ardoise::MessageTone::Success : Ardoise::MessageTone::Error);
        m_komgaMessage->setText(message);
    });
    connect(m_controller, &AppController::mountResult, this, [this](bool ok, const QString &message) {
        m_komgaMessage->setTone(ok ? Ardoise::MessageTone::Success : Ardoise::MessageTone::Error);
        m_komgaMessage->setText(message);
    });

    rebuildKobos();
    updateMessages();
    updateLock();
}

void MainWindow::openSettings(const QString &moduleId)
{
    if (!m_settings) {
        m_settings = new SettingsDialog(m_controller, m_signIn, m_pin, this);
        connect(m_settings, &SettingsDialog::manageBooksRequested, this, &MainWindow::openBooks);
    }
    m_settings->showModule(moduleId);
    m_settings->show();
    m_settings->raise();
    m_settings->activateWindow();
}

void MainWindow::openBooks(const QString &serial)
{
    if (!m_booksWindow) {
        m_booksWindow = new KoboBooksWindow(m_controller, this);
        m_booksWindow->setWindowFlag(Qt::Window);
    }
    m_booksWindow->openKobo(serial);
}

bool MainWindow::canRun() const
{
    return m_controller->currentKoboConnected() && !m_controller->busy() && m_controller->komgaState() == QLatin1String("ready");
}

void MainWindow::rebuildKobos()
{
    const QSignalBlocker blocker(m_kobos);
    m_kobos->clear();
    for (const QVariantMap &row : m_controller->kobos()->items()) {
        const QString name = row.value(QStringLiteral("name")).toString();
        const QString model = row.value(QStringLiteral("model")).toString();
        const QString label = row.value(QStringLiteral("connected")).toBool() ? i18nc("@item Kobo name — model", "%1 — %2 (connected)", name, model)
                                                                                : i18nc("@item Kobo name — model", "%1 — %2", name, model);
        m_kobos->addItem(label, row.value(QStringLiteral("serial")));
    }
    if (m_kobos->count() == 0) {
        m_kobos->addItem(i18n("No Kobo known yet"));
    }
    const int current = m_kobos->findData(m_controller->currentKobo());
    m_kobos->setCurrentIndex(current);
    m_kobos->setEnabled(m_kobos->count() > 0 && !m_controller->kobos()->items().isEmpty() && !m_controller->busy());
    updateKoboState();
}

void MainWindow::updateKoboState()
{
    const QString serial = m_controller->currentKobo();
    const bool connected = m_controller->currentKoboConnected();
    m_koboStatus->setText(serial.isEmpty()                         ? i18n("Plug in a Kobo")
                              : connected                          ? i18n("Connected")
                              : m_controller->currentKoboMountable() ? i18n("Plugged in, not mounted")
                                                                     : i18n("Not connected"));
    m_koboStatus->setEnabled(connected);
    m_mount->setVisible(m_controller->currentKoboMountable() || (serial.isEmpty() && m_controller->unknownUnmountedCount() > 0));
    m_mount->setEnabled(!m_controller->busy());
    m_eject->setVisible(connected);
    m_eject->setEnabled(!m_controller->busy());
    m_sync->setEnabled(canRun());
    m_preview->setEnabled(canRun());
    const int index = m_kobos->findData(serial);
    if (index >= 0) {
        const QSignalBlocker blocker(m_kobos);
        m_kobos->setCurrentIndex(index);
    }
    updateMessages();
}

void MainWindow::updateLock()
{
    m_lock->setVisible(m_controller->parentalEnabled());
    const bool locked = m_controller->parentalLocked();
    m_lock->setText(locked ? i18nc("@action:button", "Unlock") : i18nc("@action:button", "Lock"));
    m_lock->setToolTip(locked ? i18n("Adult content is hidden; enter the PIN to show it") : i18n("Hide adult content again"));
}

void MainWindow::updateMessages()
{
    const QString state = m_controller->komgaState();
    if (state == QLatin1String("ready")) {
        if (m_komgaMessage->tone() != Ardoise::MessageTone::Success) {
            m_komgaMessage->setText(QString());
        }
    } else {
        m_komgaMessage->setTone(state == QLatin1String("error") ? Ardoise::MessageTone::Error
                                : state == QLatin1String("noKey") ? Ardoise::MessageTone::Warning
                                                                   : Ardoise::MessageTone::Info);
        m_komgaMessage->setActions(state == QLatin1String("connecting") ? QStringList() : QStringList{i18nc("@action:button", "Komga Settings…")});
        m_komgaMessage->setText(state == QLatin1String("connecting") ? i18n("Connecting to Komga…") : m_controller->komgaMessage());
    }

    const QString sync = m_controller->currentKoboSyncMessage();
    m_koboSyncMessage->setText(sync);
    if (!sync.isEmpty()) {
        m_koboSyncMessage->setActions({m_controller->currentKoboSyncFix() == QLatin1String("reinstall") ? i18nc("@action:button", "Reinstall")
                                                                                                       : i18nc("@action:button", "Change Key…")});
        m_koboSyncMessage->setActionsEnabled(!m_controller->koboSyncBusy() && m_controller->currentKoboConnected());
    }
}

void MainWindow::closeEvent(QCloseEvent *event)
{
    // An operation must not be cut by closing the window (SPEC-APP.md §8).
    if (m_controller->busy()) {
        const auto answer = QMessageBox::question(this,
                                                  i18nc("@title:window", "Operation in Progress"),
                                                  i18n("Kobold is still working with the Kobo. Quitting now may leave the sync unfinished."),
                                                  QMessageBox::Close | QMessageBox::Cancel,
                                                  QMessageBox::Cancel);
        if (answer != QMessageBox::Close) {
            event->ignore();
            return;
        }
    }
    Ardoise::MainWindow::closeEvent(event);
}

} // namespace Kobold::Widgets
