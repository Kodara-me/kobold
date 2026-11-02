// SPDX-License-Identifier: MIT

#include "contentpane.h"

#include "appcontroller.h"
#include "bookdelegate.h"
#include "coverloader.h"
#include "shelfeditordialog.h"
#include "shelflookupdialog.h"

#include <Ardoise/InlineMessage.h>
#include <Ardoise/Theme.h>

#include <KLocalizedString>

#include <QCheckBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <Ardoise/ListView.h>
#include <QListView>
#include <QPushButton>
#include <QSignalBlocker>
#include <QStackedLayout>
#include <QVBoxLayout>

namespace Kobold::Widgets
{

ContentPane::ContentPane(AppController *controller, CoverLoader *covers, ShelfEditorDialog *editor, ShelfLookupDialog *lookup, QWidget *parent)
    : QWidget(parent)
    , m_controller(controller)
    , m_covers(covers)
    , m_stack(new QStackedLayout(this))
    , m_cover(new QLabel)
    , m_title(new QLabel)
    , m_details(new QLabel)
    , m_follow(new QCheckBox)
    , m_volumesRow(new QWidget)
    , m_shelfButtons(new QWidget)
    , m_shelfEditor(editor)
    , m_lookup(lookup)
    , m_volumes(new QLineEdit)
    , m_apply(new QPushButton(i18nc("@action:button", "Apply")))
    , m_error(new Ardoise::InlineMessage)
    , m_placeholder(new QLabel)
    , m_books(new Ardoise::ListView)
    , m_delegate(new BookDelegate(covers, this))
{
    const auto &m = Ardoise::Theme::tokens().metrics;

    auto *empty = new QWidget;
    auto *emptyLayout = new QVBoxLayout(empty);
    emptyLayout->addStretch(1);
    auto *emptyTitle = new QLabel(i18n("Choose a series in the sidebar"));
    emptyTitle->setAlignment(Qt::AlignCenter);
    Ardoise::Theme::applyTypography(emptyTitle, Ardoise::TextRole::SectionTitle);
    auto *emptyHint = new QLabel(i18n("Check books, or follow the whole series, to put them on the current Kobo."));
    emptyHint->setAlignment(Qt::AlignCenter);
    emptyHint->setWordWrap(true);
    emptyHint->setEnabled(false);
    emptyLayout->addWidget(emptyTitle);
    emptyLayout->addWidget(emptyHint);
    emptyLayout->addStretch(1);
    m_stack->addWidget(empty);

    auto *page = new QWidget;
    auto *layout = new QVBoxLayout(page);
    layout->setContentsMargins(m.spacing16, m.spacing12, m.spacing16, m.spacing8);
    layout->setSpacing(m.spacing8);

    // Header: what is shown and how it is selected.
    auto *header = new QHBoxLayout;
    header->setSpacing(m.spacing16);
    m_cover->setFixedSize(96, 144);
    m_cover->setAlignment(Qt::AlignTop | Qt::AlignLeft);
    header->addWidget(m_cover, 0, Qt::AlignTop);

    auto *info = new QVBoxLayout;
    info->setSpacing(m.spacing6);
    m_title->setWordWrap(true);
    Ardoise::Theme::applyTypography(m_title, Ardoise::TextRole::PageTitle);
    m_details->setWordWrap(true);
    Ardoise::Theme::applyTypography(m_details, Ardoise::TextRole::Caption);
    m_details->setEnabled(false);
    info->addWidget(m_title);
    info->addWidget(m_details);
    info->addSpacing(m.spacing4);
    // The series of a shelf can be edited and looked up online (SPEC-SHELF.md section 4.4).
    auto *shelfLayout = new QHBoxLayout(m_shelfButtons);
    shelfLayout->setContentsMargins(0, 0, 0, 0);
    auto *editSeries = new QPushButton(i18nc("@action:button", "Edit Series…"));
    auto *findMetadata = new QPushButton(i18nc("@action:button", "Find Metadata…"));
    shelfLayout->addWidget(editSeries);
    shelfLayout->addWidget(findMetadata);
    shelfLayout->addStretch(1);
    info->addWidget(m_shelfButtons);
    connect(editSeries, &QPushButton::clicked, this, [this] {
        report(m_shelfEditor->openSeries(m_controller->currentItem().value(QStringLiteral("id")).toString()));
    });
    connect(findMetadata, &QPushButton::clicked, this, [this] {
        const QString message = m_controller->shelfEditor()->openSeries(m_controller->currentItem().value(QStringLiteral("id")).toString());
        report(message);
        if (message.isEmpty()) {
            m_lookup->start();
        }
    });
    info->addWidget(m_follow);

    auto *volumesLayout = new QHBoxLayout(m_volumesRow);
    volumesLayout->setContentsMargins(0, 0, 0, 0);
    volumesLayout->setSpacing(m.spacing8);
    volumesLayout->addWidget(new QLabel(i18nc("@label:textbox", "Volumes:")));
    m_volumes->setPlaceholderText(i18n("All"));
    m_volumes->setToolTip(i18n("Leave empty for every volume, or enter a range such as 1-10 or 1-3,7,10-"));
    m_volumes->setFixedWidth(160);
    m_apply->setFixedHeight(m.controlHeight);
    volumesLayout->addWidget(m_volumes);
    volumesLayout->addWidget(m_apply);
    volumesLayout->addStretch(1);
    info->addWidget(m_volumesRow);
    info->addStretch(1);
    header->addLayout(info, 1);
    layout->addLayout(header);

    m_error->setTone(Ardoise::MessageTone::Error);
    m_error->setCloseButtonVisible(true);
    layout->addWidget(m_error);

    m_books->setModel(m_controller->books());
    m_books->setItemDelegate(m_delegate);
    m_books->setFrameShape(QFrame::NoFrame);
    m_books->setSelectionMode(QAbstractItemView::NoSelection);
    m_books->setMouseTracking(true);
    m_books->setUniformItemSizes(true);
    layout->addWidget(m_books, 1);
    m_placeholder->setAlignment(Qt::AlignCenter);
    m_placeholder->setEnabled(false);
    layout->addWidget(m_placeholder);
    m_stack->addWidget(page);

    connect(m_delegate, &BookDelegate::toggleRequested, this, [this](const QString &bookId, bool selected) {
        report(m_controller->setBookSelected(bookId, selected));
    });
    connect(m_delegate, &BookDelegate::editRequested, this, [this](const QString &bookId) {
        report(m_shelfEditor->openBooks({bookId}));
    });
    connect(m_follow, &QCheckBox::clicked, this, [this](bool checked) {
        report(m_controller->setCurrentItemFollowed(checked, m_volumes->text()));
    });
    connect(m_volumes, &QLineEdit::textChanged, this, &ContentPane::updateVolumes);
    connect(m_volumes, &QLineEdit::returnPressed, m_apply, &QPushButton::click);
    connect(m_apply, &QPushButton::clicked, this, [this] {
        report(m_controller->setCurrentItemFollowed(true, m_volumes->text()));
    });
    connect(m_covers, &CoverLoader::loaded, m_books->viewport(), qOverload<>(&QWidget::update));
    connect(m_covers, &CoverLoader::loaded, this, [this] {
        if (!m_coverAddress.isEmpty()) {
            const QPixmap pixmap = m_covers->cover(m_coverAddress);
            m_cover->setPixmap(pixmap.isNull() ? pixmap : pixmap.scaled(m_cover->size() * devicePixelRatioF(), Qt::KeepAspectRatio, Qt::SmoothTransformation));
        }
    });
    connect(m_controller, &AppController::currentItemChanged, this, &ContentPane::refresh);
    connect(m_controller, &AppController::currentKoboChanged, this, &ContentPane::refresh);
    connect(m_controller, &AppController::selectionChanged, this, &ContentPane::refresh);
    connect(m_controller, &AppController::coverStampChanged, m_covers, &CoverLoader::clear);
    refresh();
}

void ContentPane::report(const QString &message)
{
    m_error->setText(message);
}

void ContentPane::updateVolumes()
{
    const QVariantMap item = m_controller->currentItem();
    const bool valid = m_controller->checkVolumes(m_volumes->text()).isEmpty();
    QPalette palette = m_volumes->palette();
    palette.setColor(QPalette::Text, valid ? Ardoise::Theme::tokens().colors.textPrimary : Ardoise::Theme::tokens().colors.danger);
    m_volumes->setPalette(palette);
    m_apply->setEnabled(valid && (m_volumes->text() != item.value(QStringLiteral("volumes")).toString() || !item.value(QStringLiteral("followed")).toBool()));
}

void ContentPane::refresh()
{
    const QVariantMap item = m_controller->currentItem();
    const QString kind = item.value(QStringLiteral("kind")).toString();
    if (kind.isEmpty()) {
        m_stack->setCurrentIndex(0);
        return;
    }
    const bool canSelect = !m_controller->currentKobo().isEmpty();
    const QString kobo = m_controller->currentKoboName();

    m_title->setText(item.value(QStringLiteral("title")).toString());
    m_details->setText(item.value(QStringLiteral("details")).toString());

    m_coverAddress = item.value(QStringLiteral("cover")).toString();
    m_cover->setVisible(!m_coverAddress.isEmpty());
    if (!m_coverAddress.isEmpty()) {
        m_coverAddress += m_controller->coverStamp();
        const QPixmap pixmap = m_covers->cover(m_coverAddress);
        m_cover->setPixmap(pixmap.isNull() ? pixmap : pixmap.scaled(m_cover->size() * devicePixelRatioF(), Qt::KeepAspectRatio, Qt::SmoothTransformation));
    }

    const QSignalBlocker follow(m_follow);
    if (kobo.isEmpty()) {
        m_follow->setText(kind == QLatin1String("series") ? i18nc("@option:check", "Follow this series") : i18nc("@option:check", "Follow"));
    } else {
        m_follow->setText(kind == QLatin1String("series") ? i18nc("@option:check", "Follow this series on %1", kobo) : i18nc("@option:check", "Follow on %1", kobo));
    }
    m_follow->setChecked(item.value(QStringLiteral("followed")).toBool());
    m_follow->setEnabled(canSelect);

    m_shelfButtons->setVisible(item.value(QStringLiteral("id")).toString().startsWith(QLatin1String("shelf:")));
    m_volumesRow->setVisible(kind == QLatin1String("series"));
    m_volumesRow->setEnabled(canSelect);
    {
        const QSignalBlocker volumes(m_volumes);
        m_volumes->setText(item.value(QStringLiteral("volumes")).toString());
    }
    updateVolumes();

    m_delegate->setSelectable(canSelect);
    const bool empty = m_controller->books()->rowCount() == 0;
    m_placeholder->setVisible(empty);
    m_placeholder->setText(m_controller->booksLoading() ? i18n("Loading books…") : i18n("No books"));
    m_books->viewport()->update();
    m_stack->setCurrentIndex(1);
}

} // namespace Kobold::Widgets
