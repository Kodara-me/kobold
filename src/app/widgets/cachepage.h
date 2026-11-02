// SPDX-License-Identifier: MIT

#pragma once

#include <QWidget>

class QLabel;

namespace Kobold
{
class AppController;
}

namespace Kobold::Widgets
{

// Settings: cover cache (SPEC-APP.md §9, §10).
class CachePage : public QWidget
{
    Q_OBJECT

public:
    explicit CachePage(AppController *controller, QWidget *parent = nullptr);

private:
    void refresh();

    AppController *m_controller;
    QLabel *m_size;
};

} // namespace Kobold::Widgets
