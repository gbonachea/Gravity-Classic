#include "powermanager.h"
#include "sessionlocker.h"

#include <QCoreApplication>
#include <QDBusConnection>
#include <QDBusConnectionInterface>
#include <QDBusInterface>
#include <QDBusPendingCall>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QProcess>
#include <QStandardPaths>

PowerManager::PowerManager(QObject *parent)
    : QObject(parent)
{
    refreshCapabilities();
}

bool PowerManager::canCall(const QString &method) const
{
    QDBusInterface iface(QStringLiteral("org.freedesktop.login1"),
                         QStringLiteral("/org/freedesktop/login1"),
                         QStringLiteral("org.freedesktop.login1.Manager"),
                         QDBusConnection::systemBus());
    if (!iface.isValid())
        return false;
    const QDBusMessage reply = iface.call(method);
    if (reply.type() == QDBusMessage::ErrorMessage)
        return false;
    const QString value = reply.arguments().value(0).toString().toLower();
    return value == QLatin1String("yes") || value == QLatin1String("challenge");
}

void PowerManager::refreshCapabilities()
{
    m_locker = sessionLockerProgram();
    const QDBusConnection bus = QDBusConnection::systemBus();
    const bool connected = bus.isConnected();
    m_available = connected
        && bus.interface()
        && bus.interface()->isServiceRegistered(QStringLiteral("org.freedesktop.login1"));

    if (m_available) {
        m_canPowerOff = canCall(QStringLiteral("CanPowerOff"));
        m_canReboot = canCall(QStringLiteral("CanReboot"));
        m_canSuspend = canCall(QStringLiteral("CanSuspend"));
        m_canLogout = !qEnvironmentVariable("XDG_SESSION_ID").isEmpty();
    } else {
        m_canPowerOff = m_canReboot = m_canSuspend = m_canLogout = false;
    }
    emit capabilitiesChanged();
}

void PowerManager::callManager(const QString &method, const QString &action, bool interactive)
{
    if (!m_available) {
        emit actionFailed(tr("El servicio de energía no está disponible."));
        return;
    }

    QDBusInterface iface(QStringLiteral("org.freedesktop.login1"),
                         QStringLiteral("/org/freedesktop/login1"),
                         QStringLiteral("org.freedesktop.login1.Manager"),
                         QDBusConnection::systemBus());
    if (!iface.isValid()) {
        emit actionFailed(tr("No se pudo contactar con el servicio de energía del sistema."));
        return;
    }

    QDBusPendingCall call = iface.asyncCall(method, interactive);
    auto *watcher = new QDBusPendingCallWatcher(call, this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [this, watcher, action](QDBusPendingCallWatcher *w) {
        const QDBusPendingReply<> reply = *w;
        if (reply.isError())
            emit actionFailed(tr("No se pudo %1: %2").arg(action, reply.error().message()));
        else
            emit actionStarted(action);
        watcher->deleteLater();
    });
}

void PowerManager::fallbackCommand(const QStringList &arguments, const QString &action)
{
    if (arguments.isEmpty()) {
        emit actionFailed(tr("No hay un mecanismo de energía disponible."));
        return;
    }
    const QString program = QStandardPaths::findExecutable(arguments.first());
    if (program.isEmpty()) {
        emit actionFailed(tr("No se encontró el comando «%1».").arg(arguments.first()));
        return;
    }
    QStringList args = arguments.mid(1);
    if (QProcess::startDetached(program, args)) {
        emit actionStarted(action);
    } else {
        emit actionFailed(tr("No se pudo ejecutar la acción «%1».").arg(action));
    }
}

void PowerManager::powerOff()
{
    callManager(QStringLiteral("PowerOff"), tr("apagar el equipo"), true);
}

void PowerManager::reboot()
{
    callManager(QStringLiteral("Reboot"), tr("reiniciar el equipo"), true);
}

void PowerManager::suspend()
{
    callManager(QStringLiteral("Suspend"), tr("suspender el equipo"), true);
}

void PowerManager::logout()
{
    const QString sessionId = qEnvironmentVariable("XDG_SESSION_ID");
    if (m_available && !sessionId.isEmpty()) {
        QDBusInterface iface(QStringLiteral("org.freedesktop.login1"),
                             QStringLiteral("/org/freedesktop/login1"),
                             QStringLiteral("org.freedesktop.login1.Manager"),
                             QDBusConnection::systemBus());
        QDBusPendingCall call = iface.asyncCall(QStringLiteral("TerminateSession"), sessionId);
        auto *watcher = new QDBusPendingCallWatcher(call, this);
        connect(watcher, &QDBusPendingCallWatcher::finished, this, [this, watcher](QDBusPendingCallWatcher *w) {
            const QDBusPendingReply<> reply = *w;
            if (reply.isError())
                emit actionFailed(tr("No se pudo cerrar la sesión: %1").arg(reply.error().message()));
            else
                emit actionStarted(tr("cerrar la sesión"));
            watcher->deleteLater();
        });
        return;
    }
    emit actionFailed(tr("No se ha identificado la sesión de logind."));
}

void PowerManager::lock()
{
    if (m_locker.isEmpty() || !QProcess::startDetached(m_locker, {}))
        emit actionFailed(tr("No se pudo iniciar el bloqueador de sesión."));
}
