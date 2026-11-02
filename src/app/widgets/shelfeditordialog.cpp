// SPDX-License-Identifier: MIT

#include "shelfeditordialog.h"

#include "appcontroller.h"
#include "coverloader.h"
#include "shelfeditcontroller.h"

#include <Ardoise/IconButton.h>
#include <Ardoise/InlineMessage.h>
#include <Ardoise/PrimaryButton.h>
#include <Ardoise/Theme.h>

#include <KLocalizedString>

#include <QFileDialog>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QScrollArea>
#include <QSpinBox>
#include <QTimer>
#include <QVBoxLayout>

namespace Kobold::Widgets
{

ShelfEditorDialog::ShelfEditorDialog(AppController *controller, CoverLoader *covers, QWidget *parent)
    : Ardoise::Dialog(parent)
    , m_controller(controller)
    , m_editor(controller->shelfEditor())
    , m_covers(covers)
    , m_error(new Ardoise::InlineMessage)
    , m_coverBox(new QWidget)
    , m_cover(new QLabel)
    , m_coverText(new QLabel)
    , m_pageRow(new QWidget)
    , m_page(new QSpinBox)
    , m_resetCover(new QPushButton)
    , m_fields(new QWidget)
    , m_fieldsLayout(new QVBoxLayout)
    , m_find(new QPushButton(i18nc("@action:button", "Find Metadata…")))
    , m_every(new QPushButton(i18nc("@action:button", "Edit Every Volume…")))
    , m_save(new Ardoise::PrimaryButton(i18nc("@action:button", "Save")))
    , m_rebuildTimer(new QTimer(this))
{
    const auto &m = Ardoise::Theme::tokens().metrics;
    setObjectName(QStringLiteral("shelfEditorDialog"));
    resize(820, 640);

    auto *content = new QWidget;
    auto *layout = new QVBoxLayout(content);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(m.spacing8);
    m_error->setTone(Ardoise::MessageTone::Error);
    m_error->setCloseButtonVisible(true);
    layout->addWidget(m_error);

    auto *body = new QHBoxLayout;
    body->setSpacing(m.spacing16);

    // Cover and where it comes from (§4.4): the file, another page, an image.
    auto *coverLayout = new QVBoxLayout(m_coverBox);
    coverLayout->setContentsMargins(0, 0, 0, 0);
    coverLayout->setSpacing(m.spacing6);
    m_cover->setFixedSize(180, 260);
    m_cover->setAlignment(Qt::AlignTop | Qt::AlignHCenter);
    m_coverText->setWordWrap(true);
    m_coverText->setEnabled(false);
    coverLayout->addWidget(m_cover);
    coverLayout->addWidget(m_coverText);
    auto *pageLayout = new QHBoxLayout(m_pageRow);
    pageLayout->setContentsMargins(0, 0, 0, 0);
    auto *usePage = new QPushButton(i18nc("@action:button", "Use Page"));
    pageLayout->addWidget(m_page);
    pageLayout->addWidget(usePage);
    coverLayout->addWidget(m_pageRow);
    auto *image = new QPushButton(i18nc("@action:button", "Image…"));
    coverLayout->addWidget(image);
    coverLayout->addWidget(m_resetCover);
    coverLayout->addStretch(1);
    m_coverBox->setFixedWidth(190);
    body->addWidget(m_coverBox, 0, Qt::AlignTop);

    auto *area = new QScrollArea;
    area->setWidgetResizable(true);
    area->setFrameShape(QFrame::NoFrame);
    area->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    m_fieldsLayout->setContentsMargins(0, 0, m.spacing8, 0);
    m_fieldsLayout->setSpacing(m.spacing8);
    m_fields->setLayout(m_fieldsLayout);
    area->setWidget(m_fields);
    body->addWidget(area, 1);
    layout->addLayout(body, 1);

    auto *buttons = new QHBoxLayout;
    auto *close = new QPushButton(i18nc("@action:button", "Close"));
    buttons->addWidget(m_find);
    buttons->addWidget(m_every);
    buttons->addStretch(1);
    buttons->addWidget(m_save);
    buttons->addWidget(close);
    layout->addLayout(buttons);
    setContentWidget(content);

    connect(close, &QPushButton::clicked, this, [this] {
        m_edits.clear();
        reject();
    });
    connect(m_save, &QPushButton::clicked, this, &ShelfEditorDialog::save);
    connect(m_find, &QPushButton::clicked, this, [this] {
        if (save()) {
            Q_EMIT findMetadata();
        }
    });
    connect(m_every, &QPushButton::clicked, this, [this] {
        if (save()) {
            m_error->setText(m_editor->openBooks(m_controller->seriesBookIds(m_editor->ids().value(0))));
            m_edits.clear();
        }
    });
    connect(usePage, &QPushButton::clicked, this, [this] {
        m_error->setText(m_editor->setCoverPage(m_page->value() - 1));
    });
    connect(image, &QPushButton::clicked, this, [this] {
        const QUrl file = QFileDialog::getOpenFileUrl(this, i18nc("@title:window", "Choose the Cover"), QUrl(), i18n("Images (*.jpg *.jpeg *.png *.webp)"));
        if (!file.isEmpty()) {
            m_error->setText(m_editor->setCoverImage(file));
        }
    });
    connect(m_resetCover, &QPushButton::clicked, this, [this] {
        m_error->setText(m_editor->resetCover());
    });

    m_rebuildTimer->setSingleShot(true);
    m_rebuildTimer->setInterval(0);
    connect(m_rebuildTimer, &QTimer::timeout, this, &ShelfEditorDialog::rebuild);
    const auto schedule = [this] {
        m_rebuildTimer->start();
    };
    connect(m_editor, &ShelfEditController::targetChanged, this, schedule);
    connect(m_editor->fields(), &QAbstractItemModel::modelReset, this, schedule);
    connect(m_covers, &CoverLoader::loaded, this, &ShelfEditorDialog::refreshCover);
    connect(m_controller, &AppController::coverStampChanged, this, &ShelfEditorDialog::refreshCover);
}

QString ShelfEditorDialog::openBooks(const QStringList &bookIds)
{
    const QString message = m_editor->openBooks(bookIds);
    if (message.isEmpty()) {
        m_edits.clear();
        m_error->setText(QString());
        rebuild();
        open();
    }
    return message;
}

QString ShelfEditorDialog::openSeries(const QString &seriesId)
{
    const QString message = m_editor->openSeries(seriesId);
    if (message.isEmpty()) {
        m_edits.clear();
        m_error->setText(QString());
        rebuild();
        open();
    }
    return message;
}

bool ShelfEditorDialog::save()
{
    if (m_edits.isEmpty()) {
        return true;
    }
    QVariantMap values;
    for (auto it = m_edits.cbegin(); it != m_edits.cend(); ++it) {
        values.insert(it.key(), it.value());
    }
    const QString message = m_editor->save(values);
    m_error->setText(message);
    if (message.isEmpty()) {
        m_edits.clear();
    }
    updateButtons();
    return message.isEmpty();
}

void ShelfEditorDialog::edited(const QString &field, const QString &text)
{
    m_edits.insert(field, text);
    updateButtons();
}

void ShelfEditorDialog::updateButtons()
{
    const QString kind = m_editor->kind();
    m_save->setEnabled(!m_edits.isEmpty());
    m_find->setVisible(kind != QLatin1String("books"));
    m_every->setVisible(kind == QLatin1String("series"));
}

void ShelfEditorDialog::refreshCover()
{
    const QString address = m_editor->coverUrl();
    m_cover->clear();
    if (address.isEmpty()) {
        return;
    }
    const QPixmap pixmap = m_covers->cover(address);
    if (!pixmap.isNull()) {
        m_cover->setPixmap(pixmap.scaled(m_cover->size() * devicePixelRatioF(), Qt::KeepAspectRatio, Qt::SmoothTransformation));
    }
}

void ShelfEditorDialog::rebuild()
{
    const auto &m = Ardoise::Theme::tokens().metrics;
    const QString kind = m_editor->kind();
    setWindowTitle(kind == QLatin1String("series") ? i18nc("@title:dialog", "Edit Series")
                       : kind == QLatin1String("books") ? i18nc("@title:dialog", "Edit %1", m_editor->title())
                                                        : i18nc("@title:dialog", "Edit Book"));

    // The cover, for a book or a series.
    m_coverBox->setVisible(kind != QLatin1String("books"));
    const QString choice = m_editor->coverChoice();
    m_coverText->setText(choice == QLatin1String("image")  ? i18n("Cover: a chosen image")
                             : choice == QLatin1String("page") ? i18n("Cover: page %1", m_editor->coverPage() + 1)
                                                               : i18n("Cover: from the file"));
    m_pageRow->setVisible(m_editor->pageCount() > 1);
    m_page->setRange(1, qMax(1, m_editor->pageCount()));
    m_page->setValue(qMax(1, m_editor->coverPage() + 1));
    m_resetCover->setVisible(choice != QLatin1String("file"));
    m_resetCover->setText(kind == QLatin1String("series") ? i18nc("@action:button", "First Book's Cover") : i18nc("@action:button", "File's Cover"));
    refreshCover();

    // The fields.
    while (QLayoutItem *item = m_fieldsLayout->takeAt(0)) {
        delete item->widget();
        delete item;
    }
    for (const QVariantMap &row : m_editor->fields()->items()) {
        const QString field = row.value(QStringLiteral("field")).toString();
        const bool manual = row.value(QStringLiteral("manual")).toBool();
        const QString sourceLabel = row.value(QStringLiteral("sourceLabel")).toString();

        auto *box = new QWidget;
        auto *boxLayout = new QVBoxLayout(box);
        boxLayout->setContentsMargins(0, 0, 0, 0);
        boxLayout->setSpacing(m.spacing2);
        auto *head = new QHBoxLayout;
        head->addWidget(new QLabel(row.value(QStringLiteral("label")).toString()));
        auto *source = new QLabel(sourceLabel.isEmpty() ? QString() : QStringLiteral("(") + sourceLabel + QStringLiteral(")"));
        Ardoise::Theme::applyTypography(source, Ardoise::TextRole::Caption);
        if (manual) {
            QPalette palette = source->palette();
            palette.setColor(QPalette::WindowText, Ardoise::Theme::tokens().colors.success);
            source->setPalette(palette);
        } else {
            source->setEnabled(false);
        }
        head->addWidget(source, 1);
        if (manual) {
            auto *revert = new Ardoise::IconButton(Ardoise::Icon::Refresh, i18nc("@action:button", "Revert"));
            revert->setToolTip(i18nc("@info:tooltip", "Clear the manual value: the next source shows again"));
            revert->setProperty("ardoiseFlat", true);
            revert->setFixedSize(m.controlHeightSmall, m.controlHeightSmall);
            connect(revert, &QToolButton::clicked, this, [this, field] {
                m_error->setText(m_editor->clear(field));
            });
            head->addWidget(revert);
        }
        boxLayout->addLayout(head);

        const QString value = row.value(QStringLiteral("value")).toString();
        const bool mixed = row.value(QStringLiteral("mixed")).toBool();
        if (row.value(QStringLiteral("multiline")).toBool()) {
            auto *edit = new QPlainTextEdit(value);
            edit->setPlaceholderText(mixed ? i18n("Several values") : QString());
            edit->setFixedHeight(110);
            connect(edit, &QPlainTextEdit::textChanged, this, [this, field, edit] {
                if (edit->hasFocus()) {
                    edited(field, edit->toPlainText());
                }
            });
            boxLayout->addWidget(edit);
        } else {
            auto *edit = new QLineEdit(value);
            edit->setPlaceholderText(mixed ? i18n("Several values") : QString());
            connect(edit, &QLineEdit::textEdited, this, [this, field](const QString &text) {
                edited(field, text);
            });
            boxLayout->addWidget(edit);
        }
        m_fieldsLayout->addWidget(box);
    }
    m_fieldsLayout->addStretch(1);
    updateButtons();
}

} // namespace Kobold::Widgets
