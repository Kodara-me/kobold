// SPDX-License-Identifier: MIT

#pragma once

#include <QWidget>

class QCheckBox;
class QTimer;
class QVBoxLayout;

namespace Kobold
{
class AppController;
}

namespace Kobold::Widgets
{

class SignInDialog;

// Settings: known Kobos, their names, comic profiles and Komga sync (SPEC-APP.md §10,
// SPEC-KOBO-SYNC.md §8).
class KobosPage : public QWidget
{
    Q_OBJECT

public:
    KobosPage(AppController *controller, SignInDialog *signIn, QWidget *parent = nullptr);

Q_SIGNALS:
    // The window of the books of this Kobo is wanted (SPEC-KOBO-BOOKS.md §6).
    void manageBooksRequested(const QString &serial);

private:
    void rebuild();
    void runSync(const QString &serial, const QString &action);

    AppController *m_controller;
    SignInDialog *m_signIn;
    QWidget *m_content;
    QVBoxLayout *m_list;
    QTimer *m_rebuildTimer;
    // The Kobo of the last Komga sync action, whose card shows the outcome.
    QString m_lastSerial;
    QCheckBox *m_eject = nullptr;
    QCheckBox *m_seriesOnConnect = nullptr;
    QCheckBox *m_showSteps = nullptr;
};

} // namespace Kobold::Widgets
