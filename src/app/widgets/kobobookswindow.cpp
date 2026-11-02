// SPDX-License-Identifier: MIT

#include "kobobookswindow.h"

#include "appcontroller.h"
#include "kobobookscontroller.h"
#include "rowdelegate.h"

#include <Ardoise/IconButton.h>
#include <Ardoise/InlineMessage.h>
#include <Ardoise/ListView.h>
#include <Ardoise/Panel.h>
#include <Ardoise/SearchField.h>
#include <Ardoise/Theme.h>

#include <KLocalizedString>

#include <QApplication>
#include <QComboBox>
#include <QFutureWatcher>
#include <QHBoxLayout>
#include <QImageReader>
#include <QLabel>
#include <QMessageBox>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPushButton>
#include <QScrollArea>
#include <QStyledItemDelegate>
#include <QStyleOptionButton>
#include <QTabWidget>
#include <QTimer>
#include <QUrl>
#include <QVBoxLayout>
#include <QtConcurrent>

namespace Kobold::Widgets
{

namespace
{
constexpr int ThumbHeight = 48;
constexpr int ThumbWidth = 34;
}

// The Kobo's own thumbnails are files on a slow USB device: read on the thread pool, kept in memory.
class ThumbnailLoader : public QObject
{
    Q_OBJECT

public:
    using QObject::QObject;

    QPixmap thumbnail(const QString &url)
    {
        if (url.isEmpty()) {
            return {};
        }
        if (const auto it = m_pixmaps.constFind(url); it != m_pixmaps.constEnd()) {
            return it.value();
        }
        if (m_pending.contains(url)) {
            return {};
        }
        m_pending.insert(url);
        const QString path = QUrl(url).toLocalFile();
        auto *watcher = new QFutureWatcher<QImage>(this);
        connect(watcher, &QFutureWatcher<QImage>::finished, this, [this, watcher, url] {
            m_pending.remove(url);
            // A book with no readable thumbnail stays a null pixmap: it is not read again.
            m_pixmaps.insert(url, QPixmap::fromImage(watcher->result()));
            watcher->deleteLater();
            Q_EMIT loaded();
        });
        watcher->setFuture(QtConcurrent::run([path] {
            QImageReader reader(path);
            reader.setAutoTransform(true);
            const QSize size = reader.size();
            if (size.isValid() && size.height() > ThumbHeight * 3) {
                reader.setScaledSize(size.scaled(QSize(size.width(), ThumbHeight * 3), Qt::KeepAspectRatio));
            }
            return reader.read();
        }));
        return {};
    }

    void clear()
    {
        m_pixmaps.clear();
    }

Q_SIGNALS:
    void loaded();

private:
    QHash<QString, QPixmap> m_pixmaps;
    QSet<QString> m_pending;
};

namespace
{
QString field(const QModelIndex &index, const char *name)
{
    const int role = roleByName(index.model(), name);
    return role < 0 ? QString() : index.data(role).toString();
}

bool flag(const QModelIndex &index, const char *name)
{
    const int role = roleByName(index.model(), name);
    return role >= 0 && index.data(role).toBool();
}

// A book of the Kobo: a check box, its thumbnail, title, details, origin and whether it is hidden.
class BookRowDelegate : public QStyledItemDelegate
{
    Q_OBJECT

public:
    BookRowDelegate(ThumbnailLoader *thumbnails, QObject *parent)
        : QStyledItemDelegate(parent)
        , m_thumbnails(thumbnails)
    {
    }

    QSize sizeHint(const QStyleOptionViewItem &, const QModelIndex &) const override
    {
        return {0, ThumbHeight + Ardoise::Theme::tokens().metrics.spacing12};
    }

    void paint(QPainter *painter, const QStyleOptionViewItem &option, const QModelIndex &index) const override
    {
        const auto &t = Ardoise::Theme::tokens();
        const bool marked = flag(index, "marked");
        const bool hidden = flag(index, "hidden");
        painter->save();
        painter->setRenderHint(QPainter::Antialiasing);
        const QRectF box = QRectF(option.rect).adjusted(t.metrics.spacing4, 1, -t.metrics.spacing4, -1);
        if (option.state & QStyle::State_MouseOver) {
            painter->setPen(Qt::NoPen);
            painter->setBrush(t.colors.panelBackgroundHover);
            painter->drawRoundedRect(box, t.metrics.radiusSmall, t.metrics.radiusSmall);
        }

        QStyleOptionButton check;
        check.state = QStyle::State_Active | QStyle::State_Enabled | (marked ? QStyle::State_On : QStyle::State_Off);
        check.rect = QRect(QPoint(int(box.left()) + t.metrics.spacing8, int(box.center().y()) - 9), QSize(18, 18));
        QApplication::style()->drawPrimitive(QStyle::PE_IndicatorCheckBox, &check, painter, option.widget);

        // The Kobo's own thumbnail (SPEC-KOBO-BOOKS.md §2).
        const QRectF thumb(check.rect.right() + t.metrics.spacing12, box.center().y() - ThumbHeight / 2.0, ThumbWidth, ThumbHeight);
        painter->setPen(Qt::NoPen);
        painter->setBrush(t.colors.backgroundElevated);
        painter->drawRoundedRect(thumb, t.metrics.radiusSmall, t.metrics.radiusSmall);
        const QPixmap pixmap = m_thumbnails->thumbnail(field(index, "thumbnail"));
        painter->setOpacity(hidden ? 0.4 : 1.0);
        if (!pixmap.isNull()) {
            QPainterPath clip;
            clip.addRoundedRect(thumb, t.metrics.radiusSmall, t.metrics.radiusSmall);
            painter->setClipPath(clip);
            const QSizeF fitted = QSizeF(pixmap.size()).scaled(thumb.size(), Qt::KeepAspectRatio);
            painter->drawPixmap(QRectF(QPointF(thumb.center().x() - fitted.width() / 2, thumb.center().y() - fitted.height() / 2), fitted), pixmap, QRectF(pixmap.rect()));
            painter->setClipping(false);
        }
        painter->setOpacity(1.0);

        // Origin and visibility, on the right.
        qreal right = box.right() - t.metrics.spacing8;
        const QFont small = Ardoise::Theme::font(Ardoise::TextRole::Caption);
        painter->setFont(small);
        const QFontMetrics fm(small);
        const QString visibility = hidden ? i18nc("@info:tooltip", "Hidden on the Kobo") : QString();
        for (const QString &text : {visibility, field(index, "originLabel")}) {
            if (text.isEmpty()) {
                continue;
            }
            const qreal width = fm.horizontalAdvance(text) + t.metrics.spacing12;
            const QRectF pill(right - width, box.center().y() - (fm.height() + 4) / 2.0, width, fm.height() + 4);
            painter->setPen(Qt::NoPen);
            painter->setBrush(text == visibility ? t.colors.accentMuted : t.colors.backgroundElevated);
            painter->drawRoundedRect(pill, pill.height() / 2, pill.height() / 2);
            painter->setPen(t.colors.textSecondary);
            painter->drawText(pill, Qt::AlignCenter, text);
            right = pill.left() - t.metrics.spacing8;
        }

        const qreal left = thumb.right() + t.metrics.spacing12;
        const QFont body = Ardoise::Theme::font(Ardoise::TextRole::Body);
        painter->setFont(body);
        painter->setPen(hidden ? t.colors.textDisabled : t.colors.textPrimary);
        const QRectF titleRect(left, box.top() + 4, right - left, box.height() / 2 - 4);
        painter->drawText(titleRect, Qt::AlignVCenter | Qt::AlignLeft, QFontMetrics(body).elidedText(field(index, "title"), Qt::ElideRight, int(titleRect.width())));
        painter->setFont(small);
        painter->setPen(t.colors.textMuted);
        const QRectF detailsRect(left, box.center().y(), right - left, box.height() / 2 - 4);
        painter->drawText(detailsRect, Qt::AlignVCenter | Qt::AlignLeft, fm.elidedText(field(index, "details"), Qt::ElideRight, int(detailsRect.width())));
        painter->restore();
    }

    bool editorEvent(QEvent *event, QAbstractItemModel *, const QStyleOptionViewItem &, const QModelIndex &index) override
    {
        if (event->type() != QEvent::MouseButtonRelease || static_cast<QMouseEvent *>(event)->button() != Qt::LeftButton) {
            return false;
        }
        Q_EMIT toggleRequested(field(index, "contentId"), !flag(index, "marked"));
        return true;
    }

Q_SIGNALS:
    void toggleRequested(const QString &contentId, bool checked);

private:
    ThumbnailLoader *m_thumbnails;
};

// A line of text that wraps.
QLabel *wrapped(const QString &text)
{
    auto *label = new QLabel(text);
    label->setWordWrap(true);
    return label;
}

QScrollArea *scrollArea(QWidget *content)
{
    auto *area = new QScrollArea;
    area->setWidgetResizable(true);
    area->setFrameShape(QFrame::NoFrame);
    area->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    area->setWidget(content);
    return area;
}
}

KoboBooksWindow::KoboBooksWindow(AppController *controller, QWidget *parent)
    : Ardoise::MainWindow(parent)
    , m_controller(controller)
    , m_books(controller->koboBooks())
    , m_thumbnails(new ThumbnailLoader(this))
    , m_tabs(new QTabWidget)
    , m_busy(new QLabel(i18n("Working…")))
    , m_message(new Ardoise::InlineMessage)
    , m_search(new Ardoise::SearchField)
    , m_list(new Ardoise::ListView)
    , m_summary(new QLabel)
    , m_checkAll(new QPushButton(i18nc("@action:button", "Check All Shown")))
    , m_uncheck(new QPushButton(i18nc("@action:button", "Uncheck")))
    , m_noBooks(new QLabel)
    , m_historyContent(new QWidget)
    , m_historyList(new QVBoxLayout)
    , m_backupsContent(new QWidget)
    , m_backupsList(new QVBoxLayout)
    , m_rebuildTimer(new QTimer(this))
{
    const auto &m = Ardoise::Theme::tokens().metrics;
    resize(920, 700);
    setMinimumSize(520, 420);

    auto *root = new QWidget;
    auto *rootLayout = new QVBoxLayout(root);
    rootLayout->setContentsMargins(m.spacing12, m.spacing12, m.spacing12, m.spacing12);
    rootLayout->setSpacing(m.spacing8);

    // Tabs, with the busy label and Refresh at the right.
    auto *corner = new QWidget;
    auto *cornerLayout = new QHBoxLayout(corner);
    cornerLayout->setContentsMargins(0, 0, 0, 0);
    m_busy->setEnabled(false);
    m_busy->hide();
    auto *refresh = new Ardoise::IconButton(Ardoise::Icon::Refresh, i18nc("@action:button", "Refresh"));
    refresh->setProperty("ardoiseFlat", true);
    cornerLayout->addWidget(m_busy);
    cornerLayout->addWidget(refresh);
    m_tabs->setCornerWidget(corner);
    connect(refresh, &QToolButton::clicked, m_books, &KoboBooksController::reload);

    m_message->setCloseButtonVisible(true);
    m_message->setActions({});
    rootLayout->addWidget(m_message);

    // Books.
    auto *booksPage = new QWidget;
    auto *booksLayout = new QVBoxLayout(booksPage);
    booksLayout->setContentsMargins(0, m.spacing8, 0, 0);
    booksLayout->setSpacing(m.spacing8);

    auto *filters = new QHBoxLayout;
    m_search->setPlaceholderText(i18n("Search books"));
    auto *origin = new QComboBox;
    origin->addItem(i18nc("@item:inlistbox origin filter", "All origins"), QString());
    origin->addItem(i18nc("@info book origin", "Kobo Store"), QStringLiteral("store"));
    origin->addItem(i18nc("@info book origin", "Komga"), QStringLiteral("komga"));
    origin->addItem(i18nc("@info book origin", "Kobold"), QStringLiteral("kobold"));
    origin->addItem(i18nc("@info book origin", "Other file"), QStringLiteral("other"));
    auto *visibility = new QComboBox;
    visibility->addItem(i18nc("@item:inlistbox visibility filter", "Shown and hidden"), QString());
    visibility->addItem(i18nc("@item:inlistbox visibility filter", "Shown"), QStringLiteral("shown"));
    visibility->addItem(i18nc("@item:inlistbox visibility filter", "Hidden"), QStringLiteral("hidden"));
    filters->addWidget(m_search, 1);
    filters->addWidget(origin);
    filters->addWidget(visibility);
    booksLayout->addLayout(filters);
    connect(m_search, &QLineEdit::textChanged, m_books, &KoboBooksController::setFilterText);
    connect(origin, &QComboBox::activated, this, [this, origin](int index) {
        m_books->setFilterOrigin(origin->itemData(index).toString());
    });
    connect(visibility, &QComboBox::activated, this, [this, visibility](int index) {
        m_books->setFilterVisibility(visibility->itemData(index).toString());
    });

    auto *delegate = new BookRowDelegate(m_thumbnails, m_list);
    m_list->setModel(m_books->books());
    m_list->setItemDelegate(delegate);
    m_list->setUniformItemSizes(true);
    m_list->setSelectionMode(QAbstractItemView::NoSelection);
    connect(delegate, &BookRowDelegate::toggleRequested, m_books, &KoboBooksController::setChecked);
    connect(m_thumbnails, &ThumbnailLoader::loaded, m_list->viewport(), qOverload<>(&QWidget::update));
    auto *listPanel = new Ardoise::Panel;
    auto *listLayout = new QVBoxLayout(listPanel);
    listLayout->setContentsMargins(m.spacing4, m.spacing4, m.spacing4, m.spacing4);
    listLayout->addWidget(m_list, 1);
    m_noBooks->setAlignment(Qt::AlignCenter);
    m_noBooks->setEnabled(false);
    listLayout->addWidget(m_noBooks);
    booksLayout->addWidget(listPanel, 1);

    auto *summaryRow = new QHBoxLayout;
    m_summary->setEnabled(false);
    summaryRow->addWidget(m_summary, 1);
    summaryRow->addWidget(m_checkAll);
    summaryRow->addWidget(m_uncheck);
    booksLayout->addLayout(summaryRow);
    connect(m_checkAll, &QPushButton::clicked, this, [this] {
        m_books->checkShown(true);
    });
    connect(m_uncheck, &QPushButton::clicked, this, [this] {
        m_books->checkShown(false);
    });

    auto *actions = new QHBoxLayout;
    actions->addStretch(1);
    const QList<QPair<QString, QString>> actionList{
        {QStringLiteral("hide"), i18nc("@action:button", "Hide")},
        {QStringLiteral("show"), i18nc("@action:button", "Show")},
        {QStringLiteral("markRead"), i18nc("@action:button", "Mark as Read")},
        {QStringLiteral("markUnread"), i18nc("@action:button", "Mark as Unread")},
        {QStringLiteral("delete"), i18nc("@action:button", "Delete…")},
    };
    for (const auto &[action, label] : actionList) {
        auto *button = new QPushButton(label);
        actions->addWidget(button);
        m_actions.append({action, button});
        connect(button, &QPushButton::clicked, this, [this, action, label] {
            confirm(action, label);
        });
    }
    booksLayout->addLayout(actions);
    m_tabs->addTab(booksPage, i18nc("@title:tab", "Books"));

    // History and backups: small lists, rebuilt when they change.
    m_historyList->setContentsMargins(0, m.spacing8, m.spacing8, 0);
    m_historyList->setSpacing(m.spacing8);
    m_historyContent->setLayout(m_historyList);
    m_tabs->addTab(scrollArea(m_historyContent), i18nc("@title:tab", "History"));
    m_backupsList->setContentsMargins(0, m.spacing8, m.spacing8, 0);
    m_backupsList->setSpacing(m.spacing8);
    m_backupsContent->setLayout(m_backupsList);
    m_tabs->addTab(scrollArea(m_backupsContent), i18nc("@title:tab", "Backups"));

    rootLayout->addWidget(m_tabs, 1);
    setContentWidget(root);

    m_rebuildTimer->setSingleShot(true);
    m_rebuildTimer->setInterval(0);
    connect(m_rebuildTimer, &QTimer::timeout, this, [this] {
        rebuildHistory();
        rebuildBackups();
    });
    const auto schedule = [this] {
        m_rebuildTimer->start();
    };
    connect(m_books->history(), &QAbstractItemModel::modelReset, this, schedule);
    connect(m_books->backups(), &QAbstractItemModel::modelReset, this, schedule);
    connect(m_books, &KoboBooksController::busyChanged, this, schedule);
    connect(m_controller, &AppController::busyChanged, this, schedule);

    connect(m_books, &KoboBooksController::koboChanged, this, &KoboBooksWindow::refreshTitle);
    connect(m_books, &KoboBooksController::busyChanged, this, &KoboBooksWindow::refreshState);
    connect(m_books, &KoboBooksController::booksChanged, this, &KoboBooksWindow::refreshState);
    connect(m_books, &KoboBooksController::resultChanged, this, &KoboBooksWindow::refreshMessage);
    connect(m_controller, &AppController::busyChanged, this, &KoboBooksWindow::refreshState);
    connect(m_message, &Ardoise::InlineMessage::actionTriggered, this, [this] {
        m_controller->ejectKobo(m_books->serial());
        close();
    });

    refreshTitle();
    refreshState();
    rebuildHistory();
    rebuildBackups();
}

void KoboBooksWindow::openKobo(const QString &serial)
{
    m_books->open(serial);
    m_thumbnails->clear();
    m_tabs->setCurrentIndex(0);
    show();
    raise();
    activateWindow();
}

void KoboBooksWindow::refreshTitle()
{
    setWindowTitle(i18nc("@title:window", "Books on %1", m_books->koboName()));
}

void KoboBooksWindow::refreshState()
{
    const bool idle = !m_books->busy() && !m_controller->busy();
    m_busy->setVisible(m_books->busy());

    QStringList parts{i18np("1 book", "%1 books", m_books->totalCount()),
                      i18np("1 hidden", "%1 hidden", m_books->hiddenCount()),
                      i18np("1 checked", "%1 checked", m_books->checkedCount())};
    if (m_books->adultCount() > 0) {
        parts << i18np("1 left out by parental control", "%1 left out by parental control", m_books->adultCount());
    }
    m_summary->setText(parts.join(QStringLiteral(" · ")));

    const int shown = m_books->books()->rowCount();
    m_checkAll->setEnabled(shown > 0);
    m_uncheck->setEnabled(m_books->checkedCount() > 0);
    for (const auto &[action, button] : std::as_const(m_actions)) {
        button->setEnabled(m_books->checkedCount() > 0 && idle && !m_books->preview(action).isEmpty());
    }

    m_noBooks->setVisible(shown == 0 && !m_books->busy());
    m_noBooks->setText(m_books->totalCount() == 0 ? i18n("No books") : i18n("No book matches the filters"));
    m_list->setVisible(shown > 0 || m_books->busy());
    m_list->viewport()->update();
}

void KoboBooksWindow::refreshMessage()
{
    if (!m_books->errorString().isEmpty()) {
        m_message->setTone(Ardoise::MessageTone::Error);
        m_message->setActions({});
        m_message->setText(m_books->errorString());
    } else if (!m_books->message().isEmpty()) {
        m_message->setTone(Ardoise::MessageTone::Success);
        m_message->setActions({i18nc("@action:button", "Eject Now")});
        m_message->setText(m_books->message());
    } else {
        m_message->setText(QString());
    }
}

void KoboBooksWindow::confirm(const QString &action, const QString &label)
{
    QString text = m_books->preview(action) + QLatin1Char('\n') + i18n("The Kobo's database is backed up first.");
    if (action == QLatin1String("delete")) {
        text += QStringLiteral("\n\n")
            + i18n("Kobo Store books are left out: the store would bring them back; hide them instead. Files are kept with the backup, so that Undo can bring them back. A book still selected in Kobold, or synced by Komga, comes back at the next sync.");
    }
    QString title = label;
    title.remove(QStringLiteral("…"));
    QMessageBox box(QMessageBox::Question, title, text, QMessageBox::NoButton, this);
    auto *apply = box.addButton(action == QLatin1String("delete") ? i18nc("@action:button", "Delete") : i18nc("@action:button", "Apply"), QMessageBox::AcceptRole);
    box.addButton(i18nc("@action:button", "Cancel"), QMessageBox::RejectRole);
    box.exec();
    if (box.clickedButton() == static_cast<QAbstractButton *>(apply)) {
        m_books->apply(action);
    }
}

void KoboBooksWindow::restore(const QString &path, const QString &date)
{
    QMessageBox box(QMessageBox::Question,
                    i18nc("@title:dialog", "Restore Backup"),
                    i18n("The Kobo's database will be replaced by the backup of %1. The current one is backed up first.", date),
                    QMessageBox::NoButton,
                    this);
    auto *restoreButton = box.addButton(i18nc("@action:button", "Restore"), QMessageBox::AcceptRole);
    box.addButton(i18nc("@action:button", "Cancel"), QMessageBox::RejectRole);
    box.exec();
    if (box.clickedButton() == static_cast<QAbstractButton *>(restoreButton)) {
        m_books->restore(path);
    }
}

void KoboBooksWindow::rebuildHistory()
{
    while (QLayoutItem *item = m_historyList->takeAt(0)) {
        delete item->widget();
        delete item;
    }
    const bool idle = !m_books->busy() && !m_controller->busy();
    const QList<QVariantMap> entries = m_books->history()->items();
    for (const QVariantMap &entry : entries) {
        const QString batch = entry.value(QStringLiteral("batch")).toString();
        const QString date = entry.value(QStringLiteral("date")).toString();
        const bool undone = entry.value(QStringLiteral("undone")).toBool();
        const bool isUndo = entry.value(QStringLiteral("isUndo")).toBool();

        auto *row = new QWidget;
        auto *rowLayout = new QHBoxLayout(row);
        rowLayout->setContentsMargins(0, 0, 0, 0);
        auto *texts = new QVBoxLayout;
        texts->setSpacing(0);
        auto *heading = wrapped(isUndo ? i18nc("@info date, undo", "%1 · undo", date) : undone ? i18nc("@info date, undone", "%1 · undone", date) : date);
        Ardoise::Theme::applyTypography(heading, Ardoise::TextRole::BodyStrong);
        auto *lines = wrapped(entry.value(QStringLiteral("lines")).toString());
        lines->setEnabled(!undone);
        texts->addWidget(heading);
        texts->addWidget(lines);
        rowLayout->addLayout(texts, 1);
        if (!isUndo) {
            auto *undo = new QPushButton(i18nc("@action:button", "Undo"));
            undo->setEnabled(!undone && idle);
            connect(undo, &QPushButton::clicked, this, [this, batch] {
                m_books->undo(batch);
            });
            rowLayout->addWidget(undo, 0, Qt::AlignTop);
        }
        m_historyList->addWidget(row);
    }
    if (entries.isEmpty()) {
        m_historyList->addSpacing(Ardoise::Theme::tokens().metrics.spacing24);
        auto *empty = wrapped(i18n("No change yet") + QLatin1Char('\n') + i18n("Changes made here are listed with a way to undo them."));
        empty->setAlignment(Qt::AlignCenter);
        empty->setEnabled(false);
        m_historyList->addWidget(empty);
    }
    m_historyList->addStretch(1);
}

void KoboBooksWindow::rebuildBackups()
{
    while (QLayoutItem *item = m_backupsList->takeAt(0)) {
        delete item->widget();
        delete item;
    }
    const bool idle = !m_books->busy() && !m_controller->busy();
    const QList<QVariantMap> backups = m_books->backups()->items();
    for (const QVariantMap &backup : backups) {
        const QString path = backup.value(QStringLiteral("path")).toString();
        const QString date = backup.value(QStringLiteral("date")).toString();
        auto *row = new QWidget;
        auto *rowLayout = new QHBoxLayout(row);
        rowLayout->setContentsMargins(0, 0, 0, 0);
        rowLayout->addWidget(new QLabel(date), 1);
        auto *restoreButton = new QPushButton(i18nc("@action:button", "Restore…"));
        restoreButton->setEnabled(idle);
        connect(restoreButton, &QPushButton::clicked, this, [this, path, date] {
            restore(path, date);
        });
        rowLayout->addWidget(restoreButton);
        m_backupsList->addWidget(row);
    }
    if (backups.isEmpty()) {
        m_backupsList->addSpacing(Ardoise::Theme::tokens().metrics.spacing24);
        auto *empty = wrapped(i18n("No backup yet") + QLatin1Char('\n') + i18n("The Kobo's database is backed up before every change."));
        empty->setAlignment(Qt::AlignCenter);
        empty->setEnabled(false);
        m_backupsList->addWidget(empty);
    }
    m_backupsList->addStretch(1);
}

} // namespace Kobold::Widgets

#include "kobobookswindow.moc"
