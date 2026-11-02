// SPDX-License-Identifier: MIT

#include "shelvespage.h"

#include "appcontroller.h"
#include "shelfeditcontroller.h"

#include <Ardoise/Panel.h>
#include <Ardoise/Theme.h>

#include <KLocalizedString>

#include <QFileDialog>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QScrollArea>
#include <QTimer>
#include <QUrl>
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

QLabel *wrapped(const QString &text)
{
    auto *label = new QLabel(text);
    label->setWordWrap(true);
    return label;
}

QLabel *heading(const QString &text)
{
    auto *label = new QLabel(text);
    Ardoise::Theme::applyTypography(label, Ardoise::TextRole::SectionTitle);
    return label;
}

QLabel *errorLabel()
{
    auto *label = new QLabel;
    label->setWordWrap(true);
    QPalette palette = label->palette();
    palette.setColor(QPalette::WindowText, Ardoise::Theme::tokens().colors.danger);
    label->setPalette(palette);
    label->hide();
    return label;
}

void showText(QLabel *label, const QString &text)
{
    label->setText(text);
    label->setVisible(!text.isEmpty());
}
}

ShelvesPage::ShelvesPage(AppController *controller, QWidget *parent)
    : QWidget(parent)
    , m_controller(controller)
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
    connect(m_rebuildTimer, &QTimer::timeout, this, &ShelvesPage::rebuild);
    const auto schedule = [this] {
        // Not while a field is being typed in.
        if (!(m_name && m_name->hasFocus()) && !(m_comicVineKey && m_comicVineKey->hasFocus())) {
            m_rebuildTimer->start();
        }
    };
    connect(m_controller, &AppController::shelvesChanged, this, schedule);
    connect(m_controller->shelfEditor(), &ShelfEditController::comicVineKeyChanged, this, schedule);
    rebuild();
}

void ShelvesPage::showEvent(QShowEvent *event)
{
    QWidget::showEvent(event);
    m_controller->shelfEditor()->loadComicVineKey();
}

void ShelvesPage::addShelf()
{
    const QUrl folder = QFileDialog::getExistingDirectoryUrl(this, i18nc("@title:window", "Choose the Shelf's Folder"));
    if (folder.isEmpty()) {
        return;
    }
    const QString message = m_controller->addShelf(m_name->text(), folder);
    showText(m_addMessage, message);
    if (message.isEmpty()) {
        m_name->clear();
    }
}

void ShelvesPage::exportEdits()
{
    const QUrl file = QFileDialog::getSaveFileUrl(this, i18nc("@title:window", "Export the Shelf Edits"), QUrl(), i18n("Kobold shelf edits (*.json)"));
    if (file.isEmpty()) {
        return;
    }
    const QString message = m_controller->shelfEditor()->exportEdits(file);
    m_editsMessage->setText(message.isEmpty() ? i18n("Edits exported.") : message);
    m_editsMessage->show();
}

void ShelvesPage::importEdits()
{
    const QUrl file = QFileDialog::getOpenFileUrl(this, i18nc("@title:window", "Import Shelf Edits"), QUrl(), i18n("Kobold shelf edits (*.json)"));
    if (file.isEmpty()) {
        return;
    }
    const QString message = m_controller->shelfEditor()->importEdits(file);
    m_editsMessage->setText(message.isEmpty() ? m_controller->shelfEditor()->message() : message);
    m_editsMessage->show();
}

void ShelvesPage::rebuild()
{
    const auto &m = Ardoise::Theme::tokens().metrics;
    while (QLayoutItem *item = m_list->takeAt(0)) {
        delete item->widget();
        delete item;
    }
    const bool scanning = m_controller->shelfScanning();
    const QList<QVariantMap> shelves = m_controller->shelves()->items();

    m_list->addWidget(heading(i18nc("@title", "Shelves")));

    // No shelf yet: one click makes a folder for Kobold (SPEC-SHELF.md §2.1).
    m_addMessage = errorLabel();
    if (shelves.isEmpty()) {
        auto *create = new QPushButton(i18nc("@action:button", "Create a Kobold Library"));
        create->setEnabled(!scanning);
        create->setObjectName(QStringLiteral("createKoboldLibrary"));
        connect(create, &QPushButton::clicked, this, [this] {
            showText(m_addMessage, m_controller->createKoboldLibrary());
        });
        m_list->addWidget(create, 0, Qt::AlignLeft);
        m_list->addWidget(note(i18n("Creates the folder \"%1\" in %2, with its own icon, and adds it as a shelf. Put books there, then rescan.",
                                    i18nc("@info folder and shelf name", "Kobold Library"),
                                    m_controller->koboldLibraryParent())));
    }

    m_list->addWidget(note(i18n("A shelf is a folder of books outside Komga, on this computer or on a network share mounted by the system. Kobold reads it and never changes it.")));
    auto *addRow = new QHBoxLayout;
    m_name = new QLineEdit;
    // Optional: the folder's name otherwise.
    addRow->addWidget(new QLabel(i18nc("@label:textbox", "Name (optional):")));
    addRow->addWidget(m_name, 1);
    auto *add = new QPushButton(i18nc("@action:button", "Add Shelf…"));
    add->setEnabled(!scanning);
    addRow->addWidget(add);
    m_list->addLayout(addRow);
    connect(add, &QPushButton::clicked, this, &ShelvesPage::addShelf);
    m_list->addWidget(note(i18n("Choose the folder, then Kobold scans it. Without a name, the shelf takes the folder's name.")));
    m_list->addWidget(m_addMessage);
    if (!m_controller->shelfScanStatus().isEmpty()) {
        m_list->addWidget(wrapped(m_controller->shelfScanStatus()));
    }

    for (const QVariantMap &shelf : shelves) {
        const qint64 id = shelf.value(QStringLiteral("id")).toLongLong();
        const QString name = shelf.value(QStringLiteral("name")).toString();
        const int books = shelf.value(QStringLiteral("books")).toInt();
        const QString lastScan = shelf.value(QStringLiteral("lastScan")).toString();
        const bool available = shelf.value(QStringLiteral("available")).toBool();

        auto *card = new Ardoise::Panel;
        auto *cardLayout = new QVBoxLayout(card);
        cardLayout->setContentsMargins(m.spacing16, m.spacing12, m.spacing16, m.spacing16);
        cardLayout->setSpacing(m.spacing8);
        cardLayout->addWidget(heading(name));
        cardLayout->addWidget(wrapped(shelf.value(QStringLiteral("path")).toString()));
        auto *state = wrapped(!available             ? i18n("Unavailable: is the share mounted?")
                                  : lastScan.isEmpty() ? i18np("1 book", "%1 books", books)
                                                       : i18n("%1, scanned %2", i18np("1 book", "%1 books", books), lastScan));
        if (!available) {
            QPalette palette = state->palette();
            palette.setColor(QPalette::WindowText, Ardoise::Theme::tokens().colors.danger);
            state->setPalette(palette);
        } else {
            state->setEnabled(false);
        }
        cardLayout->addWidget(state);

        auto *rename = new QPushButton(i18nc("@action:button", "Rename"));
        auto *nameField = new QLineEdit(name);
        auto *renameMessage = errorLabel();
        rename->setEnabled(false);
        auto *renameRow = new QHBoxLayout;
        renameRow->addWidget(new QLabel(i18nc("@label:textbox", "Name:")));
        renameRow->addWidget(nameField, 1);
        renameRow->addWidget(rename);
        cardLayout->addLayout(renameRow);
        cardLayout->addWidget(renameMessage);
        connect(nameField, &QLineEdit::textChanged, rename, [rename, name](const QString &text) {
            rename->setEnabled(!text.trimmed().isEmpty() && text != name);
        });
        connect(nameField, &QLineEdit::returnPressed, rename, &QPushButton::click);
        connect(rename, &QPushButton::clicked, this, [this, id, nameField, renameMessage] {
            showText(renameMessage, m_controller->renameShelf(id, nameField->text()));
        });

        auto *buttons = new QHBoxLayout;
        auto *rescan = new QPushButton(i18nc("@action:button", "Rescan"));
        rescan->setEnabled(!scanning);
        auto *remove = new QPushButton(i18nc("@action:button", "Remove Shelf"));
        remove->setEnabled(!scanning);
        remove->setToolTip(i18n("Kobold forgets this shelf; its files are not touched."));
        buttons->addWidget(rescan);
        buttons->addWidget(remove);
        buttons->addStretch(1);
        cardLayout->addLayout(buttons);
        connect(rescan, &QPushButton::clicked, this, [this, id] {
            m_controller->scanShelf(id);
        });
        connect(remove, &QPushButton::clicked, this, [this, id] {
            m_controller->removeShelf(id);
        });
        m_list->addWidget(card);
    }

    // Edits move between computers as a file (SPEC-SHELF.md §5).
    m_editsMessage = wrapped(QString());
    m_editsMessage->hide();
    m_comicVineKey = nullptr;
    if (!shelves.isEmpty()) {
        m_list->addWidget(heading(i18nc("@title:group", "Edits and Online Lookup")));
        auto *edits = new QHBoxLayout;
        auto *exportButton = new QPushButton(i18nc("@action:button", "Export Edits…"));
        exportButton->setToolTip(i18n("Your edits and the values accepted online, with their covers, in one file for another computer."));
        auto *importButton = new QPushButton(i18nc("@action:button", "Import Edits…"));
        importButton->setToolTip(i18n("Shelves of the same name get the edits; books are found even when they moved."));
        edits->addWidget(exportButton);
        edits->addWidget(importButton);
        edits->addStretch(1);
        m_list->addLayout(edits);
        connect(exportButton, &QPushButton::clicked, this, &ShelvesPage::exportEdits);
        connect(importButton, &QPushButton::clicked, this, &ShelvesPage::importEdits);
        m_list->addWidget(m_editsMessage);

        const bool hasKey = m_controller->shelfEditor()->hasComicVineKey();
        m_comicVineKey = new QLineEdit;
        m_comicVineKey->setEchoMode(QLineEdit::Password);
        auto *saveKey = new QPushButton(hasKey ? i18nc("@action:button", "Remove the Key") : i18nc("@action:button", "Save the Key"));
        saveKey->setEnabled(hasKey);
        auto *keyRow = new QHBoxLayout;
        keyRow->addWidget(new QLabel(i18nc("@label:textbox", "ComicVine API key:")));
        keyRow->addWidget(m_comicVineKey, 1);
        keyRow->addWidget(saveKey);
        m_list->addLayout(keyRow);
        m_list->addWidget(note(hasKey ? i18n("A key is stored in the keychain. Comics are looked up on ComicVine.")
                                      : i18n("Optional: comics are looked up on ComicVine with your free key (comicvine.gamespot.com/api); without it, on the book sources.")));
        connect(m_comicVineKey, &QLineEdit::textChanged, saveKey, [saveKey, hasKey, this](const QString &text) {
            saveKey->setText(text.trimmed().isEmpty() && hasKey ? i18nc("@action:button", "Remove the Key") : i18nc("@action:button", "Save the Key"));
            saveKey->setEnabled(!text.trimmed().isEmpty() || hasKey);
        });
        connect(m_comicVineKey, &QLineEdit::returnPressed, saveKey, &QPushButton::click);
        connect(saveKey, &QPushButton::clicked, this, [this] {
            m_controller->shelfEditor()->setComicVineKey(m_comicVineKey->text());
            m_comicVineKey->clear();
        });
    }
    m_list->addStretch(1);
}

} // namespace Kobold::Widgets
