#include "defaultappscontroller.h"
#include "devicescontroller.h"
#include "settingscontroller.h"
#include "settingswindow.h"
#include "systemmanager.h"
#include "systemstatus.h"

#include <QApplication>
#include <QScreen>
#include <QTimer>

int main(int argc, char *argv[])
{
    QApplication app(argc, argv);
    app.setApplicationName(QStringLiteral("StellarSettings"));
    app.setApplicationDisplayName(QStringLiteral("Centro de configuración"));
    app.setOrganizationName(QStringLiteral("Stellar"));
    app.setOrganizationDomain(QStringLiteral("gravity"));
    app.setDesktopFileName(QStringLiteral("stellar-settings"));

    SystemManager system;
    SystemStatus systemStatus;
    SettingsController settings;
    DevicesController devices;
    DefaultAppsController defaultApps;

    SettingsWindow window(&settings, &system, &systemStatus, &devices, &defaultApps);
    if (QScreen *screen = QGuiApplication::primaryScreen()) {
        const QRect available = screen->availableGeometry();
        window.resize(qMin(900, available.width() - 32),
                      qMin(620, available.height() - 32));
    }
    window.show();

    // La consulta completa de pantalla (KScreen) se lanza con la ventana ya
    // visible y de forma asíncrona para no retrasar la apertura.
    QTimer::singleShot(600, &settings, [&settings] { settings.refreshDisplayInfo(); });

    return app.exec();
}
