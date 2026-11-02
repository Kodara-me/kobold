// SPDX-License-Identifier: MIT

#include "shelflookupdialog.h"

#include "appcontroller.h"
#include "shelfeditcontroller.h"

#include <Ardoise/InlineMessage.h>
#include <Ardoise/PrimaryButton.h>
#include <Ardoise/SearchField.h>
#include <Ardoise/Theme.h>

#include <KLocalizedString>

#include <QCheckBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QListWidget>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QPixmap>
#include <QPointer>
#include <QPushButton>
#include <QSignalBlocker>
#include <QStackedWidget>
#include <QVBoxLayout>

namespace Kobold::Widgets
{

ShelfLookupDialog::ShelfLookupDialog(AppController *controller, QWidget *parent)
    : Ardoise::Dialog(parent)
    , m_controller(controller)
    , m_editor(controller->shelfEditor())
    , m_network(new QNetworkAccessManager(this))
    , m_query(new Ardoise::SearchField)
    , m_search(new QPushButton(i18nc("@action:button", "Search")))
    , m_error(new Ardoise::InlineMessage)
    , m_busy(new QLabel(i18n("Searching…")))
    , m_steps(new QStackedWidget)
    , m_results(new QListWidget)
    , m_comparison(new QListWidget)
    , m_copyToVolumes(new QCheckBox(i18nc("@option:check", "Also give the genres and age to every volume")))
    , m_back(new QPushButton(i18nc("@action:button", "Back to Results")))
    , m_apply(new Ardoise::PrimaryButton(i18nc("@action:button", "Apply Checked Fields")))
{
    const auto &m = Ardoise::Theme::tokens().metrics;
    setWindowTitle(i18nc("@title:dialog", "Find Metadata"));
    resize(720, 640);

    auto *content = new QWidget;
    auto *layout = new QVBoxLayout(content);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(m.spacing8);

    auto *intro = new QLabel(i18n("Searches Open Library and Google Books, and ComicVine for comics when its key is set. Nothing is changed until you apply fields."));
    intro->setWordWrap(true);
    intro->setEnabled(false);
    layout->addWidget(intro);

    auto *searchRow = new QHBoxLayout;
    searchRow->addWidget(m_query, 1);
    searchRow->addWidget(m_search);
    layout->addLayout(searchRow);

    m_error->setTone(Ardoise::MessageTone::Error);
    layout->addWidget(m_error);
    m_busy->setAlignment(Qt::AlignCenter);
    m_busy->setEnabled(false);
    m_busy->hide();
    layout->addWidget(m_busy);

    m_results->setIconSize(QSize(44, 62));
    m_results->setFrameShape(QFrame::NoFrame);
    m_results->setWordWrap(true);
    m_comparison->setFrameShape(QFrame::NoFrame);
    m_comparison->setWordWrap(true);
    m_steps->addWidget(m_results);
    m_steps->addWidget(m_comparison);
    layout->addWidget(m_steps, 1);
    layout->addWidget(m_copyToVolumes);

    auto *buttons = new QHBoxLayout;
    auto *close = new QPushButton(i18nc("@action:button", "Close"));
    buttons->addWidget(m_back);
    buttons->addStretch(1);
    buttons->addWidget(m_apply);
    buttons->addWidget(close);
    layout->addLayout(buttons);
    setContentWidget(content);

    connect(close, &QPushButton::clicked, this, &QDialog::reject);
    connect(m_search, &QPushButton::clicked, this, [this] {
        showStep(false);
        m_editor->search(m_query->text());
    });
    connect(m_query, &QLineEdit::returnPressed, m_search, &QPushButton::click);
    connect(m_query, &QLineEdit::textChanged, this, &ShelfLookupDialog::refresh);
    connect(m_back, &QPushButton::clicked, this, [this] {
        showStep(false);
    });
    connect(m_apply, &QPushButton::clicked, this, [this] {
        m_editor->applyLookup(m_copyToVolumes->isChecked());
    });
    connect(m_results, &QListWidget::itemClicked, this, [this](QListWidgetItem *item) {
        m_editor->choose(m_results->row(item));
        showStep(true);
    });
    connect(m_comparison, &QListWidget::itemChanged, this, [this](QListWidgetItem *item) {
        m_editor->setCompared(item->data(Qt::UserRole).toString(), item->checkState() == Qt::Checked);
    });
    connect(m_editor->results(), &QAbstractItemModel::modelReset, this, &ShelfLookupDialog::rebuildResults);
    connect(m_editor->comparison(), &QAbstractItemModel::modelReset, this, &ShelfLookupDialog::rebuildComparison);
    connect(m_editor, &ShelfEditController::busyChanged, this, &ShelfLookupDialog::refresh);
    connect(m_editor, &ShelfEditController::resultChanged, this, &ShelfLookupDialog::refresh);
    connect(m_editor, &ShelfEditController::lookupFinished, this, [this](bool ok) {
        if (ok && m_compare) {
            accept();
        }
    });
}

void ShelfLookupDialog::start()
{
    m_query->setText(m_editor->lookupText());
    m_editor->loadComicVineKey();
    showStep(false);
    open();
    m_editor->search(m_query->text());
}

void ShelfLookupDialog::showStep(bool compare)
{
    m_compare = compare;
    m_steps->setCurrentIndex(compare ? 1 : 0);
    refresh();
}

void ShelfLookupDialog::refresh()
{
    const bool busy = m_editor->busy();
    m_error->setText(m_editor->errorString());
    m_busy->setVisible(busy);
    m_steps->setVisible(!busy);
    m_search->setEnabled(!busy && !m_query->text().trimmed().isEmpty());
    m_query->setVisible(!m_compare);
    m_search->setVisible(!m_compare);
    m_copyToVolumes->setVisible(m_compare && m_editor->kind() == QLatin1String("series"));
    m_back->setVisible(m_compare);
    m_apply->setVisible(m_compare);
    m_apply->setEnabled(!busy);
}

void ShelfLookupDialog::rebuildResults()
{
    m_results->clear();
    for (const QVariantMap &row : m_editor->results()->items()) {
        auto *item = new QListWidgetItem(row.value(QStringLiteral("label")).toString(), m_results);
        const QString url = row.value(QStringLiteral("coverUrl")).toString();
        if (url.isEmpty()) {
            continue;
        }
        if (const auto it = m_covers.constFind(url); it != m_covers.constEnd()) {
            item->setIcon(it.value());
            continue;
        }
        // The cover of a result comes from the web, when it arrives.
        QNetworkReply *reply = m_network->get(QNetworkRequest(QUrl(url)));
        QPointer<QListWidget> list(m_results);
        const int row_index = m_results->row(item);
        connect(reply, &QNetworkReply::finished, this, [this, reply, url, list, row_index] {
            reply->deleteLater();
            QPixmap pixmap;
            if (reply->error() == QNetworkReply::NoError && pixmap.loadFromData(reply->readAll())) {
                const QIcon icon(pixmap);
                m_covers.insert(url, icon);
                if (list && row_index < list->count()) {
                    list->item(row_index)->setIcon(icon);
                }
            }
        });
    }
    refresh();
}

void ShelfLookupDialog::rebuildComparison()
{
    const QSignalBlocker blocker(m_comparison);
    m_comparison->clear();
    for (const QVariantMap &row : m_editor->comparison()->items()) {
        const QString current = row.value(QStringLiteral("current")).toString();
        auto *item = new QListWidgetItem(row.value(QStringLiteral("label")).toString() + QLatin1Char('\n') + i18nc("@info current value", "Now: %1", current.isEmpty() ? QStringLiteral("—") : current)
                                             + QLatin1Char('\n') + i18nc("@info found value", "Found: %1", row.value(QStringLiteral("found")).toString()),
                                         m_comparison);
        item->setData(Qt::UserRole, row.value(QStringLiteral("field")).toString());
        item->setFlags(item->flags() | Qt::ItemIsUserCheckable);
        item->setCheckState(row.value(QStringLiteral("checked")).toBool() ? Qt::Checked : Qt::Unchecked);
    }
}

} // namespace Kobold::Widgets
