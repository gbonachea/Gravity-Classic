#include "classicconfig.h"
#include "systemintegration.h"

#include "appmodel.h"
#include "mimeapps.h"
#include "stellarsettings.h"

#include <QDateTime>
#include <QDesktopServices>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QFontDatabase>
#include <QGuiApplication>
#include <QIcon>
#include <QImage>
#include <QMimeDatabase>
#include <QPainter>
#include <QPainterPath>
#include <QPixmap>
#include <QProcess>
#include <QRegularExpression>
#include <QSettings>
#include <QStandardPaths>
#include <QUrl>

#include <pwd.h>
#include <unistd.h>

namespace {

QString cleanGecos(const QString &gecos)
{
    QString value = gecos;
    const qsizetype comma = value.indexOf(QLatin1Char(','));
    if (comma >= 0)
        value = value.left(comma);
    return value.trimmed();
}

QStringList runningProcessNames()
{
    QStringList names;
    const QDir proc(QStringLiteral("/proc"));
    const QStringList entries = proc.entryList(QDir::Dirs | QDir::NoDotAndDotDot);
    for (const QString &entry : entries) {
        bool isPid = false;
        entry.toInt(&isPid);
        if (!isPid)
            continue;

        QFile comm(proc.filePath(entry + QStringLiteral("/comm")));
        if (!comm.open(QIODevice::ReadOnly | QIODevice::Text))
            continue;
        const QString name = QString::fromLocal8Bit(comm.readAll()).trimmed();
        if (!name.isEmpty())
            names.append(name);
    }
    return names;
}

// Finds the window manager actually running in this session. Reading /proc is
// more reliable than XDG_CURRENT_DESKTOP, which can be inherited or stale.
QString detectWindowManager()
{
    if (qEnvironmentVariable("STELLAR_GRAVITY_COMPOSITOR") == QLatin1String("stellar-wim")
        || !qEnvironmentVariableIsEmpty("STELLAR_WIM_PID"))
        return QStringLiteral("stellar-wim");
    const QStringList processes = runningProcessNames();
    const auto running = [&processes](const QStringList &candidates) {
        for (const QString &candidate : candidates) {
            for (const QString &process : processes) {
                if (process.compare(candidate, Qt::CaseInsensitive) == 0)
                    return true;
            }
        }
        return false;
    };

    if (running({QStringLiteral("kwin_wayland"), QStringLiteral("kwin_wayland_wrapper"),
                 QStringLiteral("kwin_x11"), QStringLiteral("kwin")}))
        return QStringLiteral("kwin");
    if (running({QStringLiteral("gnome-shell"), QStringLiteral("mutter")}))
        return QStringLiteral("mutter");
    if (running({QStringLiteral("xfwm4")}))
        return QStringLiteral("xfwm4");
    if (running({QStringLiteral("marco")}))
        return QStringLiteral("marco");
    if (running({QStringLiteral("muffin"), QStringLiteral("cinnamon")}))
        return QStringLiteral("muffin");
    if (running({QStringLiteral("openbox")}))
        return QStringLiteral("openbox");
    if (running({QStringLiteral("sway")}))
        return QStringLiteral("sway");
    if (running({QStringLiteral("stellar-wim")}))
        return QStringLiteral("stellar-wim");
    if (running({QStringLiteral("labwc")}))
        return QStringLiteral("labwc");
    if (running({QStringLiteral("i3")}))
        return QStringLiteral("i3");
    if (running({QStringLiteral("bspwm")}))
        return QStringLiteral("bspwm");
    if (running({QStringLiteral("fluxbox")}))
        return QStringLiteral("fluxbox");
    if (running({QStringLiteral("icewm")}))
        return QStringLiteral("icewm");

    const QString desktop = (qEnvironmentVariable("XDG_CURRENT_DESKTOP") + QLatin1Char(':')
                             + qEnvironmentVariable("XDG_SESSION_DESKTOP") + QLatin1Char(':')
                             + qEnvironmentVariable("DESKTOP_SESSION")).toLower();
    if (desktop.contains(QLatin1String("kde")) || desktop.contains(QLatin1String("plasma")))
        return QStringLiteral("kwin");
    if (desktop.contains(QLatin1String("gnome")))
        return QStringLiteral("mutter");
    if (desktop.contains(QLatin1String("xfce")))
        return QStringLiteral("xfwm4");
    if (desktop.contains(QLatin1String("mate")))
        return QStringLiteral("marco");
    if (desktop.contains(QLatin1String("cinnamon")))
        return QStringLiteral("muffin");
    if (desktop.contains(QLatin1String("sway")))
        return QStringLiteral("sway");
    if (desktop.contains(QLatin1String("stellar-wim")))
        return QStringLiteral("stellar-wim");
    if (desktop.contains(QLatin1String("labwc")))
        return QStringLiteral("labwc");
    if (desktop.contains(QLatin1String("i3")))
        return QStringLiteral("i3");
    if (desktop.contains(QLatin1String("bspwm")))
        return QStringLiteral("bspwm");
    return {};
}

struct LaunchCandidate {
    QString program;
    QStringList arguments;
};

bool tryLaunch(const LaunchCandidate &candidate)
{
    QString program = candidate.program;
    if (!program.contains(QLatin1Char('/')))
        program = QStandardPaths::findExecutable(program);
    if (program.isEmpty() || !QFileInfo(program).isExecutable())
        return false;
    return QProcess::startDetached(program, candidate.arguments, QDir::homePath());
}

QString windowManagerConfigPath(const QString &wm)
{
    const QString home = QDir::homePath();
    const QString configHome = QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation);
    const QList<QPair<QString, QString>> candidates = {
        {QStringLiteral("sway"), home + QStringLiteral("/.config/sway/config")},
        {QStringLiteral("labwc"), configHome + QStringLiteral("/labwc/rc.xml")},
        {QStringLiteral("stellar-wim"), configHome + QStringLiteral("/stellar-wim/rc.xml")},
        {QStringLiteral("i3"), home + QStringLiteral("/.config/i3/config")},
        {QStringLiteral("bspwm"), home + QStringLiteral("/.config/bspwm/bspwmrc")},
        {QStringLiteral("fluxbox"), home + QStringLiteral("/.fluxbox/init")},
        {QStringLiteral("icewm"), home + QStringLiteral("/.icewm/preferences")}
    };
    for (const auto &candidate : candidates) {
        if (candidate.first == wm && QFileInfo::exists(candidate.second))
            return candidate.second;
    }
    return {};
}

// Renders any user photo into a square PNG with a circular alpha mask.
// Doing this once in C++ keeps the avatar round with every scene-graph backend
// (OpenGL, Vulkan and software) without depending on shader effects.
QString circularAvatar(const QString &path)
{
    if (path.isEmpty() || path.startsWith(QLatin1String("qrc:")))
        return path;

    const QFileInfo info(path);
    if (!info.exists() || !info.isFile())
        return path;

    QImage source(path);
    if (source.isNull())
        return path;

    constexpr int size = 256;
    QImage scaled = source.scaled(size, size, Qt::KeepAspectRatioByExpanding,
                                  Qt::SmoothTransformation);
    const int x = (scaled.width() - size) / 2;
    const int y = (scaled.height() - size) / 2;
    scaled = scaled.copy(x, y, size, size);

    QImage masked(size, size, QImage::Format_ARGB32_Premultiplied);
    masked.fill(Qt::transparent);
    QPainter painter(&masked);
    painter.setRenderHint(QPainter::Antialiasing, true);
    QPainterPath clip;
    clip.addEllipse(0, 0, size, size);
    painter.setClipPath(clip);
    painter.drawImage(0, 0, scaled);
    painter.end();

    QString cacheDir = QStandardPaths::writableLocation(QStandardPaths::CacheLocation);
    if (cacheDir.isEmpty())
        cacheDir = QDir::tempPath() + QStringLiteral("/gravitymenu");
    cacheDir += QStringLiteral("/avatars");
    if (!QDir().mkpath(cacheDir))
        return path;

    const QString cachePath = cacheDir + QStringLiteral("/avatar.png");
    if (!masked.save(cachePath, "PNG"))
        return path;
    return QUrl::fromLocalFile(cachePath).toString();
}

} // namespace

SystemIntegration::SystemIntegration(AppModel *apps, MimeApps *mimeApps, QObject *parent)
    : QObject(parent)
    , m_apps(apps)
    , m_mimeApps(mimeApps)
{
    m_desktopEnvironment = qEnvironmentVariable("XDG_CURRENT_DESKTOP");
    if (m_desktopEnvironment.isEmpty())
        m_desktopEnvironment = qEnvironmentVariable("DESKTOP_SESSION");
    m_sessionType = QGuiApplication::platformName();

    const QStringList families = QFontDatabase::families();
    const QStringList candidates = {
        QStringLiteral("Tahoma"),
        QStringLiteral("Wine Tahoma"),
        QStringLiteral("DejaVu Sans"),
        QStringLiteral("Liberation Sans"),
        QStringLiteral("Noto Sans"),
        QStringLiteral("Arial")
    };
    for (const QString &candidate : candidates) {
        if (families.contains(candidate, Qt::CaseInsensitive)) {
            m_fontFamily = candidate;
            break;
        }
    }
    if (m_fontFamily.isEmpty())
        m_fontFamily = QGuiApplication::font().family();

    // Make sure the system icon theme is usable even when the platform theme
    // does not publish the usual search paths (common in minimal Wayland
    // sessions and offscreen tests).
    QStringList iconPaths = QIcon::themeSearchPaths();
    const QStringList extraIconPaths = {
        QStringLiteral("/usr/share/icons"),
        QStringLiteral("/usr/local/share/icons"),
        QDir::homePath() + QStringLiteral("/.local/share/icons"),
        QDir::homePath() + QStringLiteral("/.icons")
    };
    for (const QString &path : extraIconPaths) {
        if (QFileInfo(path).isDir() && !iconPaths.contains(path))
            iconPaths.append(path);
    }
    QIcon::setThemeSearchPaths(iconPaths);
    if (QIcon::themeName().isEmpty()) {
        const QStringList themes = {
            QStringLiteral("breeze"),
            QStringLiteral("Adwaita"),
            QStringLiteral("Yaru"),
            QStringLiteral("Papirus"),
            QStringLiteral("hicolor")
        };
        for (const QString &theme : themes) {
            if (QFileInfo(QStringLiteral("/usr/share/icons/") + theme).isDir()) {
                QIcon::setThemeName(theme);
                break;
            }
        }
    }

    loadUserInfo();
    loadRecentCommands();
    connect(m_apps, &AppModel::appsChanged, this, &SystemIntegration::loadFavorites);
    refresh();
}

void SystemIntegration::loadUserInfo()
{
    uid_t uid = getuid();
    struct passwd pwd;
    struct passwd *result = nullptr;
    char buffer[4096];
    if (getpwuid_r(uid, &pwd, buffer, sizeof(buffer), &result) == 0 && result) {
        m_userName = QString::fromLocal8Bit(result->pw_name);
        m_fullName = cleanGecos(QString::fromLocal8Bit(result->pw_gecos));
    }
    if (m_userName.isEmpty())
        m_userName = qEnvironmentVariable("USER");
    if (m_fullName.isEmpty())
        m_fullName = m_userName;
    m_hostName = QSysInfo::machineHostName();

    const QString home = QDir::homePath();
    const QStringList avatarCandidates = {
        home + QStringLiteral("/.face"),
        home + QStringLiteral("/.face.icon"),
        QStringLiteral("/var/lib/AccountsService/icons/") + m_userName,
        home + QStringLiteral("/.local/share/AccountsService/icons/") + m_userName,
        home + QStringLiteral("/.config/AccountsService/icons/") + m_userName
    };
    m_avatarSource = QStringLiteral("qrc:/resources/icons/avatar.svg");
    for (const QString &candidate : avatarCandidates) {
        const QFileInfo info(candidate);
        if (info.exists() && info.isFile() && info.size() > 0) {
            m_avatarSource = circularAvatar(candidate);
            break;
        }
    }
    emit userInfoChanged();
}

SystemIntegration::ResolvedApp SystemIntegration::resolveExecutable(const QString &executable,
                                                                     const QString &friendlyName) const
{
    ResolvedApp result;
    const QString path = QStandardPaths::findExecutable(executable);
    if (path.isEmpty()) {
        result.name = friendlyName;
        return result;
    }

    const QString desktopId = m_apps->desktopIdForExecutable(executable);
    if (!desktopId.isEmpty() && m_apps->hasDesktop(desktopId)) {
        const QVariantMap info = m_apps->entryInfo(desktopId);
        result.desktopId = desktopId;
        result.name = info.value(QStringLiteral("name")).toString();
        result.icon = info.value(QStringLiteral("icon")).toString();
        return result;
    }

    result.name = friendlyName;
    result.executable = path;
    return result;
}

SystemIntegration::ResolvedApp SystemIntegration::resolve(const QStringList &mimeTypes,
                                                           const QStringList &knownExecutables,
                                                           const QStringList &knownDesktopIds,
                                                           const QStringList &rawCategories,
                                                           const QString &friendlyName) const
{
    for (const QString &mimeType : mimeTypes) {
        const QStringList candidates = m_mimeApps->candidateDesktops(mimeType);
        for (const QString &desktopId : candidates) {
            if (!m_apps->hasDesktop(desktopId))
                continue;
            const QVariantMap info = m_apps->entryInfo(desktopId);
            ResolvedApp result;
            result.desktopId = desktopId;
            result.name = info.value(QStringLiteral("name")).toString();
            result.icon = info.value(QStringLiteral("icon")).toString();
            return result;
        }
    }

    for (const QString &desktopId : knownDesktopIds) {
        if (!m_apps->hasDesktop(desktopId))
            continue;
        const QVariantMap info = m_apps->entryInfo(desktopId);
        ResolvedApp result;
        result.desktopId = desktopId;
        result.name = info.value(QStringLiteral("name")).toString();
        result.icon = info.value(QStringLiteral("icon")).toString();
        return result;
    }

    for (const QString &executable : knownExecutables) {
        ResolvedApp result = resolveExecutable(executable, friendlyName);
        if (result.isValid())
            return result;
    }

    for (const QString &category : rawCategories) {
        const QVariantList apps = m_apps->appsWithCategory(category);
        if (!apps.isEmpty()) {
            const QVariantMap info = apps.first().toMap();
            ResolvedApp result;
            result.desktopId = info.value(QStringLiteral("desktopId")).toString();
            result.name = info.value(QStringLiteral("name")).toString();
            result.icon = info.value(QStringLiteral("icon")).toString();
            return result;
        }
    }

    ResolvedApp result;
    result.name = friendlyName;
    return result;
}

void SystemIntegration::refresh()
{
    m_mimeApps->reload();

    m_browser = resolve(
        {QStringLiteral("x-scheme-handler/https"), QStringLiteral("x-scheme-handler/http"),
         QStringLiteral("text/html")},
        {QStringLiteral("firefox"), QStringLiteral("firefox-esr"), QStringLiteral("librewolf"),
         QStringLiteral("chromium"), QStringLiteral("chromium-browser"), QStringLiteral("google-chrome"),
         QStringLiteral("brave-browser"), QStringLiteral("microsoft-edge"), QStringLiteral("vivaldi"),
         QStringLiteral("opera"), QStringLiteral("epiphany"), QStringLiteral("falkon"),
         QStringLiteral("qutebrowser"), QStringLiteral("midori")},
        {QStringLiteral("firefox.desktop"), QStringLiteral("chromium.desktop"),
         QStringLiteral("brave-browser.desktop"), QStringLiteral("google-chrome.desktop")},
        {QStringLiteral("WebBrowser")},
        tr("Navegador"));

    m_mail = resolve(
        {QStringLiteral("x-scheme-handler/mailto"), QStringLiteral("message/rfc822")},
        {QStringLiteral("thunderbird"), QStringLiteral("betterbird"), QStringLiteral("evolution"),
         QStringLiteral("kmail"), QStringLiteral("geary"), QStringLiteral("claws-mail"),
         QStringLiteral("mailspring")},
        {QStringLiteral("thunderbird.desktop"), QStringLiteral("org.gnome.Evolution.desktop"),
         QStringLiteral("org.kde.kmail2.desktop")},
        {QStringLiteral("Email")},
        tr("Correo"));

    m_gallery = resolve(
        {QStringLiteral("image/jpeg"), QStringLiteral("image/png"), QStringLiteral("image/webp"),
         QStringLiteral("image/gif")},
        {QStringLiteral("gwenview"), QStringLiteral("eog"), QStringLiteral("loupe"),
         QStringLiteral("shotwell"), QStringLiteral("ristretto"), QStringLiteral("geeqie"),
         QStringLiteral("gthumb"), QStringLiteral("digikam"), QStringLiteral("nomacs"),
         QStringLiteral("xviewer"), QStringLiteral("imv"), QStringLiteral("feh")},
        {QStringLiteral("org.gnome.Loupe.desktop"), QStringLiteral("org.kde.gwenview.desktop"),
         QStringLiteral("eog.desktop")},
        {QStringLiteral("Viewer")},
        tr("Visor de imágenes"));

    m_music = resolve(
        {QStringLiteral("audio/mpeg"), QStringLiteral("audio/flac"), QStringLiteral("audio/x-wav"),
         QStringLiteral("audio/ogg"), QStringLiteral("audio/mp4")},
        {QStringLiteral("elisa"), QStringLiteral("amarok"), QStringLiteral("rhythmbox"),
         QStringLiteral("spotify"), QStringLiteral("vlc"), QStringLiteral("clementine"),
         QStringLiteral("strawberry"), QStringLiteral("audacious"), QStringLiteral("lollypop"),
         QStringLiteral("banshee"), QStringLiteral("mpv"), QStringLiteral("celluloid"),
         QStringLiteral("haruna")},
        {QStringLiteral("org.kde.elisa.desktop"), QStringLiteral("vlc.desktop"),
         QStringLiteral("rhythmbox.desktop")},
        {QStringLiteral("Audio"), QStringLiteral("Player")},
        tr("Reproductor de música"));

    m_settings = resolve(
        {},
        {QStringLiteral("systemsettings"), QStringLiteral("gnome-control-center"),
         QStringLiteral("xfce4-settings-manager"), QStringLiteral("mate-control-center"),
         QStringLiteral("cinnamon-settings"), QStringLiteral("lxqt-config"),
         QStringLiteral("cosmic-settings"), QStringLiteral("budgie-control-center"),
         QStringLiteral("deepin-control-center")},
        {QStringLiteral("systemsettings.desktop"), QStringLiteral("gnome-control-center.desktop"),
         QStringLiteral("xfce4-settings-manager.desktop"), QStringLiteral("cinnamon-settings.desktop")},
        {QStringLiteral("Settings")},
        tr("Configuración"));

    m_help = resolve(
        {},
        {QStringLiteral("yelp"), QStringLiteral("khelpcenter"), QStringLiteral("gnome-help"),
         QStringLiteral("xfce4-help"), QStringLiteral("help")},
        {QStringLiteral("yelp.desktop"), QStringLiteral("org.gnome.Yelp.desktop"),
         QStringLiteral("khelpcenter.desktop"), QStringLiteral("org.kde.khelpcenter.desktop")},
        {QStringLiteral("Documentation"), QStringLiteral("Help")},
        tr("Ayuda y soporte"));

    m_fileManager = resolve(
        {QStringLiteral("inode/directory")},
        {QStringLiteral("dolphin"), QStringLiteral("nautilus"), QStringLiteral("nemo"),
         QStringLiteral("thunar"), QStringLiteral("pcmanfm-qt"), QStringLiteral("pcmanfm"),
         QStringLiteral("caja"), QStringLiteral("krusader"), QStringLiteral("doublecmd"),
         QStringLiteral("spacefm")},
        {QStringLiteral("org.kde.dolphin.desktop"), QStringLiteral("org.gnome.Nautilus.desktop"),
         QStringLiteral("thunar.desktop")},
        {QStringLiteral("FileManager")},
        tr("Gestor de archivos"));

    m_network = resolve(
        {},
        {QStringLiteral("nm-connection-editor"), QStringLiteral("systemsettings"),
         QStringLiteral("gnome-control-center"), QStringLiteral("xfce4-settings-manager"),
         QStringLiteral("connman-gtk")},
        {},
        {QStringLiteral("Network")},
        tr("Configuración de red"));

    m_printers = resolve(
        {},
        {QStringLiteral("system-config-printer"), QStringLiteral("systemsettings"),
         QStringLiteral("gnome-control-center")},
        {},
        {},
        tr("Impresoras"));

    emit applicationsChanged();
    loadFavorites();
}

bool SystemIntegration::launchDirect(const QString &executable, const QStringList &arguments, bool terminal)
{
    if (executable.isEmpty()) {
        emit errorOccurred(tr("No hay una aplicación disponible para esta acción."));
        return false;
    }
    if (terminal) {
        if (!runInTerminal(executable, arguments)) {
            emit errorOccurred(tr("No se pudo abrir una terminal."));
            return false;
        }
        return true;
    }
    QString program = executable;
    if (!program.contains(QLatin1Char('/')))
        program = QStandardPaths::findExecutable(program);
    if (program.isEmpty() || !QFileInfo(program).isExecutable()) {
        emit errorOccurred(tr("No se encontró el ejecutable «%1».").arg(executable));
        return false;
    }
    if (!QProcess::startDetached(program, arguments, QDir::homePath())) {
        emit errorOccurred(tr("No se pudo iniciar «%1».").arg(executable));
        return false;
    }
    return true;
}

void SystemIntegration::launch(const ResolvedApp &app, const QStringList &arguments)
{
    if (!app.desktopId.isEmpty()) {
        m_apps->launchWithArgs(app.desktopId, arguments);
        return;
    }
    if (!app.executable.isEmpty()) {
        QStringList allArgs = app.fixedArgs;
        allArgs.append(arguments);
        launchDirect(app.executable, allArgs, app.terminal);
        return;
    }
    emit errorOccurred(tr("No se encontró una aplicación para «%1».").arg(app.name));
}

QString SystemIntegration::findTerminal(QStringList *prefix) const
{
    const QStringList candidates = {
        QStringLiteral("x-terminal-emulator"), QStringLiteral("kgx"),
        QStringLiteral("gnome-terminal"), QStringLiteral("konsole"),
        QStringLiteral("xfce4-terminal"), QStringLiteral("mate-terminal"),
        QStringLiteral("lxterminal"), QStringLiteral("qterminal"),
        QStringLiteral("alacritty"), QStringLiteral("kitty"), QStringLiteral("foot"),
        QStringLiteral("wezterm"), QStringLiteral("terminator"), QStringLiteral("tilix"),
        QStringLiteral("xterm")
    };
    for (const QString &candidate : candidates) {
        const QString path = QStandardPaths::findExecutable(candidate);
        if (path.isEmpty())
            continue;
        if (prefix) {
            prefix->clear();
            if (candidate == QLatin1String("gnome-terminal") || candidate == QLatin1String("kgx"))
                *prefix << QStringLiteral("--");
            else if (candidate == QLatin1String("wezterm"))
                *prefix << QStringLiteral("start") << QStringLiteral("--");
            else if (candidate == QLatin1String("xfce4-terminal")
                     || candidate == QLatin1String("mate-terminal"))
                *prefix << QStringLiteral("-x");
            else if (candidate != QLatin1String("kitty") && candidate != QLatin1String("foot"))
                *prefix << QStringLiteral("-e");
        }
        return path;
    }
    return {};
}

bool SystemIntegration::runInTerminal(const QString &executable, const QStringList &arguments)
{
    QStringList prefix;
    const QString terminal = findTerminal(&prefix);
    if (terminal.isEmpty())
        return false;
    QStringList allArgs = prefix;
    allArgs << executable << arguments;
    return QProcess::startDetached(terminal, allArgs, QDir::homePath());
}

void SystemIntegration::launchBrowser()
{
    launch(m_browser);
}

void SystemIntegration::launchMail()
{
    launch(m_mail);
}

void SystemIntegration::launchGallery()
{
    launch(m_gallery);
}

void SystemIntegration::launchMusic()
{
    launch(m_music);
}

void SystemIntegration::launchSettings()
{
    // La configuración del escritorio abre el Centro de configuración de
    // Stellar cuando está disponible.
    launchControlPanel();
}

void SystemIntegration::launchHelp()
{
    if (m_help.isValid()) {
        launch(m_help);
        return;
    }
    openPath(QStringLiteral("/usr/share/doc"));
}

void SystemIntegration::launchDocuments()
{
    QString path = QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation);
    if (path.isEmpty() || !QFileInfo(path).isDir())
        path = QDir::homePath();
    if (m_fileManager.isValid()) {
        launch(m_fileManager, {path});
    } else {
        QDesktopServices::openUrl(QUrl::fromLocalFile(path));
    }
}

void SystemIntegration::launchComputer()
{
    if (m_fileManager.isValid()) {
        launch(m_fileManager, {QDir::homePath()});
    } else {
        QDesktopServices::openUrl(QUrl::fromLocalFile(QDir::homePath()));
    }
}

void SystemIntegration::launchControlPanel()
{
    // El Centro de configuración de Stellar tiene prioridad sobre las
    // herramientas del escritorio anfitrión (systemsettings, etc.).
    ResolvedApp app = resolveExecutable(QStringLiteral("gravity-classic-settings"),
                                        tr("Centro de configuración"));
    if (app.isValid()) {
        launch(app);
        return;
    }
    launch(m_settings);
}

void SystemIntegration::launchNetwork()
{
    ResolvedApp app = resolveExecutable(QStringLiteral("nm-connection-editor"), tr("Configuración de red"));
    if (app.isValid()) {
        launch(app);
        return;
    }
    app = resolveExecutable(QStringLiteral("systemsettings"), tr("Configuración de red"));
    if (app.isValid()) {
        app.fixedArgs = {QStringLiteral("kcm_networkmanagement")};
        launch(app);
        return;
    }
    app = resolveExecutable(QStringLiteral("gnome-control-center"), tr("Configuración de red"));
    if (app.isValid()) {
        app.fixedArgs = {QStringLiteral("network")};
        launch(app);
        return;
    }
    if (m_settings.isValid()) {
        launch(m_settings);
        return;
    }
    emit errorOccurred(tr("No se encontró una aplicación de configuración de red."));
}

void SystemIntegration::launchPrinters()
{
    ResolvedApp app = resolveExecutable(QStringLiteral("system-config-printer"), tr("Impresoras"));
    if (app.isValid()) {
        launch(app);
        return;
    }
    app = resolveExecutable(QStringLiteral("systemsettings"), tr("Impresoras"));
    if (app.isValid()) {
        app.fixedArgs = {QStringLiteral("kcm_printer_manager")};
        launch(app);
        return;
    }
    app = resolveExecutable(QStringLiteral("gnome-control-center"), tr("Impresoras"));
    if (app.isValid()) {
        app.fixedArgs = {QStringLiteral("printers")};
        launch(app);
        return;
    }
    openUrl(QStringLiteral("http://localhost:631"));
}

void SystemIntegration::launchTerminal()
{
    QStringList prefix;
    const QString terminal = findTerminal(&prefix);
    if (terminal.isEmpty()) {
        emit errorOccurred(tr("No se encontró una terminal compatible."));
        return;
    }
    QString shell = qEnvironmentVariable("SHELL");
    if (shell.isEmpty() || !QFileInfo(shell).isExecutable())
        shell = QStringLiteral("/bin/sh");
    QStringList args = prefix;
    args << shell;
    if (!QProcess::startDetached(terminal, args, QDir::homePath()))
        emit errorOccurred(tr("No se pudo abrir la terminal."));
}

void SystemIntegration::launchWindowManager()
{
    const QString wm = detectWindowManager();

    QList<LaunchCandidate> candidates;
    if (wm == QLatin1String("kwin")) {
        candidates = {
            {QStringLiteral("systemsettings"), {QStringLiteral("kcm_kwinoptions")}},
            {QStringLiteral("kcmshell6"), {QStringLiteral("kcm_kwinoptions")}},
            {QStringLiteral("kcmshell5"), {QStringLiteral("kcm_kwinoptions")}},
            {QStringLiteral("systemsettings"), {QStringLiteral("kcm_kwindecoration")}},
            {QStringLiteral("kcmshell6"), {QStringLiteral("kcm_kwindecoration")}}
        };
    } else if (wm == QLatin1String("mutter")) {
        candidates = {
            {QStringLiteral("gnome-tweaks"), {}},
            {QStringLiteral("gnome-control-center"), {}}
        };
    } else if (wm == QLatin1String("xfwm4")) {
        candidates = {
            {QStringLiteral("xfwm4-settings"), {}},
            {QStringLiteral("xfce4-settings-manager"), {}}
        };
    } else if (wm == QLatin1String("marco")) {
        candidates = {
            {QStringLiteral("mate-window-properties"), {}},
            {QStringLiteral("mate-control-center"), {}}
        };
    } else if (wm == QLatin1String("muffin")) {
        candidates = {
            {QStringLiteral("cinnamon-settings"), {QStringLiteral("windows")}}
        };
    } else if (wm == QLatin1String("openbox")) {
        candidates = {
            {QStringLiteral("obconf"), {}},
            {QStringLiteral("obconf-qt"), {}}
        };
    } else if (wm == QLatin1String("icewm")) {
        candidates = {
            {QStringLiteral("icewm-setup"), {}}
        };
    }

    for (const LaunchCandidate &candidate : candidates) {
        if (tryLaunch(candidate))
            return;
    }

    // Tiling and minimalist window managers usually have no settings GUI, so
    // open their configuration file with the system's default editor.
    const QString configPath = windowManagerConfigPath(wm);
    if (!configPath.isEmpty()) {
        if (QDesktopServices::openUrl(QUrl::fromLocalFile(configPath)))
            return;
    }

    static const QStringList windowManagerIds = {
        QStringLiteral("kcm_kwinoptions.desktop"),
        QStringLiteral("kcm_kwinrules.desktop"),
        QStringLiteral("kcm_kwindecoration.desktop"),
        QStringLiteral("kcm_kwin_effects.desktop"),
        QStringLiteral("gnome-tweaks.desktop"),
        QStringLiteral("org.gnome.tweaks.desktop"),
        QStringLiteral("xfwm4-settings.desktop"),
        QStringLiteral("mate-window-properties.desktop"),
        QStringLiteral("openbox-obconf.desktop")
    };
    for (const QString &desktopId : windowManagerIds) {
        if (m_apps->hasDesktop(desktopId)) {
            m_apps->launch(desktopId);
            return;
        }
    }
    if (m_settings.isValid()) {
        launch(m_settings);
        return;
    }
    emit errorOccurred(tr("No se encontró una aplicación para configurar el gestor de ventanas."));
}

bool SystemIntegration::toggleFavorite(const QString &desktopId)
{
    if (desktopId.isEmpty() || !m_apps->hasDesktop(desktopId))
        return false;

    // Favoritos compartidos con el Centro de configuración de Stellar.
    QSettings settings = GravityClassic::settings();
    GravityClassic::importOriginalPreferencesOnce();
    QStringList configured;
    if (settings.contains(QStringLiteral("menuFavorites"))) {
        configured = settings.value(QStringLiteral("menuFavorites")).toStringList();
    } else {
        // Turn the automatically detected favorites into an explicit list so
        // the user's first change does not discard the defaults.
        for (const QVariant &value : m_favorites) {
            const QString id = value.toMap().value(QStringLiteral("desktopId")).toString();
            if (!id.isEmpty() && !configured.contains(id))
                configured.append(id);
        }
    }

    const bool added = !configured.contains(desktopId);
    if (added)
        configured.append(desktopId);
    else
        configured.removeAll(desktopId);

    settings.setValue(QStringLiteral("menuFavorites"), configured);
    loadFavorites();
    return added;
}

QString SystemIntegration::resolveThemedIcon(const QString &iconName) const
{
    if (iconName.isEmpty())
        return {};

    if (iconName.startsWith(QLatin1String("qrc:"))
        || iconName.startsWith(QLatin1String("file:"))
        || iconName.startsWith(QLatin1String("image:"))) {
        return iconName;
    }
    if (iconName.startsWith(QLatin1Char('/'))) {
        const QFileInfo info(iconName);
        return info.exists() ? QUrl::fromLocalFile(iconName).toString() : QString();
    }
    if (iconName.contains(QLatin1Char('/')) && QFileInfo::exists(iconName))
        return QUrl::fromLocalFile(QFileInfo(iconName).absoluteFilePath()).toString();

    const QIcon icon = QIcon::fromTheme(iconName);
    if (icon.isNull())
        return {};

    const QString themePath = icon.name();
    if (!themePath.isEmpty() && QFileInfo(themePath).isFile())
        return QUrl::fromLocalFile(themePath).toString();

    // Some icon themes only expose in-memory pixmaps. Cache one as PNG so QML can load it.
    const QPixmap pixmap = icon.pixmap(64, 64);
    if (pixmap.isNull())
        return {};

    QString cacheDir = QStandardPaths::writableLocation(QStandardPaths::CacheLocation);
    if (cacheDir.isEmpty())
        cacheDir = QDir::tempPath() + QStringLiteral("/gravity-classic-menu-icons");
    QDir().mkpath(cacheDir);
    QString safeName = iconName;
    safeName.replace(QRegularExpression(QStringLiteral("[^A-Za-z0-9_.-]")), QStringLiteral("_"));
    const QString cachePath = cacheDir + QLatin1Char('/') + safeName + QStringLiteral("-64.png");
    if (!QFileInfo::exists(cachePath)) {
        if (!pixmap.save(cachePath, "PNG"))
            return {};
    }
    return QUrl::fromLocalFile(cachePath).toString();
}

QString SystemIntegration::iconSource(const QString &iconName) const
{
    const QString resolved = resolveThemedIcon(iconName);
    return resolved.isEmpty() ? QStringLiteral("qrc:/resources/icons/app.svg") : resolved;
}

QString SystemIntegration::themedIcon(const QStringList &names, const QString &fallback) const
{
    for (const QString &name : names) {
        const QString resolved = resolveThemedIcon(name);
        if (!resolved.isEmpty())
            return resolved;
    }
    if (!fallback.isEmpty())
        return fallback;
    return QStringLiteral("qrc:/resources/icons/app.svg");
}

void SystemIntegration::openPath(const QString &path)
{
    const QString expanded = expandHome(path);
    const QFileInfo info(expanded);
    if (!info.exists()) {
        emit errorOccurred(tr("La ruta «%1» no existe.").arg(expanded));
        return;
    }

    if (info.isDir()) {
        if (m_fileManager.isValid())
            launch(m_fileManager, {info.absoluteFilePath()});
        else
            QDesktopServices::openUrl(QUrl::fromLocalFile(info.absoluteFilePath()));
        return;
    }

    QMimeDatabase database;
    const QMimeType mime = database.mimeTypeForFile(info);
    const QStringList candidates = m_mimeApps->candidateDesktops(mime.name());
    for (const QString &desktopId : candidates) {
        if (m_apps->hasDesktop(desktopId)) {
            m_apps->launchWithArgs(desktopId, {info.absoluteFilePath()});
            return;
        }
    }
    if (!QDesktopServices::openUrl(QUrl::fromLocalFile(info.absoluteFilePath())))
        emit errorOccurred(tr("No se pudo abrir «%1».").arg(info.fileName()));
}

void SystemIntegration::openUrl(const QString &urlString)
{
    const QUrl url(urlString);
    if (!url.isValid()) {
        emit errorOccurred(tr("La dirección «%1» no es válida.").arg(urlString));
        return;
    }
    if (url.isLocalFile()) {
        openPath(url.toLocalFile());
        return;
    }
    if (url.scheme().isEmpty()) {
        openPath(urlString);
        return;
    }

    const QString mime = QStringLiteral("x-scheme-handler/") + url.scheme();
    const QStringList candidates = m_mimeApps->candidateDesktops(mime);
    for (const QString &desktopId : candidates) {
        if (m_apps->hasDesktop(desktopId)) {
            m_apps->launchWithArgs(desktopId, {url.toString()});
            return;
        }
    }
    if (!QDesktopServices::openUrl(url))
        emit errorOccurred(tr("No se pudo abrir «%1».").arg(urlString));
}

QStringList SystemIntegration::tokenizeCommand(const QString &command, QString *error)
{
    QStringList tokens;
    QString current;
    bool inSingleQuotes = false;
    bool inDoubleQuotes = false;
    bool escaped = false;
    bool started = false;

    for (qsizetype i = 0; i < command.size(); ++i) {
        const QChar c = command.at(i);
        if (escaped) {
            current.append(c);
            started = true;
            escaped = false;
            continue;
        }
        if (c == QLatin1Char('\\') && !inSingleQuotes) {
            escaped = true;
            continue;
        }
        if (c == QLatin1Char('\'') && !inDoubleQuotes) {
            inSingleQuotes = !inSingleQuotes;
            started = true;
            continue;
        }
        if (c == QLatin1Char('"') && !inSingleQuotes) {
            inDoubleQuotes = !inDoubleQuotes;
            started = true;
            continue;
        }
        if (c.isSpace() && !inSingleQuotes && !inDoubleQuotes) {
            if (started) {
                tokens.append(current);
                current.clear();
                started = false;
            }
            continue;
        }
        current.append(c);
        started = true;
    }
    if (inSingleQuotes || inDoubleQuotes) {
        if (error)
            *error = tr("La comilla no está cerrada.");
        return {};
    }
    if (escaped)
        current.append(QLatin1Char('\\'));
    if (started)
        tokens.append(current);
    return tokens;
}

bool SystemIntegration::containsShellSyntax(const QString &command)
{
    bool inSingleQuotes = false;
    bool inDoubleQuotes = false;
    bool escaped = false;
    static const QString forbidden = QStringLiteral("|&;<>$`(){}[]*?#");
    for (qsizetype i = 0; i < command.size(); ++i) {
        const QChar c = command.at(i);
        if (escaped) {
            escaped = false;
            continue;
        }
        if (c == QLatin1Char('\\') && !inSingleQuotes) {
            escaped = true;
            continue;
        }
        if (c == QLatin1Char('\'') && !inDoubleQuotes) {
            inSingleQuotes = !inSingleQuotes;
            continue;
        }
        if (c == QLatin1Char('"') && !inSingleQuotes) {
            inDoubleQuotes = !inDoubleQuotes;
            continue;
        }
        if (inSingleQuotes || inDoubleQuotes)
            continue;
        if (forbidden.contains(c))
            return true;
    }
    return false;
}

QString SystemIntegration::expandHome(const QString &path)
{
    if (path == QLatin1String("~"))
        return QDir::homePath();
    if (path.startsWith(QLatin1String("~/")))
        return QDir::homePath() + path.mid(1);
    return path;
}

bool SystemIntegration::runCommand(const QString &command, bool inTerminal)
{
    const QString trimmed = command.trimmed();
    if (trimmed.isEmpty()) {
        emit errorOccurred(tr("Escriba un comando para ejecutar."));
        return false;
    }
    if (containsShellSyntax(trimmed)) {
        emit errorOccurred(tr("No se admite sintaxis de shell (tuberías, redirecciones, comodines, etc.). "
                              "Escriba el programa y sus argumentos, por ejemplo: firefox --new-window."));
        return false;
    }

    QString error;
    QStringList tokens = tokenizeCommand(trimmed, &error);
    if (tokens.isEmpty()) {
        emit errorOccurred(error.isEmpty() ? tr("El comando no es válido.") : error);
        return false;
    }

    QString program = expandHome(tokens.takeFirst());
    QString resolved = program;
    if (!program.contains(QLatin1Char('/')))
        resolved = QStandardPaths::findExecutable(program);
    if (resolved.isEmpty() || !QFileInfo(resolved).isExecutable()) {
        emit errorOccurred(tr("No se encontró el programa «%1».").arg(program));
        return false;
    }

    for (QString &token : tokens)
        token = expandHome(token);

    const bool started = inTerminal ? runInTerminal(resolved, tokens)
                                    : QProcess::startDetached(resolved, tokens, QDir::homePath());
    if (!started) {
        emit errorOccurred(tr("No se pudo ejecutar «%1».").arg(program));
        return false;
    }
    addRecentCommand(trimmed);
    return true;
}

QVariantMap SystemIntegration::favoriteForDesktop(const QString &desktopId) const
{
    if (desktopId.isEmpty() || !m_apps->hasDesktop(desktopId))
        return {};
    const QVariantMap info = m_apps->entryInfo(desktopId);
    return {
        {QStringLiteral("name"), info.value(QStringLiteral("name"))},
        {QStringLiteral("icon"), info.value(QStringLiteral("icon"))},
        {QStringLiteral("desktopId"), desktopId},
        {QStringLiteral("action"), QString()}
    };
}

void SystemIntegration::reloadPreferences()
{
    loadFavorites();
    loadRecentCommands();
}

void SystemIntegration::loadFavorites()
{
    QVariantList favorites;

    QSettings settings = GravityClassic::settings();
    GravityClassic::importOriginalPreferencesOnce();
    const bool hasConfiguredFavorites = settings.contains(QStringLiteral("menuFavorites"));
    const QStringList configured = settings.value(QStringLiteral("menuFavorites")).toStringList();
    for (const QString &raw : configured) {
        QString desktopId = raw.trimmed();
        if (desktopId.isEmpty())
            continue;
        if (!m_apps->hasDesktop(desktopId)) {
            const QString byExecutable = m_apps->desktopIdForExecutable(desktopId);
            if (!byExecutable.isEmpty())
                desktopId = byExecutable;
        }
        const QVariantMap favorite = favoriteForDesktop(desktopId);
        if (!favorite.isEmpty())
            favorites.append(favorite);
    }

    if (!hasConfiguredFavorites) {
        if (m_browser.isValid()) {
            QVariantMap favorite = favoriteForDesktop(m_browser.desktopId);
            if (favorite.isEmpty()) {
                favorite = {
                    {QStringLiteral("name"), tr("Internet")},
                    {QStringLiteral("icon"), m_browser.icon},
                    {QStringLiteral("desktopId"), QString()},
                    {QStringLiteral("action"), QStringLiteral("browser")}
                };
            } else {
                favorite[QStringLiteral("name")] = tr("Internet");
            }
            favorites.append(favorite);
        } else {
            favorites.append(QVariantMap{
                {QStringLiteral("name"), tr("Internet")},
                {QStringLiteral("icon"), QStringLiteral("web-browser")},
                {QStringLiteral("desktopId"), QString()},
                {QStringLiteral("action"), QStringLiteral("browser")}
            });
        }

        const QString terminalExecutable = QFileInfo(findTerminal(nullptr)).fileName();
        const QString terminalId = terminalExecutable.isEmpty()
            ? QString()
            : m_apps->desktopIdForExecutable(terminalExecutable);
        if (!terminalId.isEmpty()) {
            QVariantMap favorite = favoriteForDesktop(terminalId);
            favorite[QStringLiteral("name")] = tr("Terminal");
            favorites.append(favorite);
        } else {
            favorites.append(QVariantMap{
                {QStringLiteral("name"), tr("Terminal")},
                {QStringLiteral("icon"), QStringLiteral("utilities-terminal")},
                {QStringLiteral("desktopId"), QString()},
                {QStringLiteral("action"), QStringLiteral("terminal")}
            });
        }

        static const QStringList windowManagerIds = {
            QStringLiteral("kcm_kwinoptions.desktop"),
            QStringLiteral("kcm_kwinrules.desktop"),
            QStringLiteral("kcm_kwindecoration.desktop"),
            QStringLiteral("kcm_kwin_effects.desktop"),
            QStringLiteral("gnome-tweaks.desktop"),
            QStringLiteral("org.gnome.tweaks.desktop"),
            QStringLiteral("xfwm4-settings.desktop"),
            QStringLiteral("mate-window-properties.desktop"),
            QStringLiteral("openbox-obconf.desktop")
        };
        bool windowManagerAdded = false;
        for (const QString &desktopId : windowManagerIds) {
            if (!m_apps->hasDesktop(desktopId))
                continue;
            QVariantMap favorite = favoriteForDesktop(desktopId);
            favorite[QStringLiteral("name")] = tr("Gestor de ventanas");
            favorites.append(favorite);
            windowManagerAdded = true;
            break;
        }
        if (!windowManagerAdded) {
            favorites.append(QVariantMap{
                {QStringLiteral("name"), tr("Gestor de ventanas")},
                {QStringLiteral("icon"), QStringLiteral("preferences-system-windows")},
                {QStringLiteral("desktopId"), QString()},
                {QStringLiteral("action"), QStringLiteral("windowmanager")}
            });
        }
    }

    if (favorites == m_favorites)
        return;
    m_favorites = favorites;
    emit favoritesChanged();
}

void SystemIntegration::loadRecentCommands()
{
    QSettings settings = GravityClassic::settings();
    m_recentCommands = settings.value(QStringLiteral("commandHistory")).toStringList();
}

void SystemIntegration::addRecentCommand(const QString &command)
{
    m_recentCommands.removeAll(command);
    m_recentCommands.prepend(command);
    while (m_recentCommands.size() > 10)
        m_recentCommands.removeLast();
    QSettings settings = GravityClassic::settings();
    settings.setValue(QStringLiteral("commandHistory"), m_recentCommands);
    emit recentCommandsChanged();
}

void SystemIntegration::clearRecentCommands()
{
    m_recentCommands.clear();
    QSettings settings = GravityClassic::settings();
    settings.remove(QStringLiteral("commandHistory"));
    emit recentCommandsChanged();
}
