// SPDX-License-Identifier: MIT

#include "kobopane.h"

#include "appcontroller.h"
#include "coverloader.h"
#include "elidedlabel.h"

#include <Ardoise/IconButton.h>
#include <Ardoise/InlineMessage.h>
#include <Ardoise/Theme.h>

#include <KLocalizedString>

#include <QFileDialog>
#include <QHBoxLayout>
#include <QLabel>
#include <QMessageBox>
#include <QMouseEvent>
#include <QPainter>
#include <QPushButton>
#include <QScrollArea>
#include <QTimer>
#include <QVBoxLayout>

#include <functional>

namespace Kobold::Widgets
{

namespace
{
constexpr int CoverWidth = 28;
constexpr int CoverHeight = 40;

// A selection entry: cover, title, details and a visible remove button (HIG: inline remove controls).
class SelectionRow : public QWidget
{
public:
    SelectionRow(const QPixmap &cover, bool hasCover, const QString &title, const QString &details, const QString &removeText, std::function<void()> remove, std::function<void()> open)
        : m_open(std::move(open))
    {
        const auto &m = Ardoise::Theme::tokens().metrics;
        auto *layout = new QHBoxLayout(this);
        layout->setContentsMargins(m.spacing4, m.spacing4, m.spacing4, m.spacing4);
        layout->setSpacing(m.spacing8);

        if (hasCover) {
            auto *image = new QLabel;
            image->setFixedSize(CoverWidth, CoverHeight);
            if (!cover.isNull()) {
                image->setPixmap(cover.scaled(QSize(CoverWidth, CoverHeight) * devicePixelRatioF(), Qt::KeepAspectRatio, Qt::SmoothTransformation));
            }
            layout->addWidget(image);
        }

        auto *texts = new QVBoxLayout;
        texts->setSpacing(0);
        auto *titleLabel = new ElidedLabel(title);
        texts->addWidget(titleLabel);
        if (!details.isEmpty()) {
            auto *detailsLabel = new ElidedLabel(details);
            detailsLabel->setEnabled(false);
            Ardoise::Theme::applyTypography(detailsLabel, Ardoise::TextRole::Caption);
            texts->addWidget(detailsLabel);
        }
        layout->addLayout(texts, 1);

        auto *button = new Ardoise::IconButton(Ardoise::Icon::Clear, removeText);
        button->setProperty("ardoiseFlat", true);
        button->setFixedSize(m.controlHeightSmall, m.controlHeightSmall);
        layout->addWidget(button);
        QObject::connect(button, &QToolButton::clicked, this, std::move(remove));

        if (m_open) {
            setCursor(Qt::PointingHandCursor);
        }
    }

protected:
    void mouseReleaseEvent(QMouseEvent *event) override
    {
        if (m_open && event->button() == Qt::LeftButton) {
            m_open();
        }
        QWidget::mouseReleaseEvent(event);
    }

private:
    std::function<void()> m_open;
};
}

KoboPane::KoboPane(AppController *controller, CoverLoader *covers, QWidget *parent)
    : QWidget(parent)
    , m_controller(controller)
    , m_covers(covers)
    , m_name(new QLabel)
    , m_summary(new QLabel)
    , m_hidden(new QLabel)
    , m_error(new Ardoise::InlineMessage)
    , m_content(new QWidget)
    , m_list(new QVBoxLayout)
    , m_rebuildTimer(new QTimer(this))
{
    const auto &m = Ardoise::Theme::tokens().metrics;
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(m.spacing16, m.spacing12, m.spacing16, m.spacing8);
    layout->setSpacing(m.spacing4);

    Ardoise::Theme::applyTypography(m_name, Ardoise::TextRole::SectionTitle);
    m_summary->setEnabled(false);
    m_hidden->setEnabled(false);
    m_error->setTone(Ardoise::MessageTone::Error);
    layout->addWidget(m_name);
    layout->addWidget(m_summary);
    layout->addWidget(m_hidden);
    layout->addWidget(m_error);
    layout->addSpacing(m.spacing8);

    auto *area = new QScrollArea;
    area->setWidgetResizable(true);
    area->setFrameShape(QFrame::NoFrame);
    area->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    m_list->setContentsMargins(0, 0, m.spacing8, 0);
    m_list->setSpacing(m.spacing2);
    m_content->setLayout(m_list);
    area->setWidget(m_content);
    layout->addWidget(area, 1);

    // Models change together: one rebuild after them.
    m_rebuildTimer->setSingleShot(true);
    m_rebuildTimer->setInterval(0);
    connect(m_rebuildTimer, &QTimer::timeout, this, &KoboPane::rebuild);
    const auto schedule = [this] {
        m_rebuildTimer->start();
    };
    for (QAbstractItemModel *model : std::initializer_list<QAbstractItemModel *>{m_controller->selectionGroups(), m_controller->selectionBooks(), m_controller->localFiles(), m_controller->keptBooks()}) {
        connect(model, &QAbstractItemModel::modelReset, this, schedule);
        connect(model, &QAbstractItemModel::rowsInserted, this, schedule);
        connect(model, &QAbstractItemModel::rowsRemoved, this, schedule);
    }
    connect(m_covers, &CoverLoader::loaded, this, schedule);
    connect(m_controller, &AppController::currentKoboChanged, this, schedule);
    connect(m_controller, &AppController::selectionChanged, this, schedule);
    connect(m_controller, &AppController::parentalChanged, this, schedule);
    rebuild();
}

void KoboPane::refreshHeader()
{
    const QString kobo = m_controller->currentKobo();
    m_name->setText(m_controller->currentKoboName().isEmpty() ? i18n("No Kobo") : m_controller->currentKoboName());
    m_summary->setText(kobo.isEmpty() ? i18n("Plug in a Kobo to start.") : i18np("1 book selected", "%1 books selected", m_controller->selectionCount()));

    // Adult items of the selection, left out while locked (SPEC-PARENTAL.md §4).
    const int hidden = m_controller->hiddenSelectionCount();
    m_hidden->setVisible(hidden > 0);
    m_hidden->setText(i18np("1 item hidden", "%1 items hidden", hidden));

    m_error->setText(m_controller->selectionError());
}

void KoboPane::addSection(const QString &title, QWidget *accessory)
{
    const auto &m = Ardoise::Theme::tokens().metrics;
    auto *header = new QWidget;
    auto *row = new QHBoxLayout(header);
    row->setContentsMargins(m.spacing4, m.spacing12, 0, m.spacing2);
    auto *label = new QLabel(title);
    Ardoise::Theme::applyTypography(label, Ardoise::TextRole::BodyStrong);
    label->setEnabled(false);
    row->addWidget(label, 1);
    if (accessory) {
        row->addWidget(accessory);
    }
    m_list->addWidget(header);
}

void KoboPane::addRow(const QString &cover, const QString &title, const QString &details, const QString &removeText, std::function<void()> remove, std::function<void()> open)
{
    const QPixmap pixmap = cover.isEmpty() ? QPixmap() : m_covers->cover(cover);
    m_list->addWidget(new SelectionRow(pixmap, !cover.isEmpty(), title, details, removeText, std::move(remove), std::move(open)));
}

void KoboPane::rebuild()
{
    refreshHeader();
    while (QLayoutItem *item = m_list->takeAt(0)) {
        delete item->widget();
        delete item;
    }
    const QString stamp = m_controller->coverStamp();

    const QList<QVariantMap> groups = m_controller->selectionGroups()->items();
    if (!groups.isEmpty()) {
        addSection(i18nc("@title:group", "Followed"));
    }
    for (const QVariantMap &group : groups) {
        const QString kind = group.value(QStringLiteral("kind")).toString();
        const QString id = group.value(QStringLiteral("id")).toString();
        const QString volumes = group.value(QStringLiteral("volumes")).toString();
        const int count = group.value(QStringLiteral("count")).toInt();
        QStringList parts{group.value(QStringLiteral("kindLabel")).toString()};
        if (!volumes.isEmpty()) {
            parts << i18n("volumes %1", volumes);
        }
        if (count >= 0) {
            parts << i18np("1 book", "%1 books", count);
        }
        parts.removeAll(QString());
        addRow(kind == QLatin1String("series") ? QStringLiteral("series/") + id + stamp : QString(),
               group.value(QStringLiteral("name")).toString(),
               parts.join(QStringLiteral(" · ")),
               i18nc("@action:button", "Stop Following"),
               [this, kind, id] {
                   m_controller->removeFromSelection(kind, id);
               },
               kind == QLatin1String("series") ? std::function<void()>([this, id] {
                   m_controller->openItem(QStringLiteral("series"), id);
               })
                                               : std::function<void()>());
    }

    const QList<QVariantMap> books = m_controller->selectionBooks()->items();
    if (!books.isEmpty()) {
        addSection(i18nc("@title:group", "Books"));
    }
    for (const QVariantMap &book : books) {
        const QString id = book.value(QStringLiteral("id")).toString();
        addRow(QStringLiteral("book/") + id + stamp,
               book.value(QStringLiteral("title")).toString(),
               book.value(QStringLiteral("format")).toString(),
               i18nc("@action:button", "Remove from Selection"),
               [this, id] {
                   m_controller->removeFromSelection(QStringLiteral("book"), id);
               });
    }

    // Files from the computer (SPEC-LOCAL.md §6).
    if (!m_controller->currentKobo().isEmpty()) {
        auto *add = new Ardoise::IconButton(Ardoise::Icon::Plus, i18nc("@action:button", "Add Files…"));
        add->setProperty("ardoiseFlat", true);
        add->setFixedSize(Ardoise::Theme::tokens().metrics.controlHeightSmall, Ardoise::Theme::tokens().metrics.controlHeightSmall);
        connect(add, &QToolButton::clicked, this, &KoboPane::addFiles);
        addSection(i18nc("@title:group", "Local Files"), add);
    }
    for (const QVariantMap &file : m_controller->localFiles()->items()) {
        const QString path = file.value(QStringLiteral("path")).toString();
        addRow(QString(),
               file.value(QStringLiteral("name")).toString(),
               file.value(QStringLiteral("missing")).toBool() ? i18n("Missing on the computer") : path,
               i18nc("@action:button", "Remove from Selection"),
               [this, path] {
                   m_controller->removeLocalFile(path);
               });
    }

    // Books the user kept although sync would remove them (SPEC-UNSYNC.md §4).
    const QList<QVariantMap> kept = m_controller->keptBooks()->items();
    if (!kept.isEmpty()) {
        addSection(i18nc("@title:group", "Kept on the Kobo"));
    }
    for (const QVariantMap &book : kept) {
        const QString bookId = book.value(QStringLiteral("bookId")).toString();
        const QString label = book.value(QStringLiteral("label")).toString();
        addRow(QString(), label, book.value(QStringLiteral("reason")).toString(), i18nc("@action:button", "Remove Now"), [this, bookId, label] {
            removeKept(bookId, label);
        });
    }

    if (!m_controller->currentKobo().isEmpty() && groups.isEmpty() && books.isEmpty() && m_controller->localFiles()->items().isEmpty()) {
        auto *empty = new QLabel(i18n("Nothing selected yet") + QLatin1Char('\n') + i18n("Check books or follow series in the content pane."));
        empty->setAlignment(Qt::AlignCenter);
        empty->setWordWrap(true);
        empty->setEnabled(false);
        m_list->addSpacing(Ardoise::Theme::tokens().metrics.spacing24);
        m_list->addWidget(empty);
    }
    m_list->addStretch(1);
}

void KoboPane::addFiles()
{
    const QList<QUrl> files = QFileDialog::getOpenFileUrls(this, i18nc("@title:window", "Add Files to the Selection"), QUrl(), i18n("Books (*.epub *.pdf *.cbz *.cbr)"));
    if (files.isEmpty()) {
        return;
    }
    m_error->setText(m_controller->addLocalFiles(files));
}

void KoboPane::removeKept(const QString &bookId, const QString &label)
{
    QMessageBox box(QMessageBox::Question, i18nc("@title:dialog", "Remove from the Kobo?"), i18n("%1 will be deleted from the Kobo now.", label), QMessageBox::NoButton, this);
    auto *remove = box.addButton(i18nc("@action:button", "Remove"), QMessageBox::DestructiveRole);
    box.addButton(i18nc("@action:button", "Cancel"), QMessageBox::RejectRole);
    box.exec();
    if (box.clickedButton() == static_cast<QAbstractButton *>(remove)) {
        m_error->setText(m_controller->removeKeptBook(bookId));
    }
}

} // namespace Kobold::Widgets
