#include "classicconfig.h"
#include "appcontroller.h"
#include "menuwindow.h"
#include "menuipc.h"
#include "shellsurface.h"
#include "stellarsettings.h"
#include "stellarui.h"
#include "waylandsupport.h"

#include <QApplication>
#include <QCommandLineParser>
#include <QEvent>
#include <QImage>
#include <QLocalServer>
#include <QLocalSocket>
#include <QPixmap>
#include <QProcess>
#include <QScreen>
#include <QSettings>
#include <QTimer>
#include <QWindow>

#include <functional>

#include <unistd.h>

namespace {

/*!
 * Pequeño filtro de eventos sin Q_OBJECT para detectar cuándo la ventana del
 * menú pierde el foco en el modo ventana (sin layer-shell). En layer-shell la
 * superficie cubre la pantalla y detecta los clics externos por sí misma.
 */
class WindowWatcher final : public QObject
{
public:
    std::function<void()> deactivated;

protected:
    bool eventFilter(QObject *watched, QEvent *event) override
    {
        if (event->type() == QEvent::WindowDeactivate && deactivated)
            deactivated();
        return QObject::eventFilter(watched, event);
    }
};

/*
 * Cuando el demonio se sustituye a sí mismo por una compilación nueva, deja de
 * ser dueño del socket: el proceso nuevo lo crea y el antiguo no debe
 * borrárselo al salir.
 */
bool g_ownsSocket = true;

} // namespace

int main(int argc, char *argv[])
{
    QApplication app(argc, argv);
    QCoreApplication::setOrganizationName(QStringLiteral("GravityClassic"));
    QCoreApplication::setApplicationName(QStringLiteral("gravity-classic-menu"));
    QCoreApplication::setApplicationVersion(QStringLiteral("0.1.0"));
    QApplication::setApplicationDisplayName(QStringLiteral("GravityMenu"));
    QApplication::setDesktopFileName(QStringLiteral("gravity-classic-menu"));
    QApplication::setQuitOnLastWindowClosed(false);
    Stellar::Ui::applyApplicationStyle();

    QCommandLineParser parser;
    parser.setApplicationDescription(QStringLiteral("Menú de aplicaciones clásico de Windows XP para GNU/Linux"));
    parser.addHelpOption();
    parser.addVersionOption();
    parser.addOption({QStringLiteral("toggle"), QStringLiteral("Alterna la visibilidad del menú.")});
    parser.addOption({QStringLiteral("show"), QStringLiteral("Muestra el menú.")});
    parser.addOption({QStringLiteral("hide"), QStringLiteral("Oculta el menú.")});
    parser.addOption({QStringLiteral("quit"), QStringLiteral("Cierra la instancia en ejecución.")});
    parser.addOption({QStringLiteral("daemon"), QStringLiteral("Arranca oculto, listo para --toggle.")});
    parser.addOption({QStringLiteral("windowed"), QStringLiteral("Fuerza el modo ventana (sin layer-shell).")});
    parser.addOption({QStringLiteral("no-layer-shell"), QStringLiteral("Desactiva layer-shell.")});
    parser.addOption({QStringLiteral("force-layer-shell"), QStringLiteral("Fuerza layer-shell (diagnóstico).")});
    parser.addOption({QStringLiteral("panel-height"), QStringLiteral("Altura del panel en píxeles."), QStringLiteral("px")});
    parser.addOption({QStringLiteral("margin-left"), QStringLiteral("Separación horizontal desde el borde."), QStringLiteral("px")});
    parser.addOption({QStringLiteral("margin-bottom"), QStringLiteral("Separación vertical desde el panel."), QStringLiteral("px")});
    parser.addOption({QStringLiteral("edge"), QStringLiteral("Borde del panel: bottom o top."), QStringLiteral("borde")});
    parser.addOption({QStringLiteral("scale"), QStringLiteral("Escala del menú (0.6 - 2.0; predeterminada 1.1)."), QStringLiteral("factor")});
    parser.addOption({QStringLiteral("screen"), QStringLiteral("Índice de pantalla (0 = primera)."), QStringLiteral("n")});
    parser.addOption({QStringLiteral("screenshot"), QStringLiteral("Guarda una captura y sale (depuración)."), QStringLiteral("archivo")});
    parser.addOption({QStringLiteral("screenshot-programs"), QStringLiteral("Abre Todos los programas antes de la captura (depuración).")});
    parser.process(app);

    // Identidad del binario que estamos ejecutando ahora mismo. Debe tomarse
    // antes de que un paquete nuevo pueda reemplazar el archivo en disco.
    menuCaptureRuntimeStamp();

    QString command = QStringLiteral("show");
    if (parser.isSet(QStringLiteral("toggle")))
        command = QStringLiteral("toggle");
    else if (parser.isSet(QStringLiteral("hide")))
        command = QStringLiteral("hide");
    else if (parser.isSet(QStringLiteral("show")))
        command = QStringLiteral("show");
    else if (parser.isSet(QStringLiteral("quit")))
        command = QStringLiteral("quit");
    else if (parser.isSet(QStringLiteral("daemon")))
        command = QStringLiteral("daemon");

    const QString socketName = menuSocketName();
    if (menuSendCommandToCurrent(command.toUtf8()))
        return 0;
    if (command == QLatin1String("quit"))
        return 0;

    QLocalServer server;
    QLocalServer::removeServer(socketName);
    server.setSocketOptions(QLocalServer::UserAccessOption);
    if (!server.listen(socketName))
        qWarning("GravityMenu: no se pudo crear el servidor de instancia única: %s", qPrintable(server.errorString()));

    // Geometría compartida con el panel de Stellar: el menú se apoya justo
    // encima de la barra del panel, también si el usuario la mueve arriba.
    QSettings settings = GravityClassic::settings();
    GravityClassic::importOriginalPreferencesOnce();
    const bool forceWindowed = parser.isSet(QStringLiteral("windowed"))
        || parser.isSet(QStringLiteral("no-layer-shell"));
    const bool forceLayerShell = parser.isSet(QStringLiteral("force-layer-shell"));
    const bool layerShellAvailable = !forceWindowed
        && (forceLayerShell
            || (WaylandSupport::isWaylandSession() && WaylandSupport::hasWlrLayerShell()));

    MenuConfig config;
    config.forceWindowed = forceWindowed;
#if STELLAR_HAVE_LAYERSHELLQT
    config.layerShellActive = layerShellAvailable;
#else
    config.layerShellActive = false;
#endif
    // Con el panel de borde a borde no hay margen exterior que sumar; el menú
    // se apoya directamente sobre el borde del panel.
    const bool panelFlush =
        settings.value(QStringLiteral("panelFullWidth"), true).toBool()
        || settings.value(QStringLiteral("panelSquareEnds"), false).toBool();
    config.panelHeightFromCli = parser.isSet(QStringLiteral("panel-height"));
    config.panelHeightRaw = config.panelHeightFromCli
        ? parser.value(QStringLiteral("panel-height")).toInt()
        : settings.value(QStringLiteral("panelHeight"), 62).toInt();
    config.panelHeight = qBound(0, config.panelHeightRaw
                                    + (panelFlush ? 0 : Stellar::PanelMargin), 400);
    config.marginLeft = qBound(0, parser.isSet(QStringLiteral("margin-left"))
        ? parser.value(QStringLiteral("margin-left")).toInt()
        : settings.value(QStringLiteral("marginLeft"), 4).toInt(), 400);
    config.marginBottom = qBound(0, parser.isSet(QStringLiteral("margin-bottom"))
        ? parser.value(QStringLiteral("margin-bottom")).toInt()
        : settings.value(QStringLiteral("marginBottom"), 8).toInt(), 400);
    config.edgeFromCli = parser.isSet(QStringLiteral("edge"));
    config.edge = config.edgeFromCli
        ? parser.value(QStringLiteral("edge")).toLower()
        : (settings.value(QStringLiteral("panelPosition"),
                          QStringLiteral("bottom")).toString() == QLatin1String("top")
               ? QStringLiteral("top")
               : QStringLiteral("bottom"));
    if (config.edge != QLatin1String("top") && config.edge != QLatin1String("bottom"))
        config.edge = QStringLiteral("bottom");
    config.scale = parser.isSet(QStringLiteral("scale"))
        ? parser.value(QStringLiteral("scale")).toDouble()
        : settings.value(QStringLiteral("scale"), 1.0).toDouble();
    config.scale = qBound(0.6, config.scale, 2.0);
    config.screenIndex = parser.isSet(QStringLiteral("screen"))
        ? parser.value(QStringLiteral("screen")).toInt()
        : settings.value(QStringLiteral("screenIndex"), -1).toInt();

    const QList<QScreen *> screens = QApplication::screens();
    QScreen *screen = QApplication::primaryScreen();
    if (config.screenIndex >= 0 && config.screenIndex < screens.size())
        screen = screens.at(config.screenIndex);
    if (!screen)
        screen = QApplication::primaryScreen();

    // Convert centimetres to logical pixels using the physical DPI reported by
    // the monitor. This keeps the 1 cm / 2 cm size increase physically accurate
    // on both 96 DPI panels and HiDPI displays.
    if (screen) {
        const qreal dpr = screen->devicePixelRatio() > 0.0 ? screen->devicePixelRatio() : 1.0;
        qreal pxPerCm = screen->physicalDotsPerInch() > 0.0
            ? screen->physicalDotsPerInch() / 2.54 / dpr
            : 0.0;
        if (pxPerCm <= 0.0)
            pxPerCm = screen->logicalDotsPerInch() / 2.54;
        if (pxPerCm <= 0.0)
            pxPerCm = 96.0 / 2.54;
        config.pixelsPerCm = qBound(28.0, pxPerCm, 90.0);
    }

    AppController controller(config);

    WindowWatcher watcher;
    MenuWindow menu(&controller, screen);

    QTimer focusGuard;
    focusGuard.setSingleShot(true);
    focusGuard.setInterval(350);

    QObject::connect(&controller, &AppController::showRequested, &menu, [&]() {
        focusGuard.stop();
        menu.openMenu();
        focusGuard.start();
    });

    QObject::connect(&controller, &AppController::hideRequested, &menu, [&]() {
        menu.closeMenu();
    });

    QObject::connect(&controller, &AppController::errorOccurred, &menu,
                     [&](const QString &message) {
        menu.presentMessage(message);
    });

    watcher.deactivated = [&]() {
        if (config.layerShellActive || QApplication::activePopupWidget())
            return;
        if (controller.menuVisible() && !focusGuard.isActive())
            controller.hideMenu();
    };
    menu.installEventFilter(&watcher);

    QObject::connect(&controller, &AppController::quitRequested, &app, [&]() {
        if (g_ownsSocket) {
            server.close();
            QLocalServer::removeServer(socketName);
        }
        app.quit();
    });

    QObject::connect(&server, &QLocalServer::newConnection, &controller, [&]() {
        while (QLocalSocket *client = server.nextPendingConnection()) {
            QObject::connect(client, &QLocalSocket::disconnected, client, &QLocalSocket::deleteLater);
            client->setReadBufferSize(4096);
            auto *timeout = new QTimer(client);
            timeout->setSingleShot(true);
            QObject::connect(timeout, &QTimer::timeout, client, &QLocalSocket::disconnectFromServer);
            timeout->start(1000);
            QObject::connect(client, &QLocalSocket::readyRead, client, [&, client, timeout] {
            if (!client->canReadLine())
                return;
            timeout->stop();
            const QString incoming = QString::fromUtf8(client->readLine()).trimmed();
            QByteArray response = QByteArrayLiteral("ok");

            // Si el paquete se actualizó mientras este demonio seguía vivo, el
            // primer "toggle"/"show" arranca el binario nuevo y se cierra. Así
            // el menú se actualiza solo aunque el panel que lo invoca aún sea
            // el de la sesión anterior.
            if (incoming == QLatin1String("toggle") || incoming == QLatin1String("show")) {
                const QString onDisk = menuBuildStamp();
                if (!onDisk.isEmpty() && onDisk != menuRuntimeBuildStamp()) {
                    // El socket se libera antes de arrancar al sucesor; si no,
                    // este proceso podría borrar el socket del binario nuevo al
                    // terminar.
                    g_ownsSocket = false;
                    server.close();
                    QLocalServer::removeServer(socketName);
                    QProcess::startDetached(QCoreApplication::applicationFilePath(),
                                            {incoming == QLatin1String("toggle")
                                                 ? QStringLiteral("--toggle")
                                                 : QStringLiteral("--show")});
                    controller.quit();
                    return;
                }
            }

            if (incoming == QLatin1String("toggle"))
                controller.toggleMenu();
            else if (incoming == QLatin1String("show"))
                controller.showMenu();
            else if (incoming == QLatin1String("hide"))
                controller.hideMenu();
            else if (incoming == QLatin1String("reload"))
                controller.refreshApplications();
            else if (incoming == QLatin1String("version"))
                response = menuRuntimeBuildStamp().toUtf8();
            else if (incoming == QLatin1String("visible"))
                response = controller.menuVisible() ? QByteArrayLiteral("visible")
                                                    : QByteArrayLiteral("hidden");
            else if (incoming == QLatin1String("quit")) {
                controller.quit();
                return;
            }
            client->write(response);
            client->flush();
            client->disconnectFromServer();
            });
        }
    });

    QObject::connect(&app, &QCoreApplication::aboutToQuit, [&]() {
        if (g_ownsSocket) {
            server.close();
            QLocalServer::removeServer(socketName);
        }
    });

    if (command == QLatin1String("daemon")) {
        menu.hide();
    } else {
        controller.showMenu();
    }

    if (parser.isSet(QStringLiteral("screenshot"))) {
        const QString path = parser.value(QStringLiteral("screenshot"));
        if (parser.isSet(QStringLiteral("screenshot-programs"))) {
            QTimer::singleShot(500, &menu, [&menu]() { menu.openPrograms(); });
        }
        QTimer::singleShot(1400, &app, [&]() {
            const QImage image = menu.grab().toImage();
            if (!image.isNull() && image.save(path))
                qInfo("GravityMenu: captura guardada en %s", qPrintable(path));
            else
                qWarning("GravityMenu: no se pudo guardar la captura");
            app.quit();
        });
    }

    return app.exec();
}
