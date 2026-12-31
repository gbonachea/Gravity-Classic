#include "appcontroller.h"

#include <QTimer>

AppController::AppController(const MenuConfig &config, QObject *parent)
    : QObject(parent)
    , m_config(config)
    , m_system(&m_apps, &m_mimeApps, this)
{
    connect(&m_apps, &AppModel::launchFailed, this, &AppController::errorOccurred);
    connect(&m_system, &SystemIntegration::errorOccurred, this, &AppController::errorOccurred);
    connect(&m_power, &PowerManager::actionFailed, this, &AppController::errorOccurred);
}

void AppController::setMenuVisible(bool visible)
{
    if (m_menuVisible == visible)
        return;
    m_menuVisible = visible;
    emit menuVisibleChanged();
}

void AppController::showMenu()
{
    if (m_menuVisible)
        return;
    m_system.refresh();
    m_power.refreshCapabilities();
    setMenuVisible(true);
    emit showRequested();
}

void AppController::hideMenu()
{
    if (!m_menuVisible)
        return;
    setMenuVisible(false);
    emit hideRequested();
}

void AppController::toggleMenu()
{
    if (m_menuVisible)
        hideMenu();
    else
        showMenu();
}

void AppController::quit()
{
    emit quitRequested();
}

void AppController::runAfterHide(const std::function<void()> &action)
{
    hideMenu();
    QTimer::singleShot(190, this, action);
}

void AppController::launchBrowser()
{
    runAfterHide([this]() { m_system.launchBrowser(); });
}

void AppController::launchMail()
{
    runAfterHide([this]() { m_system.launchMail(); });
}

void AppController::launchGallery()
{
    runAfterHide([this]() { m_system.launchGallery(); });
}

void AppController::launchMusic()
{
    runAfterHide([this]() { m_system.launchMusic(); });
}

void AppController::launchSettings()
{
    runAfterHide([this]() { m_system.launchSettings(); });
}

void AppController::launchHelp()
{
    runAfterHide([this]() { m_system.launchHelp(); });
}

void AppController::launchDocuments()
{
    runAfterHide([this]() { m_system.launchDocuments(); });
}

void AppController::launchComputer()
{
    runAfterHide([this]() { m_system.launchComputer(); });
}

void AppController::launchControlPanel()
{
    runAfterHide([this]() { m_system.launchControlPanel(); });
}

void AppController::launchNetwork()
{
    runAfterHide([this]() { m_system.launchNetwork(); });
}

void AppController::launchPrinters()
{
    runAfterHide([this]() { m_system.launchPrinters(); });
}

void AppController::launchTerminal()
{
    runAfterHide([this]() { m_system.launchTerminal(); });
}

void AppController::launchWindowManager()
{
    runAfterHide([this]() { m_system.launchWindowManager(); });
}

bool AppController::toggleFavorite(const QString &desktopId)
{
    return m_system.toggleFavorite(desktopId);
}

void AppController::launchDesktop(const QString &desktopId)
{
    runAfterHide([this, desktopId]() { m_apps.launch(desktopId); });
}

bool AppController::launchCommand(const QString &command, bool inTerminal)
{
    if (m_system.runCommand(command, inTerminal)) {
        hideMenu();
        return true;
    }
    return false;
}

void AppController::openPath(const QString &path)
{
    runAfterHide([this, path]() { m_system.openPath(path); });
}

void AppController::openUrl(const QString &url)
{
    runAfterHide([this, url]() { m_system.openUrl(url); });
}

void AppController::searchFiles(const QString &query)
{
    m_fileSearch.search(query);
}

void AppController::clearFileSearch()
{
    m_fileSearch.clear();
}

void AppController::refreshApplications()
{
    m_apps.rescan();
    m_system.refresh();
}
