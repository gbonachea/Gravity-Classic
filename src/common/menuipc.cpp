#include "menuipc.h"

#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QFutureWatcher>
#include <QLocalSocket>
#include <QProcess>
#include <QStandardPaths>
#include <QStringList>
#include <QThread>
#include <QTimer>
#include <QtConcurrentRun>

#include <unistd.h>

namespace
{

bool writeCommand(QLocalSocket &socket, const QByteArray &command)
{
    if (socket.state() != QLocalSocket::ConnectedState) {
        return false;
    }
    const QByteArray payload = command + '\n';
    if (socket.write(payload) != payload.size()) {
        return false;
    }
    socket.flush();
    socket.waitForBytesWritten(150);
    return true;
}

bool connectToMenu(QLocalSocket &socket)
{
    socket.connectToServer(menuSocketName());
    return socket.waitForConnected(200);
}

bool acknowledgeVersion(QLocalSocket &socket, QByteArray *version)
{
    if (!writeCommand(socket, QByteArrayLiteral("version"))
        || !socket.waitForReadyRead(500)) {
        return false;
    }
    *version = socket.readAll().trimmed();
    return true;
}

/*!
 * Espera a que el demonio antiguo deje de escuchar. Es importante antes de
 * arrancar el binario nuevo: si todavía vive, al salir eliminaría el socket
 * que acaba de crear la instancia nueva.
 */
void waitForServerGone(const QString &socketName)
{
    for (int attempt = 0; attempt < 20; ++attempt) {
        QLocalSocket probe;
        probe.connectToServer(socketName);
        if (!probe.waitForConnected(50)) {
            return;
        }
        probe.disconnectFromServer();
        QThread::msleep(50);
    }
}

bool quitRunningMenu()
{
    QLocalSocket socket;
    if (!connectToMenu(socket)) {
        return false;
    }
    const bool written = writeCommand(socket, QByteArrayLiteral("quit"));
    if (written) {
        socket.waitForDisconnected(600);
    }
    socket.disconnectFromServer();
    waitForServerGone(menuSocketName());
    return written;
}

} // namespace

QString menuSocketName()
{
    const QString name = QStringLiteral("gravity-classic-menu-%1").arg(getuid());
    const QByteArray leaf = name.toUtf8();

    // sun_path de Unix limita la ruta completa a unos 108 bytes. Si TMPDIR es
    // largo (por ejemplo, un proyecto con espacios), QLocalServer falla con
    // "Name error"; en ese caso se usa una ruta corta y estable.
    const auto fits = [&leaf](const QString &directory) {
        return directory.toUtf8().size() + 1 + leaf.size() < 100;
    };

    const QString tempDir = QDir::tempPath();
    if (fits(tempDir))
        return name; // relativo: QLocalServer lo crea en QDir::tempPath()

    const QString runtime = QStandardPaths::writableLocation(QStandardPaths::RuntimeLocation);
    const QStringList candidates{QStringLiteral("/tmp"), runtime};
    for (const QString &directory : candidates) {
        const QFileInfo info(directory);
        if (directory.isEmpty() || !info.isDir() || !info.isWritable() || !fits(directory))
            continue;
        return directory + QLatin1Char('/') + name;
    }
    return name;
}

QString menuExecutablePath()
{
    const QString dir = QCoreApplication::applicationDirPath();
    const QString localMenu = dir + QStringLiteral("/gravity-classic-menu");
    const QFileInfo localInfo(localMenu);
    if (localInfo.exists() && localInfo.isExecutable()) {
        return localInfo.absoluteFilePath();
    }
    return QStandardPaths::findExecutable(QStringLiteral("gravity-classic-menu"));
}

namespace
{

QString buildStampFor(const QString &path)
{
    const QFileInfo info(path);
    if (!info.exists()) {
        return {};
    }
    return info.canonicalFilePath() + QLatin1Char('|')
        + QString::number(info.size()) + QLatin1Char('|')
        + QString::number(info.lastModified().toMSecsSinceEpoch());
}

} // namespace

QString menuBuildStamp()
{
    // La huella incluye la fecha del ejecutable del menú, no la del panel. Así
    // cualquier reinstalación o recompilación del menú invalida al demonio
    // anterior aunque el número de versión no cambie.
    return buildStampFor(menuExecutablePath());
}

namespace
{

QString g_runtimeStamp;
bool g_runtimeCaptured = false;

} // namespace

void menuCaptureRuntimeStamp()
{
    if (!g_runtimeCaptured) {
        g_runtimeStamp = buildStampFor(QCoreApplication::applicationFilePath());
        g_runtimeCaptured = true;
    }
}

QString menuRuntimeBuildStamp()
{
    // La huella se toma al arrancar, no en cada consulta: si el paquete nuevo
    // reemplaza el archivo mientras el demonio sigue vivo, la ruta del
    // ejecutable pasaría a describir el binario nuevo y el demonio creería que
    // ya está actualizado.
    menuCaptureRuntimeStamp();
    return g_runtimeStamp;
}

bool menuSendCommand(const QByteArray &command)
{
    QLocalSocket socket;
    socket.connectToServer(menuSocketName());
    if (!socket.waitForConnected(150)) {
        return false;
    }

    // Un socket local entrega el comando en cuanto se hace flush. No usamos
    // waitForBytesWritten como condición de éxito: si devuelve false tras un
    // write correcto, toggle() interpretaría que el menú no está y enviaría un
    // "show" extra, provocando el cierre+reapertura instantáneo.
    const bool written = writeCommand(socket, command);
    socket.disconnectFromServer();
    return written;
}

bool menuSendCommandToCurrent(const QByteArray &command)
{
    QLocalSocket probe;
    if (!connectToMenu(probe)) {
        return false;
    }

    QByteArray version;
    const bool replied = acknowledgeVersion(probe, &version);
    probe.disconnectFromServer();
    if (!replied) {
        return false;
    }

    if (version != menuBuildStamp().toUtf8()) {
        // Demonio de una instalación anterior: se le pide que salga para que
        // el llamador arranque el ejecutable recién instalado.
        quitRunningMenu();
        return false;
    }

    // Cada comando usa una conexión nueva: el demonio cierra la conexión tras
    // responder, también a la consulta de versión.
    return menuSendCommand(command);
}

MenuClient::MenuClient(QObject *parent)
    : QObject(parent)
    , m_currentGeneration(std::make_shared<std::atomic<int>>(0))
{
    m_worker.setMaxThreadCount(1);
    m_worker.setExpiryTimeout(-1);
}

void MenuClient::toggle()
{
    ++m_generation;
    m_currentGeneration->store(m_generation);
    sendOpeningCommand(QByteArrayLiteral("toggle"), m_generation, 0);
}

void MenuClient::showMenu()
{
    ++m_generation;
    m_currentGeneration->store(m_generation);
    sendOpeningCommand(QByteArrayLiteral("show"), m_generation, 0);
}

void MenuClient::hideMenu()
{
    ++m_generation;
    m_currentGeneration->store(m_generation);
    sendSimpleCommand(QByteArrayLiteral("hide"), m_generation);
}

void MenuClient::quitMenu()
{
    ++m_generation;
    m_currentGeneration->store(m_generation);
    sendSimpleCommand(QByteArrayLiteral("quit"), m_generation);
}

void MenuClient::queryMenuVisible(std::function<void(bool)> callback)
{
    auto *watcher = new QFutureWatcher<bool>(this);
    const int generation = m_generation;
    connect(watcher, &QFutureWatcher<bool>::finished, this,
            [this, watcher, generation, callback = std::move(callback)] {
        const bool visible = watcher->result();
        watcher->deleteLater();
        // Si el usuario ha interactuado con Inicio durante la consulta, el
        // resultado anterior no debe provocar la ocultación del panel.
        callback(generation != m_generation || visible);
    });
    watcher->setFuture(QtConcurrent::run(&m_worker, [] {
        QLocalSocket socket;
        if (!connectToMenu(socket))
            return false;
        if (!writeCommand(socket, QByteArrayLiteral("visible")))
            return false;
        const bool replied = socket.waitForReadyRead(250);
        const QByteArray answer = replied ? socket.readAll().trimmed() : QByteArray();
        socket.disconnectFromServer();
        return replied && answer == QByteArrayLiteral("visible");
    }));
}

void MenuClient::sendOpeningCommand(const QByteArray &command, int generation, int attempt)
{
    if (generation != m_generation || attempt >= 12)
        return;
    auto *watcher = new QFutureWatcher<bool>(this);
    connect(watcher, &QFutureWatcher<bool>::finished, this, [this, watcher, generation, attempt] {
        const bool sent = watcher->result();
        watcher->deleteLater();
        if (!sent && generation == m_generation)
            scheduleShowRetry(generation, attempt + 1);
    });
    const auto current = m_currentGeneration;
    watcher->setFuture(QtConcurrent::run(&m_worker, [command, generation, attempt, current] {
        if (current->load() != generation)
            return true;
        if (menuSendCommandToCurrent(command))
            return true;
        if (current->load() != generation)
            return true;
        if (attempt == 0) {
            const QString program = menuExecutablePath();
            if (!program.isEmpty())
                QProcess::startDetached(program, {QStringLiteral("--daemon")});
        }
        return false;
    }));
}

void MenuClient::sendSimpleCommand(const QByteArray &command, int generation)
{
    const auto current = m_currentGeneration;
    (void)QtConcurrent::run(&m_worker, [command, generation, current] {
        if (current->load() == generation)
            menuSendCommand(command);
    });
}

void MenuClient::scheduleShowRetry(int generation, int attempt)
{
    QTimer::singleShot(250, this, [this, generation, attempt] {
        sendOpeningCommand(QByteArrayLiteral("show"), generation, attempt);
    });
}
