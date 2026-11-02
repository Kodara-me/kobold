// SPDX-License-Identifier: MIT

#pragma once

#include <QWidget>

class QToolButton;

namespace Kobold
{
class AppController;
}

namespace Kobold::Widgets
{

// Settings: the application icon (SPEC-APP.md §12.1).
class AppearancePage : public QWidget
{
    Q_OBJECT

public:
    explicit AppearancePage(AppController *controller, QWidget *parent = nullptr);

private:
    void refresh();

    AppController *m_controller;
    QList<QPair<QString, QToolButton *>> m_choices;
};

} // namespace Kobold::Widgets
