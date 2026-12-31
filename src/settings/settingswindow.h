#pragma once

#include <QMainWindow>

class DefaultAppsController;
class DevicesController;
class SettingsController;
class SystemManager;
class SystemStatus;

class SettingsWindow final : public QMainWindow
{
    Q_OBJECT

public:
    SettingsWindow(SettingsController *settings, SystemManager *system,
                   SystemStatus *status, DevicesController *devices,
                   DefaultAppsController *defaultApps, QWidget *parent = nullptr);

private:
    SettingsController *m_settings;
    SystemManager *m_system;
    SystemStatus *m_status;
    DevicesController *m_devices;
    DefaultAppsController *m_defaultApps;

    QWidget *createPanelPage();
    QWidget *createMenuPage();
    QWidget *createWidgetsPage();
    QWidget *createVolumePage();
    QWidget *createNetworkPage();
    QWidget *createPowerPage();
    QWidget *createDateTimePage();
    QWidget *createAppearancePage();
    QWidget *createDisplayPage();
    QWidget *createWorkspacesPage();
    QWidget *createNotificationsPage();
    QWidget *createDevicesPage();
    QWidget *createDefaultAppsPage();
    QWidget *createKeyboardPage();
    QWidget *createMousePage();
    QWidget *createTouchpadPage();
    QWidget *createSystemPage();
    void applyStyle();
};
