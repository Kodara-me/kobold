// SPDX-License-Identifier: MIT

#pragma once

#include <Ardoise/Dialog.h>

class QListWidget;
class QStackedWidget;

namespace Kobold
{
class AppController;
}

namespace Kobold::Widgets
{

class ParentalPinDialog;
class SignInDialog;

// The settings, one page per module (SPEC-APP.md §10): a list of modules and their pages.
class SettingsDialog : public Ardoise::Dialog
{
    Q_OBJECT

public:
    SettingsDialog(AppController *controller, SignInDialog *signIn, ParentalPinDialog *pin, QWidget *parent = nullptr);

    // Shows the page with this module id ("komga", ...); an unknown or empty id keeps the current one.
    void showModule(const QString &moduleId);

Q_SIGNALS:
    // The window of the books of this Kobo is wanted (SPEC-KOBO-BOOKS.md §6).
    void manageBooksRequested(const QString &serial);

private:
    void addModule(const QString &moduleId, const QString &title, QWidget *page);

    QListWidget *m_modules;
    QStackedWidget *m_pages;
};

} // namespace Kobold::Widgets
