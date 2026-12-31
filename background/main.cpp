#include "desktopfileactions.h"
#include "desktopiconmodel.h"
#include "desktopwindow.h"
#include "settingscontroller.h"
#include "systemactions.h"
#include "wallpapersource.h"

#include <QApplication>
#include <QScreen>
#include <QTimer>

int main(int argc, char *argv[])
{
    QApplication app(argc, argv);
    app.setApplicationName(QStringLiteral("gravity-classic-background"));
    app.setApplicationDisplayName(QStringLiteral("Stellar Background"));
    app.setOrganizationName(QStringLiteral("GravityClassic"));
    app.setOrganizationDomain(QStringLiteral("gravity"));
    app.setDesktopFileName(QStringLiteral("gravity-classic-background"));
    app.setQuitOnLastWindowClosed(false);

    // El escritorio comparte los ajustes del shell: tema de iconos, accesos
    // especiales y carpeta de escritorio.
    SettingsController settings;
    DesktopIconModel desktopIcons(&settings);
    DesktopFileActions desktopFiles;
    SystemActions systemActions;
    WallpaperSource wallpaper;

    QObject::connect(&desktopFiles, &DesktopFileActions::filesChanged,
                     &desktopIcons, &DesktopIconModel::reload);

    const QList<QScreen *> screens = QGuiApplication::screens();
    if (screens.isEmpty())
        return 1;

    QList<DesktopWindow *> windows;
    windows.reserve(screens.size());

    for (QScreen *screen : screens) {
        // Cada pantalla tiene su propia superficie: los atajos del escritorio
        // se aplican a la ventana que acaba de recibir el foco.
        auto *window = new DesktopWindow(&settings, &desktopIcons, &desktopFiles,
                                         &systemActions, &wallpaper, screen);
        window->applySurface();
        window->show();
        windows.append(window);
    }
    QString currentWallpaper = settings.wallpaper();
    QTimer settingsRefresh;
    settingsRefresh.setInterval(1000);
    QObject::connect(&settingsRefresh, &QTimer::timeout, &app, [&] {
        settings.reloadSettings();
        const QString updated = settings.wallpaper();
        if (updated != currentWallpaper) {
            currentWallpaper = updated;
            // Al restaurar el fondo predeterminado, vuelve a resolverlo: la
            // fuente puede haber conservado la selección anterior al arrancar.
            if (updated.isEmpty())
                wallpaper.reload();
            for (DesktopWindow *window : windows)
                window->update();
        }
    });
    settingsRefresh.start();

    return app.exec();
}
