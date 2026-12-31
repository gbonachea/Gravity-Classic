#include "classicconfig.h"
#include "clock.h"
#include "notificationclient.h"
#include "settingscontroller.h"
#include "storagemonitor.h"
#include "systemhealth.h"
#include "weatherservice.h"
#include "widgetswindow.h"

#include <QApplication>
#include <QSettings>
#include <QTimer>

int main(int argc, char *argv[])
{
    QApplication app(argc, argv);
    app.setApplicationName(QStringLiteral("gravity-classic-widgets"));
    app.setApplicationDisplayName(QStringLiteral("Stellar Widgets"));
    app.setOrganizationName(QStringLiteral("GravityClassic"));
    app.setOrganizationDomain(QStringLiteral("gravity"));
    app.setDesktopFileName(QStringLiteral("gravity-classic-widgets"));
    app.setQuitOnLastWindowClosed(false);

    SettingsController settings;
    app.setProperty("gravityStellarTheme", settings.colorScheme() == QLatin1String("stellar"));
    Clock clock;
    WeatherService weather(&settings);
    StorageMonitor storage;
    SystemHealth health;
    NotificationClient notifications;

    WidgetsWindow window(&settings, &clock, &weather, &storage, &health, &notifications,
                         QGuiApplication::primaryScreen());
    window.applySurface();
    window.show();

    // El Centro de Configuración se ejecuta en otro proceso; sus señales Qt no
    // llegan aquí. Sincroniza el archivo y compara solo los ajustes de widgets.
    QStringList visibleWidgets = settings.visibleWidgets();
    QString weatherCity = settings.weatherCity();
    bool weatherAutoLocate = settings.weatherAutoLocate();
    // Además de la lista visible, estas claves cambian el contenido de las
    // tarjetas y deben reconstruirlas cuando las escribe el Centro.
    const auto widgetSignature = [] {
        QSettings classic = GravityClassic::settings();
        classic.sync();
        return QStringList{
            classic.value(QStringLiteral("widgets/quickApps")).toStringList().join(QChar(0x1f)),
            classic.value(QStringLiteral("notificationsMuted"), false).toString(),
            classic.value(QStringLiteral("widgets/photoPath")).toString(),
            classic.value(QStringLiteral("widgets/performanceMount"), QStringLiteral("/")).toString(),
            classic.value(QStringLiteral("appearance/opaque"), false).toBool()
                ? QStringLiteral("opaque") : QStringLiteral("glass"),
        };
    };
    QStringList previousSignature = widgetSignature();
    QTimer settingsPoll;
    settingsPoll.setInterval(1000);
    QObject::connect(&settingsPoll, &QTimer::timeout, &window, [&] {
        settings.reloadSettings();
        const bool stellar = settings.colorScheme() == QLatin1String("stellar");
        if (app.property("gravityStellarTheme").toBool() != stellar) {
            app.setProperty("gravityStellarTheme", stellar);
            window.rebuild();
        }
        bool rebuildNeeded = false;
        const QStringList visible = settings.visibleWidgets();
        if (visible != visibleWidgets) {
            visibleWidgets = visible;
            rebuildNeeded = true;
        }
        const QStringList signature = widgetSignature();
        if (signature != previousSignature) {
            previousSignature = signature;
            rebuildNeeded = true;
        }
        if (rebuildNeeded)
            window.rebuild();
        const QString city = settings.weatherCity();
        const bool autoLocate = settings.weatherAutoLocate();
        if (city != weatherCity || autoLocate != weatherAutoLocate) {
            weatherCity = city;
            weatherAutoLocate = autoLocate;
            weather.reloadLocation();
        }
    });
    settingsPoll.start();
    QTimer::singleShot(1200, &storage, &StorageMonitor::refresh);
    QTimer::singleShot(1200, &health, &SystemHealth::refresh);

    return app.exec();
}
