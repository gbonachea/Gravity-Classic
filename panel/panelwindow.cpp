#include "classicapproles.h"
#include "panelwindow.h"
#include "pinnedapps.h"

#include "clock.h"
#include "applauncher.h"
#include "classicconfig.h"
#include "desktopentrymodel.h"
#include "glassdialog.h"
#include "menuipc.h"
#include "notificationclient.h"
#include "settingscontroller.h"
#include "shellsurface.h"
#include "stellaripcclient.h"
#include "stellarui.h"
#include "systemmanager.h"
#include "systemstatus.h"
#include "toplevelmodel.h"

#include <QAction>
#include <QApplication>
#include <QDBusArgument>
#include <QDBusConnection>
#include <QDBusConnectionInterface>
#include <QDBusInterface>
#include <QDBusMessage>
#include <QDBusObjectPath>
#include <QDBusPendingCallWatcher>
#include <QDBusReply>
#include <QDBusServiceWatcher>
#include <QDBusVariant>
#include <QDate>
#include <QDateTime>
#include <QEnterEvent>
#include <QFileInfo>
#include <QFileSystemWatcher>
#include <QFontMetrics>
#include <QFrame>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QImage>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QLocale>
#include <QMenu>
#include <QProcess>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPersistentModelIndex>
#include <QPixmap>
#include <QPushButton>
#include <QScreen>
#include <QSet>
#include <QShowEvent>
#include <QTimer>
#include <QToolButton>
#include <QVBoxLayout>
#include <QWheelEvent>
#include <QWindow>

#include <cstring>
#include <functional>

namespace
{

QLabel *makeLabel(const QString &text, int size = 11, bool bold = false,
                  const QString &objectName = QString())
{
    auto *label = new QLabel(text);
    label->setFont(Stellar::Ui::font(size, bold));
    if (!objectName.isEmpty())
        label->setObjectName(objectName);
    if (objectName == QLatin1String("sectionLabel")) {
        label->setStyleSheet(QStringLiteral(
            "color: #c6dcf7; font-size: 10px; font-weight: 600; letter-spacing: 1px;"));
    }
    return label;
}

QPushButton *makeButton(const QString &text, QWidget *parent = nullptr)
{
    auto *button = new QPushButton(text, parent);
    button->setCursor(Qt::PointingHandCursor);
    return button;
}

QFrame *makeDivider(QWidget *parent = nullptr)
{
    auto *line = new QFrame(parent);
    line->setFrameShape(QFrame::HLine);
    line->setFrameShadow(QFrame::Plain);
    line->setFixedHeight(1);
    line->setStyleSheet(QStringLiteral("background: rgba(46,143,199,255); border: none;"));
    return line;
}

QString capitalize(const QString &text)
{
    if (text.isEmpty())
        return text;
    return text.left(1).toUpper() + text.mid(1);
}

constexpr auto SniWatcherService = "org.kde.StatusNotifierWatcher";
constexpr auto SniWatcherPath = "/StatusNotifierWatcher";
constexpr auto SniWatcherInterface = "org.kde.StatusNotifierWatcher";
constexpr auto SniItemInterface = "org.kde.StatusNotifierItem";
constexpr auto SniDefaultItemPath = "/StatusNotifierItem";
constexpr auto SniHostService = "org.gravityclassic.StatusNotifierHost";
constexpr auto PropertiesInterface = "org.freedesktop.DBus.Properties";
constexpr auto DBusMenuInterface = "com.canonical.dbusmenu";

// IconPixmap es a(iiay): bytes ARGB32 en orden de red. Solo se convierte
// cuando el tamaño y la payload son coherentes; nunca se inventa un pixmap.
bool decodePixmapStruct(const QVariant &value, int &width, int &height, QByteArray &bytes)
{
    if (value.userType() == qMetaTypeId<QDBusArgument>()) {
        QDBusArgument argument = value.value<QDBusArgument>();
        argument >> width >> height >> bytes;
        return true;
    }
    const QVariantList list = value.toList();
    if (list.size() < 3)
        return false;
    width = list.at(0).toInt();
    height = list.at(1).toInt();
    bytes = list.at(2).toByteArray();
    return true;
}

QPixmap pixmapFromIconPixmap(const QVariant &value)
{
    QPixmap best;
    int bestArea = 0;

    const auto consider = [&best, &bestArea](int width, int height, const QByteArray &bytes) {
        if (width <= 0 || height <= 0 || width > 512 || height > 512)
            return;
        const int needed = width * height * 4;
        if (bytes.size() < needed || width * height <= bestArea)
            return;

        QByteArray ordered;
        ordered.resize(needed);
        const uchar *in = reinterpret_cast<const uchar *>(bytes.constData());
        uchar *out = reinterpret_cast<uchar *>(ordered.data());
#if Q_BYTE_ORDER == Q_LITTLE_ENDIAN
        for (int i = 0; i < needed; i += 4) {
            out[i] = in[i + 3];
            out[i + 1] = in[i + 2];
            out[i + 2] = in[i + 1];
            out[i + 3] = in[i];
        }
#else
        std::memcpy(out, in, size_t(needed));
#endif
        QImage image(reinterpret_cast<const uchar *>(ordered.constData()), width, height,
                     QImage::Format_ARGB32);
        if (image.isNull())
            return;
        best = QPixmap::fromImage(image.copy());
        bestArea = width * height;
    };

    if (value.userType() == qMetaTypeId<QDBusArgument>()) {
        QDBusArgument argument = value.value<QDBusArgument>();
        argument.beginArray();
        while (!argument.atEnd()) {
            int width = 0;
            int height = 0;
            QByteArray bytes;
            argument.beginStructure();
            argument >> width >> height >> bytes;
            argument.endStructure();
            consider(width, height, bytes);
        }
        argument.endArray();
        return best;
    }

    for (const QVariant &item : value.toList()) {
        int width = 0;
        int height = 0;
        QByteArray bytes;
        if (decodePixmapStruct(item, width, height, bytes))
            consider(width, height, bytes);
    }
    return best;
}

bool decodeDbusMenuItem(const QVariant &value, int &id, QVariantMap &properties,
                        QVariantList &children)
{
    if (value.userType() == qMetaTypeId<QDBusArgument>()) {
        QDBusArgument argument = value.value<QDBusArgument>();
        argument >> id >> properties >> children;
        return true;
    }
    const QVariantList list = value.toList();
    if (list.size() < 3)
        return false;
    id = list.at(0).toInt();
    properties = list.at(1).toMap();
    children = list.at(2).toList();
    return true;
}

void fillDbusMenu(QMenu *menu, const QVariantList &items, const QString &service,
                  const QString &path)
{
    for (const QVariant &value : items) {
        int id = 0;
        QVariantMap properties;
        QVariantList children;
        if (!decodeDbusMenuItem(value, id, properties, children))
            continue;
        if (!properties.value(QStringLiteral("visible"), true).toBool())
            continue;

        const QString type = properties.value(QStringLiteral("type")).toString();
        const QString label = properties.value(QStringLiteral("label")).toString();
        if (type == QLatin1String("separator")) {
            menu->addSeparator();
            continue;
        }
        if (label.isEmpty())
            continue;

        QAction *action = nullptr;
        if (!children.isEmpty()) {
            QMenu *submenu = menu->addMenu(label);
            fillDbusMenu(submenu, children, service, path);
            action = submenu->menuAction();
        } else {
            action = menu->addAction(label);
            if (properties.contains(QStringLiteral("toggle-state"))) {
                action->setCheckable(true);
                action->setChecked(properties.value(QStringLiteral("toggle-state")).toInt() != 0);
            }
            const auto clicked = [service, path, id] {
                QDBusMessage message = QDBusMessage::createMethodCall(
                    service, path, QLatin1String(DBusMenuInterface), QStringLiteral("Event"));
                message << id << QStringLiteral("clicked") << QVariant()
                        << uint(QDateTime::currentSecsSinceEpoch());
                QDBusConnection::sessionBus().asyncCall(message);
            };
            QObject::connect(action, &QAction::triggered, menu, clicked);
        }
        if (action)
            action->setEnabled(properties.value(QStringLiteral("enabled"), true).toBool());
    }
}

// Devuelve false cuando no hay DBusMenu real: en ese caso el cliente usa el
// ContextMenu del propio SNI, nunca un menú inventado por el panel.
bool showDbusMenu(const QString &service, const QString &path, const QPoint &pos)
{
    if (service.isEmpty() || path.isEmpty())
        return false;
    QDBusInterface interface(service, path, QLatin1String(DBusMenuInterface),
                             QDBusConnection::sessionBus());
    if (!interface.isValid())
        return false;
    const QDBusReply<QVariant> reply = interface.call(
        QStringLiteral("GetLayout"), 0, -1,
        QStringList{QStringLiteral("type"), QStringLiteral("label"),
                    QStringLiteral("enabled"), QStringLiteral("visible"),
                    QStringLiteral("toggle-state")});
    if (!reply.isValid())
        return false;

    int id = 0;
    QVariantMap properties;
    QVariantList children;
    if (!decodeDbusMenuItem(reply.value(), id, properties, children) || children.isEmpty())
        return false;

    QMenu menu;
    fillDbusMenu(&menu, children, service, path);
    if (menu.isEmpty())
        return false;
    menu.exec(pos);
    return true;
}

enum class TrayKind {
    Wifi,
    Volume,
    Battery,
    Notifications,
    Clock,
};

/*!
 * Barra de nivel reutilizable para volumen y batería. Con `interactive`
 * convierte los clics y arrastres en un porcentaje.
 */
class LevelBar final : public QWidget
{
public:
    explicit LevelBar(QWidget *parent = nullptr)
        : QWidget(parent)
    {
        setFixedHeight(12);
        setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    }

    void setLevel(int level, bool charging = false)
    {
        const int value = qBound(0, level, 100);
        if (m_level == value && m_charging == charging)
            return;
        m_level = value;
        m_charging = charging;
        update();
    }

    void setSeekCallback(std::function<void(int)> callback) { m_seek = std::move(callback); }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);

        const QRectF track = QRectF(rect()).adjusted(0, 0, 0, -1);
        painter.setPen(Qt::NoPen);
        painter.setBrush(QColor(0xff, 0xff, 0xff, 0x26));
        painter.drawRoundedRect(track, 6, 6);

        const qreal fraction = qBound(0.0, m_level / 100.0, 1.0);
        if (fraction <= 0.0)
            return;

        const QRectF fill(track.left(), track.top(),
                          qMax<qreal>(6, track.width() * fraction), track.height());
        QLinearGradient gradient(fill.topLeft(), fill.topRight());
        if (m_charging) {
            gradient.setColorAt(0.0, QColor(0x42, 0xc4, 0x6e));
            gradient.setColorAt(1.0, QColor(0x2a, 0x9d, 0x55));
        } else {
            gradient.setColorAt(0.0, QColor(0x59, 0xaa, 0xff));
            gradient.setColorAt(1.0, QColor(0x2a, 0x7c, 0xf0));
        }
        painter.setBrush(gradient);
        painter.drawRoundedRect(fill, fill.height() / 2, fill.height() / 2);
    }

    void mousePressEvent(QMouseEvent *event) override
    {
        if (m_seek && event->button() == Qt::LeftButton) {
            seek(event->position().x());
            event->accept();
            return;
        }
        QWidget::mousePressEvent(event);
    }

    void mouseMoveEvent(QMouseEvent *event) override
    {
        if (m_seek && (event->buttons() & Qt::LeftButton)) {
            seek(event->position().x());
            event->accept();
            return;
        }
        QWidget::mouseMoveEvent(event);
    }

private:
    void seek(qreal x)
    {
        if (width() <= 0)
            return;
        const int percent = qRound(qBound<qreal>(0.0, x / width(), 1.0) * 100.0);
        m_seek(percent);
    }

    int m_level = 0;
    bool m_charging = false;
    std::function<void(int)> m_seek;
};

} // namespace

// ===========================================================================
// StatusNotifierWatcher / StatusNotifierItem (D-Bus real)
// ===========================================================================

StatusNotifierWatcherAdaptor::StatusNotifierWatcherAdaptor(StatusNotifierManager *manager,
                                                           QObject *parent)
    : QObject(parent)
    , m_manager(manager)
{
}

QStringList StatusNotifierWatcherAdaptor::registeredItems() const
{
    return m_manager ? m_manager->registeredItems() : QStringList();
}

bool StatusNotifierWatcherAdaptor::hostRegistered() const
{
    return m_manager && m_manager->hostRegistered();
}

int StatusNotifierWatcherAdaptor::protocolVersion() const
{
    return 1;
}

void StatusNotifierWatcherAdaptor::RegisterStatusNotifierItem(const QString &serviceOrPath)
{
    if (!m_manager || serviceOrPath.isEmpty())
        return;

    QString service = message().service();
    QString path = serviceOrPath;
    if (!serviceOrPath.startsWith(QLatin1Char('/'))) {
        // Formato antiguo: el argumento es el nombre de servicio y el objeto
        // vive en la ruta estándar.
        service = serviceOrPath;
        path = QLatin1String(SniDefaultItemPath);
    } else if (service.isEmpty()) {
        return;
    }
    m_manager->addItem(service, path);
}

void StatusNotifierWatcherAdaptor::RegisterStatusNotifierHost(const QString &service)
{
    if (!m_manager)
        return;
    // Se guarda el servicio real del llamador; el argumento del protocolo no
    // se acepta como identidad si el bus dice otra cosa.
    const QString caller = message().service();
    const QString host = caller.isEmpty() ? service : caller;
    if (host.isEmpty())
        return;
    const bool wasEmpty = !m_manager->hostRegistered();
    m_manager->registerHost(host);
    if (wasEmpty)
        emit StatusNotifierHostRegistered();
}

StatusNotifierItemClient::StatusNotifierItemClient(const QString &service, const QString &path,
                                                   QObject *parent)
    : QObject(parent)
    , m_service(service)
    , m_path(path)
{
    QDBusConnection bus = QDBusConnection::sessionBus();
    m_serviceWatcher = new QDBusServiceWatcher(this);
    m_serviceWatcher->setConnection(bus);
    m_serviceWatcher->setWatchedServices({service});
    m_serviceWatcher->setWatchMode(QDBusServiceWatcher::WatchForOwnerChange);
    connect(m_serviceWatcher, &QDBusServiceWatcher::serviceOwnerChanged, this,
            &StatusNotifierItemClient::handleOwnerChanged);

    bus.connect(service, path, QLatin1String(PropertiesInterface),
                QStringLiteral("PropertiesChanged"), QString(), this,
                SLOT(handlePropertiesChanged(QString,QVariantMap,QStringList)));
    for (const char *signal : {"NewIcon", "NewTitle", "NewStatus", "NewMenu",
                               "NewIconThemePath", "NewToolTip"}) {
        bus.connect(service, path, QLatin1String(SniItemInterface),
                    QLatin1String(signal), QString(), this, SLOT(handleItemSignal()));
    }
}

StatusNotifierItemClient::~StatusNotifierItemClient() = default;

void StatusNotifierItemClient::applyProperties(const QVariantMap &properties)
{
    const QString title = properties.value(QStringLiteral("Title")).toString();
    const QString status = properties.value(QStringLiteral("Status")).toString();
    const QString iconName = properties.value(QStringLiteral("IconName")).toString();
    const QVariant menuValue = properties.value(QStringLiteral("Menu"));
    const QString menuPath = menuValue.userType() == qMetaTypeId<QDBusObjectPath>()
        ? menuValue.value<QDBusObjectPath>().path()
        : menuValue.toString();
    const bool itemIsMenu = properties.value(QStringLiteral("ItemIsMenu")).toBool();
    const QVariant rawPixmap = properties.value(QStringLiteral("IconPixmap"));

    QPixmap icon = pixmapFromIconPixmap(rawPixmap);
    if (icon.isNull() && !iconName.isEmpty())
        icon = QIcon::fromTheme(iconName).pixmap(22, 22);

    const bool propertiesChanged = title != m_title || status != m_status || iconName != m_iconName
        || menuPath != m_menuPath || itemIsMenu != m_itemIsMenu || icon.cacheKey() != m_icon.cacheKey();
    m_title = title;
    m_status = status;
    m_iconName = iconName;
    m_menuPath = menuPath.isEmpty() ? QString() : menuPath;
    m_itemIsMenu = itemIsMenu;
    m_icon = icon;
    if (propertiesChanged)
        emit changed();
}

void StatusNotifierItemClient::refresh()
{
    QDBusMessage message = QDBusMessage::createMethodCall(
        m_service, m_path, QLatin1String(PropertiesInterface), QStringLiteral("GetAll"));
    message << QLatin1String(SniItemInterface);
    QDBusPendingCallWatcher *watcher =
        new QDBusPendingCallWatcher(QDBusConnection::sessionBus().asyncCall(message), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this,
            &StatusNotifierItemClient::onGetAllFinished);
}

void StatusNotifierItemClient::onGetAllFinished(QDBusPendingCallWatcher *watcher)
{
    const QDBusPendingReply<QVariantMap> reply(*watcher);
    if (reply.isValid())
        applyProperties(reply.value());
    watcher->deleteLater();
}

void StatusNotifierItemClient::handlePropertiesChanged(const QString &interfaceName,
                                                       const QVariantMap &changed,
                                                       const QStringList &invalidated)
{
    Q_UNUSED(invalidated)
    if (interfaceName != QLatin1String(SniItemInterface) || changed.isEmpty())
        return;
    // PropertiesChanged no incluye todas las propiedades: volver a leerlas
    // mantiene el botón sincronizado con el servicio real.
    refresh();
}

void StatusNotifierItemClient::handleItemSignal()
{
    refresh();
}

void StatusNotifierItemClient::handleOwnerChanged(const QString &service,
                                                  const QString &oldOwner,
                                                  const QString &newOwner)
{
    Q_UNUSED(service)
    if (oldOwner.isEmpty())
        return;
    if (newOwner.isEmpty())
        emit gone();
    else
        refresh();
}

bool StatusNotifierItemClient::invokeItemMethod(const QString &method,
                                                const QVariantList &arguments) const
{
    QDBusConnection bus = QDBusConnection::sessionBus();
    QDBusInterface interface(m_service, m_path, QLatin1String(SniItemInterface), bus);
    const QByteArray signature = method == QLatin1String("Scroll")
        ? QByteArray("Scroll(int,QString)")
        : method.toLatin1() + QByteArray("(int,int)");
    if (!interface.isValid()
        || interface.metaObject()->indexOfMethod(signature.constData()) < 0) {
        return false;
    }
    QDBusMessage message =
        QDBusMessage::createMethodCall(m_service, m_path, QLatin1String(SniItemInterface), method);
    for (const QVariant &argument : arguments)
        message << argument;
    bus.asyncCall(message);
    return true;
}

void StatusNotifierItemClient::activate(const QPoint &pos)
{
    invokeItemMethod(QStringLiteral("Activate"), {pos.x(), pos.y()});
}

void StatusNotifierItemClient::contextMenu(const QPoint &pos)
{
    invokeItemMethod(QStringLiteral("ContextMenu"), {pos.x(), pos.y()});
}

void StatusNotifierItemClient::scroll(int delta, const QString &orientation)
{
    invokeItemMethod(QStringLiteral("Scroll"), {delta, orientation});
}

void StatusNotifierItemClient::showMenu(const QPoint &pos)
{
    if (showDbusMenu(m_service, m_menuPath, pos))
        return;
    // Sin DBusMenu real se delega al propio item; no se construye un menú
    // simulado con entradas inventadas.
    contextMenu(pos);
}

StatusNotifierDiscovery::StatusNotifierDiscovery(StatusNotifierManager *manager,
                                                 const QString &path, QObject *parent)
    : QObject(parent)
    , m_manager(manager)
    , m_path(path)
{
    QDBusConnection bus = QDBusConnection::sessionBus();
    QDBusConnectionInterface *iface = bus.interface();
    if (!iface)
        return;
    const QStringList names = iface->registeredServiceNames().value();
    for (const QString &name : names) {
        if (name == QLatin1String(SniWatcherService) || name == QLatin1String(SniHostService)
            || name.startsWith(QLatin1String("org.freedesktop.DBus"))) {
            continue;
        }
        QDBusMessage message = QDBusMessage::createMethodCall(
            name, m_path, QLatin1String(PropertiesInterface), QStringLiteral("Get"));
        message << QLatin1String(SniItemInterface) << QStringLiteral("Title");
        auto *watcher = new QDBusPendingCallWatcher(bus.asyncCall(message), this);
        watcher->setProperty("sniService", name);
        ++m_pending;
        connect(watcher, &QDBusPendingCallWatcher::finished, this,
                &StatusNotifierDiscovery::onFinished);
    }
    if (m_pending == 0)
        deleteLater();
}

void StatusNotifierDiscovery::onFinished(QDBusPendingCallWatcher *watcher)
{
    if (m_manager && !m_found) {
        const QDBusPendingReply<QDBusVariant> reply(*watcher);
        if (reply.isValid() && !reply.value().variant().toString().isEmpty()) {
            m_found = true;
            m_manager->addItem(watcher->property("sniService").toString(), m_path);
        }
    }
    watcher->deleteLater();
    if (--m_pending <= 0)
        deleteLater();
}

StatusNotifierManager::StatusNotifierManager(QObject *parent)
    : QObject(parent)
{
}

StatusNotifierManager::~StatusNotifierManager()
{
    QDBusConnection bus = QDBusConnection::sessionBus();
    if (m_ownsWatcher) {
        bus.unregisterObject(QLatin1String(SniWatcherPath));
        if (QDBusConnectionInterface *iface = bus.interface())
            iface->unregisterService(QLatin1String(SniWatcherService));
    }
    if (m_hostNameRegistered) {
        if (QDBusConnectionInterface *iface = bus.interface())
            iface->unregisterService(QLatin1String(SniHostService));
    }
    qDeleteAll(m_items);
    m_items.clear();
}

void StatusNotifierManager::start()
{
    QDBusConnection bus = QDBusConnection::sessionBus();
    if (!bus.isConnected())
        return;

    m_watcherOwnerWatch = new QDBusServiceWatcher(this);
    m_watcherOwnerWatch->setConnection(bus);
    m_watcherOwnerWatch->setWatchedServices({QLatin1String(SniWatcherService)});
    m_watcherOwnerWatch->setWatchMode(QDBusServiceWatcher::WatchForOwnerChange);
    connect(m_watcherOwnerWatch, &QDBusServiceWatcher::serviceOwnerChanged, this,
            &StatusNotifierManager::onWatcherOwnerChanged);

    tryBecomeWatcher();
}

QStringList StatusNotifierManager::registeredItems() const
{
    QStringList result;
    for (StatusNotifierItemClient *client : m_items)
        result.append(client->service() + client->path());
    return result;
}

bool StatusNotifierManager::hostRegistered() const
{
    return !m_hostServices.isEmpty();
}

void StatusNotifierManager::registerHost(const QString &service)
{
    if (service.isEmpty() || m_hostServices.contains(service))
        return;
    m_hostServices.insert(service);
}

void StatusNotifierManager::tryBecomeWatcher()
{
    QDBusConnection bus = QDBusConnection::sessionBus();
    QDBusConnectionInterface *iface = bus.interface();
    if (!iface)
        return;

    // Comprobar ambos métodos antes de registrar: nunca se roba un nombre
    // ajeno ni se lanza un segundo watcher.
    const bool registered = iface->isServiceRegistered(QLatin1String(SniWatcherService)).value();
    const bool listed = iface->registeredServiceNames().value().contains(
        QLatin1String(SniWatcherService));
    if (registered || listed) {
        connectExternalWatcher();
        return;
    }

    m_adaptor = new StatusNotifierWatcherAdaptor(this, this);
    const auto flags = QDBusConnection::ExportAllSlots | QDBusConnection::ExportAllSignals
        | QDBusConnection::ExportAllProperties;
    if (!bus.registerObject(QLatin1String(SniWatcherPath), m_adaptor, flags)) {
        delete m_adaptor;
        m_adaptor = nullptr;
        connectExternalWatcher();
        return;
    }
    const QDBusReply<QDBusConnectionInterface::RegisterServiceReply> reply =
        iface->registerService(QLatin1String(SniWatcherService),
                               QDBusConnectionInterface::DontQueueService);
    if (!reply.isValid()
        || reply.value() != QDBusConnectionInterface::ServiceRegistered) {
        // Carrera: otro watcher se registró primero. Retirar el objeto y
        // conectarse como cliente.
        bus.unregisterObject(QLatin1String(SniWatcherPath));
        delete m_adaptor;
        m_adaptor = nullptr;
        connectExternalWatcher();
        return;
    }
    m_ownsWatcher = true;

    // Registrar al panel como host real con su propio nombre, sin tocar
    // org.freedesktop.Notifications ni org.gravityclassic.Notifications.
    const auto hostReply = iface->registerService(QLatin1String(SniHostService),
                                                  QDBusConnectionInterface::DontQueueService);
    if (hostReply.isValid() && hostReply.value() == QDBusConnectionInterface::ServiceRegistered) {
        m_hostNameRegistered = true;
    }
    if (m_hostNameRegistered)
        registerHost(bus.baseService());
}

void StatusNotifierManager::connectExternalWatcher()
{
    QDBusConnection bus = QDBusConnection::sessionBus();
    bus.connect(QLatin1String(SniWatcherService), QLatin1String(SniWatcherPath),
                QLatin1String(SniWatcherInterface), QStringLiteral("StatusNotifierItemRegistered"),
                QStringLiteral("s"), this, SLOT(onWatcherItemRegistered(QString)));
    bus.connect(QLatin1String(SniWatcherService), QLatin1String(SniWatcherPath),
                QLatin1String(SniWatcherInterface),
                QStringLiteral("StatusNotifierItemUnregistered"), QStringLiteral("s"), this,
                SLOT(onWatcherItemUnregistered(QString)));
    requestWatcherItems();

    QDBusConnectionInterface *iface = bus.interface();
    if (iface) {
        const auto reply = iface->registerService(QLatin1String(SniHostService),
                                                  QDBusConnectionInterface::DontQueueService);
        if (reply.isValid() && reply.value() == QDBusConnectionInterface::ServiceRegistered) {
            m_hostNameRegistered = true;
        }
    }
    if (m_hostNameRegistered) {
        auto request = QDBusMessage::createMethodCall(QLatin1String(SniWatcherService),
            QLatin1String(SniWatcherPath), QLatin1String(SniWatcherInterface),
            QStringLiteral("RegisterStatusNotifierHost"));
        request << QString::fromLatin1(SniHostService);
        bus.asyncCall(request);
    }
}

void StatusNotifierManager::requestWatcherItems()
{
    QDBusMessage message = QDBusMessage::createMethodCall(
        QLatin1String(SniWatcherService), QLatin1String(SniWatcherPath),
        QLatin1String(PropertiesInterface), QStringLiteral("Get"));
    message << QLatin1String(SniWatcherInterface)
            << QStringLiteral("RegisteredStatusNotifierItems");
    auto *watcher = new QDBusPendingCallWatcher(
        QDBusConnection::sessionBus().asyncCall(message), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this,
            &StatusNotifierManager::onWatcherItemsFinished);
}

void StatusNotifierManager::onWatcherItemsFinished(QDBusPendingCallWatcher *watcher)
{
    const QDBusPendingReply<QDBusVariant> reply(*watcher);
    if (reply.isValid()) {
        const QStringList paths = reply.value().variant().toStringList();
        for (const QString &path : paths) {
            if (!path.isEmpty())
                onWatcherItemRegistered(path);
        }
    }
    watcher->deleteLater();
}

void StatusNotifierManager::onWatcherItemRegistered(const QString &value)
{
    if (value.isEmpty())
        return;
    const int slash = value.indexOf(QLatin1Char('/'));
    if (slash == 0) {
        // Algunos watchers publican solo la ruta del objeto. Se busca el
        // servicio real que responde a la interfaz, sin inventar identidades.
        discoverItemService(value);
        return;
    }
    addItem(value.left(slash), slash < 0 ? QString::fromLatin1(SniDefaultItemPath)
                                         : value.mid(slash));
}

void StatusNotifierManager::onWatcherItemUnregistered(const QString &value)
{
    const QList<StatusNotifierItemClient *> clients = m_items.values();
    for (StatusNotifierItemClient *client : clients) {
        if (client->service() + client->path() == value || client->service() == value)
            removeClient(client);
    }
}

void StatusNotifierManager::onWatcherOwnerChanged(const QString &service,
                                                  const QString &oldOwner,
                                                  const QString &newOwner)
{
    Q_UNUSED(service)
    if (oldOwner.isEmpty())
        return;
    if (newOwner.isEmpty()) {
        clearItems();
        if (!m_ownsWatcher)
            tryBecomeWatcher();
    }
}

void StatusNotifierManager::discoverItemService(const QString &path)
{
    for (StatusNotifierItemClient *client : m_items) {
        if (client->path() == path)
            return;
    }
    new StatusNotifierDiscovery(this, path, this);
}

void StatusNotifierManager::addItem(const QString &service, const QString &path)
{
    if (service.isEmpty() || path.isEmpty())
        return;
    for (StatusNotifierItemClient *client : m_items) {
        if (client->service() == service && client->path() == path)
            return;
    }
    auto *client = new StatusNotifierItemClient(service, path, this);
    m_items.insert(service + QLatin1Char('\x1f') + path, client);
    connect(client, &StatusNotifierItemClient::gone, this, [this, client] {
        removeClient(client);
    });
    client->refresh();
    connect(client, &StatusNotifierItemClient::changed, this, &StatusNotifierManager::itemsChanged);
    if (m_ownsWatcher)
        emit m_adaptor->StatusNotifierItemRegistered(service + path);
    emit itemsChanged();
}

void StatusNotifierManager::removeItem(const QString &service, const QString &path)
{
    for (StatusNotifierItemClient *client : m_items) {
        if (client->service() == service && client->path() == path) {
            removeClient(client);
            return;
        }
    }
}

void StatusNotifierManager::removeClient(StatusNotifierItemClient *client)
{
    if (!client || !m_items.contains(m_items.key(client)))
        return;
    m_items.remove(m_items.key(client));
    if (m_ownsWatcher)
        emit m_adaptor->StatusNotifierItemUnregistered(client->service() + client->path());
    client->deleteLater();
    emit itemsChanged();
}

void StatusNotifierManager::clearItems()
{
    if (m_items.isEmpty())
        return;
    const QList<StatusNotifierItemClient *> clients = m_items.values();
    m_items.clear();
    for (StatusNotifierItemClient *client : clients)
        client->deleteLater();
    emit itemsChanged();
}

// ===========================================================================
// Franja sensible al puntero para mostrar el panel oculto
// ===========================================================================

/*!
 * Ventana fina (3 px) anclada al mismo borde que el panel. Solo se muestra
 * cuando el panel está oculto; al entrar el puntero, pide que reaparezca. Es
 * una superficie layer-shell independiente porque una ventana oculta no puede
 * recibir eventos de ratón.
 */
class PanelTrigger final : public QWidget
{
public:
    explicit PanelTrigger(QWidget *parent = nullptr)
        : QWidget(parent)
    {
        setWindowFlags(Qt::FramelessWindowHint | Qt::Tool | Qt::NoDropShadowWindowHint
                       | Qt::WindowDoesNotAcceptFocus);
        setObjectName(QStringLiteral("panelAutoHideTrigger"));
        setAttribute(Qt::WA_TranslucentBackground);
        setAttribute(Qt::WA_NoSystemBackground);
        setMouseTracking(true);
        resize(1, 3);
    }

    std::function<void()> activated;

    void applySurface(QScreen *screen, bool atTop)
    {
        if (screen)
            setScreen(screen);
        m_atTop = atTop;
        resize(screen ? screen->geometry().width() : 1, 3);
        winId();
        if (QWindow *handle = windowHandle()) {
            Stellar::applyLayerSurface(handle, Stellar::SurfaceRole::PanelTrigger, screen,
                                       atTop, height(), true);
        }
    }

protected:
    void paintEvent(QPaintEvent *) override
    {
        // Solo una línea de 1 px en el borde de la pantalla: deja claro dónde
        // hay que tocar sin dibujar una barra de 3 px sobre el escritorio.
        QPainter painter(this);
        painter.setPen(Qt::NoPen);
        painter.setBrush(Stellar::Ui::stellarShellTheme() ? QColor(0x61, 0xce, 0xc2, 150)
                                                          : QColor(0xc8, 0xe6, 0xff, 150));
        painter.drawRect(QRect(0, m_atTop ? 0 : height() - 1, width(), 1));
    }

    void enterEvent(QEnterEvent *event) override
    {
        if (activated)
            activated();
        QWidget::enterEvent(event);
    }

    void mousePressEvent(QMouseEvent *event) override
    {
        if (activated)
            activated();
        QWidget::mousePressEvent(event);
    }

private:
    bool m_atTop = false;
};

// ===========================================================================
// Botón de inicio
// ===========================================================================

class PanelWindow::StartButton final : public QWidget
{
public:
    explicit StartButton(std::function<void()> clicked, QWidget *parent = nullptr)
        : QWidget(parent)
        , m_clicked(std::move(clicked))
    {
        setCursor(Qt::PointingHandCursor);
        setToolTip(tr("Inicio"));
        setAttribute(Qt::WA_Hover);
    }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        const qreal scale = height() / 46.0;
        painter.scale(scale, scale);

        const QRectF body = QRectF(0, 0, width() / scale, 46).adjusted(0.5, 0.5, -0.5, -0.5);
        QLinearGradient gradient(body.topLeft(), body.bottomLeft());
        const bool stellar = Stellar::Ui::stellarShellTheme();
        gradient.setColorAt(0.0, stellar ? QColor(0x83, 0xeb, 0xdb)
                                          : Stellar::Ui::ClassicGlass::glassTop());
        gradient.setColorAt(0.46, stellar ? QColor(0x16, 0xa6, 0x9d)
                                           : Stellar::Ui::ClassicGlass::selectionStart());
        gradient.setColorAt(1.0, stellar ? QColor(0x08, 0x5f, 0x68)
                                          : Stellar::Ui::ClassicGlass::selectionEnd());
        painter.setBrush(gradient);
        painter.setPen(QPen(stellar ? (m_hover ? QColor(0xb2, 0xff, 0xf0) : QColor(0x45, 0xb9, 0xb0))
                                    : (m_hover ? Stellar::Ui::ClassicGlass::indicator()
                                                : Stellar::Ui::ClassicGlass::outline()),
                            1.0));
        painter.drawRoundedRect(body, Stellar::Ui::ClassicGlass::Panel,
                                Stellar::Ui::ClassicGlass::Panel);

        QPainterPath clip;
        clip.addRoundedRect(body, Stellar::Ui::ClassicGlass::Panel,
                            Stellar::Ui::ClassicGlass::Panel);
        painter.save();
        painter.setClipPath(clip);
        QLinearGradient shine(body.topLeft(),
                              QPointF(body.left(), body.top() + body.height() * 0.5));
        shine.setColorAt(0.0, QColor(0xff, 0xff, 0xff, 0x55));
        shine.setColorAt(1.0, QColor(0xff, 0xff, 0xff, 0x00));
        painter.fillRect(body, shine);
        painter.restore();

        Stellar::Ui::paintStartLogo(painter, body.adjusted(2, 1, -2, -1));
    }

    void mouseReleaseEvent(QMouseEvent *event) override
    {
        if (event->button() == Qt::LeftButton && rect().contains(event->position().toPoint())) {
            m_clicked();
            event->accept();
            return;
        }
        QWidget::mouseReleaseEvent(event);
    }

    void enterEvent(QEnterEvent *event) override
    {
        m_hover = true;
        update();
        QWidget::enterEvent(event);
    }

    void leaveEvent(QEvent *event) override
    {
        m_hover = false;
        update();
        QWidget::leaveEvent(event);
    }

private:
    std::function<void()> m_clicked;
    bool m_hover = false;
};

// ===========================================================================
// Botón de ventana
// ===========================================================================

class TaskPopupCatcher final : public QWidget
{
public:
    explicit TaskPopupCatcher(std::function<void()> closePopup)
        : QWidget(nullptr), m_closePopup(std::move(closePopup))
    {
        setWindowFlags(Qt::FramelessWindowHint | Qt::Tool | Qt::NoDropShadowWindowHint);
        setAttribute(Qt::WA_TranslucentBackground);
        setAttribute(Qt::WA_NoSystemBackground);
    }
protected:
    void mousePressEvent(QMouseEvent *event) override
    {
        m_closePopup();
        event->accept();
    }
private:
    std::function<void()> m_closePopup;
};

class TaskGlassMenu final : public QWidget
{
public:
    TaskGlassMenu() : QWidget(nullptr)
    {
        setWindowFlags(Qt::FramelessWindowHint | Qt::Tool | Qt::NoDropShadowWindowHint);
        setAttribute(Qt::WA_TranslucentBackground);
        setAttribute(Qt::WA_NoSystemBackground);
        setStyleSheet(Stellar::Ui::popupStyleSheet());
    }
    ~TaskGlassMenu() override { delete m_catcher; }
    std::function<void()> dismissed;

    void showAt(QScreen *screen, bool atTop, int panelHeight, bool flush, int left)
    {
        m_catcher = new TaskPopupCatcher([this] { close(); });
        if (screen)
            m_catcher->resize(screen->geometry().size());
        m_catcher->winId();
        Stellar::applyLayerSurface(m_catcher->windowHandle(), Stellar::SurfaceRole::PopupCatcher,
                                   screen);
        m_catcher->show();
        winId();
        Stellar::applyTaskPopupSurface(windowHandle(), screen, atTop, panelHeight, flush, left);
        show();
        raise();
    }
protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        Stellar::Ui::paintGlass(painter, QRectF(rect()).adjusted(1, 1, -1, -1), 16,
                                Stellar::Ui::MenuTop(), Stellar::Ui::MenuBottom(),
                                Stellar::Ui::stellarShellTheme() ? QColor(0x54, 0xbc, 0xb5)
                                                                : QColor(0x8f, 0xcf, 0xe7));
    }
    void hideEvent(QHideEvent *event) override
    {
        if (m_catcher)
            m_catcher->hide();
        if (dismissed)
            dismissed();
        QWidget::hideEvent(event);
    }
    void keyPressEvent(QKeyEvent *event) override
    {
        if (event->key() == Qt::Key_Escape) {
            close();
            event->accept();
            return;
        }
        QWidget::keyPressEvent(event);
    }
private:
    TaskPopupCatcher *m_catcher = nullptr;
};

class PanelWindow::TaskButton final : public QWidget
{
public:
    explicit TaskButton(QWidget *parent)
        : QWidget(parent)
    {
        setCursor(Qt::PointingHandCursor);
        setAttribute(Qt::WA_Hover);
        setToolTip(tr("Clic para activar o minimizar · clic derecho para opciones"));
    }

    void setTask(const QString &title, const QString &icon, bool active, bool minimized)
    {
        m_title = title;
        m_icon = icon;
        m_active = active;
        m_minimized = minimized;
        update();
    }

    std::function<void()> activated;
    std::function<void()> closeRequested;
    std::function<void()> contextRequested;

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        painter.setRenderHint(QPainter::SmoothPixmapTransform);
        const qreal scale = height() / 46.0;
        painter.scale(scale, scale);
        const int w = qRound(width() / scale);
        constexpr int h = 46;

        const QRectF body = QRectF(0, 0, w, h).adjusted(0.5, 0.5, -0.5, -0.5);
        painter.setBrush(m_hover ? Stellar::Ui::HoverTint()
                                 : (m_active ? QColor(0xff, 0xff, 0xff, 0x36)
                                             : QColor(0xff, 0xff, 0xff, 0x0f)));
        painter.setPen(QPen(m_active ? QColor(0xb9, 0xe2, 0xff, 0x66)
                                     : QColor(0xff, 0xff, 0xff, 0x1f),
                            1.0));
        painter.drawRoundedRect(body, 12, 12);

        const QPixmap pixmap = Stellar::Ui::iconPixmap(m_icon, 32);
        painter.setOpacity(m_minimized ? 0.6 : 1.0);
        if (!pixmap.isNull())
            painter.drawPixmap(QRect(6, (h - 32) / 2, 32, 32), pixmap);

        if (m_active && w > 66) {
            const QRect textRect(46, 0, w - 56, h);
            painter.setFont(Stellar::Ui::font(qMax(12, qRound(9.0 / scale))));
            painter.setPen(Stellar::Ui::TextPrimary());
            painter.setOpacity(m_minimized ? 0.7 : 1.0);
            const QString text = painter.fontMetrics().elidedText(m_title,
                                                                  Qt::ElideRight,
                                                                  textRect.width());
            painter.drawText(textRect, Qt::AlignLeft | Qt::AlignVCenter, text);
        }

        if (m_active) {
            painter.setOpacity(1.0);
            painter.setPen(Qt::NoPen);
            painter.setBrush(Stellar::Ui::AccentLight());
            painter.drawRoundedRect(QRectF(w / 2.0 - 8, h - 5, 16, 3), 1.5, 1.5);
        }
    }

    void mouseReleaseEvent(QMouseEvent *event) override
    {
        if (rect().contains(event->position().toPoint())) {
            if (event->button() == Qt::LeftButton && activated) {
                activated();
                event->accept();
                return;
            }
            if (event->button() == Qt::MiddleButton && closeRequested) {
                closeRequested();
                event->accept();
                return;
            }
        }
        QWidget::mouseReleaseEvent(event);
    }

    void contextMenuEvent(QContextMenuEvent *event) override
    {
        if (contextRequested) contextRequested();
        event->accept();
    }

    void enterEvent(QEnterEvent *event) override
    {
        m_hover = true;
        update();
        QWidget::enterEvent(event);
    }

    void leaveEvent(QEvent *event) override
    {
        m_hover = false;
        update();
        QWidget::leaveEvent(event);
    }

private:
    QString m_title;
    QString m_icon;
    bool m_active = false;
    bool m_minimized = false;
    bool m_hover = false;
};

// ===========================================================================
// Botón de la bandeja
// ===========================================================================

class PanelWindow::TrayButton final : public QWidget
{
public:
    TrayButton(TrayKind kind, PanelWindow *panel)
        : QWidget(panel)
        , m_kind(kind)
        , m_panel(panel)
    {
        setCursor(Qt::PointingHandCursor);
        setAttribute(Qt::WA_Hover);
    }

    std::function<void()> clicked;

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        painter.setRenderHint(QPainter::SmoothPixmapTransform);
        const qreal scale = height() / 46.0;
        painter.scale(scale, scale);
        const int w = qRound(width() / scale);
        constexpr int h = 46;

        if (m_hover) {
            painter.setPen(Qt::NoPen);
            painter.setBrush(Stellar::Ui::HoverTint());
            painter.drawRoundedRect(QRectF(0, 0, w, h).adjusted(0.5, 0.5, -0.5, -0.5), 10, 10);
        }

        const auto glyph = [&](const QString &name, int size) {
            painter.drawPixmap((w-size)/2, (h-size)/2, Stellar::Ui::iconPixmap(":/gravity-classic/" + name, size));
        };
        switch (m_kind) {
        case TrayKind::Wifi:
            glyph(m_panel->m_status->online() ? "network-wireless" : "network-wireless-offline", 30);
            break;
        case TrayKind::Volume: {
            const int volume = m_panel->m_system->volume();
            glyph(m_panel->m_system->muted() || !volume ? "audio-volume-muted" : volume < 33 ? "audio-volume-low" : volume < 67 ? "audio-volume-medium" : "audio-volume-high", 28);
            break;
        }
        case TrayKind::Battery: {
            const int level = m_panel->m_status->batteryLevel();
            if (level >= 0) {
                QString icon = QStringLiteral("battery-level-%1").arg(qBound(0, qRound(level/10.0)*10, 100));
                if (m_panel->m_status->charging()) icon += "-charging";
                glyph(icon, 32);
            } else Stellar::Ui::paintBatteryGlyph(painter, QRectF((w-30)/2,(h-16)/2,30,16), -1,false);
            break;
        }
        case TrayKind::Notifications: {
            glyph(m_panel->m_settings->notificationsMuted() ? "do-not-disturb" : "notifications", 28);
            const int count = m_panel->m_notifications->count();
            if (count > 0) {
                const QString badge = count > 99 ? QStringLiteral("99+")
                                                 : QString::number(count);
                const QFont badgeFont = Stellar::Ui::font(8, true);
                painter.setFont(badgeFont);
                const int textWidth = QFontMetrics(badgeFont).horizontalAdvance(badge);
                const int badgeWidth = qMax(14, textWidth + 6);
                const QRectF pill(w - badgeWidth - 3, 5, badgeWidth, 14);
                painter.setPen(QPen(QColor(0xff, 0xd7, 0xdc, 0x66), 1));
                painter.setBrush(QColor(0xe6, 0x44, 0x55));
                painter.drawRoundedRect(pill, 7, 7);
                painter.setPen(Qt::white);
                painter.drawText(pill, Qt::AlignCenter, badge);
            }
            break;
        }

        case TrayKind::Clock: {
            const QString time = m_panel->m_clock->timeText();
            const QString period = m_panel->m_clock->periodText();
            painter.setPen(Stellar::Ui::TextPrimary());
            painter.setFont(Stellar::Ui::font(20,true));
            painter.drawText(QRect(0,0,w,25), Qt::AlignCenter, (time + " " + period).trimmed());
            painter.setFont(Stellar::Ui::font(14));
            painter.drawText(QRect(0,25,w,21), Qt::AlignCenter, QLocale().toString(QDate::currentDate(), "ddd, d MMM"));
            break;
        }
        }
    }

    void mouseReleaseEvent(QMouseEvent *event) override
    {
        if (event->button() == Qt::LeftButton && rect().contains(event->position().toPoint())) {
            if (clicked)
                clicked();
            event->accept();
            return;
        }
        QWidget::mouseReleaseEvent(event);
    }

    void wheelEvent(QWheelEvent *event) override
    {
        if (m_kind == TrayKind::Volume) {
            if (event->angleDelta().y() > 0)
                m_panel->m_system->increaseVolume();
            else if (event->angleDelta().y() < 0)
                m_panel->m_system->decreaseVolume();
            event->accept();
            return;
        }
        QWidget::wheelEvent(event);
    }

    void enterEvent(QEnterEvent *event) override
    {
        m_hover = true;
        update();
        QWidget::enterEvent(event);
    }

    void leaveEvent(QEvent *event) override
    {
        m_hover = false;
        update();
        QWidget::leaveEvent(event);
    }

private:
    TrayKind m_kind;
    PanelWindow *m_panel = nullptr;
    bool m_hover = false;
};

// ===========================================================================
// Ventana emergente de la bandeja
// ===========================================================================

class TrayPopupController::PopupWindow final : public QWidget
{
public:
    explicit PopupWindow(TrayPopupController *controller)
        : QWidget(nullptr)
        , m_controller(controller)
    {
        setWindowFlags(Qt::FramelessWindowHint | Qt::Tool | Qt::NoDropShadowWindowHint);
        setAttribute(Qt::WA_TranslucentBackground);
        setAttribute(Qt::WA_NoSystemBackground);
        setWindowTitle(QStringLiteral("Stellar Popup"));
        setStyleSheet(Stellar::Ui::popupStyleSheet());
        resize(Stellar::PopupWidth, Stellar::PopupHeight);

        m_title = new QLabel(this);
        m_title->setObjectName(QStringLiteral("popupTitle"));
        m_title->setFont(Stellar::Ui::font(20, true));

        m_close = new QPushButton(tr("Cerrar"), this);
        m_close->setCursor(Qt::PointingHandCursor);
        connect(m_close, &QPushButton::clicked, this, [this] { m_controller->close(); });

        m_body = new QWidget(this);
        m_body->setObjectName(QStringLiteral("popupContent"));
        m_layout = new QVBoxLayout(m_body);
        m_layout->setContentsMargins(0, 0, 0, 8);
        m_layout->setSpacing(8);

        // Los datos de red pueden tardar en llegar: la vista se reconstruye
        // solo cuando está visible y el tipo coincide.
        const auto networkRefresh = [this] {
            if (isVisible() && m_type == QLatin1String("network"))
                rebuild();
        };
        connect(m_controller->m_system, &SystemManager::networkManagerAvailableChanged,
                this, networkRefresh);
        connect(m_controller->m_system, &SystemManager::connectivityChanged, this,
                networkRefresh);
        connect(m_controller->m_system, &SystemManager::wifiEnabledChanged, this,
                networkRefresh);
        connect(m_controller->m_system, &SystemManager::interfacesChanged, this,
                networkRefresh);
        connect(m_controller->m_system, &SystemManager::wifiNetworksChanged, this,
                networkRefresh);
        connect(m_controller->m_system, &SystemManager::scanningChanged, this,
                networkRefresh);

        const auto notificationRefresh = [this] {
            if (isVisible() && m_type == QLatin1String("notifications"))
                rebuild();
        };
        connect(m_controller->m_notifications, &NotificationClient::changed, this,
                notificationRefresh);
        connect(m_controller->m_notifications, &NotificationClient::currentChanged, this,
                notificationRefresh);

        const auto batteryRefresh = [this] {
            if (isVisible() && m_type == QLatin1String("battery"))
                rebuild();
        };
        connect(m_controller->m_status, &SystemStatus::statusChanged, this, batteryRefresh);
    }

    QString type() const { return m_type; }

    void applySurface(QScreen *screen)
    {
        winId();
        if (QWindow *handle = windowHandle()) {
            Stellar::applyLayerSurface(handle, Stellar::SurfaceRole::Popup, screen, false,
                                       m_controller->m_settings->panelHeight(),
                                       m_controller->m_settings->panelFullWidth()
                                           || m_controller->m_settings->panelSquareEnds());
        }
    }

    void setType(const QString &type)
    {
        m_type = type;
        if (type == QLatin1String("network"))
            m_title->setText(tr("Red y sonido"));
        else if (type == QLatin1String("volume"))
            m_title->setText(tr("Volumen"));
        else if (type == QLatin1String("calendar"))
            m_title->setText(tr("Calendario"));
        else if (type == QLatin1String("notifications"))
            m_title->setText(tr("Notificaciones"));
        else
            m_title->setText(tr("Batería"));

        rebuild();
    }

    void rebuild()
    {
        while (QLayoutItem *item = m_layout->takeAt(0)) {
            if (QWidget *widget = item->widget()) {
                widget->hide();
                widget->deleteLater();
            }
            delete item;
        }

        if (m_type == QLatin1String("network"))
            buildNetwork();
        else if (m_type == QLatin1String("volume"))
            buildVolume();
        else if (m_type == QLatin1String("battery"))
            buildBattery();
        else if (m_type == QLatin1String("calendar"))
            buildCalendar();
        else if (m_type == QLatin1String("notifications"))
            buildNotifications();
    }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        Stellar::Ui::paintGlass(painter, QRectF(rect()).adjusted(1, 1, -1, -1), 16,
                                Stellar::Ui::MenuTop(), Stellar::Ui::MenuBottom(),
                                Stellar::Ui::stellarShellTheme() ? QColor(0x54, 0xbc, 0xb5)
                                                                : QColor(0x8f, 0xcf, 0xe7));
    }

    void resizeEvent(QResizeEvent *event) override
    {
        QWidget::resizeEvent(event);
        if (!m_title || !m_close || !m_body)
            return;
        m_title->setGeometry(20, 14, width() - 130, 30);
        m_close->setGeometry(width() - 104, 14, 84, 34);
        const bool calendar = m_type == QLatin1String("calendar");
        m_body->setGeometry(20, calendar ? 60 : 52, width() - 40,
                            height() - (calendar ? 92 : 60));
    }

    void keyPressEvent(QKeyEvent *event) override
    {
        if (event->key() == Qt::Key_Escape) {
            m_controller->close();
            event->accept();
            return;
        }
        QWidget::keyPressEvent(event);
    }

private:
    void buildNetwork()
    {
        auto *content = new QWidget;
        auto *layout = new QVBoxLayout(content);
        layout->setContentsMargins(0, 0, 0, 0);
        layout->setSpacing(8);

        SystemManager *system = m_controller->m_system;

        auto *connectivity = makeLabel(
            system->networkManagerAvailable()
                ? tr("Conectividad: %1").arg(system->connectivity())
                : tr("NetworkManager no disponible"),
            11);
        connectivity->setObjectName(QStringLiteral("networkConnectivity"));
        layout->addWidget(connectivity);

        // Interruptor de Wi-Fi.
        auto *toggleCard = new QWidget;
        toggleCard->setObjectName(QStringLiteral("networkToggle"));
        toggleCard->setStyleSheet(QStringLiteral(
            "QWidget#networkToggle { background: rgba(255,255,255,0.08);"
            " border: 1px solid rgba(255,255,255,0.15); border-radius: 10px; }"));
        auto *toggleLayout = new QHBoxLayout(toggleCard);
        toggleLayout->setContentsMargins(12, 5, 8, 5);
        toggleLayout->setSpacing(8);

        auto *names = new QVBoxLayout;
        names->setSpacing(1);
        names->addWidget(makeLabel(tr("Wi-Fi"), 13, true));
        auto *wifiState = makeLabel(system->wifiEnabled() ? tr("Activado")
                                                          : tr("Desactivado"), 11);
        wifiState->setStyleSheet(system->wifiEnabled()
                                     ? QStringLiteral("color: #9befb3;")
                                     : QStringLiteral("color: #c6dcf7;"));
        names->addWidget(wifiState);
        toggleLayout->addLayout(names, 1);

        auto *switchButton = makeButton(
            system->wifiEnabled() ? tr("Desactivar") : tr("Activar"));
        switchButton->setCheckable(true);
        switchButton->setChecked(system->wifiEnabled());
        switchButton->setEnabled(system->networkManagerAvailable());
        switchButton->setFixedHeight(30);
        switchButton->setMinimumWidth(94);
        connect(switchButton, &QPushButton::toggled, this, [system](bool checked) {
            system->setWifiEnabled(checked);
        });
        toggleLayout->addWidget(switchButton);
        layout->addWidget(toggleCard);

        layout->addWidget(makeLabel(tr("INTERFACES"), 10, true,
                                    QStringLiteral("sectionLabel")));

        auto *interfaces = new QListWidget;
        interfaces->setFixedHeight(72);
        interfaces->setSelectionMode(QAbstractItemView::NoSelection);
        interfaces->setFocusPolicy(Qt::NoFocus);
        const QVariantList interfaceList = system->interfaces();
        for (const QVariant &value : interfaceList) {
            const QVariantMap entry = value.toMap();
            const QString text = QStringLiteral("%1    %2    %3")
                                     .arg(entry.value(QStringLiteral("name")).toString(),
                                          entry.value(QStringLiteral("type")).toString(),
                                          entry.value(QStringLiteral("state")).toString());
            auto *item = new QListWidgetItem(text, interfaces);
            if (entry.value(QStringLiteral("connected")).toBool())
                item->setForeground(QColor(0x9b, 0xef, 0xb3));
        }
        if (interfaceList.isEmpty()) {
            auto *item = new QListWidgetItem(
                system->networkManagerAvailable() ? tr("Sin interfaces")
                                                  : tr("NetworkManager no disponible"),
                interfaces);
            item->setForeground(Stellar::Ui::TextMuted());
        }
        layout->addWidget(interfaces);

        auto *networksHeader = new QHBoxLayout;
        networksHeader->setContentsMargins(0, 0, 0, 0);
        networksHeader->addWidget(makeLabel(tr("REDES WI-FI"), 10, true,
                                            QStringLiteral("sectionLabel")));
        networksHeader->addStretch(1);
        auto *scan = makeButton(system->scanning() ? tr("Escaneando…") : tr("Escanear"));
        scan->setFixedSize(112, 26);
        scan->setEnabled(!system->scanning());
        connect(scan, &QPushButton::clicked, system, &SystemManager::scanWifi);
        networksHeader->addWidget(scan);
        layout->addLayout(networksHeader);

        auto *networks = new QListWidget;
        networks->setSelectionMode(QAbstractItemView::NoSelection);
        networks->setFocusPolicy(Qt::NoFocus);
        networks->setSpacing(2);
        const QVariantList wifiNetworks = system->wifiNetworks();
        for (const QVariant &value : wifiNetworks) {
            const QVariantMap entry = value.toMap();
            const QString ssid = entry.value(QStringLiteral("ssid")).toString();
            const bool secured = entry.value(QStringLiteral("secured")).toBool();
            const QString detail = secured
                ? QStringLiteral("%1 · %2")
                      .arg(entry.value(QStringLiteral("security")).toString(),
                           entry.value(QStringLiteral("band")).toString())
                : tr("Abierta · %1").arg(entry.value(QStringLiteral("band")).toString());
            const QString text = QStringLiteral("%1\n%2 · %3%")
                                     .arg(ssid, detail,
                                          QString::number(entry.value(QStringLiteral("strength")).toInt()));
            auto *item = new QListWidgetItem(text, networks);
            item->setData(Qt::UserRole, ssid);
            item->setData(Qt::UserRole + 1, secured);
            item->setSizeHint(QSize(0, 46));
        }
        if (wifiNetworks.isEmpty()) {
            auto *item = new QListWidgetItem(
                system->scanning()
                    ? tr("Escaneando redes…")
                    : (system->networkManagerAvailable()
                           ? tr("Sin resultados. Pulsa Escanear.")
                           : tr("NetworkManager no disponible")),
                networks);
            item->setForeground(Stellar::Ui::TextMuted());
        }
        connect(networks, &QListWidget::itemClicked, this,
                [this](QListWidgetItem *item) {
                    const QString ssid = item->data(Qt::UserRole).toString();
                    if (ssid.isEmpty())
                        return;
                    if (item->data(Qt::UserRole + 1).toBool())
                        askWifiPassword(ssid);
                    else
                        m_controller->m_system->connectToWifi(ssid, QString());
                });
        layout->addWidget(networks, 1);

        m_layout->addWidget(content, 1);
    }

    void askWifiPassword(const QString &ssid)
    {
        GlassDialog dialog(tr("Contraseña para %1").arg(ssid), this);
        dialog.resize(400, 206);

        auto *field = new QLineEdit;
        field->setEchoMode(QLineEdit::Password);
        field->setPlaceholderText(tr("Contraseña"));
        dialog.contentLayout()->addWidget(field);

        auto *cancel = dialog.addButton(tr("Cancelar"));
        auto *connectButton = dialog.addButton(tr("Conectar"), true);
        connect(cancel, &QPushButton::clicked, &dialog, &QDialog::reject);
        connect(field, &QLineEdit::returnPressed, connectButton, &QPushButton::click);
        connect(connectButton, &QPushButton::clicked, &dialog, [&] {
            m_controller->m_system->connectToWifi(ssid, field->text());
            dialog.accept();
        });

        field->setFocus();
        dialog.exec();
    }

    void buildVolume()
    {
        SystemManager *system = m_controller->m_system;

        auto *content = new QWidget;
        auto *layout = new QVBoxLayout(content);
        layout->setContentsMargins(0, 4, 0, 0);
        layout->setSpacing(14);

        auto *value = makeLabel(system->muted() ? tr("Silenciado")
                                                : QStringLiteral("%1%").arg(system->volume()),
                                30, true);
        value->setAlignment(Qt::AlignHCenter);
        value->setStyleSheet(system->muted() ? QStringLiteral("color: #ffb3bd;")
                                             : QStringLiteral("color: white;"));
        layout->addWidget(value);

        auto *bar = new LevelBar;
        bar->setLevel(system->muted() ? 0 : qMax(0, system->volume()));
        bar->setSeekCallback([system](int percent) { system->setVolume(percent); });
        layout->addWidget(bar);

        auto *buttons = new QHBoxLayout;
        buttons->setSpacing(6);
        buttons->addStretch(1);
        auto *mute = makeButton(system->muted() ? tr("Activar sonido") : tr("Silenciar"));
        mute->setFixedSize(150, 34);
        auto *down = makeButton(QStringLiteral("−"));
        down->setFixedSize(60, 34);
        auto *up = makeButton(QStringLiteral("+"));
        up->setFixedSize(60, 34);
        buttons->addWidget(mute);
        buttons->addWidget(down);
        buttons->addWidget(up);
        buttons->addStretch(1);
        layout->addLayout(buttons);

        auto *hint = makeLabel(
            tr("Usa la rueda del ratón sobre el icono de volumen para ajustar."), 11);
        hint->setWordWrap(true);
        hint->setStyleSheet(QStringLiteral("color: #c6dcf7;"));
        layout->addWidget(hint);
        layout->addStretch(1);

        connect(mute, &QPushButton::clicked, system, &SystemManager::toggleMute);
        connect(down, &QPushButton::clicked, system, [system] { system->decreaseVolume(); });
        connect(up, &QPushButton::clicked, system, [system] { system->increaseVolume(); });

        // Actualización en vivo sin reconstruir la vista.
        connect(system, &SystemManager::volumeChanged, content, [value, bar, system] {
            value->setText(system->muted() ? tr("Silenciado")
                                           : QStringLiteral("%1%").arg(system->volume()));
            bar->setLevel(system->muted() ? 0 : qMax(0, system->volume()));
        });
        connect(system, &SystemManager::mutedChanged, content,
                [value, bar, mute, system] {
                    value->setText(system->muted()
                                       ? tr("Silenciado")
                                       : QStringLiteral("%1%").arg(system->volume()));
                    value->setStyleSheet(system->muted() ? QStringLiteral("color: #ffb3bd;")
                                                         : QStringLiteral("color: white;"));
                    bar->setLevel(system->muted() ? 0 : qMax(0, system->volume()));
                    mute->setText(system->muted() ? tr("Activar sonido") : tr("Silenciar"));
                });

        m_layout->addWidget(content, 1);
    }

    void buildBattery()
    {
        SystemStatus *status = m_controller->m_status;

        auto *content = new QWidget;
        auto *layout = new QVBoxLayout(content);
        layout->setContentsMargins(0, 4, 0, 0);
        layout->setSpacing(12);

        auto *header = new QHBoxLayout;
        header->setSpacing(12);
        header->addStretch(1);

        QPixmap glyph(40, 20);
        glyph.fill(Qt::transparent);
        {
            QPainter painter(&glyph);
            painter.setRenderHint(QPainter::Antialiasing);
            Stellar::Ui::paintBatteryGlyph(painter, QRectF(0, 0, 36, 20),
                                           status->batteryLevel(), status->charging());
        }
        auto *glyphLabel = new QLabel;
        glyphLabel->setPixmap(glyph);
        glyphLabel->setFixedSize(40, 20);
        header->addWidget(glyphLabel);

        auto *value = makeLabel(status->batteryLevel() >= 0
                                    ? QStringLiteral("%1%").arg(status->batteryLevel())
                                    : tr("Sin batería"),
                                30, true);
        value->setStyleSheet(QStringLiteral("color: white;"));
        header->addWidget(value);
        header->addStretch(1);
        layout->addLayout(header);

        auto *state = makeLabel(status->charging() ? tr("Cargando…") : tr("Descargando"), 13);
        state->setAlignment(Qt::AlignHCenter);
        state->setStyleSheet(status->charging() ? QStringLiteral("color: #9befb3;")
                                                : QStringLiteral("color: #e8f2ff;"));
        layout->addWidget(state);

        auto *bar = new LevelBar;
        bar->setLevel(qMax(0, status->batteryLevel()), status->charging());
        layout->addWidget(bar);

        auto *usage = makeLabel(tr("Estado: %1").arg(status->charging() ? tr("En carga")
                                                                        : tr("En uso")),
                                11);
        layout->addWidget(usage);
        layout->addWidget(makeLabel(
            tr("Nivel actual: %1%").arg(status->batteryLevel() >= 0 ? status->batteryLevel() : 0),
            11));
        if (!status->hasBattery()) {
            auto *missing = makeLabel(tr("No se detectó batería en este equipo."), 11);
            missing->setStyleSheet(QStringLiteral("color: #c6dcf7;"));
            layout->addWidget(missing);
        }
        layout->addStretch(1);

        m_layout->addWidget(content, 1);
    }

    void buildCalendar()
    {
        m_layout->addWidget(new CalendarPanel(m_controller->m_clock), 1);
    }

    void buildNotifications()
    {
        NotificationClient *notifications = m_controller->m_notifications;

        auto *content = new QWidget;
        auto *layout = new QVBoxLayout(content);
        layout->setContentsMargins(0, 0, 0, 0);
        layout->setSpacing(8);

        auto *header = new QHBoxLayout;
        header->setContentsMargins(0, 0, 0, 0);
        header->addWidget(makeLabel(notifications->count() > 0
                                        ? tr("%1 notificaciones").arg(notifications->count())
                                        : tr("No hay notificaciones"),
                                    11));
        header->addStretch(1);
        auto *clear = makeButton(tr("Limpiar"));
        clear->setFixedSize(90, 30);
        clear->setEnabled(notifications->count() > 0);
        connect(clear, &QPushButton::clicked, notifications, &NotificationClient::clear);
        header->addWidget(clear);
        layout->addLayout(header);

        auto *list = new QListWidget;
        list->setSelectionMode(QAbstractItemView::NoSelection);
        list->setFocusPolicy(Qt::NoFocus);
        list->setSpacing(4);

        const QVariantList items = notifications->items();
        for (const QVariant &value : items) {
            const QVariantMap item = value.toMap();
            auto *row = new QWidget;
            auto *rowLayout = new QHBoxLayout(row);
            rowLayout->setContentsMargins(8, 6, 6, 6);
            rowLayout->setSpacing(10);

            auto *icon = new QLabel;
            const QString iconName = item.value(QStringLiteral("appIcon")).toString().isEmpty()
                ? QStringLiteral("preferences-desktop-notification-bell")
                : item.value(QStringLiteral("appIcon")).toString();
            icon->setPixmap(Stellar::Ui::iconPixmap(iconName, 28));
            icon->setFixedSize(28, 28);
            rowLayout->addWidget(icon, 0, Qt::AlignTop);

            auto *texts = new QVBoxLayout;
            texts->setContentsMargins(0, 0, 0, 0);
            texts->setSpacing(1);

            auto *app = makeLabel(item.value(QStringLiteral("appName")).toString().isEmpty()
                                      ? tr("Notificación")
                                      : item.value(QStringLiteral("appName")).toString(),
                                  9, true);
            app->setStyleSheet(QStringLiteral("color: #c6dcf7;"));
            texts->addWidget(app);

            auto *summary = makeLabel(item.value(QStringLiteral("summary")).toString(), 12, true);
            summary->setStyleSheet(QStringLiteral("color: white;"));
            texts->addWidget(summary);

            auto *body = makeLabel(item.value(QStringLiteral("body")).toString(), 10);
            body->setWordWrap(true);
            body->setMaximumHeight(30);
            texts->addWidget(body);

            rowLayout->addLayout(texts, 1);

            auto *meta = new QVBoxLayout;
            meta->setContentsMargins(0, 0, 0, 0);
            meta->setSpacing(2);

            const qint64 timestamp = item.value(QStringLiteral("timestamp")).toLongLong();
            auto *time = makeLabel(timestamp > 0
                                       ? QLocale().toString(
                                             QDateTime::fromMSecsSinceEpoch(timestamp),
                                             QStringLiteral("hh:mm"))
                                       : QString(),
                                   9);
            time->setAlignment(Qt::AlignRight);
            time->setStyleSheet(QStringLiteral("color: #c6dcf7;"));
            meta->addWidget(time);

            auto *dismiss = new QToolButton;
            dismiss->setText(QStringLiteral("✕"));
            dismiss->setCursor(Qt::PointingHandCursor);
            dismiss->setFixedSize(22, 22);
            dismiss->setStyleSheet(QStringLiteral(
                "QToolButton { background: transparent; color: #e8f2ff; border: none;"
                " border-radius: 11px; }"
                "QToolButton:hover { background: rgba(255,255,255,0.20); }"));
            const uint id = item.value(QStringLiteral("id")).toUInt();
            connect(dismiss, &QToolButton::clicked, notifications,
                    [notifications, id] { notifications->dismiss(id); });
            meta->addWidget(dismiss, 0, Qt::AlignRight);
            meta->addStretch(1);
            rowLayout->addLayout(meta);

            auto *listItem = new QListWidgetItem(list);
            listItem->setSizeHint(QSize(0, 82));
            list->setItemWidget(listItem, row);
        }

        if (items.isEmpty()) {
            auto *empty = makeLabel(tr("No hay notificaciones"), 11);
            empty->setAlignment(Qt::AlignCenter);
            empty->setStyleSheet(QStringLiteral("color: #c6dcf7;"));
            layout->addWidget(empty, 1);
        } else {
            layout->addWidget(list, 1);
        }

        m_layout->addWidget(content, 1);
    }

    TrayPopupController *m_controller = nullptr;
    QString m_type;
    QLabel *m_title = nullptr;
    QPushButton *m_close = nullptr;
    QWidget *m_body = nullptr;
    QVBoxLayout *m_layout = nullptr;

    /*!
     * Calendario mensual con la semana empezando según la configuración
     * regional, igual que qml/panel/CalendarPopup.qml.
     */
    class CalendarPanel final : public QWidget
    {
    public:
        explicit CalendarPanel(Clock *clock, QWidget *parent = nullptr)
            : QWidget(parent)
            , m_clock(clock)
            , m_year(QDate::currentDate().year())
            , m_month(QDate::currentDate().month())
        {
            auto *layout = new QVBoxLayout(this);
            layout->setContentsMargins(0, 0, 0, 0);
            layout->setSpacing(8);

            auto *top = new QHBoxLayout;
            top->setSpacing(12);
            m_time = makeLabel(clock->timeText(), 36);
            m_time->setStyleSheet(QStringLiteral("color: white; font-weight: 300;"));
            top->addWidget(m_time, 0, Qt::AlignVCenter);

            auto *dateColumn = new QVBoxLayout;
            dateColumn->setSpacing(1);
            m_weekday = makeLabel(clock->weekdayText(), 13, true);
            m_date = makeLabel(clock->dateText(), 11);
            m_date->setStyleSheet(QStringLiteral("color: #e8f2ff;"));
            dateColumn->addWidget(m_weekday);
            dateColumn->addWidget(m_date);
            top->addLayout(dateColumn);
            top->addStretch(1);
            layout->addLayout(top);

            layout->addWidget(makeDivider());

            auto *navigation = new QHBoxLayout;
            navigation->setSpacing(8);
            auto *previous = makeButton(QStringLiteral("‹"));
            previous->setFixedSize(38, 30);
            auto *next = makeButton(QStringLiteral("›"));
            next->setFixedSize(38, 30);
            auto *today = makeButton(tr("Hoy"));
            today->setFixedSize(60, 30);
            m_monthLabel = makeLabel(QString(), 15, true);
            m_monthLabel->setAlignment(Qt::AlignCenter);
            navigation->addWidget(previous);
            navigation->addWidget(m_monthLabel, 1);
            navigation->addWidget(next);
            navigation->addWidget(today);
            layout->addLayout(navigation);

            connect(previous, &QPushButton::clicked, this, [this] { shiftMonth(-1); });
            connect(next, &QPushButton::clicked, this, [this] { shiftMonth(1); });
            connect(today, &QPushButton::clicked, this, [this] { goToday(); });

            auto *grid = new QGridLayout;
            grid->setContentsMargins(0, 0, 0, 0);
            grid->setSpacing(0);
            const int first = firstDay();
            for (int column = 0; column < 7; ++column) {
                const int qtDay = ((first + column) % 7 == 0) ? 7 : (first + column) % 7;
                auto *header = makeLabel(
                    QLocale().dayName(qtDay, QLocale::ShortFormat).remove(QLatin1Char('.')),
                    10, true);
                header->setAlignment(Qt::AlignCenter);
                header->setStyleSheet(QStringLiteral("color: #c6dcf7;"));
                header->setFixedHeight(18);
                grid->addWidget(header, 0, column);
            }
            for (int index = 0; index < 42; ++index) {
                auto *day = new QLabel;
                day->setAlignment(Qt::AlignCenter);
                day->setFixedHeight(34);
                grid->addWidget(day, 1 + index / 7, index % 7);
                m_days.append(day);
            }
            layout->addLayout(grid);

            auto *hint = makeLabel(tr("Haz clic fuera del calendario para cerrarlo"), 10);
            hint->setAlignment(Qt::AlignCenter);
            hint->setStyleSheet(QStringLiteral("color: #c6dcf7;"));
            layout->addWidget(hint);
            layout->addStretch(1);

            connect(clock, &Clock::timeChanged, this, [this] { refresh(); });
            refresh();
        }

    private:
        static int firstDay()
        {
            return int(QLocale().firstDayOfWeek()) % 7;
        }

        void shiftMonth(int delta)
        {
            const QDate shifted = QDate(m_year, m_month, 1).addMonths(delta);
            m_year = shifted.year();
            m_month = shifted.month();
            refresh();
        }

        void goToday()
        {
            const QDate now = QDate::currentDate();
            m_year = now.year();
            m_month = now.month();
            refresh();
        }

        void refresh()
        {
            m_time->setText(m_clock->timeText());
            m_weekday->setText(m_clock->weekdayText());
            m_date->setText(m_clock->dateText());
            m_monthLabel->setText(capitalize(QLocale().monthName(m_month, QLocale::LongFormat))
                                  + QLatin1Char(' ') + QString::number(m_year));

            const QDate today = QDate::currentDate();
            const QDate first(m_year, m_month, 1);
            const int offset = (first.dayOfWeek() % 7 - firstDay() + 7) % 7;
            const QDate start = first.addDays(-offset);
            for (int index = 0; index < m_days.size(); ++index) {
                const QDate day = start.addDays(index);
                QLabel *label = m_days.at(index);
                label->setText(QString::number(day.day()));
                const bool currentMonth = day.month() == m_month;
                if (day == today) {
                    label->setStyleSheet(QStringLiteral(
                        "background: #3f8fe0; border: 1px solid #a7d6ff;"
                        " border-radius: 16px; color: white; font-weight: 600;"));
                } else if (currentMonth) {
                    label->setStyleSheet(QStringLiteral("color: #f0f6ff;"));
                } else {
                    label->setStyleSheet(QStringLiteral("color: #6f8aa8;"));
                }
            }
        }

        Clock *m_clock = nullptr;
        int m_year = 0;
        int m_month = 0;
        QLabel *m_time = nullptr;
        QLabel *m_weekday = nullptr;
        QLabel *m_date = nullptr;
        QLabel *m_monthLabel = nullptr;
        QVector<QLabel *> m_days;
    };
};

// ===========================================================================
// Catcher transparente
// ===========================================================================

class TrayPopupController::Catcher final : public QWidget
{
public:
    explicit Catcher(TrayPopupController *controller)
        : QWidget(nullptr)
        , m_controller(controller)
    {
        setWindowFlags(Qt::FramelessWindowHint | Qt::Tool | Qt::NoDropShadowWindowHint);
        setAttribute(Qt::WA_TranslucentBackground);
        setAttribute(Qt::WA_NoSystemBackground);
        setFocusPolicy(Qt::StrongFocus);
        setWindowTitle(QStringLiteral("Stellar Popup Catcher"));
        if (QScreen *screen = QGuiApplication::primaryScreen())
            resize(screen->geometry().size());
    }

    void applySurface(QScreen *screen)
    {
        winId();
        if (QWindow *handle = windowHandle())
            Stellar::applyLayerSurface(handle, Stellar::SurfaceRole::PopupCatcher, screen);
    }

protected:
    void mousePressEvent(QMouseEvent *event) override
    {
        m_controller->close();
        event->accept();
    }

    void keyPressEvent(QKeyEvent *event) override
    {
        if (event->key() == Qt::Key_Escape) {
            m_controller->close();
            event->accept();
            return;
        }
        QWidget::keyPressEvent(event);
    }

private:
    TrayPopupController *m_controller = nullptr;
};

class PanelWindow::StatusNotifierButton final : public QToolButton
{
public:
    StatusNotifierButton(StatusNotifierItemClient *item, QWidget *parent)
        : QToolButton(parent), m_item(item)
    {
        setAutoRaise(true);
        setIcon(item->icon());
        setToolTip(item->title());
        connect(this, &QToolButton::clicked, this, [this] {
            if (!m_item)
                return;
            const QPoint pos = mapToGlobal(rect().center());
            if (m_item->itemIsMenu())
                m_item->showMenu(pos);
            else
                m_item->activate(pos);
        });
    }
protected:
    void contextMenuEvent(QContextMenuEvent *event) override
    {
        if (m_item)
            m_item->showMenu(event->globalPos());
    }
    void wheelEvent(QWheelEvent *event) override
    {
        const QPoint delta = event->angleDelta();
        if (m_item)
            m_item->scroll(delta.y() ? delta.y() : delta.x(),
                           delta.y() ? QStringLiteral("vertical") : QStringLiteral("horizontal"));
        event->accept();
    }
private:
    QPointer<StatusNotifierItemClient> m_item;
};

void PanelWindow::reloadPinnedApps()
{
    refreshPinnedApps();
}

void PanelWindow::refreshPinnedApps()
{
    qDeleteAll(m_pinned);
    m_pinned.clear();
    for (const DesktopEntry &entry : resolvePinnedApps()) {
        auto *button = new QToolButton(this);
        button->setAutoRaise(true);
        button->setToolTip(entry.name);
        button->setProperty("gravityClassicPinnedPath", entry.sourceFile);
        button->installEventFilter(this);
        QString icon = entry.icon;
        for (const auto &role : classicAppRoles) {
            if (role.desktopIds.contains(entry.fileName)) icon = role.icon;
        }
        button->setIcon(Stellar::Ui::icon(icon));
        connect(button, &QToolButton::clicked, this, [this, path = entry.sourceFile] {
            AppLauncher launcher;
            if (!launcher.launchDesktopFile(path))
                showToast(tr("No se pudo abrir la aplicación"));
        });
        button->setContextMenuPolicy(Qt::CustomContextMenu);
        connect(button, &QWidget::customContextMenuRequested, this,
                [this, button, path = entry.sourceFile](const QPoint &pos) {
            auto *menu = new QMenu(this);
            menu->setAttribute(Qt::WA_DeleteOnClose);
            menu->setStyleSheet(Stellar::Ui::contextMenuStyleSheet());
            menu->addAction(tr("Desanclar del panel"), this, [this, path] {
                if (!setPanelAppPinned(path, false))
                    showToast(tr("No se pudo guardar el cambio"));
            });
            menu->popup(button->mapToGlobal(pos));
        });
        m_pinned.append(button);
    }
    refreshLayout();
}

bool PanelWindow::eventFilter(QObject *watched, QEvent *event)
{
    auto *button = qobject_cast<QToolButton *>(watched);
    if (!button || !m_pinned.contains(button))
        return QWidget::eventFilter(watched, event);

    if (event->type() == QEvent::MouseButtonPress) {
        auto *mouse = static_cast<QMouseEvent *>(event);
        if (mouse->button() == Qt::LeftButton) {
            m_draggedPin = button;
            m_pinPressPosition = mouse->globalPosition().toPoint();
            m_pinDragging = false;
        }
    } else if (event->type() == QEvent::MouseMove && m_draggedPin == button) {
        auto *mouse = static_cast<QMouseEvent *>(event);
        if ((mouse->buttons() & Qt::LeftButton)
            && (mouse->globalPosition().toPoint() - m_pinPressPosition).manhattanLength()
                >= QApplication::startDragDistance()) {
            m_pinDragging = true;
            button->setDown(false);
            button->setCursor(Qt::ClosedHandCursor);
            return true;
        }
    } else if (event->type() == QEvent::MouseButtonRelease && m_draggedPin == button) {
        auto *mouse = static_cast<QMouseEvent *>(event);
        if (mouse->button() == Qt::LeftButton) {
            const bool dragged = m_pinDragging;
            m_draggedPin.clear();
            m_pinDragging = false;
            button->unsetCursor();
            if (dragged) {
                button->setDown(false);
                const QPoint position = mapFromGlobal(mouse->globalPosition().toPoint());
                QToolButton *target = nullptr;
                for (QToolButton *candidate : m_pinned) {
                    if (!candidate->isHidden()
                        && position.x() < candidate->geometry().center().x()) {
                        target = candidate;
                        break;
                    }
                }
                bool after = false;
                if (!target) {
                    for (auto it = m_pinned.crbegin(); it != m_pinned.crend(); ++it) {
                        if (!(*it)->isHidden()) {
                            target = *it;
                            after = true;
                            break;
                        }
                    }
                }
                if (target && !movePanelAppPinned(
                                  button->property("gravityClassicPinnedPath").toString(),
                                  target->property("gravityClassicPinnedPath").toString(), after)) {
                    showToast(tr("No se pudo guardar el orden del panel"));
                }
                // No destruir el botón desde su propio filtro de eventos.
                QTimer::singleShot(0, this, &PanelWindow::reloadPinnedApps);
                return true;
            }
        }
    }
    return QWidget::eventFilter(watched, event);
}

void PanelWindow::refreshSniButtons()
{
    qDeleteAll(m_sniButtons);
    m_sniButtons.clear();
    for (StatusNotifierItemClient *item : m_sni->clients()) {
        if (!item->icon().isNull() && item->status() != QLatin1String("Passive"))
            m_sniButtons.append(new StatusNotifierButton(item, this));
    }
    refreshLayout();
}

void PanelWindow::showEvent(QShowEvent *event)
{
    QWidget::showEvent(event);
    refreshPinnedApps();
}

PanelWindow::PanelWindow(SettingsController *settings, ToplevelModel *toplevels, Clock *clock,
                         SystemStatus *status, SystemManager *system, MenuClient *menu,
                         NotificationClient *notifications, QScreen *screen, QWidget *parent)
    : QWidget(parent)
    , m_settings(settings)
    , m_toplevels(toplevels)
    , m_clock(clock)
    , m_status(status)
    , m_system(system)
    , m_menu(menu)
    , m_notifications(notifications)
    , m_screen(screen)
{
    setWindowFlags(Qt::FramelessWindowHint | Qt::Tool | Qt::NoDropShadowWindowHint);
    setAttribute(Qt::WA_TranslucentBackground);
    setAttribute(Qt::WA_NoSystemBackground);
    setWindowTitle(QStringLiteral("Gravity Classic Panel"));
    setMouseTracking(true);

    m_start = new StartButton([this] { m_menu->toggle(); }, this);

    m_wifi = new TrayButton(TrayKind::Wifi, this);
    m_wifi->clicked = [this] {
        m_menu->hideMenu();
        m_popup->show(QStringLiteral("network"));
    };

    m_volume = new TrayButton(TrayKind::Volume, this);
    m_volume->clicked = [this] {
        m_menu->hideMenu();
        m_popup->show(QStringLiteral("volume"));
    };

    m_battery = new TrayButton(TrayKind::Battery, this);
    m_battery->clicked = [this] {
        m_menu->hideMenu();
        m_popup->show(QStringLiteral("battery"));
    };

    m_notification = new TrayButton(TrayKind::Notifications, this);
    m_notification->clicked = [this] {
        m_menu->hideMenu();
        m_popup->show(QStringLiteral("notifications"));
    };

    m_clockButton = new TrayButton(TrayKind::Clock, this);
    m_clockButton->clicked = [this] {
        m_menu->hideMenu();
        m_popup->show(QStringLiteral("calendar"));
    };

    m_toast = new QLabel(this);
    m_toast->setAlignment(Qt::AlignCenter);
    m_toast->setStyleSheet(QStringLiteral(
        "QLabel { background: rgba(12,32,70,235); color: #f4f7ff;"
        " border: 1px solid rgba(138,189,233,190); border-radius: 9px;"
        " padding: 0 12px; font-size: 11px; font-weight: 600; }"));
    m_toast->hide();

    m_toastTimer = new QTimer(this);
    m_toastTimer->setSingleShot(true);
    m_toastTimer->setInterval(2600);
    connect(m_toastTimer, &QTimer::timeout, m_toast, &QLabel::hide);

    m_autoHideTimer = new QTimer(this);
    m_autoHideTimer->setSingleShot(true);
    m_autoHideTimer->setInterval(700);
    connect(m_autoHideTimer, &QTimer::timeout, this, &PanelWindow::hideForAutoHide);

    m_popup = new TrayPopupController(settings, system, status, notifications, clock, screen, this);

    connect(m_toplevels, &QAbstractItemModel::modelReset, this, &PanelWindow::refreshTasks);
    connect(m_toplevels, &QAbstractItemModel::rowsInserted, this, &PanelWindow::refreshTasks);
    connect(m_toplevels, &QAbstractItemModel::rowsRemoved, this, &PanelWindow::refreshTasks);
    connect(m_toplevels, &QAbstractItemModel::dataChanged, this, &PanelWindow::refreshTasks);

    connect(m_clock, &Clock::timeChanged, this, [this] {
        m_clockButton->update();
        refreshLayout();
    });
    connect(m_status, &SystemStatus::statusChanged, this, &PanelWindow::updateTray);
    connect(m_notifications, &NotificationClient::changed, this, &PanelWindow::updateTray);
    connect(m_system, &SystemManager::volumeChanged, this, [this] { m_volume->update(); });
    connect(m_system, &SystemManager::mutedChanged, this, [this] { m_volume->update(); });
    connect(m_system, &SystemManager::wifiEnabledChanged, this, [this] { m_wifi->update(); });
    connect(m_system, &SystemManager::connectivityChanged, this, [this] { m_wifi->update(); });

    connect(m_system, &SystemManager::errorOccurred, this, &PanelWindow::showToast);
    connect(m_system, &SystemManager::scanningChanged, this, [this] {
        if (m_system->scanning())
            return;
        const int count = int(m_system->wifiNetworks().size());
        showToast(count > 0 ? tr("%1 redes Wi-Fi encontradas").arg(count)
                            : tr("No se encontraron redes Wi-Fi"));
    });
    connect(m_system, &SystemManager::wifiEnabledChanged, this, [this] {
        if (!m_popup->isOpen()) return;
        showToast(m_system->wifiEnabled() ? tr("Wi-Fi activado") : tr("Wi-Fi desactivado"));
    });
    connect(m_system, &SystemManager::mutedChanged, this, [this] {
        showToast(m_system->muted() ? tr("Silenciado")
                                    : tr("Volumen %1%").arg(m_system->volume()));
    });
    connect(m_system, &SystemManager::networkManagerAvailableChanged, this, [this] {
        if (!m_system->networkManagerAvailable())
            showToast(tr("NetworkManager no disponible"));
    });

    connect(m_settings, &SettingsController::panelHeightChanged, this, [this] {
        refreshLayout();
        applySurface();
        update();
    });
    connect(m_settings, &SettingsController::panelPositionChanged, this, [this] {
        refreshLayout();
        applySurface();
        update();
    });
    connect(m_settings, &SettingsController::panelFullWidthChanged, this, [this] {
        refreshLayout();
        applySurface();
        update();
    });
    connect(m_settings, &SettingsController::panelSquareEndsChanged, this, [this] {
        refreshLayout();
        applySurface();
        update();
    });
    connect(m_settings, &SettingsController::panelAutoHideChanged, this,
            &PanelWindow::updateAutoHide);
    connect(m_settings, &SettingsController::panelOpacityChanged, this,
            qOverload<>(&QWidget::update));
    connect(m_settings, &SettingsController::notificationsSettingsChanged, this,
            &PanelWindow::updateTray);

    // Stellar WiM config/profile events are shown in the panel toast so the
    // user gets immediate feedback even when Settings is not open.
    m_wimIpc = new StellarIpcClient(this);
    connect(m_wimIpc, &StellarIpcClient::eventReceived, this,
            [this](const QJsonObject &event) {
        const QString type = event.value(QStringLiteral("type")).toString();
        if (type == QLatin1String("config")) {
            const QString key = event.value(QStringLiteral("key")).toString();
            showToast(tr("Stellar WiM: %1 actualizado").arg(key));
        } else if (type == QLatin1String("profile")) {
            const QString profile =
                event.value(QStringLiteral("profile")).toString();
            showToast(tr("Perfil Stellar WiM: %1").arg(profile));
        }
    });
    m_wimIpc->subscribe([](const QJsonObject &) {});

    if (m_screen) {
        setScreen(m_screen);
        resize(m_screen->geometry().width(), m_settings->panelHeight());
    }
    // Un único host para todas las salidas del proceso.
    static QPointer<StatusNotifierManager> host;
    if (!host) {
        host = new StatusNotifierManager(qApp);
        host->start();
    }
    m_sni = host;
    connect(m_sni, &StatusNotifierManager::itemsChanged, this, &PanelWindow::refreshSniButtons);
    connect(m_settings, &SettingsController::widgetsChanged, this, &PanelWindow::refreshPinnedApps);
    refreshSniButtons();
    refreshTasks();
    updateTray();
    refreshLayout();
}

void PanelWindow::applySurface()
{
    const bool flush = m_settings->panelFullWidth() || m_settings->panelSquareEnds();
    const bool atTop = m_settings->panelPosition() == QLatin1String("top");
    if (m_trigger)
        m_trigger->applySurface(m_screen, atTop);

    winId();
    if (QWindow *handle = windowHandle()) {
        Stellar::applyLayerSurface(handle, Stellar::SurfaceRole::Panel, m_screen,
                                   atTop, m_settings->panelHeight(), flush);
    }
}

PanelWindow::~PanelWindow()
{
    if (m_taskMenu) {
        delete m_taskMenu.data();
        m_taskMenu = nullptr;
    }
    if (m_trigger) {
        m_trigger->hide();
        delete m_trigger;
        m_trigger = nullptr;
    }
}

void PanelWindow::ensureTrigger()
{
    if (m_trigger)
        return;
    m_trigger = new PanelTrigger;
    m_trigger->activated = [this] { revealFromAutoHide(); };
}

void PanelWindow::updateAutoHide()
{
    if (!m_settings->panelAutoHide()) {
        ++m_autoHideGeneration;
        m_autoHideTimer->stop();
        if (m_trigger)
            m_trigger->hide();
        if (m_autoHidden) {
            m_autoHidden = false;
            applySurface();
            show();
            raise();
        }
        return;
    }

    if (m_autoHidden) {
        ensureTrigger();
        const bool atTop = m_settings->panelPosition() == QLatin1String("top");
        m_trigger->applySurface(m_screen, atTop);
        m_trigger->show();
        m_trigger->raise();
    } else if (m_trigger) {
        m_trigger->hide();
    }

    // Al activar la ocultación (o al arrancar con ella activa) el puntero puede
    // estar lejos del panel; no habrá un leaveEvent que inicie la cuenta atrás.
    if (!m_autoHidden && !underMouse())
        m_autoHideTimer->start();
}

void PanelWindow::scheduleAutoHide()
{
    if (!m_settings->panelAutoHide() || m_autoHidden)
        return;
    ++m_autoHideGeneration;
    m_autoHideTimer->start();
}

void PanelWindow::hideForAutoHide()
{
    if (!m_settings->panelAutoHide() || m_autoHidden)
        return;

    // No ocultar mientras haya un desplegable de la bandeja o el menú de
    // inicio abiertos: el puntero puede estar fuera del panel pero la
    // interacción sigue activa. El aviso interno del panel no cuenta: es un
    // hijo del panel y se oculta con él, así que no debe retrasar la
    // ocultación automática.
    const bool busy = QApplication::activePopupWidget() || (m_popup && m_popup->isOpen())
        || (m_taskMenu && m_taskMenu->isVisible());
    if (busy) {
        m_autoHideTimer->start();
        return;
    }

    const int generation = m_autoHideGeneration;
    if (m_menu) {
        QPointer<PanelWindow> panel(this);
        m_menu->queryMenuVisible([panel, generation](bool visible) {
            if (panel)
                panel->finishAutoHide(generation, visible);
        });
    } else {
        finishAutoHide(generation, false);
    }
}

void PanelWindow::finishAutoHide(int generation, bool menuVisible)
{
    if (generation != m_autoHideGeneration || !m_settings->panelAutoHide() || m_autoHidden)
        return;
    if (menuVisible || QApplication::activePopupWidget() || (m_popup && m_popup->isOpen())
        || (m_taskMenu && m_taskMenu->isVisible())) {
        m_autoHideTimer->start();
        return;
    }
    m_autoHidden = true;
    if (m_popup)
        m_popup->close();
    hide();

    ensureTrigger();
    const bool atTop = m_settings->panelPosition() == QLatin1String("top");
    m_trigger->applySurface(m_screen, atTop);
    m_trigger->show();
    m_trigger->raise();
}

void PanelWindow::revealFromAutoHide()
{
    if (!m_autoHidden)
        return;
    m_autoHidden = false;
    m_autoHideTimer->stop();
    if (m_trigger)
        m_trigger->hide();
    applySurface();
    show();
    raise();
}

int PanelWindow::clockWidth() const
{
    const qreal scale = qBound(24, height() - 8, 46) / 46.0;
    const QFont timeFont = Stellar::Ui::font(qMax(14, qRound(10.0 / scale)), true);
    QFontMetrics timeMetrics(timeFont);
    int width = timeMetrics.horizontalAdvance(m_clock->timeText());
    if (!m_clock->periodText().isEmpty()) {
        QFontMetrics periodMetrics(Stellar::Ui::font(qMax(10, qRound(8.0 / scale)), true));
        width += 4 + periodMetrics.horizontalAdvance(m_clock->periodText());
    }
    return qMax(128, width + 22);
}

void PanelWindow::refreshTasks()
{
    for (TaskButton *button : m_tasks) {
        button->hide();
        button->deleteLater();
    }
    m_tasks.clear();

    const int count = m_toplevels->count();
    for (int row = 0; row < count; ++row) {
        auto *button = new TaskButton(this);
        const QModelIndex index = m_toplevels->index(row, 0);
        QString title = m_toplevels->data(index, ToplevelModel::TitleRole).toString();
        const QString appId = m_toplevels->data(index, ToplevelModel::AppIdRole).toString();
        if (title.isEmpty())
            title = appId.isEmpty() ? tr("Sin título") : appId;
        button->setTask(title,
                        m_toplevels->data(index, ToplevelModel::IconRole).toString(),
                        m_toplevels->data(index, ToplevelModel::ActiveRole).toBool(),
                        m_toplevels->data(index, ToplevelModel::MinimizedRole).toBool());
        button->setProperty("activeTask",
                            m_toplevels->data(index, ToplevelModel::ActiveRole).toBool());
        const QPersistentModelIndex taskIndex(index);
        button->activated = [this, taskIndex] {
            if (taskIndex.isValid())
                m_toplevels->toggleMinimize(taskIndex.row());
        };
        button->closeRequested = [this, taskIndex] {
            if (taskIndex.isValid())
                m_toplevels->closeWindow(taskIndex.row());
        };
        button->contextRequested = [this, button, taskIndex] {
            showTaskMenu(button, taskIndex);
        };
        button->show();
        m_tasks.append(button);
    }
    refreshLayout();
}

void PanelWindow::showTaskMenu(TaskButton *button, const QPersistentModelIndex &index)
{
    if (!button || !index.isValid())
        return;
    if (m_taskMenu)
        m_taskMenu->close();

    auto *menu = new TaskGlassMenu;
    menu->setObjectName(QStringLiteral("panelTaskMenu"));
    menu->setAttribute(Qt::WA_DeleteOnClose);
    m_taskMenu = menu;
    m_autoHideTimer->stop();

    auto *content = new QWidget(menu);
    content->setObjectName(QStringLiteral("popupContent"));
    auto *layout = new QVBoxLayout(content);
    layout->setContentsMargins(12, 12, 12, 12);
    layout->setSpacing(6);
    auto *open = new QPushButton(QIcon::fromTheme(QStringLiteral("window-new")),
                                 tr("Abrir nueva ventana"), content);
    auto *close = new QPushButton(QIcon::fromTheme(QStringLiteral("window-close")),
                                  tr("Cerrar"), content);
    open->setObjectName(QStringLiteral("openNewWindow"));
    close->setObjectName(QStringLiteral("closeTaskWindow"));
    open->setCursor(Qt::PointingHandCursor);
    close->setCursor(Qt::PointingHandCursor);
    layout->addWidget(open);
    layout->addWidget(close);
    auto *menuLayout = new QVBoxLayout(menu);
    menuLayout->setContentsMargins(0, 0, 0, 0);
    menuLayout->addWidget(content);
    menu->setFixedSize(content->sizeHint());

    const DesktopEntry *entry = DesktopEntryIndex::instance().findByAppId(
        index.data(ToplevelModel::AppIdRole).toString());
    const QString desktopFile = entry ? entry->sourceFile : QString();
    open->setEnabled(!desktopFile.isEmpty());
    if (desktopFile.isEmpty())
        open->setToolTip(tr("No se encontró un lanzador para esta aplicación"));
    connect(open, &QPushButton::clicked, this, [this, menu, desktopFile] {
        menu->close();
        AppLauncher launcher;
        if (!launcher.launchDesktopFile(desktopFile))
            showToast(tr("No se pudo abrir una nueva ventana"));
    });
    connect(close, &QPushButton::clicked, this, [this, menu, index] {
        menu->close();
        if (index.isValid())
            m_toplevels->closeWindow(index.row());
    });
    connect(m_toplevels, &QAbstractItemModel::rowsRemoved, menu, [menu, index] {
        if (!index.isValid())
            menu->close();
    });
    menu->dismissed = [this] {
        if (!underMouse())
            scheduleAutoHide();
    };

    const bool atTop = m_settings->panelPosition() == QLatin1String("top");
    const int buttonX = button->mapTo(this, QPoint(0, 0)).x();
    const bool flush = m_settings->panelFullWidth() || m_settings->panelSquareEnds();
    menu->showAt(m_screen, atTop, m_settings->panelHeight(), flush,
                 buttonX + (flush ? 0 : Stellar::PanelMargin));
}

void PanelWindow::updateTray()
{
    m_battery->setVisible(m_status->hasBattery());
    m_notification->setVisible(m_settings->notificationsTrayIcon());
    m_wifi->update();
    m_volume->update();
    m_battery->update();
    m_notification->update();
    m_clockButton->update();
    refreshLayout();
}

void PanelWindow::refreshLayout()
{
    if (m_settings->panelHeight() != height())
        resize(width(), m_settings->panelHeight());

    const int panelHeight = height();
    const int itemSize = qBound(24, panelHeight - 8, 46);
    const qreal scale = itemSize / 46.0;
    const auto scaled = [scale](int value) { return qMax(1, qRound(value * scale)); };
    const int centered = (panelHeight - itemSize) / 2;
    m_start->setGeometry(scaled(4), 1, scaled(77), panelHeight - 2);

    int right = width() - scaled(10);
    const int clockW = scaled(clockWidth());
    m_clockButton->setGeometry(right - clockW, centered, clockW, itemSize);
    right = m_clockButton->x() - scaled(16);

    // isVisible() también depende de que el panel ya esté mostrado. Antes del
    // primer show(), usar el estado explícito de cada botón para posicionarlo.
    if (!m_notification->isHidden()) {
        right -= scaled(44);
        m_notification->setGeometry(right, centered, scaled(44), itemSize);
        right -= scaled(2);
    }
    if (!m_battery->isHidden()) {
        const int batteryWidth = 44;
        right -= scaled(batteryWidth);
        m_battery->setGeometry(right, centered, scaled(batteryWidth), itemSize);
        right -= scaled(2);
    }
    right -= scaled(44);
    m_volume->setGeometry(right, centered, scaled(44), itemSize);
    right -= scaled(2);
    right -= scaled(44);
    m_wifi->setGeometry(right, centered, scaled(44), itemSize);

    const int left = m_start->geometry().right() + scaled(12);
    int startX = left + scaled(12);
    for (auto *button : m_sniButtons) {
        right -= scaled(30);
        button->setGeometry(right, centered, scaled(30), itemSize);
        button->show();
    }
    for (auto *button : m_pinned) {
        const bool fits = startX + itemSize < right - scaled(60);
        button->setVisible(fits);
        if (fits) {
            button->setIconSize(QSize(itemSize-4,itemSize-4));
            button->setGeometry(startX, centered, itemSize, itemSize);
            startX += itemSize + scaled(18);
        }
    }

    int endX = right - scaled(58);
    int x = startX;
    for (TaskButton *button : m_tasks) {
        const int desired = scaled(button->property("activeTask").toBool() ? 178 : 46);
        const int remaining = endX - x;
        if (remaining < scaled(30)) {
            button->hide();
            continue;
        }
        const int taskWidth = qMin(desired, remaining);
        button->setGeometry(x, centered, taskWidth, itemSize);
        button->show();
        x += taskWidth + scaled(8);
    }
}

void PanelWindow::enterEvent(QEnterEvent *event)
{
    ++m_autoHideGeneration;
    m_autoHideTimer->stop();
    if (m_autoHidden)
        revealFromAutoHide();
    QWidget::enterEvent(event);
}

void PanelWindow::leaveEvent(QEvent *event)
{
    scheduleAutoHide();
    QWidget::leaveEvent(event);
}

void PanelWindow::paintEvent(QPaintEvent *)
{
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing);

    const bool square = m_settings->panelSquareEnds();
    painter.setOpacity(qBound(0.3, m_settings->panelOpacity() / 100.0, 1.0));
    Stellar::Ui::paintGlass(painter,
                            square ? QRectF(rect())
                                   : QRectF(rect()).adjusted(1, 1, -1, -1),
                            square ? 0 : Stellar::Ui::ClassicGlass::Panel,
                            Stellar::Ui::stellarShellTheme() ? Stellar::Ui::PanelTop() : QColor(8, 24, 53, 224), Stellar::Ui::PanelBottom(),
                            Stellar::Ui::stellarShellTheme() ? QColor(0x61, 0xce, 0xc2, 0x99)
                                                            : Stellar::Ui::ClassicGlass::outline());
    painter.setOpacity(1.0);

    painter.setPen(Qt::NoPen);
    painter.setBrush(Stellar::Ui::Divider());
    const int dividerHeight = qMin(30, qMax(8, height() - 12));
    painter.drawRect(QRect(m_start->geometry().right() + qMax(4, m_start->width() * 12 / 46),
                           (height() - dividerHeight) / 2, 1, dividerHeight));
    if (m_clockButton) {
        painter.drawRect(QRect(m_clockButton->x() - qMax(4, m_start->width() * 10 / 46),
                               (height() - dividerHeight) / 2, 1, dividerHeight));
    }
}

void PanelWindow::resizeEvent(QResizeEvent *event)
{
    QWidget::resizeEvent(event);
    refreshLayout();
    if (m_toast && m_toast->isVisible()) {
        m_toast->adjustSize();
        showToast(m_toast->text());
    }
}

void PanelWindow::contextMenuEvent(QContextMenuEvent *event)
{
    auto *menu = new QMenu(this);
    menu->setAttribute(Qt::WA_DeleteOnClose);
    menu->setStyleSheet(Stellar::Ui::contextMenuStyleSheet());
    menu->addAction(tr("Configurar panel…"), this, [this] {
        if (!QProcess::startDetached(QCoreApplication::applicationDirPath()+"/gravity-classic-settings", {"--panel-settings"}))
            showToast(tr("No se pudo abrir la configuración del panel"));
    });
    auto *autoHide = menu->addAction(tr("Ocultar automáticamente"));
    autoHide->setCheckable(true);
    autoHide->setChecked(m_settings->panelAutoHide());
    connect(autoHide, &QAction::toggled, m_settings, &SettingsController::setPanelAutoHide);
    menu->popup(event->globalPos());
    event->accept();
}

void PanelWindow::mousePressEvent(QMouseEvent *event)
{
    if (event->button() == Qt::LeftButton)
        m_menu->hideMenu();
    QWidget::mousePressEvent(event);
}

void PanelWindow::keyPressEvent(QKeyEvent *event)
{
    if (event->key() == Qt::Key_Escape) {
        m_popup->close();
        event->accept();
        return;
    }
    QWidget::keyPressEvent(event);
}

void PanelWindow::wheelEvent(QWheelEvent *event)
{
    QWidget::wheelEvent(event);
}

void PanelWindow::showToast(const QString &message)
{
    if (message.isEmpty())
        return;
    m_toast->setText(message);
    m_toast->adjustSize();
    const int width = qMin(280, m_toast->sizeHint().width() + 24);
    int right = m_wifi->x();
    if (m_volume->x() < right)
        right = m_volume->x();
    const int toastHeight = qMin(34, qMax(20, height() - 6));
    m_toast->setGeometry(qMax(4, right - 12 - width), (height() - toastHeight) / 2,
                         width, toastHeight);
    m_toast->show();
    m_toast->raise();
    m_toastTimer->start();
}

// ===========================================================================
// TrayPopupController
// ===========================================================================

TrayPopupController::TrayPopupController(SettingsController *settings, SystemManager *system,
                                         SystemStatus *status,
                                         NotificationClient *notifications, Clock *clock,
                                         QScreen *screen, QObject *parent)
    : QObject(parent)
    , m_settings(settings)
    , m_system(system)
    , m_status(status)
    , m_notifications(notifications)
    , m_clock(clock)
    , m_screen(screen)
{
}

TrayPopupController::~TrayPopupController()
{
    delete m_popup;
    delete m_catcher;
}

void TrayPopupController::ensureWindows()
{
    if (!m_popup) {
        m_popup = new PopupWindow(this);
        m_popup->applySurface(m_screen);
    }
    if (!m_catcher) {
        m_catcher = new Catcher(this);
        m_catcher->applySurface(m_screen);
    }
}

void TrayPopupController::show(const QString &type)
{
    ensureWindows();
    if (m_type == type && m_popup && m_popup->isVisible()) {
        close();
        return;
    }

    m_type = type;
    m_popup->applySurface(m_screen);
    m_popup->setStyleSheet(Stellar::Ui::popupStyleSheet());
    m_popup->setType(type);
    if (m_catcher) {
        m_catcher->show();
        m_catcher->raise();
    }
    m_popup->show();
    m_popup->raise();
    m_popup->activateWindow();
}

void TrayPopupController::close()
{
    m_type.clear();
    if (m_popup)
        m_popup->hide();
    if (m_catcher)
        m_catcher->hide();
}

void TrayPopupController::refresh()
{
    if (m_popup && m_popup->isVisible() && !m_type.isEmpty())
        m_popup->rebuild();
}

bool TrayPopupController::isOpen() const
{
    return m_popup && m_popup->isVisible();
}

// ===========================================================================
// NotificationToast
// ===========================================================================

NotificationToast::NotificationToast(SettingsController *settings, QScreen *screen, QWidget *parent)
    : QWidget(parent)
    , m_settings(settings)
    , m_screen(screen)
{
    setWindowFlags(Qt::FramelessWindowHint | Qt::Tool | Qt::NoDropShadowWindowHint);
    setAttribute(Qt::WA_TranslucentBackground);
    setAttribute(Qt::WA_NoSystemBackground);
    setWindowTitle(QStringLiteral("Stellar Notification"));
    setCursor(Qt::ArrowCursor);
    resize(Stellar::ToastWidth, Stellar::ToastHeight);

    m_timer = new QTimer(this);
    m_timer->setSingleShot(true);
    m_timer->setInterval(7000);
    connect(m_timer, &QTimer::timeout, this, &NotificationToast::dismiss);
}

void NotificationToast::applySurface()
{
    winId();
    if (QWindow *handle = windowHandle()) {
        Stellar::applyLayerSurface(handle, Stellar::SurfaceRole::NotificationToast, m_screen,
                                   false, m_settings->panelHeight(),
                                   m_settings->panelFullWidth()
                                       || m_settings->panelSquareEnds());
    }
}

void NotificationToast::showNotification(const QVariantMap &notification)
{
    m_notification = notification;
    update();
    show();
    raise();
    m_timer->start();
}

void NotificationToast::dismiss()
{
    m_timer->stop();
    m_notification.clear();
    hide();
}

void NotificationToast::paintEvent(QPaintEvent *)
{
    if (m_notification.isEmpty())
        return;

    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing);
    painter.setRenderHint(QPainter::SmoothPixmapTransform);
    Stellar::Ui::paintGlass(painter, QRectF(rect()).adjusted(1, 1, -1, -1), 16,
                            Stellar::Ui::MenuTop(), Stellar::Ui::MenuBottom(),
                            Stellar::Ui::stellarShellTheme() ? QColor(0x54, 0xbc, 0xb5)
                                                            : QColor(0x8f, 0xcf, 0xe7));

    const QString iconName = m_notification.value(QStringLiteral("appIcon")).toString().isEmpty()
        ? QStringLiteral("preferences-desktop-notification-bell")
        : m_notification.value(QStringLiteral("appIcon")).toString();
    const QPixmap icon = Stellar::Ui::iconPixmap(iconName, 42);
    if (!icon.isNull())
        painter.drawPixmap(QRect(16, 18, 42, 42), icon);

    painter.setFont(Stellar::Ui::font(10, true));
    painter.setPen(Stellar::Ui::TextSecondary());
    const QString appName = m_notification.value(QStringLiteral("appName")).toString().isEmpty()
        ? tr("Notificación")
        : m_notification.value(QStringLiteral("appName")).toString();
    painter.drawText(QRect(70, 16, width() - 120, 16),
                     Qt::AlignLeft | Qt::AlignVCenter,
                     painter.fontMetrics().elidedText(appName, Qt::ElideRight, width() - 120));

    painter.setFont(Stellar::Ui::font(14, true));
    painter.setPen(Stellar::Ui::TextPrimary());
    painter.drawText(QRect(70, 32, width() - 120, 20),
                     Qt::AlignLeft | Qt::AlignVCenter,
                     painter.fontMetrics().elidedText(
                         m_notification.value(QStringLiteral("summary")).toString(),
                         Qt::ElideRight, width() - 120));

    painter.setFont(Stellar::Ui::font(11));
    painter.setPen(Stellar::Ui::TextSecondary());
    painter.save();
    painter.setClipRect(QRect(20, 66, width() - 40, 62));
    painter.drawText(QRect(20, 66, width() - 40, 62),
                     Qt::AlignLeft | Qt::AlignTop | Qt::TextWordWrap,
                     m_notification.value(QStringLiteral("body")).toString());
    painter.restore();

    painter.setFont(Stellar::Ui::font(10));
    painter.setPen(Stellar::Ui::TextMuted());
    const qint64 timestamp = m_notification.value(QStringLiteral("timestamp")).toLongLong();
    if (timestamp > 0) {
        painter.drawText(QRect(20, height() - 24, 100, 16),
                         Qt::AlignLeft | Qt::AlignVCenter,
                         QLocale().toString(QDateTime::fromMSecsSinceEpoch(timestamp),
                                            QStringLiteral("hh:mm")));
    }
    painter.drawText(QRect(width() - 150, height() - 24, 132, 16),
                     Qt::AlignRight | Qt::AlignVCenter, QStringLiteral("Stellar Gravity"));

    painter.setFont(Stellar::Ui::font(12));
    painter.setPen(Stellar::Ui::TextSecondary());
    painter.drawText(QRect(width() - 38, 8, 26, 26), Qt::AlignCenter,
                     QStringLiteral("✕"));
}

void NotificationToast::mousePressEvent(QMouseEvent *event)
{
    const QRect closeRect(width() - 38, 8, 26, 26);
    if (event->button() == Qt::LeftButton
        && closeRect.contains(event->position().toPoint())) {
        dismiss();
        event->accept();
        return;
    }
    QWidget::mousePressEvent(event);
}
