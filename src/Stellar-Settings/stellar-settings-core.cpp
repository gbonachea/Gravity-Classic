// ============================================================================
//  stellar-settings-core — implementación
//  ---------------------------------------------------------------------------
//  Generado por extracción del monolito stellarbox-windesktop.cpp. Contiene la
//  configuración persistente, el modelo de energía y la aplicación de la
//  apariencia (iconos, cursor, teclado, ratón, paleta, QSS y tema de KWin).
// ============================================================================

#include "stellar-settings-core.h"

#include "classicconfig.h"

#include <QtWidgets>
#include <QtDBus>
#include <QProcess>
#include <QStandardPaths>
#include <QSettings>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QTextStream>
#include <QRegularExpression>
#include <QSaveFile>
#include <QDomDocument>
#include <QThread>

#include <xcb/xcb.h>

#include <csignal>
#include <sys/types.h>
#include <unistd.h>

#include <algorithm>
#include <cstdio>

QString configFilePath()
{
    // Mismo perfil aislado que usan el panel, el fondo y los widgets del fork.
    // QSettings respeta XDG_CONFIG_HOME y evita rutas fijas dentro de HOME.
    return GravityClassic::settings().fileName();
}

// Instancia global única, consultada por main, las vistas y el diálogo
AppSettings &globalSettings()
{
    static AppSettings settings;
    return settings;
}

// ============================================================================
//  Tema de iconos predeterminado del sistema
//  ============================================================================
//  Detecta el tema de iconos que usa el escritorio (GTK 3/4, KDE o XFCE) para
//  que stellarbox adopte por defecto los mismos iconos que el resto del
//  sistema. Devuelve una cadena vacía si el entorno no define ninguno (Qt usa
//  entonces su tema por defecto, normalmente "hicolor").
QString systemIconThemeName()
{
    // GTK (GNOME, Cinnamon, MATE, XFCE...): gtk-icon-theme-name = ...
    const QStringList gtkInis = {
        xdgConfigHome() + QStringLiteral("/gtk-3.0/settings.ini"),
        xdgConfigHome() + QStringLiteral("/gtk-4.0/settings.ini"),
    };
    for (const QString &iniPath : gtkInis) {
        QFile ini(iniPath);
        if (!ini.open(QIODevice::ReadOnly))
            continue;
        QTextStream in(&ini);
        bool inSettings = false;
        while (!in.atEnd()) {
            const QString line = in.readLine().trimmed();
            if (!inSettings && line == QStringLiteral("[Settings]")) {
                inSettings = true;
                continue;
            }
            if (!inSettings)
                continue;
            if (line.startsWith(QLatin1Char('[')))
                break;                       // fin del grupo [Settings]
            static const QString key = QStringLiteral("gtk-icon-theme-name=");
            if (line.startsWith(key)) {
                const QString value = line.mid(key.size()).trimmed();
                if (!value.isEmpty())
                    return value;
            }
        }
    }

    // KDE/Plasma: ~/.config/kdeglobals, grupo [Icons], clave Theme=
    QFile kde(QDir::homePath() + QStringLiteral("/.config/kdeglobals"));
    if (kde.open(QIODevice::ReadOnly)) {
        QTextStream in(&kde);
        bool inIcons = false;
        while (!in.atEnd()) {
            const QString line = in.readLine().trimmed();
            if (!inIcons && line == QStringLiteral("[Icons]")) {
                inIcons = true;
                continue;
            }
            if (!inIcons)
                continue;
            if (line.startsWith(QLatin1Char('[')))
                break;                       // fin del grupo [Icons]
            if (line.startsWith(QStringLiteral("Theme="))) {
                const QString value = line.mid(6).trimmed();
                if (!value.isEmpty())
                    return value;
            }
        }
    }

    // XFCE: xsettings.xml → <property name="Net/IconThemeName" ... value="..."/>
    QFile xfs(QDir::homePath()
              + QStringLiteral("/.config/xfce4/xfconf/xfce-perchannel-xml/xsettings.xml"));
    if (xfs.open(QIODevice::ReadOnly)) {
        const QRegularExpression re(
            QStringLiteral("name=\"Net/IconThemeName\"[^>]*?value=\"([^\"]*)\""));
        const QRegularExpressionMatch match = re.match(QString::fromUtf8(xfs.readAll()));
        const QString value = match.captured(1).trimmed();
        if (!value.isEmpty())
            return value;
    }

    return QString();
}

// Tema de iconos configurado para el stack Stellar: lo lee libqtstellar de
// ~/.config/stellar/stellar.conf (o del predeterminado del paquete vía XDG).
static QString stellarIconTheme()
{
    QSettings s(QSettings::UserScope, QStringLiteral("stellar"), QStringLiteral("stellar"));
    QString v = s.value(QStringLiteral("icon_theme")).toString().trimmed();
    if (!v.isEmpty())
        return v;
    // Respaldo: el stellar.conf que viaja junto al ejecutable (paquete portable),
    // por si el proceso no recibió XDG_CONFIG_DIRS.
    const QString appDir = QCoreApplication::applicationDirPath();
    const QStringList bases = { appDir + QStringLiteral("/xdg"),
                                appDir + QStringLiteral("/../xdg") };
    for (const QString &base : bases) {
        const QString path = base + QStringLiteral("/stellar/stellar.conf");
        if (!QFile::exists(path))
            continue;
        QSettings ps(path, QSettings::IniFormat);
        v = ps.value(QStringLiteral("icon_theme")).toString().trimmed();
        if (!v.isEmpty())
            return v;
    }
    return QString();
}

// ¿Está instalado un tema de iconos (tiene index.theme en alguna ruta de búsqueda)?
static bool isIconThemeAvailable(const QString &name)
{
    if (name.isEmpty())
        return false;
    for (const QString &dir : QIcon::themeSearchPaths()) {
        if (QFile::exists(dir + QLatin1Char('/') + name + QStringLiteral("/index.theme")))
            return true;
    }
    return false;
}

// Tema de iconos efectivo: preferencia del escritorio > stellar.conf > Kora (el
// tema del paquete, si está instalado) > tema del sistema > hicolor. Así nunca
// se queda sin tema y los iconos no salen en blanco.
QString effectiveIconTheme(const AppSettings &s)
{
    if (!s.iconTheme.isEmpty())
        return s.iconTheme;
    const QString stellar = stellarIconTheme();
    if (!stellar.isEmpty())
        return stellar;
    if (isIconThemeAvailable(QStringLiteral("Kora")))
        return QStringLiteral("Kora");
    const QString sys = systemIconThemeName();
    if (!sys.isEmpty())
        return sys;
    return QStringLiteral("hicolor");
}

void AppSettings::load()
{
    QSettings settings(configFilePath(), QSettings::IniFormat);
    desktopDir  = settings.value(QStringLiteral("Desktop/Dir"),
                                 QDir::homePath() + QStringLiteral("/Desktop")).toString();
    bgDir       = settings.value(QStringLiteral("Backgrounds/Dir"),
                                 QStringLiteral("/usr/share/backgrounds/wallpapers")).toString();
    iconTheme   = settings.value(QStringLiteral("iconTheme"),
                                 settings.value(QStringLiteral("Appearance/IconTheme"), QString())).toString();
    iconSize    = settings.value(QStringLiteral("Appearance/IconSize"), 48).toInt();
    qssFile     = settings.value(QStringLiteral("Appearance/Qss"), QString()).toString();
    colorScheme = settings.value(QStringLiteral("colorScheme")).toString()
                      == QLatin1String("stellar") ? 1 : 0;
    iconThemeConfigured = settings.contains(QStringLiteral("Appearance/IconTheme"));
    panelHeight = qBound(32, settings.value(QStringLiteral("panelHeight"), 62).toInt(), 96);
    panelOpacity = qBound(30, settings.value(QStringLiteral("panelOpacity"), 100).toInt(), 100);
    panelPosition = settings.value(QStringLiteral("panelPosition"),
                                   QStringLiteral("bottom")).toString();
    if (panelPosition != QLatin1String("top"))
        panelPosition = QStringLiteral("bottom");
    panelAutoHide = settings.value(QStringLiteral("panelAutoHide"), false).toBool();
    panelSquareEnds = settings.value(QStringLiteral("panelSquareEnds"), false).toBool();
    panelFullWidth = settings.value(QStringLiteral("panelFullWidth"), true).toBool();

    showComputer = settings.value(QStringLiteral("desktopShowComputer"), true).toBool();
    showUser     = settings.value(QStringLiteral("desktopShowUser"), true).toBool();
    showNetwork  = settings.value(QStringLiteral("Appearance/ShowNetwork"), true).toBool();
    showTrash    = settings.value(QStringLiteral("desktopShowTrash"), true).toBool();

    widgetClock  = settings.value(QStringLiteral("widgetClock"), true).toBool();
    widgetSystem = settings.value(QStringLiteral("widgetStatus"), false).toBool();
    widgetDisk   = settings.value(QStringLiteral("widgetStorage"), false).toBool();

    sessionAutostart = settings.value(QStringLiteral("Session/Autostart"), true).toBool();
    sessionWm        = settings.value(QStringLiteral("Session/Wm"), true).toBool();
    sessionWmBin     = settings.value(QStringLiteral("Session/WmBin"), QString()).toString();

    idleEnabled       = settings.value(QStringLiteral("Energy/IdleEnabled"), false).toBool();
    idleMinutes       = settings.value(QStringLiteral("Energy/IdleMinutes"), 10).toInt();
    idleAction        = settings.value(QStringLiteral("Energy/IdleAction"), 1).toInt();
    lidAction         = settings.value(QStringLiteral("Energy/LidAction"), 1).toInt();
    lowBatteryNotify  = settings.value(QStringLiteral("Energy/LowNotify"), true).toBool();
    lowBatteryPercent = settings.value(QStringLiteral("Energy/LowPercent"), 15).toInt();
    criticalAction    = settings.value(QStringLiteral("Energy/CriticalAction"), 2).toInt();
    criticalPercent   = settings.value(QStringLiteral("Energy/CriticalPercent"), 5).toInt();

    resolution  = settings.value(QStringLiteral("Desktop/Resolution"), QString()).toString();
    refreshRate = settings.value(QStringLiteral("Desktop/Rate"), 0.0).toDouble();
    rotation    = settings.value(QStringLiteral("Desktop/Rotation"), 0).toInt();

    cursorTheme = settings.value(QStringLiteral("cursorTheme"),
                                 QStringLiteral("breeze_cursors")).toString();
    cursorSize  = settings.value(QStringLiteral("cursorSize"), 24).toInt();
    kwinDark     = settings.value(QStringLiteral("Appearance/KwinDark"), true).toBool();
    timeFormat24h = settings.value(QStringLiteral("Clock/Format24h"), true).toBool();

    kbLayout         = settings.value(QStringLiteral("Keyboard/Layout"), QString()).toString();
    kbVariant        = settings.value(QStringLiteral("Keyboard/Variant"), QString()).toString();
    kbModel          = settings.value(QStringLiteral("Keyboard/Model"), QStringLiteral("pc105")).toString();
    kbRepeatDelay    = settings.value(QStringLiteral("Keyboard/RepeatDelay"), 500).toInt();
    kbRepeatInterval = settings.value(QStringLiteral("Keyboard/RepeatInterval"), 30).toInt();

    mouseAccel                 = settings.value(QStringLiteral("Mouse/Accel"), 0.0).toDouble();
    mouseLeftHanded            = settings.value(QStringLiteral("Mouse/LeftHanded"), false).toBool();
    touchpadNaturalScroll      = settings.value(QStringLiteral("Mouse/NaturalScroll"), false).toBool();
    touchpadTapToClick         = settings.value(QStringLiteral("Mouse/TapToClick"), true).toBool();
    touchpadDisableWhileTyping = settings.value(QStringLiteral("Mouse/DisableWhileTyping"), true).toBool();
}

void AppSettings::save() const
{
    QDir().mkpath(QFileInfo(configFilePath()).absolutePath());
    QSettings settings(configFilePath(), QSettings::IniFormat);
    settings.setValue(QStringLiteral("Desktop/Dir"), desktopDir);
    settings.setValue(QStringLiteral("Backgrounds/Dir"), bgDir);
    // El tema de iconos solo se guarda si el usuario lo eligió; en caso
    // contrario se usa el predeterminado del sistema (systemIconThemeName)
    if (iconThemeConfigured)
        settings.setValue(QStringLiteral("Appearance/IconTheme"), iconTheme);
    else
        settings.remove(QStringLiteral("Appearance/IconTheme"));
    settings.setValue(QStringLiteral("Appearance/IconSize"), iconSize);
    settings.setValue(QStringLiteral("Appearance/Qss"), qssFile);
    settings.setValue(QStringLiteral("Appearance/ColorScheme"), colorScheme);
    settings.setValue(QStringLiteral("panelHeight"), qBound(32, panelHeight, 96));
    settings.setValue(QStringLiteral("panelOpacity"), qBound(30, panelOpacity, 100));
    settings.setValue(QStringLiteral("panelPosition"),
                      panelPosition == QLatin1String("top") ? QStringLiteral("top")
                                                            : QStringLiteral("bottom"));
    settings.setValue(QStringLiteral("panelAutoHide"), panelAutoHide);
    settings.setValue(QStringLiteral("panelSquareEnds"), panelSquareEnds);
    settings.setValue(QStringLiteral("panelFullWidth"), panelFullWidth);
    settings.setValue(QStringLiteral("colorScheme"),
                      colorScheme == 1 ? QStringLiteral("stellar") : QStringLiteral("gravity"));
    settings.setValue(QStringLiteral("Appearance/ShowComputer"), showComputer);
    settings.setValue(QStringLiteral("Appearance/ShowUser"), showUser);
    settings.setValue(QStringLiteral("Appearance/ShowNetwork"), showNetwork);
    settings.setValue(QStringLiteral("Appearance/ShowTrash"), showTrash);
    settings.setValue(QStringLiteral("widgetClock"), widgetClock);
    settings.setValue(QStringLiteral("widgetStatus"), widgetSystem);
    settings.setValue(QStringLiteral("widgetStorage"), widgetDisk);
    settings.setValue(QStringLiteral("Session/Autostart"), sessionAutostart);
    settings.setValue(QStringLiteral("Session/Wm"), sessionWm);
    settings.setValue(QStringLiteral("Session/WmBin"), sessionWmBin);
    settings.setValue(QStringLiteral("Energy/IdleEnabled"), idleEnabled);
    settings.setValue(QStringLiteral("Energy/IdleMinutes"), idleMinutes);
    settings.setValue(QStringLiteral("Energy/IdleAction"), idleAction);
    settings.setValue(QStringLiteral("Energy/LidAction"), lidAction);
    settings.setValue(QStringLiteral("Energy/LowNotify"), lowBatteryNotify);
    settings.setValue(QStringLiteral("Energy/LowPercent"), lowBatteryPercent);
    settings.setValue(QStringLiteral("Energy/CriticalAction"), criticalAction);
    settings.setValue(QStringLiteral("Energy/CriticalPercent"), criticalPercent);
    settings.setValue(QStringLiteral("Desktop/Resolution"), resolution);
    settings.setValue(QStringLiteral("Desktop/Rate"), refreshRate);
    settings.setValue(QStringLiteral("Desktop/Rotation"), rotation);
    settings.setValue(QStringLiteral("Appearance/CursorTheme"), cursorTheme);
    settings.setValue(QStringLiteral("Appearance/CursorSize"), cursorSize);
    settings.setValue(QStringLiteral("Appearance/KwinDark"), kwinDark);
    settings.setValue(QStringLiteral("Clock/Format24h"), timeFormat24h);    settings.setValue(QStringLiteral("Keyboard/Layout"), kbLayout);
    settings.setValue(QStringLiteral("Keyboard/Variant"), kbVariant);
    settings.setValue(QStringLiteral("Keyboard/Model"), kbModel);
    settings.setValue(QStringLiteral("Keyboard/RepeatDelay"), kbRepeatDelay);
    settings.setValue(QStringLiteral("Keyboard/RepeatInterval"), kbRepeatInterval);
    settings.setValue(QStringLiteral("Mouse/Accel"), mouseAccel);
    settings.setValue(QStringLiteral("Mouse/LeftHanded"), mouseLeftHanded);
    settings.setValue(QStringLiteral("Mouse/NaturalScroll"), touchpadNaturalScroll);
    settings.setValue(QStringLiteral("Mouse/TapToClick"), touchpadTapToClick);
    settings.setValue(QStringLiteral("Mouse/DisableWhileTyping"), touchpadDisableWhileTyping);
}

void AppSettings::reset()
{
    *this = AppSettings();   // reinicializa todos los campos
    desktopDir = QDir::homePath() + QStringLiteral("/Desktop");
    bgDir      = QStringLiteral("/usr/share/backgrounds/wallpapers");
    iconTheme  = QString();   // vacío → tema predeterminado del sistema
    iconSize   = 48;
    colorScheme = 0;          // tema oscuro (predeterminado)
    cursorTheme = QStringLiteral("breeze_cursors");  // cursor de fábrica
    kbLayout    = QString();  // vacío → no cambiar la distribución
}

bool systemBusReady()
{
    return QDBusConnection::systemBus().isConnected();
}

// Gestores de ventanas por orden de preferencia. kwin_x11 antes que «kwin»: en
// Plasma 6 «kwin» a secas puede ser solo el compositor Wayland y no arranca en
// una sesión X11.
QStringList wmCandidates()
{
    return {
        QStringLiteral("kwin_x11"),   // KDE Plasma (X11)
        QStringLiteral("openbox"),    // WM de referencia del proyecto
        QStringLiteral("mutter"),     // GNOME (compositor X11)
        QStringLiteral("marco"),      // MATE
        QStringLiteral("xfwm4"),      // XFCE
        QStringLiteral("metacity"),   // GNOME clásico
        QStringLiteral("i3"),         // mosaico
        QStringLiteral("awesome"),    // mosaico
        QStringLiteral("bspwm"),      // mosaico
        QStringLiteral("fluxbox"),
        QStringLiteral("icewm"),
        QStringLiteral("twm"),        // último recurso
    };
}

// --- Perfiles de energía (power-profiles-daemon) --------------------------
struct PowerProfiles
{
    static QDBusInterface iface()
    {
        return QDBusInterface(QStringLiteral("org.freedesktop.UPower.PowerProfiles"),
                              QStringLiteral("/org/freedesktop/UPower/PowerProfiles"),
                              QStringLiteral("org.freedesktop.UPower.PowerProfiles"),
                              QDBusConnection::systemBus());
    }

    static bool available()
    {
        if (!systemBusReady())
            return false;
        QDBusInterface i = iface();
        return i.isValid() && i.property("ActiveProfile").isValid();
    }

    static QString active()
    {
        QDBusInterface i = iface();
        return i.isValid() ? i.property("ActiveProfile").toString() : QString();
    }

    // Perfiles que ofrece el servicio; si no se pueden leer, los estándar
    static QStringList profiles()
    {
        const QStringList standard = { QStringLiteral("power-saver"),
                                       QStringLiteral("balanced"),
                                       QStringLiteral("performance") };
        if (!systemBusReady())
            return standard;
        // La propiedad "Profiles" es de tipo aa{sv}: se lee por Properties.Get
        // y se descompone con QDBusArgument (el acceso genérico a QVariant no
        // sabe representar ese tipo).
        QDBusMessage msg = QDBusMessage::createMethodCall(
            QStringLiteral("org.freedesktop.UPower.PowerProfiles"),
            QStringLiteral("/org/freedesktop/UPower/PowerProfiles"),
            QStringLiteral("org.freedesktop.DBus.Properties"),
            QStringLiteral("Get"));
        msg << QStringLiteral("org.freedesktop.UPower.PowerProfiles")
            << QStringLiteral("Profiles");
        const QDBusMessage reply = QDBusConnection::systemBus().call(msg);
        if (reply.type() != QDBusMessage::ReplyMessage
            || reply.arguments().isEmpty())
            return standard;
        const QDBusVariant dbv = reply.arguments().first().value<QDBusVariant>();
        const QVariant inner = dbv.variant();
        if (!inner.canConvert<QDBusArgument>())
            return standard;
        const QDBusArgument arg = inner.value<QDBusArgument>();
        QStringList list;
        arg.beginArray();
        while (!arg.atEnd()) {
            QVariantMap m;
            arg >> m;                 // cada elemento es a{sv}
            const QString p = m.value(QStringLiteral("Profile")).toString();
            if (!p.isEmpty())
                list << p;
        }
        arg.endArray();
        return list.isEmpty() ? standard : list;
    }

    static bool setActive(const QString &profile)
    {
        QDBusInterface i = iface();
        if (!i.isValid())
            return false;
        const QDBusMessage reply =
            i.call(QStringLiteral("SetActiveProfile"), profile);
        return reply.type() == QDBusMessage::ReplyMessage;
    }

    static QString label(const QString &profile)
    {
        if (profile == QLatin1String("power-saver"))
            return QStringLiteral("Ahorro de energía");
        if (profile == QLatin1String("balanced"))
            return QStringLiteral("Equilibrado");
        if (profile == QLatin1String("performance"))
            return QStringLiteral("Rendimiento");
        return profile;
    }
};

// Envoltorios usados por el menú contextual (declarados al principio)
bool    powerProfilesAvailable() { return PowerProfiles::available(); }
QString powerProfilesActive()    { return PowerProfiles::active(); }
QStringList powerProfilesList()  { return PowerProfiles::profiles(); }
QString powerProfilesLabel(const QString &profile) { return PowerProfiles::label(profile); }
void    powerProfilesSetActive(const QString &profile) { PowerProfiles::setActive(profile); }

bool stellarHasExecutable(const QString &name)
{
    return !QStandardPaths::findExecutable(name).isEmpty();
}

// Escribe el tema de iconos en ~/.config/stellar/stellar.conf (clave icon_theme)
// para que lo adopten todas las aplicaciones Qt a través de libqtstellar.
static void writeStellarIconTheme(const QString &theme)
{
    if (theme.isEmpty())
        return;
    QSettings s(QSettings::UserScope, QStringLiteral("stellar"), QStringLiteral("stellar"));
    s.setValue(QStringLiteral("icon_theme"), theme);
    s.sync();
}

// Elimina la preferencia de tema de iconos del usuario; vuelve a aplicarse el
// predeterminado del paquete (stellar.conf del sistema).
void clearStellarIconTheme()
{
    QSettings s(QSettings::UserScope, QStringLiteral("stellar"), QStringLiteral("stellar"));
    s.remove(QStringLiteral("icon_theme"));
    s.sync();
}

// Escribe el tema y tamaño de cursor en ~/.config/stellar/session.conf
// ([Mouse] cursor_theme / cursor_size), que es lo que lee libqtstellar.
static void writeStellarCursorTheme(const QString &theme, int size)
{
    QSettings s(QSettings::UserScope, QStringLiteral("stellar"), QStringLiteral("session"));
    s.beginGroup(QStringLiteral("Mouse"));
    s.setValue(QStringLiteral("cursor_theme"), theme);
    s.setValue(QStringLiteral("cursor_size"), size);
    s.endGroup();
    s.sync();
}

// Elimina la preferencia de cursor y su variable de entorno (predeterminado).
void clearStellarCursorTheme()
{
    QSettings s(QSettings::UserScope, QStringLiteral("stellar"), QStringLiteral("session"));
    s.beginGroup(QStringLiteral("Mouse"));
    s.remove(QStringLiteral("cursor_theme"));
    s.remove(QStringLiteral("cursor_size"));
    s.endGroup();
    s.sync();
    qunsetenv("XCURSOR_THEME");
    qunsetenv("XCURSOR_SIZE");
}

// Escribe (o borra, si `value` está vacío) una clave en la sección [Settings]
// de los ficheros de GTK 3 y 4.
void writeGtkSetting(const QString &key, const QString &value)
{
    const QStringList paths = {
        xdgConfigHome() + QStringLiteral("/gtk-3.0/settings.ini"),
        xdgConfigHome() + QStringLiteral("/gtk-4.0/settings.ini"),
    };
    for (const QString &p : paths) {
        QDir().mkpath(QFileInfo(p).absolutePath());
        QSettings s(p, QSettings::IniFormat);
        s.beginGroup(QStringLiteral("Settings"));
        if (value.isEmpty())
            s.remove(key);
        else
            s.setValue(key, value);
        s.endGroup();
        s.sync();
    }
}

// Persiste los temas en la configuración de XSETTINGS del usuario
// (~/.config/xsettingsd/xsettingsd.conf), que es lo que xsettingsd reparte a
// las aplicaciones GTK/Qt de la sesión. Aquí se escriben los valores EFECTIVOS
// (tema, iconos y cursor realmente en uso), no las preferencias del usuario:
// si no, al elegir «Predeterminado del sistema» los iconos y el tema no
// llegarían nunca al resto del programa y se quedarían en los del escritorio
// con el que se inició la sesión. Es el fichero que manda sobre el del paquete.
void writeXsettingsdConfig(const QString &iconTheme, const QString &gtkTheme,
                           const QString &cursorTheme, int cursorSize)
{
    const QString path = QDir::homePath()
                         + QStringLiteral("/.config/xsettingsd/xsettingsd.conf");
    if (iconTheme.isEmpty() && gtkTheme.isEmpty() && cursorTheme.isEmpty()) {
        QFile::remove(path);
        return;
    }
    QDir().mkpath(QFileInfo(path).absolutePath());
    QFile f(path);
    if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate))
        return;
    QTextStream out(&f);
    if (!gtkTheme.isEmpty()) {
        out << "Gtk/ThemeName \"" << gtkTheme << "\"\n";
        out << "Net/ThemeName \"" << gtkTheme << "\"\n";
    }
    if (!iconTheme.isEmpty()) {
        out << "Gtk/IconThemeName \"" << iconTheme << "\"\n";
        out << "Net/IconThemeName \"" << iconTheme << "\"\n";
    }
    if (!cursorTheme.isEmpty()) {
        out << "Gtk/CursorThemeName \"" << cursorTheme << "\"\n";
        out << "Gtk/CursorThemeSize " << cursorSize << "\n";
    }
}

// Ejecuta un programa silenciando su salida (los errores de xinput/xset/etc.
// no deben ensuciar el registro de la sesión).
static void runQuiet(const QString &program, const QStringList &args)
{
    QProcess p;
    p.setStandardOutputFile(QProcess::nullDevice());
    p.setStandardErrorFile(QProcess::nullDevice());
    p.start(program, args);
    p.waitForFinished(2000);
}

// Aplica un tema de iconos al escritorio actual y a las aplicaciones Qt/GTK.
void applyIconTheme(const QString &theme)
{
    if (theme.isEmpty())
        return;
    QIcon::setThemeName(theme);
    writeStellarIconTheme(theme);
    writeGtkSetting(QStringLiteral("gtk-icon-theme-name"), theme);
}

// --- tema de la interfaz: oscuro (predeterminado) y claro -------------------
// La paleta de Qt pinta lo que el QSS no alcanza (fondo de diálogos y grupos,
// listas desplegables, casillas, pestañas…). Se definen las dos aquí y la hoja
// de estilo usa roles palette(...), de modo que toda la interfaz cambia de una
// vez. El acento verde es el mismo en ambos temas.
static QPalette buildColorScheme(int scheme)
{
    QPalette p;
    if (scheme == 1) {   // Stellar: negro azulado y verde azulado
        const QColor text(0xf2, 0xf4, 0xf8);
        p.setColor(QPalette::Window,          QColor(0x20, 0x2b, 0x39));
        p.setColor(QPalette::WindowText,      text);
        p.setColor(QPalette::Base,            QColor(0x0f, 0x17, 0x22));
        p.setColor(QPalette::AlternateBase,   QColor(0x2a, 0x36, 0x45));
        p.setColor(QPalette::ToolTipBase,     QColor(0x19, 0x23, 0x30));
        p.setColor(QPalette::ToolTipText,     text);
        p.setColor(QPalette::Text,            text);
        p.setColor(QPalette::Button,          QColor(0x33, 0x40, 0x4f));
        p.setColor(QPalette::ButtonText,      text);
        p.setColor(QPalette::BrightText,      QColor(0xd0, 0x30, 0x30));
        p.setColor(QPalette::Light,           QColor(0x4a, 0x58, 0x69));
        p.setColor(QPalette::Midlight,        QColor(0x3a, 0x49, 0x59));
        p.setColor(QPalette::Mid,             QColor(0x65, 0x74, 0x83));
        p.setColor(QPalette::Dark,            QColor(0x0c, 0x12, 0x1c));
        p.setColor(QPalette::Shadow,          QColor(0x08, 0x0c, 0x12));
        p.setColor(QPalette::Highlight,       QColor(0x0d, 0x86, 0x83));
        p.setColor(QPalette::HighlightedText, QColor(0xff, 0xff, 0xff));
        p.setColor(QPalette::Link,            QColor(0x78, 0xe2, 0xd3));
        p.setColor(QPalette::LinkVisited,     QColor(0x7f, 0xc9, 0xd4));
        p.setColor(QPalette::PlaceholderText, QColor(0xa6, 0xb3, 0xc2));
        p.setColor(QPalette::Disabled, QPalette::WindowText,      QColor(0xa0, 0xa0, 0xac));
        p.setColor(QPalette::Disabled, QPalette::Text,            QColor(0xa0, 0xa0, 0xac));
        p.setColor(QPalette::Disabled, QPalette::ButtonText,      QColor(0xa0, 0xa0, 0xac));
        p.setColor(QPalette::Disabled, QPalette::Highlight,       QColor(0xdc, 0xdc, 0xe4));
        p.setColor(QPalette::Disabled, QPalette::HighlightedText, QColor(0xa0, 0xa0, 0xac));
    } else {             // azul Gravity (predeterminado)
        const QColor text(0xec, 0xf5, 0xff);
        p.setColor(QPalette::Window,          QColor(0x17, 0x4a, 0x8b));
        p.setColor(QPalette::WindowText,      text);
        p.setColor(QPalette::Base,            QColor(0x0b, 0x24, 0x52));
        p.setColor(QPalette::AlternateBase,   QColor(0x25, 0x55, 0x90));
        p.setColor(QPalette::ToolTipBase,     QColor(0x0b, 0x24, 0x52));
        p.setColor(QPalette::ToolTipText,     text);
        p.setColor(QPalette::Text,            text);
        p.setColor(QPalette::Button,          QColor(0x25, 0x55, 0x90));
        p.setColor(QPalette::ButtonText,      text);
        p.setColor(QPalette::BrightText,      QColor(0xff, 0xff, 0xff));
        p.setColor(QPalette::Light,           QColor(0x48, 0x7c, 0xb9));
        p.setColor(QPalette::Midlight,        QColor(0x36, 0x66, 0xa1));
        p.setColor(QPalette::Mid,             QColor(0x65, 0x91, 0xc2));
        p.setColor(QPalette::Dark,            QColor(0x0b, 0x24, 0x52));
        p.setColor(QPalette::Shadow,          QColor(0x06, 0x18, 0x39));
        p.setColor(QPalette::Highlight,       QColor(0x3b, 0x80, 0xd1));
        p.setColor(QPalette::HighlightedText, QColor(0xff, 0xff, 0xff));
        p.setColor(QPalette::Link,            QColor(0x7a, 0xa2, 0xf7));
        p.setColor(QPalette::LinkVisited,     QColor(0xb4, 0x8e, 0xad));
        p.setColor(QPalette::PlaceholderText, QColor(0xaf, 0xc7, 0xe1));
        p.setColor(QPalette::Disabled, QPalette::WindowText,      QColor(0xa0, 0xb7, 0xd0));
        p.setColor(QPalette::Disabled, QPalette::Text,            QColor(0xa0, 0xb7, 0xd0));
        p.setColor(QPalette::Disabled, QPalette::ButtonText,      QColor(0xa0, 0xb7, 0xd0));
        p.setColor(QPalette::Disabled, QPalette::Highlight,       QColor(0x36, 0x5e, 0x8c));
        p.setColor(QPalette::Disabled, QPalette::HighlightedText, QColor(0xbd, 0xd0, 0xe5));
    }
    return p;
}

// Aplica la paleta del tema elegido (0 oscuro · 1 claro) a toda la aplicación.
void applyColorScheme(int scheme)
{
    if (qApp)
        qApp->setPalette(buildColorScheme(scheme));
}

// Ruta de la hoja de estilo por defecto (junto al binario o instalada).
static QString defaultStyleSheetPath()
{
    const QString appDir = QCoreApplication::applicationDirPath();
    const QStringList candidates = {
        appDir + QStringLiteral("/stellarbox.qss"),
        appDir + QStringLiteral("/../share/stellar-settings/stellarbox.qss"),
        QStringLiteral("/usr/share/stellar-settings/stellarbox.qss"),
        appDir + QStringLiteral("/../share/stellarbox/stellarbox.qss"),
        QStringLiteral("/usr/share/stellarbox/stellarbox.qss"),
        QStringLiteral("/usr/local/share/stellarbox/stellarbox.qss"),
    };
    for (const QString &c : candidates)
        if (QFile::exists(c))
            return c;
    return QString();
}

// Carga la hoja de estilo efectiva: la del usuario (si la hay) o la del
// paquete. Devuelve false si no se pudo cargar ninguna (nunca deja la interfaz
// sin tema: por eso main() y accept() la reaplican siempre).
bool applyStyleSheet(const AppSettings &s)
{
    QString path = s.qssFile;
    if (path.isEmpty() || !QFile::exists(path))
        path = defaultStyleSheetPath();
    if (path.isEmpty())
        return false;
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly))
        return false;
    qApp->setStyleSheet(QString::fromUtf8(f.readAll()));
    Theme::invalidate();
    return true;
}

// Aplica un tema y tamaño de cursor: variable de entorno para los procesos
// nuevos, recurso X (Xcursor.theme) y configuración de Qt/GTK.
void applyCursorTheme(const QString &theme, int size)
{
    if (theme.isEmpty())
        return;
    if (size <= 0)
        size = 24;
    qputenv("XCURSOR_THEME", theme.toLocal8Bit());
    qputenv("XCURSOR_SIZE", QByteArray::number(size));

    // Los recursos X se pierden al reiniciar el servidor X, por eso el escritorio
    // los reaplica en cada arranque de sesión.
    const QString resFile = QDir::homePath()
                            + QStringLiteral("/.config/stellarbox/xcursor");
    QDir().mkpath(QFileInfo(resFile).absolutePath());
    QFile f(resFile);
    if (f.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        f.write("Xcursor.theme: " + theme.toUtf8() + "\n");
        f.write("Xcursor.size: " + QByteArray::number(size) + "\n");
        f.close();
        runQuiet(QStringLiteral("xrdb"), { QStringLiteral("-merge"), resFile });
    }

    writeStellarCursorTheme(theme, size);
    writeGtkSetting(QStringLiteral("gtk-cursor-theme-name"), theme);
    writeGtkSetting(QStringLiteral("gtk-cursor-theme-size"), QString::number(size));
}

static QString activeLabwcCompositor()
{
    return qEnvironmentVariable("STELLAR_GRAVITY_COMPOSITOR") == QLatin1String("stellar-wim")
            || !qEnvironmentVariableIsEmpty("STELLAR_WIM_PID")
        ? QStringLiteral("stellar-wim") : QStringLiteral("labwc");
}

static bool isOriginalGravityLabwcConfig(const QByteArray &contents)
{
    // Solo el archivo generado exactamente por Gravity permite identificar
    // con seguridad que el radio cero no es una preferencia personalizada.
    static const QByteArray original = QByteArrayLiteral(R"(<?xml version="1.0"?>
<!-- GRAVITY_LABWC -->
<labwc_config>

  <!-- Sin <name>: se usa el tema interno por defecto de labwc. La decoración
       (layout de botones, título, maximizado) también queda por defecto; solo
       se desactivan las esquinas redondeadas y se ajusta la tipografía. -->
  <theme>
    <cornerRadius>0</cornerRadius>
    <font name="Segoe UI" size="10" />
  </theme>

  <keyboard>
    <default />
    <keybind key="A-F4">
      <action name="Close" />
    </keybind>
  </keyboard>

  <mouse>
    <default />
  </mouse>

</labwc_config>
)");
    return contents == original;
}

static bool applyLabwcInputSettings(const AppSettings &s)
{
    const QString compositor = activeLabwcCompositor();
    const QString dir = xdgConfigHome() + QLatin1Char('/') + compositor;
    const QString path = dir + QStringLiteral("/rc.xml");
    QDomDocument doc;
    const QString inherited = xdgConfigHome() + QStringLiteral("/labwc/rc.xml");
    const bool usingInherited = compositor == QLatin1String("stellar-wim")
        && !QFile::exists(path) && QFile::exists(inherited);
    QFile input(usingInherited ? inherited : path);
    if (input.exists()) {
        if (!input.open(QIODevice::ReadOnly)) {
            qWarning("No se pudo leer la configuración de labwc; no se modificó.");
            return false;
        }
        const QByteArray contents = input.readAll();
        if (!doc.setContent(contents)) {
            qWarning("No se pudo leer la configuración de labwc; no se modificó.");
            return false;
        }
        if (usingInherited && isOriginalGravityLabwcConfig(contents)) {
            QDomElement theme = doc.documentElement().firstChildElement(QStringLiteral("theme"));
            const QDomElement radius = theme.firstChildElement(QStringLiteral("cornerRadius"));
            if (!radius.isNull())
                theme.removeChild(radius);
        }
    } else {
        doc.appendChild(doc.createElement(QStringLiteral("labwc_config")));
    }
    QDomElement root = doc.documentElement();
    if (root.tagName() != QLatin1String("labwc_config")) {
        qWarning("La configuración de labwc no tiene la raíz esperada.");
        return false;
    }
    auto child = [&doc](QDomElement parent, const QString &name) {
        QDomElement element = parent.firstChildElement(name);
        if (element.isNull()) {
            element = doc.createElement(name);
            parent.appendChild(element);
        }
        return element;
    };
    auto setText = [&doc, &child](QDomElement parent, const QString &name, const QString &value) {
        QDomElement element = child(parent, name);
        while (!element.firstChild().isNull())
            element.removeChild(element.firstChild());
        element.appendChild(doc.createTextNode(value));
    };
    QDomElement keyboard = child(root, QStringLiteral("keyboard"));
    setText(keyboard, QStringLiteral("repeatDelay"), QString::number(qMax(1, s.kbRepeatDelay)));
    setText(keyboard, QStringLiteral("repeatRate"), QString::number(qMax(1, qRound(1000.0 / qMax(1, s.kbRepeatInterval)))));
    QDomElement libinput = child(root, QStringLiteral("libinput"));
    auto device = [&doc, libinput](const QString &category) mutable {
        QDomElement item = libinput.firstChildElement(QStringLiteral("device"));
        while (!item.isNull() && item.attribute(QStringLiteral("category")) != category)
            item = item.nextSiblingElement(QStringLiteral("device"));
        if (item.isNull()) {
            item = doc.createElement(QStringLiteral("device"));
            item.setAttribute(QStringLiteral("category"), category);
            libinput.appendChild(item);
        }
        return item;
    };
    const auto yesNo = [](bool value) { return value ? QStringLiteral("yes") : QStringLiteral("no"); };
    QDomElement mouse = device(QStringLiteral("non-touch"));
    setText(mouse, QStringLiteral("pointerSpeed"), QString::number(qBound(-1.0, s.mouseAccel, 1.0), 'f', 2));
    setText(mouse, QStringLiteral("leftHanded"), yesNo(s.mouseLeftHanded));
    QDomElement touchpad = device(QStringLiteral("touchpad"));
    setText(touchpad, QStringLiteral("naturalScroll"), yesNo(s.touchpadNaturalScroll));
    setText(touchpad, QStringLiteral("tap"), yesNo(s.touchpadTapToClick));
    setText(touchpad, QStringLiteral("disableWhileTyping"), yesNo(s.touchpadDisableWhileTyping));

    if (!QDir().mkpath(dir))
        return false;
    QSaveFile output(path);
    if (!output.open(QIODevice::WriteOnly) || output.write(doc.toByteArray(2)) < 0 || !output.commit())
        return false;
    if (!s.kbLayout.isEmpty()) {
        // Archivo propio: no se alteran las variables del usuario en
        // labwc/environment ni las que pertenezcan a otras aplicaciones.
        const QRegularExpression valid(QStringLiteral("^[A-Za-z0-9_,+\\-]*$"));
        if (!valid.match(s.kbLayout).hasMatch() || !valid.match(s.kbVariant).hasMatch()
            || !valid.match(s.kbModel).hasMatch())
            return false;
        const QString envDir = dir + QStringLiteral("/environment.d");
        if (!QDir().mkpath(envDir))
            return false;
        QSaveFile env(envDir + QStringLiteral("/90-gravity-input.env"));
        const QByteArray data = QStringLiteral("XKB_DEFAULT_LAYOUT=%1\nXKB_DEFAULT_VARIANT=%2\nXKB_DEFAULT_MODEL=%3\n")
                                    .arg(s.kbLayout, s.kbVariant, s.kbModel).toUtf8();
        if (!env.open(QIODevice::WriteOnly) || env.write(data) != data.size() || !env.commit())
            return false;
    }
    QProcess::startDetached(compositor, {QStringLiteral("--reconfigure")});
    return true;
}

// Aplica la distribución y la repetición del teclado.
void applyKeyboardSettings(const AppSettings &s)
{
    if (QGuiApplication::platformName().startsWith(QLatin1String("wayland"))) {
        if (!applyLabwcInputSettings(s))
            qWarning("No se pudieron aplicar los ajustes de entrada de labwc.");
        return;
    }
    if (!s.kbLayout.isEmpty()) {
        QStringList args;
        args << QStringLiteral("-model")
             << (s.kbModel.isEmpty() ? QStringLiteral("pc105") : s.kbModel)
             << QStringLiteral("-layout") << s.kbLayout;
        if (!s.kbVariant.isEmpty())
            args << QStringLiteral("-variant") << s.kbVariant;
        runQuiet(QStringLiteral("setxkbmap"), args);
    }
    if (s.kbRepeatDelay > 0 && s.kbRepeatInterval > 0) {
        // xset r rate <retardo ms> <repeticiones por segundo>
        const int rate = qMax(1, qRound(1000.0 / s.kbRepeatInterval));
        runQuiet(QStringLiteral("xset"), {
            QStringLiteral("r"), QStringLiteral("rate"),
            QString::number(s.kbRepeatDelay), QString::number(rate) });
    }
}

// Pone una propiedad libinput en todos los dispositivos de entrada (xinput).
// Es inofensivo en los dispositivos que no exponen la propiedad.
static void setXinputPropertyAll(const QString &property, const QString &value)
{
    QProcess list;
    list.setStandardErrorFile(QProcess::nullDevice());
    list.start(QStringLiteral("xinput"),
               { QStringLiteral("list"), QStringLiteral("--short") });
    if (!list.waitForStarted(1500) || !list.waitForFinished(2000))
        return;
    const QString out = QString::fromLocal8Bit(list.readAllStandardOutput());
    static const QRegularExpression re(QStringLiteral("id=(\\d+)"));
    auto it = re.globalMatch(out);
    while (it.hasNext()) {
        const QString id = it.next().captured(1);
        runQuiet(QStringLiteral("xinput"),
                 { QStringLiteral("set-prop"), id, property, value });
    }
}

// Aplica los ajustes de ratón y touchpad (libinput vía xinput).
void applyPointerSettings(const AppSettings &s)
{
    if (QGuiApplication::platformName().startsWith(QLatin1String("wayland"))) {
        if (!applyLabwcInputSettings(s))
            qWarning("No se pudieron aplicar los ajustes de entrada de labwc.");
        return;
    }
    setXinputPropertyAll(QStringLiteral("libinput Accel Speed"),
                         QString::number(s.mouseAccel, 'f', 2));
    setXinputPropertyAll(QStringLiteral("libinput Left Handed Enabled"),
                         s.mouseLeftHanded ? QStringLiteral("1") : QStringLiteral("0"));
    setXinputPropertyAll(QStringLiteral("libinput Natural Scrolling Enabled"),
                         s.touchpadNaturalScroll ? QStringLiteral("1") : QStringLiteral("0"));
    setXinputPropertyAll(QStringLiteral("libinput Tapping Enabled"),
                         s.touchpadTapToClick ? QStringLiteral("1") : QStringLiteral("0"));
    setXinputPropertyAll(QStringLiteral("libinput Disable While Typing Enabled"),
                         s.touchpadDisableWhileTyping ? QStringLiteral("1") : QStringLiteral("0"));
}

// ============================================================================
//  Tema del resto del sistema (apps GTK, XSETTINGS, KDE)
//  ============================================================================
//  El escritorio pinta sus propias ventanas con la paleta de Qt y el QSS, pero
//  el resto de aplicaciones (GTK, KDE, Electron…) leen su aspecto de otras
//  partes: el tema GTK de settings.ini, los ajustes XSETTINGS que reparte
//  xsettingsd, los ajustes del escritorio (gsettings/xfconf) y el esquema de
//  color de KDE. Sin escribirlos ahí, el sistema entero se queda con el tema
//  claro y los iconos antiguos aunque el escritorio esté oscuro y use Kora.

// Directorios donde se instalan los temas GTK.
static QStringList directoriosTemasGtk()
{
    const QString home = QDir::homePath();
    return {
        home + QStringLiteral("/.themes"),
        home + QStringLiteral("/.local/share/themes"),
        QStringLiteral("/usr/local/share/themes"),
        QStringLiteral("/usr/share/themes"),
    };
}

// ¿Está instalado un tema GTK con ese nombre? Algunos temas solo traen GTK 3 o
// solo GTK 4, así que basta con que exista cualquiera de los dos.
static bool temaGtkInstalado(const QString &name)
{
    if (name.isEmpty())
        return false;
    for (const QString &dir : directoriosTemasGtk()) {
        const QString base = dir + QLatin1Char('/') + name;
        if (QFile::exists(base + QStringLiteral("/gtk-3.0"))
            || QFile::exists(base + QStringLiteral("/gtk-4.0"))
            || QFile::exists(base + QStringLiteral("/index.theme")))
            return true;
    }
    return false;
}

// Tema GTK que usa ahora mismo el resto del sistema (gtk-3.0/gtk-4.0).
static QString temaGtkActual()
{
    static const QString key = QStringLiteral("gtk-theme-name=");
    const QStringList inis = {
        QDir::homePath() + QStringLiteral("/.config/gtk-3.0/settings.ini"),
        QDir::homePath() + QStringLiteral("/.config/gtk-4.0/settings.ini"),
    };
    for (const QString &p : inis) {
        QFile f(p);
        if (!f.open(QIODevice::ReadOnly))
            continue;
        QTextStream in(&f);
        bool inSettings = false;
        while (!in.atEnd()) {
            const QString line = in.readLine().trimmed();
            if (!inSettings && line == QStringLiteral("[Settings]")) {
                inSettings = true;
                continue;
            }
            if (!inSettings)
                continue;
            if (line.startsWith(QLatin1Char('[')))
                break;                       // fin del grupo [Settings]
            if (line.startsWith(key)) {
                const QString value = line.mid(key.size()).trimmed();
                if (!value.isEmpty())
                    return value;
            }
        }
    }
    return QStringLiteral("Adwaita");
}

// Variante oscura (o clara, según `dark`) del tema GTK `base`, si está
// instalada. Si no existe ninguna se devuelve `base` sin tocar.
static QString varianteTemaGtk(const QString &base, bool dark)
{
    if (!dark) {
        // Quita el sufijo oscuro para volver al tema claro equivalente.
        for (const QString &sufijo : { QStringLiteral("-Darker"),
                                       QStringLiteral("-Dark"),
                                       QStringLiteral("-dark") })
            if (base.endsWith(sufijo, Qt::CaseInsensitive))
                return base.left(base.size() - sufijo.size());
        return base;
    }
    if (temaGtkInstalado(base + QStringLiteral("-dark")))
        return base + QStringLiteral("-dark");
    if (temaGtkInstalado(base + QStringLiteral("-Dark")))
        return base + QStringLiteral("-Dark");
    // Mint y Cinnamon nombran los oscuros insertando «-Dark-» (Mint-Y-Dark-Sand).
    for (const QString &prefijo : { QStringLiteral("Mint-Y-"),
                                    QStringLiteral("Mint-L-"),
                                    QStringLiteral("Mint-X-") }) {
        if (!base.startsWith(prefijo))
            continue;
        const QString candidato = prefijo + QStringLiteral("Dark-")
                                  + base.mid(prefijo.size());
        if (temaGtkInstalado(candidato))
            return candidato;
    }
    // Último recurso: cualquier tema oscuro conocido que esté instalado.
    for (const QString &candidato : { QStringLiteral("Adwaita-dark"),
                                      QStringLiteral("Mint-Y-Dark"),
                                      QStringLiteral("Mint-L-Dark"),
                                      QStringLiteral("Yaru-dark"),
                                      QStringLiteral("Arc-Dark"),
                                      QStringLiteral("Breeze-Dark"),
                                      QStringLiteral("Orchis-Dark"),
                                      QStringLiteral("Numix") })
        if (temaGtkInstalado(candidato))
            return candidato;
    return base;   // ningún oscuro disponible: se recurre a prefer-dark-theme
}

// Tema GTK que debe usar el resto del sistema para el esquema elegido.
QString esquemaGtkSistema(bool dark)
{
    return varianteTemaGtk(temaGtkActual(), dark);
}

// Escribe los ajustes del escritorio (gsettings/xfconf) que no pasan por
// XSETTINGS: los escritorios basados en GNOME (Cinnamon, MATE) o XFCE guardan
// el tema en su propia configuración, así que hay que tocarla también.
static void aplicarAjustesEscritorio(const QString &gtkTheme, const QString &iconTheme,
                                     const QString &cursorTheme, int cursorSize)
{
    // Solo dentro de la sesión Stellar: fuera de ella no se toca el aspecto
    // del escritorio con el que el usuario ha iniciado sesión.
    if (!qEnvironmentVariable("XDG_CURRENT_DESKTOP")
             .contains(QStringLiteral("STELLARBOX"), Qt::CaseInsensitive))
        return;

    if (stellarHasExecutable(QStringLiteral("gsettings"))) {
        const QStringList esquemas = {
            QStringLiteral("org.cinnamon.desktop.interface"),
            QStringLiteral("org.gnome.desktop.interface"),
            QStringLiteral("org.mate.interface"),
        };
        for (const QString &esquema : esquemas) {
            runQuiet(QStringLiteral("gsettings"), { QStringLiteral("set"), esquema,
                                                    QStringLiteral("gtk-theme"), gtkTheme });
            runQuiet(QStringLiteral("gsettings"), { QStringLiteral("set"), esquema,
                                                    QStringLiteral("icon-theme"), iconTheme });
            if (!cursorTheme.isEmpty()) {
                runQuiet(QStringLiteral("gsettings"),
                         { QStringLiteral("set"), esquema,
                           QStringLiteral("cursor-theme"), cursorTheme });
                runQuiet(QStringLiteral("gsettings"),
                         { QStringLiteral("set"), esquema,
                           QStringLiteral("cursor-size"), QString::number(cursorSize) });
            }
        }
    }

    if (stellarHasExecutable(QStringLiteral("xfconf-query"))) {
        const QString canal = QStringLiteral("xsettings");
        auto set = [&canal](const QString &prop, const QString &value) {
            runQuiet(QStringLiteral("xfconf-query"),
                     { QStringLiteral("--channel"), canal,
                       QStringLiteral("--property"), prop,
                       QStringLiteral("--set"), value });
        };
        set(QStringLiteral("/Net/ThemeName"), gtkTheme);
        set(QStringLiteral("/Net/IconThemeName"), iconTheme);
        if (!cursorTheme.isEmpty()) {
            set(QStringLiteral("/Gtk/CursorThemeName"), cursorTheme);
            set(QStringLiteral("/Gtk/CursorSize"), QString::number(cursorSize));
        }
    }
}

// Aplica el esquema de color (oscuro/claro), los iconos y el cursor al RESTO
// del sistema: tema de las apps GTK, XSETTINGS y ajustes del escritorio. Se
// llama al arrancar la sesión y cada vez que se acepta el diálogo de
// configuración, de modo que todo el entorno siga al escritorio Stellar.
void aplicarTemaSistema(const AppSettings &s)
{
    const bool dark        = (s.colorScheme == 1);
    const QString iconTheme = effectiveIconTheme(s);
    const QString gtkTheme  = esquemaGtkSistema(dark);
    const QString cursor    = s.cursorTheme;
    const int cursorSize    = s.cursorSize > 0 ? s.cursorSize : 24;

    // 1) Tema, iconos y cursor de GTK 3 y 4 (los leen las apps que no usan
    //    XSETTINGS). Si el sistema no tiene variante oscura se pide la
    //    preferencia oscura, a la que responden la mayoría de temas claros.
    writeGtkSetting(QStringLiteral("gtk-theme-name"), gtkTheme);
    writeGtkSetting(QStringLiteral("gtk-icon-theme-name"), iconTheme);
    if (!cursor.isEmpty()) {
        writeGtkSetting(QStringLiteral("gtk-cursor-theme-name"), cursor);
        writeGtkSetting(QStringLiteral("gtk-cursor-theme-size"),
                        QString::number(cursorSize));
    }
    writeGtkSetting(QStringLiteral("gtk-application-prefer-dark-theme"),
                    !dark || gtkTheme.contains(QStringLiteral("dark"), Qt::CaseInsensitive)
                        ? QString() : QStringLiteral("1"));

    // 2) XSETTINGS: lo que xsettingsd reparte a las apps de la sesión.
    writeXsettingsdConfig(iconTheme, gtkTheme, cursor, cursorSize);

    // 3) Ajustes propios de cada escritorio (gsettings/xfconf).
    aplicarAjustesEscritorio(gtkTheme, iconTheme, cursor, cursorSize);
    if (stellarHasExecutable(QStringLiteral("gsettings"))) {
        QProcess::startDetached(QStringLiteral("gsettings"),
                                {QStringLiteral("set"), QStringLiteral("org.gnome.desktop.interface"),
                                 QStringLiteral("color-scheme"),
                                 dark ? QStringLiteral("prefer-dark") : QStringLiteral("default")});
    }
}

bool aplicarTemaLabwc(int scheme)
{
    const QString compositor = activeLabwcCompositor();
    const QString dir = xdgConfigHome() + QLatin1Char('/') + compositor;
    const QString path = dir + QStringLiteral("/themerc-override");
    const QString marker = QStringLiteral("# GRAVITY_LABWC_COLORS");
    QFile existing(path);
    QString content;
    if (existing.exists()) {
        if (!existing.open(QIODevice::ReadOnly | QIODevice::Text))
            return false;
        content = QString::fromUtf8(existing.readAll());
        // No alterar archivos que el usuario administra independientemente.
        if (!content.contains(marker))
            return false;
    } else {
        content = marker + QLatin1Char('\n');
    }
    if (!content.endsWith(QLatin1Char('\n')))
        content += QLatin1Char('\n');
    const bool stellar = scheme == 1;
    const QList<QPair<QString, QString>> colors = {
        {QStringLiteral("window.active.title.bg"), QStringLiteral("Solid")},
        {QStringLiteral("window.inactive.title.bg"), QStringLiteral("Solid")},
        {QStringLiteral("window.active.title.bg.color"), stellar ? QStringLiteral("#293546") : QStringLiteral("#174b8f")},
        {QStringLiteral("window.inactive.title.bg.color"), stellar ? QStringLiteral("#141e29") : QStringLiteral("#0d2a5e")},
        {QStringLiteral("window.active.label.text.color"), QStringLiteral("#ffffff")},
        {QStringLiteral("window.inactive.label.text.color"), stellar ? QStringLiteral("#b8cbd0") : QStringLiteral("#c6dcf7")},
        {QStringLiteral("window.active.button.unpressed.image.color"), QStringLiteral("#ffffff")},
        {QStringLiteral("window.inactive.button.unpressed.image.color"), stellar ? QStringLiteral("#b8cbd0") : QStringLiteral("#c6dcf7")},
        {QStringLiteral("window.active.border.color"), stellar ? QStringLiteral("#168c88") : QStringLiteral("#174b8f")},
        {QStringLiteral("window.inactive.border.color"), stellar ? QStringLiteral("#253e46") : QStringLiteral("#0d2a5e")}
    };
    for (const auto &entry : colors) {
        const QRegularExpression pattern(QStringLiteral("(?m)^[ \\t]*%1[ \\t]*:[^\\n\\r]*")
                                             .arg(QRegularExpression::escape(entry.first)));
        const QString line = entry.first + QStringLiteral(": ") + entry.second;
        if (content.contains(pattern))
            content.replace(pattern, line);
        else
            content += line + QLatin1Char('\n');
    }
    if (!QDir().mkpath(dir))
        return false;
    QSaveFile out(path);
    const QByteArray bytes = content.toUtf8();
    if (!out.open(QIODevice::WriteOnly) || out.write(bytes) != bytes.size() || !out.commit())
        return false;
    if (!qEnvironmentVariableIsEmpty("WAYLAND_DISPLAY"))
        QProcess::startDetached(compositor, {QStringLiteral("--reconfigure")});
    return true;
}

QString panelCapabilitiesPath()
{
    QString dir = QStandardPaths::writableLocation(QStandardPaths::RuntimeLocation);
    if (dir.isEmpty())
        dir = QDir::tempPath();
    return dir + QStringLiteral("/gravity-classic-panel-capabilities");
}

bool panelSupportsLiveReload()
{
    QFile file(panelCapabilitiesPath());
    if (!file.open(QIODevice::ReadOnly | QIODevice::Text))
        return false;
    const QByteArray data = file.readAll();
    if (!data.contains("version=1"))
        return false;
    const int at = data.indexOf("pid=");
    if (at < 0)
        return false;
    bool ok = false;
    const qlonglong pid = data.mid(at + 4).split('\n').first().trimmed().toLongLong(&ok);
    if (!ok || pid <= 0)
        return false;
    // La marca puede quedar tras un cierre abrupto: se valida que el PID siga
    // siendo un panel y no un proceso distinto que reutilizó el número.
    QFile comm(QStringLiteral("/proc/%1/comm").arg(pid));
    if (!comm.open(QIODevice::ReadOnly))
        return false;
    return comm.readAll().trimmed() == QByteArrayLiteral("gravity-classic");
}

bool restartPanelProcess()
{
    // El panel cambia su nombre visible a "gravity-classic" con prctl para
    // que el Centro y los scripts lo localicen sin confundirlo con el fork
    // original.
    QList<qlonglong> pids;
    QString program;
    const QDir proc(QStringLiteral("/proc"));
    const QStringList entries = proc.entryList(QDir::Dirs | QDir::NoDotAndDotDot);
    for (const QString &entry : entries) {
        bool ok = false;
        const qlonglong pid = entry.toLongLong(&ok);
        if (!ok)
            continue;
        QFile comm(QStringLiteral("/proc/%1/comm").arg(pid));
        if (!comm.open(QIODevice::ReadOnly))
            continue;
        if (comm.readAll().trimmed() != QByteArrayLiteral("gravity-classic"))
            continue;
        pids.append(pid);
        if (program.isEmpty()) {
            QFile exe(QStringLiteral("/proc/%1/exe").arg(pid));
            QString path = exe.symLinkTarget();
            // Tras una actualización el enlace apunta al inodo ya borrado; la
            // misma ruta contiene la versión nueva que dejó el paquete.
            if (path.endsWith(QStringLiteral(" (deleted)")))
                path.chop(10);
            program = path;
        }
    }
    if (pids.isEmpty())
        return true;   // no hay panel que reiniciar
    if (program.isEmpty())
        return false;

    // Comprueba que se puede relanzar antes de terminar la instancia actual.
    if (!QFileInfo(program).isExecutable()) {
        const QString installed =
            QStandardPaths::findExecutable(QStringLiteral("gravity-classic-panel"));
        if (installed.isEmpty())
            return false;
        program = installed;
    }

    QStringList args;
    if (QFileInfo(program).fileName() != QLatin1String("gravity-classic-panel"))
        args << QStringLiteral("--panel");

    bool signaled = false;
    for (qlonglong pid : pids) {
        if (::kill(pid_t(pid), SIGTERM) == 0)
            signaled = true;
    }
    if (!signaled)
        return false;

    // Espera breve a que terminen; el panel no guarda estado.
    for (int i = 0; i < 100; ++i) {
        bool alive = false;
        for (qlonglong pid : pids)
            alive = alive || QFile::exists(QStringLiteral("/proc/%1").arg(pid));
        if (!alive)
            break;
        QThread::msleep(10);
    }

    const auto launch = [](const QString &path, const QStringList &arguments) {
        const QString setsid = QStandardPaths::findExecutable(QStringLiteral("setsid"));
        if (!setsid.isEmpty())
            return QProcess::startDetached(setsid, QStringList{path} + arguments);
        return QProcess::startDetached(path, arguments);
    };
    if (launch(program, args))
        return true;

    // Último recurso: el lanzador instalado en el PATH.
    const QString installed =
        QStandardPaths::findExecutable(QStringLiteral("gravity-classic-panel"));
    return !installed.isEmpty() && installed != program && launch(installed, {});
}

QString xdgConfigHome()
{
    const QString v = qEnvironmentVariable("XDG_CONFIG_HOME").trimmed();
    return v.isEmpty() ? QDir::homePath() + QStringLiteral("/.config") : v;
}

QString xdgDataHome()
{
    const QString v = qEnvironmentVariable("XDG_DATA_HOME").trimmed();
    return v.isEmpty() ? QDir::homePath() + QStringLiteral("/.local/share") : v;
}

// Devuelve el nombre del gestor de ventanas en uso (via _NET_WM_NAME sobre
// _NET_SUPPORTING_WM_CHECK), o vacío si no hay ninguno.
static QString currentWmName()
{
    xcb_connection_t *c = xcb_connect(nullptr, nullptr);
    if (!c || xcb_connection_has_error(c)) {
        if (c)
            xcb_disconnect(c);
        return QString();
    }
    QString nombre;
    const xcb_screen_iterator_t it = xcb_setup_roots_iterator(xcb_get_setup(c));
    const xcb_window_t root = it.data ? it.data->root : XCB_WINDOW_NONE;
    if (root != XCB_WINDOW_NONE) {
        auto atomo = [c](const char *n) {
            return xcb_intern_atom_reply(
                c, xcb_intern_atom(c, 0, static_cast<uint16_t>(std::strlen(n)), n),
                nullptr);
        };
        xcb_intern_atom_reply_t *sup = atomo("_NET_SUPPORTING_WM_CHECK");
        if (sup) {
            xcb_window_t w = XCB_WINDOW_NONE;
            xcb_get_property_reply_t *prop = xcb_get_property_reply(
                c, xcb_get_property(c, 0, root, sup->atom, XCB_ATOM_WINDOW, 0, 1),
                nullptr);
            if (prop) {
                if (xcb_get_property_value_length(prop)
                    >= static_cast<int>(sizeof(xcb_window_t)))
                    w = *static_cast<const xcb_window_t *>(xcb_get_property_value(prop));
                std::free(prop);
            }
            std::free(sup);
            if (w != XCB_WINDOW_NONE) {
                xcb_intern_atom_reply_t *na = atomo("_NET_WM_NAME");
                xcb_intern_atom_reply_t *ua = atomo("UTF8_STRING");
                if (na) {
                    xcb_get_property_reply_t *np = xcb_get_property_reply(
                        c, xcb_get_property(c, 0, w, na->atom,
                                            ua ? ua->atom : XCB_ATOM_ANY, 0, 256),
                        nullptr);
                    if (np) {
                        nombre = QString::fromUtf8(
                            static_cast<const char *>(xcb_get_property_value(np)),
                            xcb_get_property_value_length(np));
                        std::free(np);
                    }
                    std::free(na);
                }
                if (ua)
                    std::free(ua);
            }
        }
    }
    xcb_disconnect(c);
    return nombre;
}

// ¿Se está usando (o se va a usar) KWin como gestor de ventanas?
static bool kwinEnUso()
{
    const QString nombre = currentWmName();
    if (!nombre.isEmpty())
        return nombre.contains(QStringLiteral("kwin"), Qt::CaseInsensitive);

    QString wanted = qEnvironmentVariable("STELLARBOX_WM").trimmed();
    if (wanted.isEmpty())
        wanted = globalSettings().sessionWmBin.trimmed();
    if (!wanted.isEmpty())
        return QFileInfo(wanted).fileName().contains(QStringLiteral("kwin"),
                                                     Qt::CaseInsensitive);
    for (const QString &cand : wmCandidates()) {
        if (!QStandardPaths::findExecutable(cand).isEmpty())
            return cand.contains(QStringLiteral("kwin"), Qt::CaseInsensitive);
    }
    return false;
}

// Esquema de color de KDE (Breeze claro/oscuro) usado para sincronizar KWin.
static QMap<QString, QMap<QString, QString>> esquemaKde(bool dark)
{
    auto grupo = [](const QString &bg, const QString &bgAlt,
                    const QString &fg, const QString &fgInact) {
        QMap<QString, QString> g;
        g[QStringLiteral("BackgroundNormal")]    = bg;
        g[QStringLiteral("BackgroundAlternate")] = bgAlt;
        g[QStringLiteral("ForegroundNormal")]    = fg;
        g[QStringLiteral("ForegroundInactive")]  = fgInact;
        g[QStringLiteral("ForegroundActive")]    = QStringLiteral("61,174,233");
        g[QStringLiteral("ForegroundLink")]      = QStringLiteral("29,153,243");
        g[QStringLiteral("ForegroundVisited")]   = QStringLiteral("155,89,182");
        g[QStringLiteral("ForegroundNegative")]  = QStringLiteral("218,68,83");
        g[QStringLiteral("ForegroundNeutral")]   = QStringLiteral("246,116,0");
        g[QStringLiteral("ForegroundPositive")]  = QStringLiteral("39,174,96");
        g[QStringLiteral("DecorationFocus")]     = QStringLiteral("61,174,233");
        g[QStringLiteral("DecorationHover")]     = QStringLiteral("61,174,233");
        return g;
    };
    QMap<QString, QMap<QString, QString>> m;
    if (dark) {
        m[QStringLiteral("Colors:Window")]  = grupo(QStringLiteral("49,54,59"), QStringLiteral("43,47,50"),
                                                    QStringLiteral("239,240,241"), QStringLiteral("161,169,177"));
        m[QStringLiteral("Colors:Button")]  = grupo(QStringLiteral("49,54,59"), QStringLiteral("43,47,50"),
                                                    QStringLiteral("239,240,241"), QStringLiteral("161,169,177"));
        m[QStringLiteral("Colors:View")]    = grupo(QStringLiteral("27,30,32"), QStringLiteral("35,38,41"),
                                                    QStringLiteral("239,240,241"), QStringLiteral("161,169,177"));
        m[QStringLiteral("Colors:Tooltip")] = grupo(QStringLiteral("35,38,41"), QStringLiteral("77,77,77"),
                                                    QStringLiteral("239,240,241"), QStringLiteral("161,169,177"));
    } else {
        m[QStringLiteral("Colors:Window")]  = grupo(QStringLiteral("239,240,241"), QStringLiteral("222,227,231"),
                                                    QStringLiteral("35,38,41"), QStringLiteral("112,111,111"));
        m[QStringLiteral("Colors:Button")]  = grupo(QStringLiteral("239,240,241"), QStringLiteral("222,227,231"),
                                                    QStringLiteral("35,38,41"), QStringLiteral("112,111,111"));
        m[QStringLiteral("Colors:View")]    = grupo(QStringLiteral("252,252,252"), QStringLiteral("239,240,241"),
                                                    QStringLiteral("35,38,41"), QStringLiteral("112,111,111"));
        m[QStringLiteral("Colors:Tooltip")] = grupo(QStringLiteral("249,249,249"), QStringLiteral("239,240,241"),
                                                    QStringLiteral("35,38,41"), QStringLiteral("112,111,111"));
    }
    QMap<QString, QString> sel;
    sel[QStringLiteral("BackgroundNormal")]    = QStringLiteral("61,174,233");
    sel[QStringLiteral("BackgroundAlternate")] = QStringLiteral("29,153,243");
    sel[QStringLiteral("ForegroundNormal")]    = QStringLiteral("252,252,252");
    sel[QStringLiteral("ForegroundInactive")]  = QStringLiteral("252,252,252");
    sel[QStringLiteral("ForegroundActive")]    = QStringLiteral("252,252,252");
    sel[QStringLiteral("ForegroundLink")]      = QStringLiteral("253,188,75");
    sel[QStringLiteral("ForegroundVisited")]   = QStringLiteral("155,89,182");
    sel[QStringLiteral("ForegroundNegative")]  = QStringLiteral("218,68,83");
    sel[QStringLiteral("ForegroundNeutral")]   = QStringLiteral("246,116,0");
    sel[QStringLiteral("ForegroundPositive")]  = QStringLiteral("39,174,96");
    sel[QStringLiteral("DecorationFocus")]     = QStringLiteral("61,174,233");
    sel[QStringLiteral("DecorationHover")]     = QStringLiteral("61,174,233");
    m[QStringLiteral("Colors:Selection")] = sel;

    QMap<QString, QString> wm;
    if (dark) {
        wm[QStringLiteral("activeBackground")]   = QStringLiteral("49,54,59");
        wm[QStringLiteral("activeForeground")]   = QStringLiteral("239,240,241");
        wm[QStringLiteral("inactiveBackground")] = QStringLiteral("43,47,50");
        wm[QStringLiteral("inactiveForeground")] = QStringLiteral("189,195,199");
    } else {
        wm[QStringLiteral("activeBackground")]   = QStringLiteral("222,227,231");
        wm[QStringLiteral("activeForeground")]   = QStringLiteral("35,38,41");
        wm[QStringLiteral("inactiveBackground")] = QStringLiteral("239,240,241");
        wm[QStringLiteral("inactiveForeground")] = QStringLiteral("112,111,111");
    }
    m[QStringLiteral("WM")] = wm;
    return m;
}

static QString nombreEsquemaKde(bool dark)
{
    return dark ? QStringLiteral("StellarboxDark") : QStringLiteral("StellarboxLight");
}

// Sincroniza el tema de KWin/KDE con el del escritorio. Solo actúa si KWin es
// el gestor de ventanas; respalda el esquema anterior la primera vez para poder
// restaurarlo si se desactiva la opción.
void aplicarTemaKwin(bool activo, int colorScheme)
{
    const QString kgPath     = xdgConfigHome() + QStringLiteral("/kdeglobals");
    const QString backupPath = xdgConfigHome() + QStringLiteral("/stellarbox/kde-backup.ini");

    if (!activo) {
        QSettings bk(backupPath, QSettings::IniFormat);
        if (!bk.contains(QStringLiteral("ColorScheme")))
            return;
        QSettings kg(kgPath, QSettings::IniFormat);
        const QString prev = bk.value(QStringLiteral("ColorScheme")).toString();
        if (prev.isEmpty())
            kg.remove(QStringLiteral("General/ColorScheme"));
        else
            kg.setValue(QStringLiteral("General/ColorScheme"), prev);
        kg.sync();
        bk.remove(QStringLiteral("ColorScheme"));
        bk.sync();
        return;
    }

    if (!kwinEnUso())
        return;

    const bool dark = (colorScheme != 1);
    const QMap<QString, QMap<QString, QString>> esquema = esquemaKde(dark);

    // 1) Archivo de esquema (para que los ajustes de KDE lo muestren).
    QDir().mkpath(xdgDataHome() + QStringLiteral("/color-schemes"));
    QFile f(xdgDataHome() + QStringLiteral("/color-schemes/")
            + nombreEsquemaKde(dark) + QStringLiteral(".colors"));
    if (f.open(QIODevice::WriteOnly | QIODevice::Truncate | QIODevice::Text)) {
        QString texto;
        texto += QStringLiteral("[General]\n");
        texto += QStringLiteral("Name=%1\n").arg(dark ? QStringLiteral("Stellarbox Dark")
                                                      : QStringLiteral("Stellarbox Light"));
        texto += QStringLiteral("ColorScheme=%1\n\n").arg(nombreEsquemaKde(dark));
        for (auto it = esquema.cbegin(); it != esquema.cend(); ++it) {
            texto += QStringLiteral("[%1]\n").arg(it.key());
            for (auto jt = it.value().cbegin(); jt != it.value().cend(); ++jt)
                texto += QStringLiteral("%1=%2\n").arg(jt.key(), jt.value());
            texto += QLatin1Char('\n');
        }
        f.write(texto.toUtf8());
        f.close();
    }

    // 2) Respaldo del esquema anterior (solo la primera vez).
    QDir().mkpath(xdgConfigHome() + QStringLiteral("/stellarbox"));
    QSettings kg(kgPath, QSettings::IniFormat);
    QSettings bk(backupPath, QSettings::IniFormat);
    if (!bk.contains(QStringLiteral("ColorScheme")))
        bk.setValue(QStringLiteral("ColorScheme"),
                    kg.value(QStringLiteral("General/ColorScheme")).toString());
    bk.sync();

    // 3) Colores en kdeglobals + nombre del esquema.
    for (auto it = esquema.cbegin(); it != esquema.cend(); ++it) {
        kg.beginGroup(it.key());
        for (auto jt = it.value().cbegin(); jt != it.value().cend(); ++jt)
            kg.setValue(jt.key(), jt.value());
        kg.endGroup();
    }
    kg.setValue(QStringLiteral("General/ColorScheme"), nombreEsquemaKde(dark));
    kg.sync();
}
