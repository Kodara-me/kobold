// SPDX-License-Identifier: MIT

#pragma once

#include <QWidget>

class QPushButton;
class QVBoxLayout;

namespace Kobold
{
class AppController;
}

namespace Kobold::Widgets
{

// Settings: the checks of `kobold doctor` (SPEC-APP.md §10).
class DiagnosticsPage : public QWidget
{
    Q_OBJECT

public:
    explicit DiagnosticsPage(AppController *controller, QWidget *parent = nullptr);

protected:
    void showEvent(QShowEvent *event) override;

private:
    void rebuild();

    AppController *m_controller;
    QVBoxLayout *m_rows;
    QPushButton *m_run;
    bool m_started = false;
};

} // namespace Kobold::Widgets
