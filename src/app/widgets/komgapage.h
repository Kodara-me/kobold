// SPDX-License-Identifier: MIT

#pragma once

#include <QWidget>

class QLabel;
class QLineEdit;
class QPushButton;

namespace Kobold
{
class AppController;
}

namespace Kobold::Widgets
{

// Settings: Komga server and API key (SPEC-APP.md §10).
class KomgaPage : public QWidget
{
    Q_OBJECT

public:
    explicit KomgaPage(AppController *controller, QWidget *parent = nullptr);

private:
    void updateStatus();
    void saveUrl();
    void checkKey();

    AppController *m_controller;
    QLineEdit *m_url;
    QPushButton *m_saveUrl;
    QLabel *m_urlMessage;
    QLabel *m_status;
    QLineEdit *m_key;
    QPushButton *m_saveKey;
    QLabel *m_keyMessage;
};

} // namespace Kobold::Widgets
