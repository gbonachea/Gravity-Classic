#pragma once

#include <QWidget>

class Clock;
class NotificationClient;
class SettingsController;
class StorageMonitor;
class SystemHealth;
class WeatherService;
class QScreen;
class QVBoxLayout;

/*!
 * Columna de widgets flotantes en Qt Widgets. Sustituye a la vista QML de
 * StellarWidgets conservando las tarjetas de reloj/clima, rendimiento, accesos
 * rápidos, foto, almacenamiento y estado del sistema.
 */
class WidgetsWindow final : public QWidget
{
    Q_OBJECT

public:
    explicit WidgetsWindow(SettingsController *settings, Clock *clock,
                           WeatherService *weather, StorageMonitor *storage,
                           SystemHealth *health, NotificationClient *notifications,
                           QScreen *screen, QWidget *parent = nullptr);

    void applySurface();
    void rebuild();

private:
    SettingsController *m_settings = nullptr;
    Clock *m_clock = nullptr;
    WeatherService *m_weather = nullptr;
    StorageMonitor *m_storage = nullptr;
    SystemHealth *m_health = nullptr;
    NotificationClient *m_notifications = nullptr;
    QScreen *m_screen = nullptr;
    QVBoxLayout *m_layout = nullptr;
};
