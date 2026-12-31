#pragma once

#include "appmodel.h"
#include "filesearchmodel.h"
#include "mimeapps.h"
#include "powermanager.h"
#include "systemintegration.h"

#include <QObject>
#include <QString>

#include <functional>

struct MenuConfig {
    bool layerShellActive = false;
    bool forceWindowed = false;
    int panelHeight = 50;
    int marginLeft = 4;
    int marginBottom = 4;
    qreal scale = 1.0;
    qreal pixelsPerCm = 96.0 / 2.54;
    QString edge = QStringLiteral("bottom");
    int screenIndex = -1;

    // Valores explícitos de la línea de comandos: el menú los respeta al
    // releer la configuración del panel en cada apertura (diagnóstico).
    bool panelHeightFromCli = false;
    int panelHeightRaw = 50;
    bool edgeFromCli = false;
};

class AppController : public QObject
{
    Q_OBJECT
    Q_PROPERTY(QObject *apps READ apps CONSTANT)
    Q_PROPERTY(QObject *system READ system CONSTANT)
    Q_PROPERTY(QObject *power READ power CONSTANT)
    Q_PROPERTY(QObject *fileSearch READ fileSearch CONSTANT)
    Q_PROPERTY(bool menuVisible READ menuVisible NOTIFY menuVisibleChanged)
    Q_PROPERTY(qreal menuScale READ menuScale CONSTANT)
    Q_PROPERTY(qreal pixelsPerCm READ pixelsPerCm CONSTANT)
    Q_PROPERTY(int panelHeight READ panelHeight CONSTANT)
    Q_PROPERTY(int marginLeft READ marginLeft CONSTANT)
    Q_PROPERTY(int marginBottom READ marginBottom CONSTANT)
    Q_PROPERTY(QString edge READ edge CONSTANT)
    Q_PROPERTY(bool layerShellActive READ layerShellActive CONSTANT)
    Q_PROPERTY(bool windowed READ windowed CONSTANT)

public:
    explicit AppController(const MenuConfig &config, QObject *parent = nullptr);

    QObject *apps() { return &m_apps; }
    QObject *system() { return &m_system; }
    QObject *power() { return &m_power; }
    QObject *fileSearch() { return &m_fileSearch; }

    // Accesores tipados para la interfaz Qt Widgets.
    AppModel *appModel() { return &m_apps; }
    SystemIntegration *systemIntegration() { return &m_system; }
    PowerManager *powerManager() { return &m_power; }
    FileSearchModel *fileSearchModel() { return &m_fileSearch; }
    const MenuConfig &config() const { return m_config; }

    bool menuVisible() const { return m_menuVisible; }
    qreal menuScale() const { return m_config.scale; }
    qreal pixelsPerCm() const { return m_config.pixelsPerCm; }
    int panelHeight() const { return m_config.panelHeight; }
    int marginLeft() const { return m_config.marginLeft; }
    int marginBottom() const { return m_config.marginBottom; }
    QString edge() const { return m_config.edge; }
    bool layerShellActive() const { return m_config.layerShellActive; }
    bool windowed() const { return !m_config.layerShellActive; }

    Q_INVOKABLE void showMenu();
    Q_INVOKABLE void hideMenu();
    Q_INVOKABLE void toggleMenu();
    Q_INVOKABLE void quit();

    Q_INVOKABLE void launchBrowser();
    Q_INVOKABLE void launchMail();
    Q_INVOKABLE void launchGallery();
    Q_INVOKABLE void launchMusic();
    Q_INVOKABLE void launchSettings();
    Q_INVOKABLE void launchHelp();
    Q_INVOKABLE void launchDocuments();
    Q_INVOKABLE void launchComputer();
    Q_INVOKABLE void launchControlPanel();
    Q_INVOKABLE void launchNetwork();
    Q_INVOKABLE void launchPrinters();
    Q_INVOKABLE void launchTerminal();
    Q_INVOKABLE void launchWindowManager();
    Q_INVOKABLE bool toggleFavorite(const QString &desktopId);
    Q_INVOKABLE void launchDesktop(const QString &desktopId);
    Q_INVOKABLE bool launchCommand(const QString &command, bool inTerminal = false);
    Q_INVOKABLE void openPath(const QString &path);
    Q_INVOKABLE void openUrl(const QString &url);
    Q_INVOKABLE void searchFiles(const QString &query);
    Q_INVOKABLE void clearFileSearch();
    Q_INVOKABLE void refreshApplications();

signals:
    void menuVisibleChanged();
    void showRequested();
    void hideRequested();
    void quitRequested();
    void errorOccurred(const QString &message);

private:
    void setMenuVisible(bool visible);
    void runAfterHide(const std::function<void()> &action);

    MenuConfig m_config;
    MimeApps m_mimeApps;
    AppModel m_apps;
    SystemIntegration m_system;
    PowerManager m_power;
    FileSearchModel m_fileSearch;
    bool m_menuVisible = false;
};
