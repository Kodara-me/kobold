// SPDX-License-Identifier: MIT

#pragma once

#include <QWidget>

namespace Kobold
{
class AppController;
}

namespace Kobold::Widgets
{

// About Kobold (SPEC-ABOUT.md): the icon the user picked, the version, the author and the credits.
class AboutPage : public QWidget
{
    Q_OBJECT

public:
    explicit AboutPage(AppController *controller, QWidget *parent = nullptr);
};

} // namespace Kobold::Widgets
