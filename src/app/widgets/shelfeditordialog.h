// SPDX-License-Identifier: MIT

#pragma once

#include <Ardoise/Dialog.h>

#include <QHash>

class QLabel;
class QPushButton;
class QSpinBox;
class QTimer;
class QVBoxLayout;
class QWidget;

namespace Ardoise
{
class InlineMessage;
}

namespace Kobold
{
class AppController;
class ShelfEditController;
}

namespace Kobold::Widgets
{

class CoverLoader;

// Edits a shelf book, several books (shared fields) or a series (SPEC-SHELF.md §4.4). Each value
// shows where it comes from; reverting a manual value brings the next source back.
class ShelfEditorDialog : public Ardoise::Dialog
{
    Q_OBJECT

public:
    ShelfEditorDialog(AppController *controller, CoverLoader *covers, QWidget *parent = nullptr);

    // Each returns an error message, empty when the dialog opened.
    QString openBooks(const QStringList &bookIds);
    QString openSeries(const QString &seriesId);

Q_SIGNALS:
    // The lookup opens next to this dialog, not inside it.
    void findMetadata();

private:
    void rebuild();
    void refreshCover();
    bool save();
    void updateButtons();
    void edited(const QString &field, const QString &text);

    AppController *m_controller;
    ShelfEditController *m_editor;
    CoverLoader *m_covers;
    // Field → text typed and not saved yet.
    QHash<QString, QString> m_edits;
    Ardoise::InlineMessage *m_error;
    QWidget *m_coverBox;
    QLabel *m_cover;
    QLabel *m_coverText;
    QWidget *m_pageRow;
    QSpinBox *m_page;
    QPushButton *m_resetCover;
    QWidget *m_fields;
    QVBoxLayout *m_fieldsLayout;
    QPushButton *m_find;
    QPushButton *m_every;
    QPushButton *m_save;
    QTimer *m_rebuildTimer;
};

} // namespace Kobold::Widgets
