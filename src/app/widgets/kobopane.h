// SPDX-License-Identifier: MIT

#pragma once

#include <QWidget>

#include <functional>

class QLabel;
class QTimer;
class QVBoxLayout;

namespace Ardoise
{
class InlineMessage;
}

namespace Kobold
{
class AppController;
}

namespace Kobold::Widgets
{

class CoverLoader;

// The current Kobo's selection (SPEC-APP.md §7): followed series, collections and read lists,
// single books, files from the computer, and books kept on the Kobo.
class KoboPane : public QWidget
{
    Q_OBJECT

public:
    KoboPane(AppController *controller, CoverLoader *covers, QWidget *parent = nullptr);

private:
    void refreshHeader();
    void rebuild();
    void addSection(const QString &title, QWidget *accessory = nullptr);
    void addRow(const QString &cover, const QString &title, const QString &details, const QString &removeText, std::function<void()> remove, std::function<void()> open = {});
    void addFiles();
    void removeKept(const QString &bookId, const QString &label);

    AppController *m_controller;
    CoverLoader *m_covers;
    QLabel *m_name;
    QLabel *m_summary;
    QLabel *m_hidden;
    Ardoise::InlineMessage *m_error;
    QWidget *m_content;
    QVBoxLayout *m_list;
    QTimer *m_rebuildTimer;
};

} // namespace Kobold::Widgets
