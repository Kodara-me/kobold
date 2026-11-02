// SPDX-License-Identifier: MIT

#include "mainwindow.h"

#include "apikeystore.h"
#include "appcontroller.h"
#include "settings.h"

#include "aboutdata.h"
#include "translations.h"

#include <Ardoise/Theme.h>

#include <KAboutData>
#include <KLocalizedString>

#include <QApplication>
#include <QNetworkAccessManager>

int main(int argc, char *argv[])
{
    QApplication app(argc, argv);
    KLocalizedString::setApplicationDomain("kobold");
    useBuildTreeTranslations();
    KAboutData::setApplicationData(koboldAboutData());

    Ardoise::Theme::apply(app);
    Ardoise::Theme::installTranslations(app);

    Kobold::Settings settings;
    Kobold::ApiKeyStore apiKeyStore;
    QNetworkAccessManager network;
    Kobold::AppController controller(&settings, &apiKeyStore, &network);

    Kobold::Widgets::MainWindow window(&controller);
    window.show();

    controller.start();
    return app.exec();
}
