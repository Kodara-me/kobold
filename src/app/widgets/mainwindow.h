// SPDX-License-Identifier: MIT

#pragma once

#include <Ardoise/MainWindow.h>

class QComboBox;
class QLabel;
class QPushButton;
class QSplitter;

namespace Ardoise
{
class InlineMessage;
}

namespace Kobold
{
class AppController;
}

namespace Kobold::Widgets
{

class KoboBooksWindow;
class ParentalPinDialog;
class SettingsDialog;
class ShelfEditorDialog;
class ShelfLookupDialog;
class SignInDialog;

// One main window: toolbar, sidebar, content and current Kobo pane (SPEC-APP.md §4).
class MainWindow : public Ardoise::MainWindow
{
    Q_OBJECT

public:
    explicit MainWindow(AppController *controller);

protected:
    void closeEvent(QCloseEvent *event) override;

private:
    void openSettings(const QString &moduleId = QString());
    void openBooks(const QString &serial);
    void rebuildKobos();
    void updateKoboState();
    void updateMessages();
    void updateLock();
    bool canRun() const;

    AppController *m_controller;
    QComboBox *m_kobos;
    QLabel *m_koboStatus;
    QPushButton *m_mount;
    QPushButton *m_eject;
    QPushButton *m_sync;
    QPushButton *m_preview;
    QPushButton *m_lock;
    ParentalPinDialog *m_pin = nullptr;
    ShelfEditorDialog *m_shelfEditor = nullptr;
    ShelfLookupDialog *m_lookup = nullptr;
    Ardoise::InlineMessage *m_komgaMessage;
    Ardoise::InlineMessage *m_koboSyncMessage;
    QSplitter *m_split;
    SettingsDialog *m_settings = nullptr;
    KoboBooksWindow *m_booksWindow = nullptr;
    SignInDialog *m_signIn;
};

} // namespace Kobold::Widgets
