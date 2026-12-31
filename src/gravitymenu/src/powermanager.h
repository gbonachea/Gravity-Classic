#pragma once

#include <QObject>
#include <QString>
#include <QStringList>

class PowerManager : public QObject
{
    Q_OBJECT
    Q_PROPERTY(bool canPowerOff READ canPowerOff NOTIFY capabilitiesChanged)
    Q_PROPERTY(bool canReboot READ canReboot NOTIFY capabilitiesChanged)
    Q_PROPERTY(bool canSuspend READ canSuspend NOTIFY capabilitiesChanged)
    Q_PROPERTY(bool canLogout READ canLogout NOTIFY capabilitiesChanged)
    Q_PROPERTY(bool available READ available NOTIFY capabilitiesChanged)

public:
    explicit PowerManager(QObject *parent = nullptr);

    bool canPowerOff() const { return m_canPowerOff; }
    bool canReboot() const { return m_canReboot; }
    bool canSuspend() const { return m_canSuspend; }
    bool canLogout() const { return m_canLogout; }
    bool canLock() const { return !m_locker.isEmpty(); }
    void lock();
    bool available() const { return m_available; }

    Q_INVOKABLE void refreshCapabilities();
    Q_INVOKABLE void powerOff();
    Q_INVOKABLE void reboot();
    Q_INVOKABLE void suspend();
    Q_INVOKABLE void logout();

signals:
    void capabilitiesChanged();
    void actionFailed(const QString &message);
    void actionStarted(const QString &action);

private:
    bool canCall(const QString &method) const;
    void callManager(const QString &method, const QString &action, bool interactive);
    void fallbackCommand(const QStringList &arguments, const QString &action);

    bool m_canPowerOff = false;
    bool m_canReboot = false;
    bool m_canSuspend = false;
    bool m_canLogout = true;
    bool m_available = false;
    QString m_locker;
};
