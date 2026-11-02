// SPDX-License-Identifier: MIT

#include "settingsdialog.h"

#include "aboutpage.h"
#include "appearancepage.h"
#include "cachepage.h"
#include "diagnosticspage.h"
#include "komgapage.h"
#include "kobospage.h"
#include "parentalpage.h"
#include "shelvespage.h"

#include <Ardoise/Theme.h>

#include <KLocalizedString>

#include <QHBoxLayout>
#include <QListWidget>
#include <QStackedWidget>

namespace Kobold::Widgets
{

namespace
{
constexpr int ModuleRole = Qt::UserRole + 1;
}

SettingsDialog::SettingsDialog(AppController *controller, SignInDialog *signIn, ParentalPinDialog *pin, QWidget *parent)
    : Ardoise::Dialog(parent)
    , m_modules(new QListWidget)
    , m_pages(new QStackedWidget)
{
    const auto &m = Ardoise::Theme::tokens().metrics;
    setWindowTitle(i18nc("@title:window", "Settings"));
    resize(820, 560);

    auto *content = new QWidget;
    auto *layout = new QHBoxLayout(content);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(m.spacing16);
    m_modules->setFixedWidth(200);
    m_modules->setFrameShape(QFrame::NoFrame);
    // The dialog surface shows through.
    QPalette modulesPalette = m_modules->palette();
    modulesPalette.setColor(QPalette::Base, Qt::transparent);
    m_modules->setPalette(modulesPalette);
    m_modules->viewport()->setAutoFillBackground(false);
    layout->addWidget(m_modules);
    layout->addWidget(m_pages, 1);
    setContentWidget(content);

    addModule(QStringLiteral("komga"), i18nc("@action:button", "Komga"), new KomgaPage(controller));
    auto *kobos = new KobosPage(controller, signIn);
    addModule(QStringLiteral("kobos"), i18nc("@action:button", "Kobos"), kobos);
    connect(kobos, &KobosPage::manageBooksRequested, this, &SettingsDialog::manageBooksRequested);
    addModule(QStringLiteral("shelves"), i18nc("@action:button", "Shelves"), new ShelvesPage(controller));
    addModule(QStringLiteral("parental"), i18nc("@action:button", "Parental Control"), new ParentalPage(controller, pin));
    addModule(QStringLiteral("appearance"), i18nc("@action:button", "Appearance"), new AppearancePage(controller));
    addModule(QStringLiteral("diagnostics"), i18nc("@action:button", "Diagnostics"), new DiagnosticsPage(controller));
    addModule(QStringLiteral("cache"), i18nc("@action:button", "Cover Cache"), new CachePage(controller));
    addModule(QStringLiteral("about"), i18nc("@action:button", "About Kobold"), new AboutPage(controller));

    connect(m_modules, &QListWidget::currentRowChanged, m_pages, &QStackedWidget::setCurrentIndex);
    m_modules->setCurrentRow(0);
}

void SettingsDialog::addModule(const QString &moduleId, const QString &title, QWidget *page)
{
    auto *item = new QListWidgetItem(title, m_modules);
    item->setData(ModuleRole, moduleId);
    m_pages->addWidget(page);
}

void SettingsDialog::showModule(const QString &moduleId)
{
    for (int i = 0; i < m_modules->count(); ++i) {
        if (m_modules->item(i)->data(ModuleRole).toString() == moduleId) {
            m_modules->setCurrentRow(i);
            return;
        }
    }
}

} // namespace Kobold::Widgets
