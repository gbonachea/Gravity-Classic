#include "classicconfig.h"
#include "clock.h"
#include "menuipc.h"
#include "notificationclient.h"
#include "panelwindow.h"
#include "settingscontroller.h"
#include "stellarui.h"
#include "systemmanager.h"
#include "systemstatus.h"
#include "toplevelmodel.h"

#include <QCoreApplication>
#include <QApplication>
#include <QDir>
#include <QFile>
#include <QGuiApplication>
#include <QSaveFile>
#include <QScreen>
#include <QSettings>
#include <QStandardPaths>
#include <QTimer>
#include <QWidget>

#if defined(Q_OS_LINUX)
#include <sys/prctl.h>
#endif

namespace
{
// Misma ruta que usa el Centro (stellar-settings-core) para consultar si el
// panel en marcha admite la recarga en vivo.
QString panelCapabilitiesPath()
{
    QString dir = QStandardPaths::writableLocation(QStandardPaths::RuntimeLocation);
    if (dir.isEmpty())
        dir = QDir::tempPath();
    return dir + QStringLiteral("/gravity-classic-panel-capabilities");
}
} // namespace

int runPanel()
{
#if defined(Q_OS_LINUX)
    // El binario real es gravity, pero los scripts de sesión y
    // settingscontroller.cpp localizan el proceso por nombre (pgrep/pkill -x).
    prctl(PR_SET_NAME, "gravity-classic", 0, 0, 0);
#endif

    qApp->setApplicationName(QStringLiteral("gravity-classic-panel"));
    qApp->setApplicationDisplayName(QStringLiteral("Stellar Panel"));
    qApp->setOrganizationName(QStringLiteral("GravityClassic"));
    qApp->setOrganizationDomain(QStringLiteral("gravity"));
    qApp->setDesktopFileName(QStringLiteral("gravity-classic-panel"));

    // Con la ocultación automática el panel se esconde temporalmente; eso no
    // debe terminar la aplicación.
    QApplication::setQuitOnLastWindowClosed(false);

    Stellar::Ui::applyApplicationStyle();

    // Anuncia que esta instancia del panel recarga la altura en vivo. El
    // Centro de Configuración lo usa para no reiniciar un panel ya actualizado
    // y para reiniciar uno anterior tras instalar el paquete.
    {
        QSaveFile capabilities(panelCapabilitiesPath());
        if (capabilities.open(QIODevice::WriteOnly)) {
            capabilities.write("version=1\npid="
                               + QByteArray::number(QCoreApplication::applicationPid())
                               + "\n");
            capabilities.commit();
        }
        QObject::connect(qApp, &QCoreApplication::aboutToQuit, qApp, [] {
            QFile file(panelCapabilitiesPath());
            if (!file.open(QIODevice::ReadOnly))
                return;
            const QByteArray data = file.readAll();
            if (data.contains("pid=" + QByteArray::number(QCoreApplication::applicationPid())))
                QFile::remove(panelCapabilitiesPath());
        });
    }

    SettingsController settings;
    settings.reloadSettings();
    auto refreshTheme = [&settings] {
        settings.reloadSettings();
        const bool stellar = settings.colorScheme() == QLatin1String("stellar");
        if (qApp->property("gravityStellarTheme").isValid()
            && qApp->property("gravityStellarTheme").toBool() == stellar)
            return;
        qApp->setProperty("gravityStellarTheme", stellar);
        for (QWidget *widget : QApplication::allWidgets())
            widget->update();
    };
    refreshTheme();
    QTimer themeTimer;
    themeTimer.setInterval(500);
    QObject::connect(&themeTimer, &QTimer::timeout, qApp, refreshTheme);
    themeTimer.start();
    ToplevelModel toplevels;
    Clock clock;
    SystemStatus systemStatus;
    SystemManager system;
    MenuClient menuClient;
    NotificationClient notificationClient;

    QScreen *screen = QGuiApplication::primaryScreen();

    PanelWindow panel(&settings, &toplevels, &clock, &systemStatus, &system,
                      &menuClient, &notificationClient, screen);
    int previousPanelHeight = settings.panelHeight();
    int previousPanelOpacity = settings.panelOpacity();
    QString previousPanelPosition = settings.panelPosition();
    bool previousPanelAutoHide = settings.panelAutoHide();
    bool previousPanelFullWidth = settings.panelFullWidth();
    bool previousPanelSquareEnds = settings.panelSquareEnds();
    bool previousOpaque = GravityClassic::settings()
        .value(QStringLiteral("appearance/opaque"), false).toBool();
    QVariant previousPinnedApps = GravityClassic::settings()
        .value(QStringLiteral("panel/pinnedApps"));
    QObject::connect(&themeTimer, &QTimer::timeout, &panel, [&] {
        settings.reloadSettings();
        const int height = settings.panelHeight();
        const int opacity = settings.panelOpacity();
        const QString position = settings.panelPosition();
        const bool autoHide = settings.panelAutoHide();
        const bool fullWidth = settings.panelFullWidth();
        const bool squareEnds = settings.panelSquareEnds();
        QSettings classic = GravityClassic::settings();
        classic.sync();
        const bool opaque = classic.value(QStringLiteral("appearance/opaque"), false).toBool();
        const QVariant pinnedApps = classic.value(QStringLiteral("panel/pinnedApps"));
        if (height == previousPanelHeight && opacity == previousPanelOpacity
            && position == previousPanelPosition && autoHide == previousPanelAutoHide
            && fullWidth == previousPanelFullWidth && squareEnds == previousPanelSquareEnds
            && opaque == previousOpaque && pinnedApps == previousPinnedApps) {
            return;
        }

        // La opacidad solo cambia lo que se pinta; el resto de opciones mueven
        // o redimensionan la superficie del panel.
        const bool geometryChanged = height != previousPanelHeight
            || position != previousPanelPosition || fullWidth != previousPanelFullWidth
            || squareEnds != previousPanelSquareEnds;

        previousPanelHeight = height;
        previousPanelOpacity = opacity;
        previousPanelPosition = position;
        previousPanelAutoHide = autoHide;
        previousPanelFullWidth = fullWidth;
        previousPanelSquareEnds = squareEnds;

        if (pinnedApps != previousPinnedApps) {
            previousPinnedApps = pinnedApps;
            panel.reloadPinnedApps();
        }
        if (opaque != previousOpaque) {
            previousOpaque = opaque;
            for (QWidget *widget : QApplication::allWidgets())
                widget->update();
        }

        if (geometryChanged) {
            panel.popupController()->close();
            panel.refreshLayout();
            panel.applySurface();
        }
        panel.updateAutoHide();
        panel.update();
    });

    NotificationToast toast(&settings, screen);
    QObject::connect(&notificationClient, &NotificationClient::notificationAdded,
                     &toast, [&settings, &toast](const QVariantMap &item) {
                         settings.reloadSettings();
                         if (settings.notificationsMuted()
                             || !settings.notificationsPopup()) {
                             return;
                         }
                         toast.showNotification(item);
                     });

    panel.applySurface();
    toast.applySurface();
    panel.show();
    panel.updateAutoHide();

    return QCoreApplication::exec();
}
