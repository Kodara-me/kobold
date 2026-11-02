// SPDX-License-Identifier: MIT

#include "sidebarpane.h"

#include "appcontroller.h"

#include <Ardoise/SearchField.h>
#include <Ardoise/Theme.h>
#include <Ardoise/TreeView.h>

#include <KLocalizedString>

#include <QVBoxLayout>

namespace Kobold::Widgets
{

namespace
{
constexpr int KindRole = Qt::UserRole + 1;
constexpr int IdRole = Qt::UserRole + 2;
}

SidebarPane::SidebarPane(AppController *controller, QWidget *parent)
    : QWidget(parent)
    , m_controller(controller)
    , m_search(new Ardoise::SearchField(this))
    , m_tree(new Ardoise::TreeView(this))
{
    const auto &m = Ardoise::Theme::tokens().metrics;
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(m.spacing8, m.spacing8, m.spacing8, m.spacing8);
    layout->setSpacing(m.spacing8);

    m_search->setPlaceholderText(i18n("Search series"));
    layout->addWidget(m_search);

    m_tree->setModel(&m_model);
    m_tree->setHeaderHidden(true);
    layout->addWidget(m_tree, 1);

    connect(m_search, &QLineEdit::textChanged, this, [this](const QString &text) {
        m_controller->setSeriesSearch(text);
    });
    connect(m_tree, &QTreeView::clicked, this, &SidebarPane::onActivated);
    connect(m_tree, &QTreeView::activated, this, &SidebarPane::onActivated);

    VariantListModel *source = m_controller->sidebar();
    connect(source, &QAbstractItemModel::modelReset, this, &SidebarPane::rebuild);
    connect(source, &QAbstractItemModel::dataChanged, this, &SidebarPane::rebuild);
    rebuild();
}

void SidebarPane::rebuild()
{
    m_model.clear();
    QStandardItem *section = nullptr;
    for (const QVariantMap &row : m_controller->sidebar()->items()) {
        const QString kind = row.value(QStringLiteral("kind")).toString();
        const QString id = row.value(QStringLiteral("id")).toString();
        const bool header = kind == QLatin1String("header");
        QString title = row.value(QStringLiteral("title")).toString();
        if (header) {
            title += QStringLiteral("  (%1)").arg(row.value(QStringLiteral("subtitle")).toString());
        }
        auto *item = new QStandardItem(title);
        item->setEditable(false);
        item->setData(kind, KindRole);
        item->setData(id, IdRole);
        const QString badge = row.value(QStringLiteral("badge")).toString();
        item->setToolTip(badge.isEmpty() ? row.value(QStringLiteral("subtitle")).toString() : row.value(QStringLiteral("subtitle")).toString() + QStringLiteral(" · ") + badge);
        if (header) {
            m_model.appendRow(item);
            section = item;
        } else if (section) {
            section->appendRow(item);
        } else {
            m_model.appendRow(item);
        }
    }
    // The controller leaves out the rows of a collapsed section, so a section with rows is open.
    for (int i = 0; i < m_model.rowCount(); ++i) {
        const QStandardItem *item = m_model.item(i);
        if (item->hasChildren()) {
            m_tree->expand(item->index());
        }
    }
}

void SidebarPane::onActivated(const QModelIndex &index)
{
    const QString kind = index.data(KindRole).toString();
    const QString id = index.data(IdRole).toString();
    if (kind == QLatin1String("header")) {
        m_controller->toggleSection(id);
    } else if (!kind.isEmpty()) {
        m_controller->openItem(kind, id);
    }
}

} // namespace Kobold::Widgets
