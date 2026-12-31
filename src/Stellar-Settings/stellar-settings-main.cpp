// ============================================================================
//  stellar-settings — configurador del sistema (aplicación independiente)
//  ---------------------------------------------------------------------------
//  Proceso separado del escritorio. Muestra el diálogo de configuración con
//  TODAS las páginas (Apariencia, Iconos y cursor, Desktop, Widget, Teclado,
//  Ratón, Energía, Redes, Sonido, Bluetooth, Fecha y Hora, Aplicaciones,
//  Dispositivos e Información).
//
//  Al no ser hijo de la ventana del escritorio, cerrarlo con el gestor de
//  ventanas (KWin) no puede terminar la sesión: era el origen del cierre
//  accidental cuando el diálogo se abría embebido en el escritorio.
//
//  Los cambios guardados se aplican aquí; el panel, el menú, los widgets y el
//  fondo releen el archivo del perfil y se actualizan sin reiniciar procesos.
// ============================================================================

#include "stellar-settings-core.h"
#include "stellar-settings.h"
#include "settingscontroller.h"

#include <QtWidgets>
#include <QtDBus>
#include <QDBusConnection>
#include <QDBusInterface>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QSettings>
#include <QStandardPaths>

#include <memory>

int main(int argc, char *argv[])
{
    QApplication app(argc, argv);

    app.setApplicationName(QStringLiteral("gravity-classic-settings"));
    app.setApplicationVersion(QStringLiteral("0.2.2"));
    app.setOrganizationName(QStringLiteral("GravityClassic"));
    app.setDesktopFileName(QStringLiteral("gravity-classic-settings"));
    app.setStyle(QStyleFactory::create(QStringLiteral("Fusion")));

    // El mismo icono del tema que usa la entrada .desktop, con respaldo para
    // temas que no proporcionan preferences-system.
    const auto updateApplicationIcon = [] {
        QIcon icon = QIcon::fromTheme(QStringLiteral("preferences-system"));
        const QString appDir = QCoreApplication::applicationDirPath();
        const QStringList iconCandidates = {
            appDir + QStringLiteral("/icons/stellar-settings.png"),
            appDir + QStringLiteral("/../icons/stellar-settings.png"),
            appDir + QStringLiteral("/stellar-settings.png"),
            QStringLiteral("/usr/share/gravity-classic/icons/stellar-settings.png"),
            QStringLiteral("/usr/share/icons/hicolor/scalable/apps/stellar-settings.svg"),
            QStringLiteral("/usr/share/icons/hicolor/256x256/apps/stellar-settings.png"),
        };
        for (const QString &p : iconCandidates) {
            if (!icon.isNull())
                break;
            if (QFile::exists(p)) {
                icon = QIcon(p);
                break;
            }
        }
        QApplication::setWindowIcon(icon);
    };

    // --- configuración persistente ------------------------------------------
    AppSettings settings;
    settings.load();
    globalSettings() = settings;

    // --- tema de la interfaz (oscuro por defecto) + hoja de estilo ----------
    applyColorScheme(settings.colorScheme);
    const QByteArray qssEnv = qgetenv("STELLARBOX_QSS");
    bool qssLoaded = false;
    if (!qssEnv.isEmpty()) {
        QFile f(QString::fromLocal8Bit(qssEnv));
        if (f.open(QIODevice::ReadOnly)) {
            app.setStyleSheet(QString::fromUtf8(f.readAll()));
            qssLoaded = true;
        }
    }
    if (!qssLoaded)
        applyStyleSheet(settings);

    // --- tema de iconos -----------------------------------------------------
    QIcon::setThemeSearchPaths({ QDir::homePath() + QStringLiteral("/.icons"),
                                 QDir::homePath() + QStringLiteral("/.local/share/icons"),
                                 QStringLiteral("/usr/local/share/icons"),
                                 QStringLiteral("/usr/share/icons") });
    QIcon::setThemeName(effectiveIconTheme(settings));
    updateApplicationIcon();

    // Al guardar el diálogo: aplica la apariencia en esta ventana y en el
    // perfil del fork. No escribe GTK/KDE, XSETTINGS ni la configuración del
    // compositor; el panel, el menú, los widgets y el fondo releen el perfil.
    StellarSettings::setApplyFunction([updateApplicationIcon](const AppSettings &s) {
        // No inicializar los controladores del shell al abrir la ventana:
        // algunas consultas a D-Bus pueden retrasar su primera presentación.
        SettingsController gravitySettings;
        gravitySettings.reloadSettings();
        gravitySettings.setIconTheme(s.iconTheme.isEmpty()
                                         ? QStringLiteral("Gravity-Classic") : s.iconTheme);
        gravitySettings.setCursorTheme(s.cursorTheme);
        gravitySettings.setCursorSize(s.cursorSize);
        gravitySettings.setDesktopShowComputer(s.showComputer);
        gravitySettings.setDesktopShowUser(s.showUser);
        gravitySettings.setDesktopShowTrash(s.showTrash);
        applyColorScheme(s.colorScheme);
        if (!applyStyleSheet(s))
            qApp->setStyleSheet(QString());
        QIcon::setThemeName(effectiveIconTheme(s));
        updateApplicationIcon();
        // Guardar apariencia del shell no modifica GTK/KDE ni el compositor.

        // Un panel anterior a la recarga en vivo no cambia de altura por sí
        // solo (p. ej. si se actualizó el paquete sin cerrar la sesión). Se
        // reinicia solo cuando la instancia no anuncia esa capacidad; el panel
        // no guarda estado.
        if (!panelSupportsLiveReload() && !restartPanelProcess())
            qWarning("No se pudo reiniciar el panel de Gravity para aplicar la configuración.");
    });

    // Fichero con el fondo de pantalla actual (lo gestiona el escritorio).
    const QString wallpaperFile = xdgConfigHome() + QStringLiteral("/gravity-classic/wallpaper");

    std::unique_ptr<QDialog> dialog(
        stellarCreateSettingsDialog(wallpaperFile, StellarSettingsMode::System));
    dialog->show();

    return app.exec();
}
