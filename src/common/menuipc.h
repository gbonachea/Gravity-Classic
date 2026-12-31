#pragma once

#include <QByteArray>
#include <QObject>
#include <QThreadPool>
#include <atomic>
#include <functional>
#include <memory>

/*!
 * Returns the per-user Unix socket name used to toggle the GravityMenu start
 * menu.
 */
QString menuSocketName();

/*!
 * Identificador de la compilación del menú. El panel lo usa para no seguir
 * hablando con un demonio antiguo que haya quedado en ejecución tras
 * actualizar el paquete: en ese caso lo cierra y arranca el binario nuevo.
 */
QString menuBuildStamp();

/*!
 * Ruta del ejecutable del menú que usaría este proceso (junto al binario o en
 * PATH), y huella del ejecutable que está sirviendo el socket ahora mismo.
 */
QString menuExecutablePath();
QString menuRuntimeBuildStamp();

/*!
 * Fija la huella del ejecutable cargado por este proceso. Debe llamarse al
 * arrancar el menú: después, si un paquete nuevo sustituye el archivo, la ruta
 * ya apunta al binario nuevo y no serviría para detectar el cambio.
 */
void menuCaptureRuntimeStamp();

/*!
 * Sends a raw command (toggle/show/hide/quit) to the running menu.
 * Returns false when no menu is listening on the socket.
 */
bool menuSendCommand(const QByteArray &command);

/*!
 * Como menuSendCommand, pero exige que el demonio sea de esta misma
 * compilación. Si es uno antiguo, le pide que se cierre y devuelve false para
 * que el llamador arranque el binario actualizado.
 */
bool menuSendCommandToCurrent(const QByteArray &command);

/*!
 * Client side, runs inside StellarPanel. If the menu is not running it is
 * spawned from the same installation directory (or PATH) and toggled after
 * a short delay.
 */
class MenuClient : public QObject
{
    Q_OBJECT

public:
    explicit MenuClient(QObject *parent = nullptr);

    Q_INVOKABLE void toggle();
    Q_INVOKABLE void showMenu();
    Q_INVOKABLE void hideMenu();
    Q_INVOKABLE void quitMenu();

    // Consulta si el menú de inicio está abierto. El panel la usa para no
    // ocultarse con la ocultación automática mientras el menú sigue visible.
    void queryMenuVisible(std::function<void(bool)> callback);

private:
    void sendOpeningCommand(const QByteArray &command, int generation, int attempt);
    void sendSimpleCommand(const QByteArray &command, int generation);
    void scheduleShowRetry(int generation, int attempt);

    QThreadPool m_worker;
    std::shared_ptr<std::atomic<int>> m_currentGeneration;
    int m_generation = 0;
};
