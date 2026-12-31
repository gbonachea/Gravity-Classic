#include "classicapproles.h"
#include "settingscontroller.h"

#include "classicconfig.h"
#include "desktopentrymodel.h"

#include <QDBusArgument>
#include <QDBusConnection>
#include <QDBusInterface>
#include <QDBusMessage>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QGuiApplication>
#include <QIcon>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonParseError>
#include <QKeySequence>
#include <QMap>
#include <QProcess>
#include <QRegularExpression>
#include <QScreen>
#include <QStandardPaths>
#include <QSysInfo>
#include <QTextStream>
#include <QTimer>

#include <algorithm>

namespace
{
struct ProcessResult
{
    int exitCode = -1;
    QByteArray out;
    QByteArray err;
};

ProcessResult runProcess(const QString &program, const QStringList &args, int timeout = 8000)
{
    ProcessResult result;
    QProcess process;
    process.start(program, args);
    if (!process.waitForFinished(timeout)) {
        process.kill();
        process.waitForFinished(500);
        return result;
    }
    result.exitCode = process.exitCode();
    result.out = process.readAllStandardOutput();
    result.err = process.readAllStandardError();
    return result;
}

bool outputReportsError(const ProcessResult &result)
{
    const QString text = QString::fromLocal8Bit(result.out + result.err);
    return text.contains(QLatin1String("error"), Qt::CaseInsensitive)
        || text.contains(QLatin1String("unknown"), Qt::CaseInsensitive)
        || text.contains(QLatin1String("failed"), Qt::CaseInsensitive);
}

QString readFileValue(const QString &path)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly | QIODevice::Text)) {
        return {};
    }
    return QString::fromLatin1(file.readAll()).trimmed();
}

QStringList defaultWidgetOrder()
{
    // Orden de referencia: reloj, rendimiento, accesos rápidos y fotografía.
    // Almacenamiento y estado se conservan como tarjetas opcionales.
    return {QStringLiteral("clock"), QStringLiteral("performance"),
            QStringLiteral("quick"), QStringLiteral("photo"),
            QStringLiteral("storage"), QStringLiteral("status")};
}

QList<int> readKGlobalAccelKeys(const QString &action)
{
    QList<int> keys;
    QDBusInterface accel(QStringLiteral("org.kde.kglobalaccel"),
                         QStringLiteral("/kglobalaccel"),
                         QStringLiteral("org.kde.KGlobalAccel"),
                         QDBusConnection::sessionBus());
    if (!accel.isValid()) {
        return keys;
    }

    const QStringList actionId = {QStringLiteral("kwin"), action,
                                  QStringLiteral("KWin"), action};
    const QDBusMessage reply = accel.call(QStringLiteral("shortcut"), actionId);
    if (reply.type() != QDBusMessage::ReplyMessage || reply.arguments().isEmpty()) {
        return keys;
    }

    const QVariant value = reply.arguments().constFirst();
    const QDBusArgument argument = value.value<QDBusArgument>();
    argument.beginArray();
    while (!argument.atEnd()) {
        int key = 0;
        argument >> key;
        if (key != 0) {
            keys.append(key);
        }
    }
    argument.endArray();
    return keys;
}

QString shortcutText(const QList<int> &keys, const QString &fallback)
{
    if (keys.isEmpty()) {
        return fallback;
    }
    return QKeySequence(keys.constFirst()).toString(QKeySequence::PortableText);
}

// ---------------------------------------------------------------------------
// Escritorios virtuales
// ---------------------------------------------------------------------------

// Permite forzar el backend de escritorios con STELLAR_WORKSPACE_BACKEND=kwin.
// Es útil para probar sin cambiar de sesión.
QString forcedWorkspaceBackend()
{
    return qEnvironmentVariable("STELLAR_WORKSPACE_BACKEND").trimmed().toLower();
}

// kscreen-doctor solo es fiable dentro de una sesión KDE. Ejecutarlo en labwc
// puede tardar varios segundos antes de fallar y bloquea la apertura del
// Centro de configuración.
bool onKDE()
{
    if (!qEnvironmentVariableIsEmpty("KDE_FULL_SESSION")) {
        return true;
    }
    return qEnvironmentVariable("XDG_CURRENT_DESKTOP")
        .contains(QStringLiteral("KDE"), Qt::CaseInsensitive);
}

} // namespace

SettingsController::SettingsController(QObject *parent)
    : QObject(parent)
    , m_settings(GravityClassic::settings())
{
    // Perfil aislado del fork. La importación del original es voluntaria
    // (GRAVITY_CLASSIC_IMPORT_ORIGINAL=1) y nunca escribe en él.
    GravityClassic::importOriginalPreferencesOnce();

    // Asegura que Qt encuentre el tema de iconos Bubble instalado por el paquete.
    QStringList paths = QIcon::themeSearchPaths();
    const QStringList extra = {
        QStringLiteral("/usr/share/icons"),
        QDir::homePath() + QStringLiteral("/.local/share/icons"),
        QDir::homePath() + QStringLiteral("/.icons"),
    };
    for (const QString &path : extra) {
        if (!paths.contains(path)) {
            paths.append(path);
        }
    }
    QIcon::setThemeSearchPaths(paths);

    // Perfil del fork: el tema propio Gravity-Classic es el predeterminado.
    // Las preferencias importadas se respetan; solo se corrigen los valores
    // de temas que no existen en esta instalación.
    QString theme = m_settings.value(QStringLiteral("iconTheme")).toString();
    if (theme.isEmpty() || theme == QLatin1String("Adwaita")
        || theme == QLatin1String("Bubble") || theme == QLatin1String("DamaDamas")) {
        theme = QStringLiteral("Gravity-Classic");
        m_settings.setValue(QStringLiteral("iconTheme"), theme);
    }
    QString cursor = m_settings.value(QStringLiteral("cursorTheme")).toString();
    if (cursor.isEmpty() || cursor == QLatin1String("Adwaita")) {
        cursor = QStringLiteral("breeze_cursors");
        m_settings.setValue(QStringLiteral("cursorTheme"), cursor);
    }

    // GravityMenu comparte esta misma lista de favoritos. Se siembra la clave
    // para que el menú y el Centro de configuración muestren lo mismo desde el
    // primer arranque.
    if (!m_settings.contains(QStringLiteral("menuFavorites"))) {
        const QStringList favorites = defaultMenuFavorites();
        if (!favorites.isEmpty()) {
            m_settings.setValue(QStringLiteral("menuFavorites"), favorites);
        }
    }

    QIcon::setThemeName(theme);
    QIcon::setFallbackThemeName(QStringLiteral("hicolor"));

    // Mantén el brillo y los escritorios sincronizados cuando cambian desde
    // las teclas del portátil, KWin o el propio Centro de configuración.
    QDBusConnection bus = QDBusConnection::sessionBus();
    bus.connect(QStringLiteral("org.kde.ScreenBrightness"),
                QStringLiteral("/org/kde/ScreenBrightness"),
                QStringLiteral("org.kde.ScreenBrightness"),
                QStringLiteral("BrightnessChanged"),
                this, SLOT(handleBrightnessChanged()));
    const QString kwin = QStringLiteral("org.kde.KWin");
    const QString desktopPath = QStringLiteral("/VirtualDesktopManager");
    const QString desktopIface = QStringLiteral("org.kde.KWin.VirtualDesktopManager");
    for (const QString &signal : {QStringLiteral("countChanged"),
                                  QStringLiteral("currentChanged"),
                                  QStringLiteral("desktopCreated"),
                                  QStringLiteral("desktopRemoved"),
                                  QStringLiteral("desktopDataChanged")}) {
        bus.connect(kwin, desktopPath, desktopIface, signal,
                    this, SLOT(refreshWorkspaces()));
    }

    primeDisplayInfo();
    refreshWorkspaces();
}

void SettingsController::reloadSettings()
{
    // QSettings cachea los valores; sync() recarga los cambios hechos por
    // otros procesos (por ejemplo, el Centro de configuración).
    m_settings.sync();
}

QString SettingsController::settingsFilePath() const
{
    return m_settings.fileName();
}

// ---------------------------------------------------------------------------
// Panel
// ---------------------------------------------------------------------------

int SettingsController::panelHeight() const
{
    return qBound(32, m_settings.value(QStringLiteral("panelHeight"), 62).toInt(), 96);
}

void SettingsController::setPanelHeight(int value)
{
    value = qBound(32, value, 96);
    if (value == panelHeight()) {
        return;
    }
    m_settings.setValue(QStringLiteral("panelHeight"), value);
    emit panelHeightChanged();
}

QString SettingsController::panelPosition() const
{
    return m_settings.value(QStringLiteral("panelPosition"), QStringLiteral("bottom")).toString();
}

void SettingsController::setPanelPosition(const QString &value)
{
    if (value != QLatin1String("top") && value != QLatin1String("bottom")) {
        return;
    }
    if (value == panelPosition()) {
        return;
    }
    m_settings.setValue(QStringLiteral("panelPosition"), value);
    emit panelPositionChanged();
}

bool SettingsController::panelAutoHide() const
{
    return m_settings.value(QStringLiteral("panelAutoHide"), false).toBool();
}

void SettingsController::setPanelAutoHide(bool value)
{
    if (value == panelAutoHide()) {
        return;
    }
    m_settings.setValue(QStringLiteral("panelAutoHide"), value);
    emit panelAutoHideChanged();
}

int SettingsController::panelOpacity() const
{
    return m_settings.value(QStringLiteral("panelOpacity"), 100).toInt();
}

void SettingsController::setPanelOpacity(int value)
{
    value = qBound(30, value, 100);
    if (value == panelOpacity()) {
        return;
    }
    m_settings.setValue(QStringLiteral("panelOpacity"), value);
    emit panelOpacityChanged();
}

bool SettingsController::panelFullWidth() const
{
    return m_settings.value(QStringLiteral("panelFullWidth"), true).toBool();
}

void SettingsController::setPanelFullWidth(bool value)
{
    if (value == panelFullWidth()) {
        return;
    }
    m_settings.setValue(QStringLiteral("panelFullWidth"), value);
    emit panelFullWidthChanged();
}

bool SettingsController::panelSquareEnds() const
{
    return m_settings.value(QStringLiteral("panelSquareEnds"), false).toBool();
}

void SettingsController::setPanelSquareEnds(bool value)
{
    if (value == panelSquareEnds()) {
        return;
    }
    m_settings.setValue(QStringLiteral("panelSquareEnds"), value);
    emit panelSquareEndsChanged();
}

// ---------------------------------------------------------------------------
// Menú
// ---------------------------------------------------------------------------

bool SettingsController::menuShowSearch() const
{
    return m_settings.value(QStringLiteral("menuShowSearch"), true).toBool();
}

void SettingsController::setMenuShowSearch(bool value)
{
    if (value == menuShowSearch()) {
        return;
    }
    m_settings.setValue(QStringLiteral("menuShowSearch"), value);
    emit menuShowSearchChanged();
}

bool SettingsController::menuShowRecent() const
{
    return m_settings.value(QStringLiteral("menuShowRecent"), true).toBool();
}

void SettingsController::setMenuShowRecent(bool value)
{
    if (value == menuShowRecent()) {
        return;
    }
    m_settings.setValue(QStringLiteral("menuShowRecent"), value);
    emit menuShowRecentChanged();
}

QStringList SettingsController::menuFavorites() const
{
    // Una lista vacía guardada explícitamente significa "sin favoritos"; solo
    // cuando la clave no existe se ofrecen los favoritos predeterminados.
    if (!m_settings.contains(QStringLiteral("menuFavorites"))) {
        return defaultMenuFavorites();
    }
    return m_settings.value(QStringLiteral("menuFavorites")).toStringList();
}

QStringList SettingsController::defaultMenuFavorites()
{
    QStringList result;
    auto &index = DesktopEntryIndex::instance();
    for (const auto &role : classicAppRoles) {
        for (const QString &id : role.desktopIds) {
            if (index.findByDesktopFile(id)) {
                result.append(id);
                break;
            }
        }
    }
    return result;
}

void SettingsController::setMenuFavorites(const QStringList &value)
{
    if (value == menuFavorites()) {
        return;
    }
    m_settings.setValue(QStringLiteral("menuFavorites"), value);
    emit menuFavoritesChanged();
}

QVariantList SettingsController::appChoices() const
{
    const QStringList favorites = menuFavorites();
    QVariantList result;
    for (const DesktopEntry &entry : DesktopEntryIndex::instance().entries()) {
        QVariantMap item;
        item.insert(QStringLiteral("file"), entry.fileName);
        item.insert(QStringLiteral("name"), entry.name);
        item.insert(QStringLiteral("icon"), entry.icon.isEmpty()
                                               ? QStringLiteral("application-x-executable")
                                               : entry.icon);
        item.insert(QStringLiteral("favorite"), favorites.contains(entry.fileName));
        result.append(item);
    }
    return result;
}

bool SettingsController::isFavorite(const QString &file) const
{
    return menuFavorites().contains(file);
}

void SettingsController::toggleFavorite(const QString &file)
{
    if (file.isEmpty()) {
        return;
    }
    QStringList favorites = menuFavorites();
    if (favorites.contains(file)) {
        favorites.removeAll(file);
    } else {
        favorites.append(file);
    }
    setMenuFavorites(favorites);
}

void SettingsController::moveFavorite(const QString &file, int delta)
{
    QStringList favorites = menuFavorites();
    const int index = favorites.indexOf(file);
    const int target = index + delta;
    if (index < 0 || target < 0 || target >= favorites.size()) {
        return;
    }
    favorites.move(index, target);
    setMenuFavorites(favorites);
}

QString SettingsController::appName(const QString &file) const
{
    for (const DesktopEntry &entry : DesktopEntryIndex::instance().entries()) {
        if (entry.fileName == file) {
            return entry.name;
        }
    }
    return file;
}

QString SettingsController::appIcon(const QString &file) const
{
    for (const DesktopEntry &entry : DesktopEntryIndex::instance().entries()) {
        if (entry.fileName == file) {
            return entry.icon.isEmpty() ? QStringLiteral("application-x-executable")
                                        : entry.icon;
        }
    }
    return QStringLiteral("application-x-executable");
}

// ---------------------------------------------------------------------------
// Widgets
// ---------------------------------------------------------------------------

bool SettingsController::widgetClock() const
{
    return m_settings.value(QStringLiteral("widgetClock"), true).toBool();
}

void SettingsController::setWidgetClock(bool value)
{
    if (value == widgetClock()) {
        return;
    }
    m_settings.setValue(QStringLiteral("widgetClock"), value);
    emit widgetsChanged();
}

bool SettingsController::widgetPerformance() const
{
    return m_settings.value(QStringLiteral("widgetPerformance"), true).toBool();
}

void SettingsController::setWidgetPerformance(bool value)
{
    if (value == widgetPerformance())
        return;
    m_settings.setValue(QStringLiteral("widgetPerformance"), value);
    emit widgetsChanged();
}

bool SettingsController::widgetQuick() const
{
    return m_settings.value(QStringLiteral("widgetQuick"), true).toBool();
}

void SettingsController::setWidgetQuick(bool value)
{
    if (value == widgetQuick())
        return;
    m_settings.setValue(QStringLiteral("widgetQuick"), value);
    emit widgetsChanged();
}

bool SettingsController::widgetPhoto() const
{
    return m_settings.value(QStringLiteral("widgetPhoto"), true).toBool();
}

void SettingsController::setWidgetPhoto(bool value)
{
    if (value == widgetPhoto())
        return;
    m_settings.setValue(QStringLiteral("widgetPhoto"), value);
    emit widgetsChanged();
}

bool SettingsController::widgetStorage() const
{
    return m_settings.value(QStringLiteral("widgetStorage"), false).toBool();
}

void SettingsController::setWidgetStorage(bool value)
{
    if (value == widgetStorage()) {
        return;
    }
    m_settings.setValue(QStringLiteral("widgetStorage"), value);
    emit widgetsChanged();
}

bool SettingsController::widgetStatus() const
{
    return m_settings.value(QStringLiteral("widgetStatus"), false).toBool();
}

void SettingsController::setWidgetStatus(bool value)
{
    if (value == widgetStatus()) {
        return;
    }
    m_settings.setValue(QStringLiteral("widgetStatus"), value);
    emit widgetsChanged();
}

QStringList SettingsController::widgetOrder() const
{
    const QStringList stored =
        m_settings.value(QStringLiteral("widgetOrder")).toStringList();
    if (stored.isEmpty()) {
        return defaultWidgetOrder();
    }
    // Sanea: solo nombres conocidos y sin duplicados.
    QStringList result;
    for (const QString &name : stored) {
        if ((name == QLatin1String("clock") || name == QLatin1String("performance")
             || name == QLatin1String("quick") || name == QLatin1String("photo")
             || name == QLatin1String("storage") || name == QLatin1String("status"))
            && !result.contains(name)) {
            result.append(name);
        }
    }
    for (const QString &name : defaultWidgetOrder()) {
        if (!result.contains(name)) {
            result.append(name);
        }
    }
    return result;
}

void SettingsController::setWidgetOrder(const QStringList &value)
{
    if (value == widgetOrder()) {
        return;
    }
    m_settings.setValue(QStringLiteral("widgetOrder"), value);
    emit widgetsChanged();
}

QStringList SettingsController::visibleWidgets() const
{
    QStringList result;
    for (const QString &name : widgetOrder()) {
        const bool enabled = name == QLatin1String("clock")       ? widgetClock()
            : name == QLatin1String("performance")                ? widgetPerformance()
            : name == QLatin1String("quick")                      ? widgetQuick()
            : name == QLatin1String("photo")                      ? widgetPhoto()
            : name == QLatin1String("storage")                    ? widgetStorage()
            : name == QLatin1String("status")                     ? widgetStatus()
                                                                  : false;
        if (enabled) {
            result.append(name);
        }
    }
    return result;
}

void SettingsController::moveWidget(const QString &name, int delta)
{
    QStringList order = widgetOrder();
    const int index = order.indexOf(name);
    const int target = index + delta;
    if (index < 0 || target < 0 || target >= order.size()) {
        return;
    }
    order.move(index, target);
    setWidgetOrder(order);
}

QString SettingsController::widgetLabel(const QString &name) const
{
    if (name == QLatin1String("clock")) {
        return tr("Reloj y clima");
    }
    if (name == QLatin1String("performance")) {
        return tr("Rendimiento");
    }
    if (name == QLatin1String("quick")) {
        return tr("Accesos rápidos");
    }
    if (name == QLatin1String("photo")) {
        return tr("Marco fotográfico");
    }
    if (name == QLatin1String("storage")) {
        return tr("Almacenamiento");
    }
    if (name == QLatin1String("status")) {
        return tr("Estado del sistema");
    }
    return name;
}

bool SettingsController::weatherAutoLocate() const
{
    return m_settings.value(QStringLiteral("weatherAutoLocate"), true).toBool();
}

void SettingsController::setWeatherAutoLocate(bool value)
{
    if (value == weatherAutoLocate()) {
        return;
    }
    m_settings.setValue(QStringLiteral("weatherAutoLocate"), value);
    emit weatherLocationChanged();
}

QString SettingsController::weatherCity() const
{
    return m_settings.value(QStringLiteral("weatherCity"),
                            QStringLiteral("Madrid")).toString();
}

void SettingsController::setWeatherCity(const QString &value)
{
    const QString city = value.trimmed();
    if (city == weatherCity()) {
        return;
    }
    m_settings.setValue(QStringLiteral("weatherCity"), city);
    emit weatherLocationChanged();
}

// ---------------------------------------------------------------------------
// Apariencia
// ---------------------------------------------------------------------------

QString SettingsController::wallpaper() const
{
    return m_settings.value(QStringLiteral("wallpaper")).toString();
}

void SettingsController::setWallpaper(const QString &value)
{
    if (value == wallpaper()) {
        return;
    }
    m_settings.setValue(QStringLiteral("wallpaper"), value);
    emit wallpaperChanged();
}

QString SettingsController::iconTheme() const
{
    return m_settings.value(QStringLiteral("iconTheme"),
                            QStringLiteral("DamaDamas")).toString();
}

void SettingsController::setIconTheme(const QString &value)
{
    if (value == iconTheme()) {
        return;
    }
    m_settings.setValue(QStringLiteral("iconTheme"), value);
    // El tema se aplica solo a los procesos del fork; guardar apariencia no
    // debe reescribir la configuración global de GTK/GNOME.
    QIcon::setThemeName(value);
    QIcon::setFallbackThemeName(QStringLiteral("DamaDamas"));
    emit iconThemeChanged();
}

QString SettingsController::cursorTheme() const
{
    return m_settings.value(QStringLiteral("cursorTheme"),
                            QStringLiteral("breeze_cursors")).toString();
}

void SettingsController::setCursorTheme(const QString &value)
{
    if (value == cursorTheme()) {
        return;
    }
    m_settings.setValue(QStringLiteral("cursorTheme"), value);
    emit cursorThemeChanged();
}

int SettingsController::cursorSize() const
{
    return m_settings.value(QStringLiteral("cursorSize"), 24).toInt();
}

void SettingsController::setCursorSize(int value)
{
    value = qBound(16, value, 64);
    if (value == cursorSize()) {
        return;
    }
    m_settings.setValue(QStringLiteral("cursorSize"), value);
    emit cursorSizeChanged();
}

bool SettingsController::desktopShowComputer() const
{
    return m_settings.value(QStringLiteral("desktopShowComputer"), true).toBool();
}

void SettingsController::setDesktopShowComputer(bool value)
{
    if (value == desktopShowComputer()) {
        return;
    }
    m_settings.setValue(QStringLiteral("desktopShowComputer"), value);
    applyDesktopIcons();
    emit desktopIconsChanged();
}

bool SettingsController::desktopShowUser() const
{
    return m_settings.value(QStringLiteral("desktopShowUser"), true).toBool();
}

void SettingsController::setDesktopShowUser(bool value)
{
    if (value == desktopShowUser()) {
        return;
    }
    m_settings.setValue(QStringLiteral("desktopShowUser"), value);
    applyDesktopIcons();
    emit desktopIconsChanged();
}

bool SettingsController::desktopShowTrash() const
{
    return m_settings.value(QStringLiteral("desktopShowTrash"), true).toBool();
}

void SettingsController::setDesktopShowTrash(bool value)
{
    if (value == desktopShowTrash()) {
        return;
    }
    m_settings.setValue(QStringLiteral("desktopShowTrash"), value);
    applyDesktopIcons();
    emit desktopIconsChanged();
}

bool SettingsController::notificationsMuted() const
{
    return m_settings.value(QStringLiteral("notificationsMuted"), false).toBool();
}

void SettingsController::setNotificationsMuted(bool value)
{
    if (value == notificationsMuted()) {
        return;
    }
    m_settings.setValue(QStringLiteral("notificationsMuted"), value);
    emit notificationsSettingsChanged();
}

bool SettingsController::notificationsTrayIcon() const
{
    return m_settings.value(QStringLiteral("notificationsTrayIcon"), true).toBool();
}

void SettingsController::setNotificationsTrayIcon(bool value)
{
    if (value == notificationsTrayIcon()) {
        return;
    }
    m_settings.setValue(QStringLiteral("notificationsTrayIcon"), value);
    emit notificationsSettingsChanged();
}

bool SettingsController::notificationsPopup() const
{
    return m_settings.value(QStringLiteral("notificationsPopup"), true).toBool();
}

void SettingsController::setNotificationsPopup(bool value)
{
    if (value == notificationsPopup()) {
        return;
    }
    m_settings.setValue(QStringLiteral("notificationsPopup"), value);
    emit notificationsSettingsChanged();
}

QString SettingsController::desktopDir() const
{
    QString dir = QStandardPaths::writableLocation(QStandardPaths::DesktopLocation);
    if (dir.isEmpty()) {
        dir = QDir::homePath() + QStringLiteral("/Desktop");
    }
    QDir().mkpath(dir);
    return dir;
}

bool SettingsController::writeDesktopEntry(const QString &fileName, const QString &name,
                                           const QString &exec, const QString &icon)
{
    const QString path = desktopDir() + QLatin1Char('/') + fileName;
    QFile file(path);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Text | QIODevice::Truncate)) {
        return false;
    }
    QTextStream out(&file);
    out << "[Desktop Entry]\n";
    out << "Type=Application\n";
    out << "Name=" << name << "\n";
    out << "Comment=Acceso de Gravity\n";
    out << "Exec=" << exec << "\n";
    out << "Icon=" << icon << "\n";
    out << "Terminal=false\n";
    out << "Categories=Utility;\n";
    out << "X-Stellar-DesktopIcon=true\n";
    file.close();
    QFile::setPermissions(path, QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner
                                    | QFile::ReadGroup | QFile::ReadOther);
    return true;
}

bool SettingsController::removeDesktopEntry(const QString &fileName)
{
    const QString path = desktopDir() + QLatin1Char('/') + fileName;
    return QFile::remove(path);
}

void SettingsController::applyDesktopIcons()
{
    if (desktopShowComputer()) {
        writeDesktopEntry(QStringLiteral("stellar-equipo.desktop"), tr("Equipo"),
                          QStringLiteral("sh -c \"xdg-open computer:/// || xdg-open /\""),
                          QStringLiteral("computer"));
    } else {
        removeDesktopEntry(QStringLiteral("stellar-equipo.desktop"));
    }

    if (desktopShowUser()) {
        writeDesktopEntry(QStringLiteral("stellar-usuario.desktop"), tr("Usuario"),
                          QStringLiteral("xdg-open %1").arg(QDir::homePath()),
                          QStringLiteral("user-home"));
    } else {
        removeDesktopEntry(QStringLiteral("stellar-usuario.desktop"));
    }

    if (desktopShowTrash()) {
        writeDesktopEntry(QStringLiteral("stellar-papelera.desktop"), tr("Papelera"),
                          QStringLiteral("xdg-open trash:///"),
                          QStringLiteral("user-trash"));
    } else {
        removeDesktopEntry(QStringLiteral("stellar-papelera.desktop"));
    }
}

bool SettingsController::pinToDesktop(const QString &desktopFile)
{
    if (desktopFile.isEmpty()) {
        return false;
    }
    for (const DesktopEntry &entry : DesktopEntryIndex::instance().entries()) {
        if (entry.fileName != desktopFile) {
            continue;
        }
        return writeDesktopEntry(entry.fileName,
                                 entry.name,
                                 entry.exec,
                                 entry.icon.isEmpty()
                                     ? QStringLiteral("application-x-executable")
                                     : entry.icon);
    }
    return false;
}

QString SettingsController::colorScheme() const
{
    return m_settings.value(QStringLiteral("colorScheme"), QStringLiteral("default")).toString();
}

void SettingsController::setColorScheme(const QString &value)
{
    if (value == colorScheme()) {
        return;
    }
    m_settings.setValue(QStringLiteral("colorScheme"), value);
    emit colorSchemeChanged();
}

// ---------------------------------------------------------------------------
// Pantalla
// ---------------------------------------------------------------------------

QString SettingsController::backlightPath() const
{
    const QDir dir(QStringLiteral("/sys/class/backlight"));
    if (!dir.exists()) {
        return {};
    }

    QString fallback;
    const QStringList names =
        dir.entryList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name);
    for (const QString &name : names) {
        const QString base = dir.filePath(name);
        if (!QFileInfo::exists(base + QStringLiteral("/brightness"))
            || !QFileInfo::exists(base + QStringLiteral("/max_brightness"))) {
            continue;
        }
        if (fallback.isEmpty()) {
            fallback = base;
        }
        if (name.startsWith(QLatin1String("amdgpu_bl"))
            || name.startsWith(QLatin1String("intel_backlight"))
            || name.startsWith(QLatin1String("acpi_video"))) {
            return base;
        }
    }
    return fallback;
}

int SettingsController::readBrightnessPercent() const
{
    // 1. sysfs (funciona si el dispositivo es escribible por el usuario).
    const QString base = backlightPath();
    if (!base.isEmpty()) {
        bool okMax = false;
        bool okCurrent = false;
        const int max = readFileValue(base + QStringLiteral("/max_brightness")).toInt(&okMax);
        const int current = readFileValue(base + QStringLiteral("/brightness")).toInt(&okCurrent);
        if (okMax && okCurrent && max > 0) {
            return qBound(0, qRound(current * 100.0 / max), 100);
        }
    }

    // 2. PowerDevil (Plasma/KWin): es la vía normal sin privilegios.
    QDBusInterface root(QStringLiteral("org.kde.ScreenBrightness"),
                        QStringLiteral("/org/kde/ScreenBrightness"),
                        QStringLiteral("org.kde.ScreenBrightness"),
                        QDBusConnection::sessionBus());
    if (root.isValid()) {
        const QString display =
            root.property("DisplaysDBusNames").toStringList().value(0);
        if (!display.isEmpty()) {
            QDBusInterface device(
                QStringLiteral("org.kde.ScreenBrightness"),
                QStringLiteral("/org/kde/ScreenBrightness/") + display,
                QStringLiteral("org.kde.ScreenBrightness.Display"),
                QDBusConnection::sessionBus());
            const int max = device.property("MaxBrightness").toInt();
            const int current = device.property("Brightness").toInt();
            if (max > 0 && current >= 0) {
                return qBound(0, qRound(current * 100.0 / max), 100);
            }
        }
    }

    // 3. KScreen: última vía de lectura, solo en sesiones KDE. Fuera de KDE
    // kscreen-doctor puede tardar varios segundos y no aporta nada.
    if (onKDE()) {
        const ProcessResult probe = runProcess(QStringLiteral("kscreen-doctor"),
                                               {QStringLiteral("-j")}, 3000);
        if (probe.exitCode == 0 && !probe.out.isEmpty()) {
            const QJsonDocument doc = QJsonDocument::fromJson(probe.out);
            for (const QJsonValue &value : doc.object().value(QStringLiteral("outputs")).toArray()) {
                const QJsonObject output = value.toObject();
                if (!output.value(QStringLiteral("enabled")).toBool()) {
                    continue;
                }
                const double brightness = output.value(QStringLiteral("brightness")).toDouble(-1.0);
                if (brightness >= 0.0) {
                    return qBound(0, qRound(brightness * 100.0), 100);
                }
            }
        }
    }

    return -1;
}

int SettingsController::brightness() const
{
    // Evita que el control vuelva al valor antiguo mientras el hardware
    // termina de aplicar el cambio (PowerDevil/KScreen son asíncronos).
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    if (m_brightnessCache >= 0 && m_brightnessCacheMs > 0
        && now - m_brightnessCacheMs < 1500) {
        return m_brightnessCache;
    }
    return readBrightnessPercent();
}

bool SettingsController::brightnessAvailable() const
{
    return brightness() >= 0;
}

bool SettingsController::writeBrightnessSysfs(int percent)
{
    const QString base = backlightPath();
    if (base.isEmpty()) {
        return false;
    }

    bool okMax = false;
    const int max = readFileValue(base + QStringLiteral("/max_brightness")).toInt(&okMax);
    if (!okMax || max <= 0) {
        return false;
    }

    QFile file(base + QStringLiteral("/brightness"));
    if (!file.open(QIODevice::WriteOnly | QIODevice::Text)) {
        return false;
    }
    const int value = qRound(percent * max / 100.0);
    return file.write(QByteArray::number(value)) > 0;
}

bool SettingsController::writeBrightnessPowerDevil(int percent)
{
    QDBusInterface root(QStringLiteral("org.kde.ScreenBrightness"),
                        QStringLiteral("/org/kde/ScreenBrightness"),
                        QStringLiteral("org.kde.ScreenBrightness"),
                        QDBusConnection::sessionBus());
    if (!root.isValid()) {
        return false;
    }

    const QString display = root.property("DisplaysDBusNames").toStringList().value(0);
    if (display.isEmpty()) {
        return false;
    }

    QDBusInterface device(QStringLiteral("org.kde.ScreenBrightness"),
                          QStringLiteral("/org/kde/ScreenBrightness/") + display,
                          QStringLiteral("org.kde.ScreenBrightness.Display"),
                          QDBusConnection::sessionBus());
    if (!device.isValid()) {
        return false;
    }

    int max = device.property("MaxBrightness").toInt();
    if (max <= 0) {
        max = 10000;
    }
    const int value = qRound(percent * max / 100.0);
    const QDBusMessage reply = device.call(QStringLiteral("SetBrightness"),
                                           value, QVariant::fromValue<uint>(0));
    return reply.type() != QDBusMessage::ErrorMessage;
}

bool SettingsController::writeBrightnessKScreen(int percent)
{
    const QString output = primaryDisplayOutput();
    if (output.isEmpty()) {
        return false;
    }
    const ProcessResult result = runProcess(
        QStringLiteral("kscreen-doctor"),
        {QStringLiteral("output.%1.brightness.%2").arg(output).arg(percent)});
    return result.exitCode == 0 && !outputReportsError(result);
}

bool SettingsController::writeBrightnessPkexec(int percent)
{
    const QString base = backlightPath();
    if (base.isEmpty()) {
        return false;
    }
    bool okMax = false;
    const int max = readFileValue(base + QStringLiteral("/max_brightness")).toInt(&okMax);
    if (!okMax || max <= 0) {
        return false;
    }
    const int value = qRound(percent * max / 100.0);
    const QString path = base + QStringLiteral("/brightness");
    QProcess process;
    process.start(QStringLiteral("pkexec"), {QStringLiteral("tee"), path});
    if (!process.waitForStarted(3000)) {
        return false;
    }
    process.write(QByteArray::number(value) + '\n');
    process.closeWriteChannel();
    process.waitForFinished(5000);
    return process.exitCode() == 0;
}

bool SettingsController::setBrightness(int percent)
{
    percent = qBound(0, percent, 100);

    bool ok = writeBrightnessSysfs(percent);
    if (!ok) {
        ok = writeBrightnessPowerDevil(percent);
    }
    if (!ok) {
        ok = writeBrightnessKScreen(percent);
    }
    if (!ok) {
        ok = writeBrightnessPkexec(percent);
    }

    if (!ok) {
        return false;
    }

    m_brightnessCache = percent;
    m_brightnessCacheMs = QDateTime::currentMSecsSinceEpoch();
    emit brightnessChanged();
    return true;
}

void SettingsController::handleBrightnessChanged()
{
    m_brightnessCache = -1;
    m_brightnessCacheMs = 0;
    emit brightnessChanged();
}

QString SettingsController::primaryDisplayOutput() const
{
    if (!m_displayOutput.isEmpty()) {
        return m_displayOutput;
    }
    if (QScreen *screen = QGuiApplication::primaryScreen()) {
        return screen->name();
    }
    return {};
}

QString SettingsController::currentDisplayModeLabel() const
{
    return m_currentModeLabel;
}

QVariantList SettingsController::displayModes() const
{
    return m_displayModes;
}

void SettingsController::primeDisplayInfo()
{
    // Información inmediata y sin procesos externos. El Centro de
    // configuración completa la lista de modos más tarde, cuando su ventana ya
    // está visible; el resto de procesos del shell no necesita esa consulta.
    applyQtDisplayInfo();
    if (!onKDE()
        && QGuiApplication::platformName().startsWith(QLatin1String("xcb"))) {
        applyXrandrDisplayInfo();
        sortDisplayModes();
    }
}

void SettingsController::applyQtDisplayInfo()
{
    QScreen *screen = QGuiApplication::primaryScreen();
    if (!screen || !m_displayModes.isEmpty()) {
        return;
    }
    if (m_displayOutput.isEmpty()) {
        m_displayOutput = screen->name();
    }
    const QRect geometry = screen->geometry();
    const int refresh = qRound(screen->refreshRate());
    if (geometry.width() <= 0 || geometry.height() <= 0) {
        return;
    }

    QVariantMap entry;
    entry.insert(QStringLiteral("output"), m_displayOutput);
    entry.insert(QStringLiteral("id"),
                 QStringLiteral("%1x%2").arg(geometry.width()).arg(geometry.height()));
    entry.insert(QStringLiteral("name"),
                 QStringLiteral("%1x%2").arg(geometry.width()).arg(geometry.height()));
    entry.insert(QStringLiteral("width"), geometry.width());
    entry.insert(QStringLiteral("height"), geometry.height());
    entry.insert(QStringLiteral("refresh"), refresh);
    entry.insert(QStringLiteral("current"), true);
    m_displayModes.append(entry);
    m_currentModeLabel = tr("%1 × %2 · %3 Hz").arg(geometry.width())
                             .arg(geometry.height()).arg(refresh);
}

void SettingsController::applyXrandrDisplayInfo()
{
    if (!QGuiApplication::platformName().startsWith(QLatin1String("xcb"))) {
        return;
    }

    const ProcessResult xrandr = runProcess(QStringLiteral("xrandr"),
                                            {QStringLiteral("--query")}, 3000);
    const QStringList lines =
        QString::fromLocal8Bit(xrandr.out).split(QLatin1Char('\n'));
    QString firstConnected;
    QString selectedOutput = m_displayOutput;
    for (const QString &line : lines) {
        if (!line.contains(QLatin1String(" connected"))) {
            continue;
        }
        const QString name = line.section(QLatin1Char(' '), 0, 0);
        if (firstConnected.isEmpty()) {
            firstConnected = name;
        }
        if (line.contains(QLatin1String(" primary"))) {
            selectedOutput = name;
        }
    }
    if (selectedOutput.isEmpty()) {
        selectedOutput = firstConnected;
    }

    QVariantList modes;
    QString label;
    bool inSelected = false;
    QSet<QString> seen;
    for (const QString &line : lines) {
        if (!line.isEmpty() && !line.at(0).isSpace()) {
            inSelected = line.contains(QLatin1String(" connected"))
                && line.section(QLatin1Char(' '), 0, 0) == selectedOutput;
            continue;
        }
        if (!inSelected) {
            continue;
        }
        const QString trimmed = line.trimmed();
        const QStringList parts =
            trimmed.split(QRegularExpression(QStringLiteral("\\s+")),
                          Qt::SkipEmptyParts);
        if (parts.size() < 2 || !parts.constFirst().contains(QLatin1Char('x'))) {
            continue;
        }
        const QString modeName = parts.constFirst();
        const int width = modeName.section(QLatin1Char('x'), 0, 0).toInt();
        const int height = modeName.section(QLatin1Char('x'), 1, 1).toInt();
        const int refresh = qRound(parts.at(1).toDouble());
        if (width <= 0 || height <= 0 || seen.contains(modeName)) {
            continue;
        }
        seen.insert(modeName);

        const bool current = trimmed.contains(QLatin1Char('*'));
        QVariantMap entry;
        entry.insert(QStringLiteral("output"), selectedOutput);
        entry.insert(QStringLiteral("id"), modeName);
        entry.insert(QStringLiteral("name"), modeName);
        entry.insert(QStringLiteral("width"), width);
        entry.insert(QStringLiteral("height"), height);
        entry.insert(QStringLiteral("refresh"), refresh);
        entry.insert(QStringLiteral("current"), current);
        modes.append(entry);
        if (current) {
            label = tr("%1 × %2 · %3 Hz").arg(width).arg(height).arg(refresh);
        }
    }

    if (modes.isEmpty()) {
        return;
    }
    m_displayOutput = selectedOutput;
    m_displayModes = modes;
    if (!label.isEmpty()) {
        m_currentModeLabel = label;
    }
}

bool SettingsController::applyKScreenInfo(const QByteArray &json)
{
    const QJsonDocument doc = QJsonDocument::fromJson(json);
    const QString qtPrimary = QGuiApplication::primaryScreen()
        ? QGuiApplication::primaryScreen()->name() : QString();

    QJsonObject selected;
    QString selectedName;
    const QJsonArray outputs = doc.object().value(QStringLiteral("outputs")).toArray();
    for (const QJsonValue &value : outputs) {
        const QJsonObject output = value.toObject();
        if (!output.value(QStringLiteral("enabled")).toBool()
            || !output.value(QStringLiteral("connected")).toBool()) {
            continue;
        }
        const QString name = output.value(QStringLiteral("name")).toString();
        if (name.isEmpty()) {
            continue;
        }
        if (selectedName.isEmpty()) {
            selected = output;
            selectedName = name;
        }
        if (!qtPrimary.isEmpty() && name == qtPrimary) {
            selected = output;
            selectedName = name;
            break;
        }
    }

    if (selected.isEmpty()) {
        return false;
    }

    QVariantList modes;
    QString label;
    const QString currentId = selected.value(QStringLiteral("currentModeId")).toString();
    QSet<QString> seen;
    for (const QJsonValue &modeValue
         : selected.value(QStringLiteral("modes")).toArray()) {
        const QJsonObject mode = modeValue.toObject();
        const QJsonObject size = mode.value(QStringLiteral("size")).toObject();
        const int width = size.value(QStringLiteral("width")).toInt();
        const int height = size.value(QStringLiteral("height")).toInt();
        const int refresh =
            qRound(mode.value(QStringLiteral("refreshRate")).toDouble());
        // Se muestran todos los modos que anuncia la pantalla. Los muy
        // pequeños pueden recortar el shell, pero la decisión es del usuario.
        if (width <= 0 || height <= 0) {
            continue;
        }
        const QString key = QStringLiteral("%1x%2@%3")
                                .arg(width).arg(height).arg(refresh);
        if (seen.contains(key)) {
            continue;
        }
        seen.insert(key);

        const bool current = mode.value(QStringLiteral("id")).toString() == currentId;
        QVariantMap entry;
        entry.insert(QStringLiteral("output"), selectedName);
        entry.insert(QStringLiteral("id"), mode.value(QStringLiteral("id")).toString());
        entry.insert(QStringLiteral("name"), mode.value(QStringLiteral("name")).toString());
        entry.insert(QStringLiteral("width"), width);
        entry.insert(QStringLiteral("height"), height);
        entry.insert(QStringLiteral("refresh"), refresh);
        entry.insert(QStringLiteral("current"), current);
        modes.append(entry);

        if (current) {
            label = tr("%1 × %2 · %3 Hz").arg(width).arg(height).arg(refresh);
        }
    }

    if (modes.isEmpty()) {
        return false;
    }
    m_displayOutput = selectedName;
    m_displayModes = modes;
    if (!label.isEmpty()) {
        m_currentModeLabel = label;
    }
    return true;
}

void SettingsController::sortDisplayModes()
{
    std::sort(m_displayModes.begin(), m_displayModes.end(),
              [](const QVariant &a, const QVariant &b) {
                  const QVariantMap ma = a.toMap();
                  const QVariantMap mb = b.toMap();
                  const int areaA = ma.value(QStringLiteral("width")).toInt()
                      * ma.value(QStringLiteral("height")).toInt();
                  const int areaB = mb.value(QStringLiteral("width")).toInt()
                      * mb.value(QStringLiteral("height")).toInt();
                  if (areaA != areaB) {
                      return areaA > areaB;
                  }
                  return ma.value(QStringLiteral("width")).toInt()
                      > mb.value(QStringLiteral("width")).toInt();
              });
}

void SettingsController::startDisplayProbe()
{
    if (!onKDE() || m_displayProbe) {
        return;
    }

    m_displayProbe = new QProcess(this);
    connect(m_displayProbe, &QProcess::errorOccurred, this,
            [this](QProcess::ProcessError) {
                if (!m_displayProbe) {
                    return;
                }
                m_displayProbe->deleteLater();
                m_displayProbe = nullptr;
            });
    connect(m_displayProbe,
            QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished),
            this, [this](int exitCode, QProcess::ExitStatus status) {
                QProcess *process = m_displayProbe;
                if (!process) {
                    return;
                }
                m_displayProbe = nullptr;
                const QByteArray output = process->readAllStandardOutput();
                const bool ok = status == QProcess::NormalExit && exitCode == 0
                    && applyKScreenInfo(output);
                process->deleteLater();
                if (ok) {
                    sortDisplayModes();
                    emit displayChanged();
                }
            });
    // Nunca deja un proceso colgado bloqueando la interfaz.
    QTimer::singleShot(4000, this, [this] {
        if (m_displayProbe) {
            m_displayProbe->kill();
        }
    });
    m_displayProbe->start(QStringLiteral("kscreen-doctor"), {QStringLiteral("-j")});
}

void SettingsController::refreshDisplayInfo()
{
    m_displayOutput.clear();
    m_currentModeLabel.clear();
    m_displayModes.clear();

    // Primero la información de Qt, siempre disponible. Después se completa
    // con KScreen de forma asíncrona o con xrandr en X11.
    applyQtDisplayInfo();
    if (onKDE()) {
        startDisplayProbe();
    } else {
        applyXrandrDisplayInfo();
    }
    sortDisplayModes();
    emit displayChanged();
}

bool SettingsController::setDisplayMode(const QString &output, const QString &mode)
{
    if (output.isEmpty() || mode.isEmpty()) {
        return false;
    }

    bool usedKScreen = false;
    if (onKDE()) {
        const ProcessResult probe = runProcess(QStringLiteral("kscreen-doctor"),
                                               {QStringLiteral("-j")}, 3000);
        if (probe.exitCode == 0 && !probe.out.isEmpty()) {
            QString modeId = mode;
            for (const QVariant &value : m_displayModes) {
                const QVariantMap entry = value.toMap();
                if (entry.value(QStringLiteral("output")).toString() != output) {
                    continue;
                }
                if (entry.value(QStringLiteral("id")).toString() == mode
                    || entry.value(QStringLiteral("name")).toString() == mode
                    || (QStringLiteral("%1x%2")
                            .arg(entry.value(QStringLiteral("width")).toInt())
                            .arg(entry.value(QStringLiteral("height")).toInt()) == mode)) {
                    modeId = entry.value(QStringLiteral("id")).toString();
                    break;
                }
            }
            const ProcessResult result = runProcess(
                QStringLiteral("kscreen-doctor"),
                {QStringLiteral("output.%1.mode.%2").arg(output, modeId)}, 4000);
            usedKScreen = result.exitCode == 0 && !outputReportsError(result);
        }
    }

    bool ok = usedKScreen;
    if (!ok) {
        QString xrandrMode = mode;
        for (const QVariant &value : m_displayModes) {
            const QVariantMap entry = value.toMap();
            if (entry.value(QStringLiteral("output")).toString() == output
                && entry.value(QStringLiteral("id")).toString() == mode) {
                xrandrMode = entry.value(QStringLiteral("name")).toString();
                break;
            }
        }
        const ProcessResult result = runProcess(
            QStringLiteral("xrandr"),
            {QStringLiteral("--output"), output, QStringLiteral("--mode"), xrandrMode});
        ok = result.exitCode == 0 && !outputReportsError(result);
    }

    if (ok) {
        // KWin aplica el modo de forma asíncrona; relee la información un
        // instante después para que el selector muestre el estado real.
        QTimer::singleShot(700, this, [this] { refreshDisplayInfo(); });
    }
    return ok;
}

// ---------------------------------------------------------------------------
// Escritorios de trabajo (KWin VirtualDesktopManager)
//
// labwc no expone una API para que una app cliente liste o cambie escritorios,
// así que en la sesión labwc esta sección queda deshabilitada.
// ---------------------------------------------------------------------------

void SettingsController::refreshWorkspaces()
{
    QVariantList list;
    QString current;
    bool available = false;
    QString backend;
    bool creatable = false;
    bool removable = false;
    bool shortcuts = false;

    const QString forced = forcedWorkspaceBackend();

    // KWin expone la lista de escritorios como a(uss), un tipo que Qt D-Bus no
    // demarshala sin registrar el struct (y que además cambió de firma entre
    // versiones). Leemos la lista de kwinrc, que es la fuente estable, y el
    // escritorio activo por el método currentDesktop().
    QDBusInterface kwin(QStringLiteral("org.kde.KWin"),
                        QStringLiteral("/KWin"),
                        QStringLiteral("org.kde.KWin"),
                        QDBusConnection::sessionBus());
    const bool useKWin = kwin.isValid()
        && (forced.isEmpty() || forced == QLatin1String("kwin"));

    if (useKWin) {
        available = true;
        int currentIndex = 0;
        const QDBusMessage reply = kwin.call(QStringLiteral("currentDesktop"));
        if (reply.type() == QDBusMessage::ReplyMessage
            && !reply.arguments().isEmpty()) {
            currentIndex = reply.arguments().constFirst().toInt();
        }

        QMap<int, QString> ids;
        QMap<int, QString> names;
        int number = 0;

        QFile config(QDir::homePath() + QStringLiteral("/.config/kwinrc"));
        if (config.open(QIODevice::ReadOnly | QIODevice::Text)) {
            QTextStream stream(&config);
            bool inDesktops = false;
            while (!stream.atEnd()) {
                const QString line = stream.readLine().trimmed();
                if (line.startsWith(QLatin1Char('['))) {
                    inDesktops = line == QLatin1String("[Desktops]");
                    continue;
                }
                if (!inDesktops || line.isEmpty() || line.startsWith(QLatin1Char('#'))) {
                    continue;
                }
                const int separator = line.indexOf(QLatin1Char('='));
                if (separator < 0) {
                    continue;
                }
                const QString key = line.left(separator).trimmed();
                const QString value = line.mid(separator + 1).trimmed();
                if (key == QLatin1String("Number")) {
                    number = value.toInt();
                } else if (key.startsWith(QLatin1String("Id_"))) {
                    ids.insert(key.mid(3).toInt(), value);
                } else if (key.startsWith(QLatin1String("Name_"))) {
                    names.insert(key.mid(5).toInt(), value);
                }
            }
        }

        if (number <= 0) {
            number = ids.size();
        }

        for (int i = 1; i <= number; ++i) {
            const QString id = ids.value(i);
            if (id.isEmpty()) {
                continue;
            }
            const QString name = names.value(i, tr("Área de trabalho %1").arg(i));
            QVariantMap entry;
            entry.insert(QStringLiteral("id"), id);
            entry.insert(QStringLiteral("name"), name);
            entry.insert(QStringLiteral("position"), i - 1);
            entry.insert(QStringLiteral("current"), i == currentIndex);
            list.append(entry);
            if (i == currentIndex) {
                current = id;
            }
        }

        backend = QStringLiteral("kwin");
        creatable = true;
        removable = true;
        shortcuts = true;
    }
    m_workspacesAvailable = available;
    m_workspaceBackend = backend;
    m_workspacesCreatable = creatable;
    m_workspacesRemovable = removable;
    m_workspaceShortcutsAvailable = shortcuts;
    m_workspaceCount = list.size();
    m_currentWorkspaceId = current;
    m_workspaces = list;
    emit workspacesChanged();
}

int SettingsController::workspaceCount() const
{
    return m_workspaceCount;
}

QString SettingsController::currentWorkspaceId() const
{
    return m_currentWorkspaceId;
}

bool SettingsController::workspacesAvailable() const
{
    return m_workspacesAvailable;
}

QString SettingsController::workspaceBackend() const
{
    return m_workspaceBackend;
}

bool SettingsController::workspacesCreatable() const
{
    return m_workspacesCreatable;
}

bool SettingsController::workspacesRemovable() const
{
    return m_workspacesRemovable;
}

bool SettingsController::workspaceShortcutsAvailable() const
{
    return m_workspaceShortcutsAvailable;
}

QVariantList SettingsController::workspaces() const
{
    return m_workspaces;
}

bool SettingsController::createWorkspace(const QString &name)
{
    if (m_workspaceBackend != QLatin1String("kwin")) {
        return false;
    }

    QDBusInterface manager(QStringLiteral("org.kde.KWin"),
                           QStringLiteral("/VirtualDesktopManager"),
                           QStringLiteral("org.kde.KWin.VirtualDesktopManager"),
                           QDBusConnection::sessionBus());
    if (!manager.isValid()) {
        return false;
    }

    const QString newName = name.trimmed().isEmpty()
        ? tr("Área de trabalho %1").arg(m_workspaceCount + 1)
        : name.trimmed();
    const QDBusMessage reply = manager.call(
        QStringLiteral("createDesktop"),
        QVariant::fromValue<uint>(m_workspaceCount), newName);
    if (reply.type() == QDBusMessage::ErrorMessage) {
        return false;
    }

    // El atajo se instala al crear el primer escritorio adicional, para que el
    // cambio entre escritorios funcione sin configuración manual.
    enableWorkspaceShortcuts();
    QTimer::singleShot(150, this, &SettingsController::refreshWorkspaces);
    QTimer::singleShot(600, this, &SettingsController::refreshWorkspaces);
    return true;
}

bool SettingsController::removeWorkspace(const QString &id)
{
    if (m_workspaceBackend != QLatin1String("kwin")) {
        return false;
    }
    if (id.isEmpty() || m_workspaceCount <= 1) {
        return false;
    }
    QDBusInterface manager(QStringLiteral("org.kde.KWin"),
                           QStringLiteral("/VirtualDesktopManager"),
                           QStringLiteral("org.kde.KWin.VirtualDesktopManager"),
                           QDBusConnection::sessionBus());
    if (!manager.isValid()) {
        return false;
    }
    const QDBusMessage reply =
        manager.call(QStringLiteral("removeDesktop"), id);
    if (reply.type() == QDBusMessage::ErrorMessage) {
        return false;
    }
    QTimer::singleShot(150, this, &SettingsController::refreshWorkspaces);
    QTimer::singleShot(600, this, &SettingsController::refreshWorkspaces);
    return true;
}

bool SettingsController::activateWorkspace(const QString &id)
{
    if (id.isEmpty()) {
        return false;
    }

    if (m_workspaceBackend != QLatin1String("kwin")) {
        return false;
    }

    // KWin solo acepta el índice (1-based) en setCurrentDesktop(); la lista
    // local conserva el orden de kwinrc.
    int index = -1;
    for (int i = 0; i < m_workspaces.size(); ++i) {
        if (m_workspaces.at(i).toMap().value(QStringLiteral("id")).toString() == id) {
            index = i;
            break;
        }
    }
    if (index < 0) {
        return false;
    }

    QDBusInterface kwin(QStringLiteral("org.kde.KWin"),
                        QStringLiteral("/KWin"),
                        QStringLiteral("org.kde.KWin"),
                        QDBusConnection::sessionBus());
    if (!kwin.isValid()) {
        return false;
    }
    const QDBusMessage reply =
        kwin.call(QStringLiteral("setCurrentDesktop"), index + 1);
    if (reply.type() == QDBusMessage::ErrorMessage) {
        return false;
    }
    QTimer::singleShot(120, this, &SettingsController::refreshWorkspaces);
    return true;
}

bool SettingsController::setNextWorkspace()
{
    if (m_workspaceCount <= 0) {
        return false;
    }
    int index = -1;
    for (int i = 0; i < m_workspaces.size(); ++i) {
        if (m_workspaces.at(i).toMap().value(QStringLiteral("current")).toBool()) {
            index = i;
            break;
        }
    }
    const int next = (index + 1) % m_workspaceCount;
    return activateWorkspace(
        m_workspaces.at(next).toMap().value(QStringLiteral("id")).toString());
}

bool SettingsController::setPreviousWorkspace()
{
    if (m_workspaceCount <= 0) {
        return false;
    }
    int index = 0;
    for (int i = 0; i < m_workspaces.size(); ++i) {
        if (m_workspaces.at(i).toMap().value(QStringLiteral("current")).toBool()) {
            index = i;
            break;
        }
    }
    const int previous = (index - 1 + m_workspaceCount) % m_workspaceCount;
    return activateWorkspace(
        m_workspaces.at(previous).toMap().value(QStringLiteral("id")).toString());
}

bool SettingsController::enableWorkspaceShortcuts()
{
    if (m_workspaceBackend != QLatin1String("kwin")) {
        return false;
    }

    QDBusInterface accel(QStringLiteral("org.kde.kglobalaccel"),
                         QStringLiteral("/kglobalaccel"),
                         QStringLiteral("org.kde.KGlobalAccel"),
                         QDBusConnection::sessionBus());
    if (!accel.isValid()) {
        return false;
    }

    const auto assign = [&accel](const QString &action, int key) {
        const QStringList actionId = {QStringLiteral("kwin"), action,
                                      QStringLiteral("KWin"), action};
        QList<int> keys = readKGlobalAccelKeys(action);
        if (!keys.contains(key)) {
            keys.append(key);
        }
        const QDBusMessage reply =
            accel.call(QStringLiteral("setForeignShortcut"), actionId,
                       QVariant::fromValue(keys));
        return reply.type() != QDBusMessage::ErrorMessage;
    };

    const int nextKey = int(Qt::CTRL) | int(Qt::ALT) | int(Qt::Key_Right);
    const int previousKey = int(Qt::CTRL) | int(Qt::ALT) | int(Qt::Key_Left);
    const bool nextOk = assign(QStringLiteral("Switch to Next Desktop"), nextKey);
    const bool previousOk =
        assign(QStringLiteral("Switch to Previous Desktop"), previousKey);
    return nextOk && previousOk;
}

QString SettingsController::workspaceShortcutNext() const
{
    if (m_workspaceBackend != QLatin1String("kwin")) {
        return {};
    }
    return shortcutText(readKGlobalAccelKeys(QStringLiteral("Switch to Next Desktop")),
                        QStringLiteral("Ctrl+Alt+→"));
}

QString SettingsController::workspaceShortcutPrevious() const
{
    if (m_workspaceBackend != QLatin1String("kwin")) {
        return {};
    }
    return shortcutText(readKGlobalAccelKeys(QStringLiteral("Switch to Previous Desktop")),
                        QStringLiteral("Ctrl+Alt+←"));
}

// ---------------------------------------------------------------------------
// Teclado
// ---------------------------------------------------------------------------

int SettingsController::repeatDelay() const
{
    return m_settings.value(QStringLiteral("repeatDelay"), 500).toInt();
}

void SettingsController::setRepeatDelay(int value)
{
    value = qBound(100, value, 1000);
    if (value == repeatDelay()) {
        return;
    }
    m_settings.setValue(QStringLiteral("repeatDelay"), value);
    gsettings(QStringLiteral("org.gnome.desktop.peripherals.keyboard"),
              QStringLiteral("repeat-delay"), QString::number(value));
    emit repeatDelayChanged();
}

int SettingsController::repeatRate() const
{
    return m_settings.value(QStringLiteral("repeatRate"), 25).toInt();
}

void SettingsController::setRepeatRate(int value)
{
    value = qBound(10, value, 100);
    if (value == repeatRate()) {
        return;
    }
    m_settings.setValue(QStringLiteral("repeatRate"), value);
    gsettings(QStringLiteral("org.gnome.desktop.peripherals.keyboard"),
              QStringLiteral("repeat-interval"), QString::number(value));
    emit repeatRateChanged();
}

// ---------------------------------------------------------------------------
// Ratón / touchpad
// ---------------------------------------------------------------------------

double SettingsController::mouseSpeed() const
{
    return m_settings.value(QStringLiteral("mouseSpeed"), 0.0).toDouble();
}

void SettingsController::setMouseSpeed(double value)
{
    value = qBound(-1.0, value, 1.0);
    if (qFuzzyCompare(value + 1.0, mouseSpeed() + 1.0)) {
        return;
    }
    m_settings.setValue(QStringLiteral("mouseSpeed"), value);
    gsettings(QStringLiteral("org.gnome.desktop.peripherals.mouse"),
              QStringLiteral("speed"), QString::number(value));
    emit mouseSpeedChanged();
}

bool SettingsController::mouseNaturalScroll() const
{
    return m_settings.value(QStringLiteral("mouseNaturalScroll"), false).toBool();
}

void SettingsController::setMouseNaturalScroll(bool value)
{
    if (value == mouseNaturalScroll()) {
        return;
    }
    m_settings.setValue(QStringLiteral("mouseNaturalScroll"), value);
    gsettings(QStringLiteral("org.gnome.desktop.peripherals.mouse"),
              QStringLiteral("natural-scroll"), value ? QStringLiteral("true")
                                                      : QStringLiteral("false"));
    emit mouseNaturalScrollChanged();
}

bool SettingsController::touchpadEnabled() const
{
    return m_settings.value(QStringLiteral("touchpadEnabled"), true).toBool();
}

void SettingsController::setTouchpadEnabled(bool value)
{
    if (value == touchpadEnabled()) {
        return;
    }
    m_settings.setValue(QStringLiteral("touchpadEnabled"), value);
    gsettings(QStringLiteral("org.gnome.desktop.peripherals.touchpad"),
              QStringLiteral("send-events"),
              value ? QStringLiteral("enabled") : QStringLiteral("disabled"));
    emit touchpadEnabledChanged();
}

bool SettingsController::touchpadTapToClick() const
{
    return m_settings.value(QStringLiteral("touchpadTapToClick"), true).toBool();
}

void SettingsController::setTouchpadTapToClick(bool value)
{
    if (value == touchpadTapToClick()) {
        return;
    }
    m_settings.setValue(QStringLiteral("touchpadTapToClick"), value);
    gsettings(QStringLiteral("org.gnome.desktop.peripherals.touchpad"),
              QStringLiteral("tap-to-click"), value ? QStringLiteral("true")
                                                    : QStringLiteral("false"));
    emit touchpadTapToClickChanged();
}

bool SettingsController::touchpadNaturalScroll() const
{
    return m_settings.value(QStringLiteral("touchpadNaturalScroll"), false).toBool();
}

void SettingsController::setTouchpadNaturalScroll(bool value)
{
    if (value == touchpadNaturalScroll()) {
        return;
    }
    m_settings.setValue(QStringLiteral("touchpadNaturalScroll"), value);
    gsettings(QStringLiteral("org.gnome.desktop.peripherals.touchpad"),
              QStringLiteral("natural-scroll"), value ? QStringLiteral("true")
                                                      : QStringLiteral("false"));
    emit touchpadNaturalScrollChanged();
}

// ---------------------------------------------------------------------------
// Utilidades
// ---------------------------------------------------------------------------

void SettingsController::gsettings(const QString &schema, const QString &key,
                                   const QString &value)
{
    QProcess::startDetached(QStringLiteral("gsettings"),
                           {QStringLiteral("set"), schema, key, value});
}

QString SettingsController::runCommand(const QString &program, const QStringList &args)
{
    QProcess process;
    process.start(program, args);
    if (!process.waitForFinished(8000)) {
        return QStringLiteral("timeout");
    }
    return QString::fromLocal8Bit(process.readAllStandardOutput()).trimmed()
        + QString::fromLocal8Bit(process.readAllStandardError()).trimmed();
}

QStringList SettingsController::listIconThemes()
{
    QStringList result;
    const QStringList roots = {
        QStringLiteral("/usr/share/icons"),
        QDir::homePath() + QStringLiteral("/.icons"),
        QDir::homePath() + QStringLiteral("/.local/share/icons"),
    };
    for (const QString &root : roots) {
        QDir dir(root);
        if (!dir.exists()) {
            continue;
        }
        for (const QString &entry : dir.entryList(QDir::Dirs | QDir::NoDotAndDotDot)) {
            const QString index = dir.filePath(entry) + QStringLiteral("/index.theme");
            if (QFileInfo::exists(index) && !result.contains(entry)) {
                result.append(entry);
            }
        }
    }
    result.sort();
    return result;
}

QStringList SettingsController::listCursorThemes()
{
    return listIconThemes();
}

QStringList SettingsController::listDisplayOutputs()
{
    QStringList result;
    if (onKDE()) {
        const ProcessResult probe = runProcess(QStringLiteral("kscreen-doctor"),
                                               {QStringLiteral("-j")}, 3000);
        if (probe.exitCode == 0 && !probe.out.isEmpty()) {
            const QJsonDocument doc = QJsonDocument::fromJson(probe.out);
            for (const QJsonValue &value : doc.object().value(QStringLiteral("outputs")).toArray()) {
                const QJsonObject output = value.toObject();
                if (output.value(QStringLiteral("connected")).toBool()) {
                    const QString name = output.value(QStringLiteral("name")).toString();
                    if (!name.isEmpty() && !result.contains(name)) {
                        result.append(name);
                    }
                }
            }
        }
    }
    if (!result.isEmpty()) {
        return result;
    }

    const QString output = runCommand(QStringLiteral("xrandr"), {});
    for (const QString &line : output.split(QLatin1Char('\n'))) {
        if (line.contains(QLatin1String(" connected"))) {
            const QString name = line.section(QLatin1Char(' '), 0, 0);
            if (!name.isEmpty()) {
                result.append(name);
            }
        }
    }
    return result;
}

QString SettingsController::currentDateTime()
{
    return QDateTime::currentDateTime().toString(QStringLiteral("dddd, d MMMM yyyy  hh:mm"));
}

void SettingsController::setAutoTime(bool enabled)
{
    QProcess::startDetached(QStringLiteral("timedatectl"),
                           {QStringLiteral("set-ntp"), enabled ? QStringLiteral("true")
                                                              : QStringLiteral("false")});
}

void SettingsController::setTimeZone(const QString &zone)
{
    if (zone.isEmpty()) {
        return;
    }
    QProcess::startDetached(QStringLiteral("timedatectl"),
                           {QStringLiteral("set-timezone"), zone});
}

void SettingsController::setKeyboardLayout(const QString &layout)
{
    if (layout.isEmpty()) {
        return;
    }
    QProcess::startDetached(QStringLiteral("setxkbmap"), {layout});
    gsettings(QStringLiteral("org.gnome.desktop.input-sources"),
              QStringLiteral("sources"),
              QStringLiteral("[('xkb', '%1')]").arg(layout));
}

QStringList SettingsController::powerProfiles()
{
    const QString output = runCommand(QStringLiteral("powerprofilesctl"),
                                     {QStringLiteral("list")});
    QStringList result;
    for (const QString &line : output.split(QLatin1Char('\n'))) {
        QString trimmed = line.trimmed();
        if (trimmed.isEmpty()) {
            continue;
        }
        trimmed.remove(QChar('*'));
        trimmed = trimmed.trimmed();
        if (!trimmed.isEmpty() && !result.contains(trimmed)) {
            result.append(trimmed);
        }
    }
    return result;
}

void SettingsController::setPowerProfile(const QString &profile)
{
    if (profile.isEmpty()) {
        return;
    }
    QProcess::startDetached(QStringLiteral("powerprofilesctl"),
                           {QStringLiteral("set"), profile});
}

QString SettingsController::currentPowerProfile()
{
    return runCommand(QStringLiteral("powerprofilesctl"), {QStringLiteral("get")}).trimmed();
}

QStringList SettingsController::listFonts()
{
    const QString output = runCommand(QStringLiteral("fc-list"),
                                     {QStringLiteral(":family")});
    QStringList result;
    for (const QString &line : output.split(QLatin1Char('\n'))) {
        const QString family = line.section(QLatin1Char(':'), 0, 0).trimmed();
        if (!family.isEmpty() && !result.contains(family)) {
            result.append(family);
        }
    }
    result.sort();
    return result;
}

void SettingsController::setFont(const QString &font)
{
    if (font.isEmpty()) {
        return;
    }
    gsettings(QStringLiteral("org.gnome.desktop.interface"),
              QStringLiteral("font-name"), font);
}

QStringList SettingsController::listKeyboardShortcuts()
{
    const QString output = runCommand(
        QStringLiteral("gsettings"),
        {QStringLiteral("list-keys"),
         QStringLiteral("org.gnome.settings-daemon.plugins.media-keys")});
    return output.split(QLatin1Char('\n'), Qt::SkipEmptyParts);
}

void SettingsController::openSystemKeyboardSettings()
{
    QProcess::startDetached(QStringLiteral("gnome-control-center"),
                           {QStringLiteral("keyboard")});
}

QString SettingsController::hostName() const
{
    return QSysInfo::machineHostName();
}

QString SettingsController::kernelVersion() const
{
    return QSysInfo::kernelVersion();
}

QString SettingsController::sessionType() const
{
    return qEnvironmentVariable("XDG_SESSION_TYPE", QStringLiteral("unknown"));
}

QString SettingsController::desktopName() const
{
    return qEnvironmentVariable("XDG_CURRENT_DESKTOP", QStringLiteral("Gravity"));
}

QString SettingsController::uptime() const
{
    const QString raw = readFileValue(QStringLiteral("/proc/uptime"));
    const double seconds = raw.section(QLatin1Char(' '), 0, 0).toDouble();
    if (seconds <= 0) {
        return {};
    }
    const int total = int(seconds);
    const int hours = total / 3600;
    const int minutes = (total % 3600) / 60;
    return tr("%1 h %2 min").arg(hours).arg(minutes);
}

void SettingsController::openTerminal()
{
    const QStringList candidates = {
        QStringLiteral("x-terminal-emulator"),
        QStringLiteral("konsole"),
        QStringLiteral("gnome-terminal"),
        QStringLiteral("alacritty"),
        QStringLiteral("foot"),
        QStringLiteral("xterm"),
    };
    for (const QString &program : candidates) {
        const QString path = QStandardPaths::findExecutable(program);
        if (!path.isEmpty()) {
            QProcess::startDetached(path, {});
            return;
        }
    }
}

void SettingsController::applyAll()
{
    // Vuelca los cambios a disco antes de reiniciar los componentes: los
    // procesos nuevos (panel, menú, widgets) leen el archivo de configuración
    // al arrancar y no verían los valores aún en memoria.
    m_settings.sync();

    // La apariencia propia del fork se queda en su perfil y se aplica a sus
    // procesos; el resto de ajustes del sistema sí se delegan a GSettings.
    QIcon::setThemeName(iconTheme());

    gsettings(QStringLiteral("org.gnome.desktop.peripherals.keyboard"),
              QStringLiteral("repeat-delay"), QString::number(repeatDelay()));
    gsettings(QStringLiteral("org.gnome.desktop.peripherals.keyboard"),
              QStringLiteral("repeat-interval"), QString::number(repeatRate()));

    gsettings(QStringLiteral("org.gnome.desktop.peripherals.mouse"),
              QStringLiteral("speed"), QString::number(mouseSpeed()));
    gsettings(QStringLiteral("org.gnome.desktop.peripherals.mouse"),
              QStringLiteral("natural-scroll"),
              mouseNaturalScroll() ? QStringLiteral("true") : QStringLiteral("false"));

    gsettings(QStringLiteral("org.gnome.desktop.peripherals.touchpad"),
              QStringLiteral("send-events"),
              touchpadEnabled() ? QStringLiteral("enabled") : QStringLiteral("disabled"));
    gsettings(QStringLiteral("org.gnome.desktop.peripherals.touchpad"),
              QStringLiteral("tap-to-click"),
              touchpadTapToClick() ? QStringLiteral("true") : QStringLiteral("false"));
    gsettings(QStringLiteral("org.gnome.desktop.peripherals.touchpad"),
              QStringLiteral("natural-scroll"),
              touchpadNaturalScroll() ? QStringLiteral("true") : QStringLiteral("false"));

    applyDesktopIcons();

    // El brillo no se guarda en la configuración: se reaplica el valor actual
    // del hardware para que «Aplicar» no lo deje a medias.
    const int currentBrightness = readBrightnessPercent();
    if (currentBrightness >= 0) {
        setBrightness(currentBrightness);
    }

}
