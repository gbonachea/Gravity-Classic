#pragma once

#include <QDBusAbstractAdaptor>
#include <QDBusContext>
#include <QHash>
#include <QPixmap>
#include <QPointer>
#include <QSet>
#include <QStringList>
#include <QVariantMap>
#include <QWidget>

class QToolButton;
class Clock;
class MenuClient;
class NotificationClient;
class PanelTrigger;
class SettingsController;
class StellarIpcClient;
class SystemManager;
class SystemStatus;
class ToplevelModel;
class QDBusPendingCallWatcher;
class QDBusServiceWatcher;
class QFileSystemWatcher;
class QLabel;
class QPersistentModelIndex;
class QPoint;
class QScreen;
class QShowEvent;
class QTimer;
class TrayPopupController;

class StatusNotifierItemClient;
class StatusNotifierManager;

/*!
 * Barra del panel en Qt Widgets: botón de inicio, lista de ventanas, bandeja
 * del sistema y reloj. Sustituye a qml/panel/Main.qml conservando los mismos
 * datos de SystemManager, SystemStatus y ToplevelModel.
 */
class PanelWindow final : public QWidget
{
    Q_OBJECT

public:
    PanelWindow(SettingsController *settings, ToplevelModel *toplevels, Clock *clock,
                SystemStatus *status, SystemManager *system, MenuClient *menu,
                NotificationClient *notifications, QScreen *screen,
                QWidget *parent = nullptr);
    ~PanelWindow() override;

    void applySurface();
    void refreshLayout();
    void showToast(const QString &message);

    // Aplica el estado de la ocultación automática (activar/desactivar la
    // franja sensible al puntero y mostrar u ocultar el panel).
    void updateAutoHide();

    TrayPopupController *popupController() const { return m_popup; }

    // Relee panel/pinnedApps tras un cambio hecho por el Centro de ajustes.
    void reloadPinnedApps();

protected:
    bool eventFilter(QObject *watched, QEvent *event) override;
    void contextMenuEvent(QContextMenuEvent *event) override;
    void enterEvent(QEnterEvent *event) override;
    void leaveEvent(QEvent *event) override;
    void showEvent(QShowEvent *event) override;
    void paintEvent(QPaintEvent *event) override;
    void resizeEvent(QResizeEvent *event) override;
    void mousePressEvent(QMouseEvent *event) override;
    void keyPressEvent(QKeyEvent *event) override;
    void wheelEvent(QWheelEvent *event) override;

private:
    class StartButton;

    class TaskButton;
    class TrayButton;
    class StatusNotifierButton;

    void refreshTasks();
    void refreshPinnedApps();
    void refreshSniButtons();
    void showTaskMenu(TaskButton *button, const QPersistentModelIndex &index);
    void updateTray();
    int clockWidth() const;
    void ensureTrigger();
    void scheduleAutoHide();
    void hideForAutoHide();
    void finishAutoHide(int generation, bool menuVisible);
    void revealFromAutoHide();

    SettingsController *m_settings = nullptr;
    ToplevelModel *m_toplevels = nullptr;
    Clock *m_clock = nullptr;
    SystemStatus *m_status = nullptr;
    SystemManager *m_system = nullptr;
    MenuClient *m_menu = nullptr;
    NotificationClient *m_notifications = nullptr;
    StellarIpcClient *m_wimIpc = nullptr;
    QScreen *m_screen = nullptr;

    StartButton *m_start = nullptr;
    QList<QToolButton *> m_pinned;
    QPointer<QToolButton> m_draggedPin;
    QPoint m_pinPressPosition;
    bool m_pinDragging = false;
    TrayButton *m_wifi = nullptr;
    TrayButton *m_volume = nullptr;
    TrayButton *m_battery = nullptr;
    TrayButton *m_notification = nullptr;
    TrayButton *m_clockButton = nullptr;
    QList<TaskButton *> m_tasks;
    QList<StatusNotifierButton *> m_sniButtons;
    QPointer<QWidget> m_taskMenu;

    QLabel *m_toast = nullptr;
    QTimer *m_toastTimer = nullptr;
    TrayPopupController *m_popup = nullptr;

    // SettingsController no expone una señal específica para panel/pinnedApps.
    // La vista se reconstruye al reaparecer y cuando cambia el archivo real de
    // QSettings (QFileSystemWatcher), sin sondeos periódicos.
    QFileSystemWatcher *m_settingsWatcher = nullptr;

    StatusNotifierManager *m_sni = nullptr;

    // Ocultación automática: franja de 3 px en el borde y temporizador que
    // oculta el panel al salir con el puntero.
    PanelTrigger *m_trigger = nullptr;
    QTimer *m_autoHideTimer = nullptr;
    bool m_autoHidden = false;
    int m_autoHideGeneration = 0;
};

/*!
 * Adaptador real de org.kde.StatusNotifierWatcher. Solo se exporta cuando no
 * existía otro watcher en el bus de sesión; en caso contrario el panel actúa
 * como cliente y nunca registra este nombre.
 */
class StatusNotifierWatcherAdaptor final : public QObject,
                                           protected QDBusContext
{
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.kde.StatusNotifierWatcher")
    Q_PROPERTY(QStringList RegisteredStatusNotifierItems READ registeredItems)
    Q_PROPERTY(bool IsStatusNotifierHostRegistered READ hostRegistered)
    Q_PROPERTY(int ProtocolVersion READ protocolVersion)

public:
    explicit StatusNotifierWatcherAdaptor(StatusNotifierManager *manager, QObject *parent);

    QStringList registeredItems() const;
    bool hostRegistered() const;
    int protocolVersion() const;

public Q_SLOTS:
    // El argumento puede ser un nombre de servicio (formato antiguo) o una
    // ruta de objeto (formato nuevo). En ambos casos se guarda el servicio
    // real que llama, nunca un valor inventado.
    void RegisterStatusNotifierItem(const QString &serviceOrPath);
    void RegisterStatusNotifierHost(const QString &service);

Q_SIGNALS:
    void StatusNotifierItemRegistered(const QString &item);
    void StatusNotifierItemUnregistered(const QString &item);
    void StatusNotifierHostRegistered();
    void StatusNotifierHostUnregistered();

private:
    StatusNotifierManager *m_manager = nullptr;
};

/*!
 * Cliente de un org.kde.StatusNotifierItem real: lee sus propiedades por
 * D-Bus y reenvía Activate/ContextMenu/Scroll al servicio que lo publica.
 */
class StatusNotifierItemClient final : public QObject
{
    Q_OBJECT

public:
    StatusNotifierItemClient(const QString &service, const QString &path,
                             QObject *parent = nullptr);
    ~StatusNotifierItemClient() override;

    QString service() const { return m_service; }
    QString path() const { return m_path; }
    QString title() const { return m_title; }
    QString status() const { return m_status; }
    QString iconName() const { return m_iconName; }
    QString menuPath() const { return m_menuPath; }
    bool itemIsMenu() const { return m_itemIsMenu; }
    QPixmap icon() const { return m_icon; }

    void refresh();
    void activate(const QPoint &pos);
    void contextMenu(const QPoint &pos);
    void scroll(int delta, const QString &orientation);
    void showMenu(const QPoint &pos);

Q_SIGNALS:
    void changed();
    void gone();

private Q_SLOTS:
    void onGetAllFinished(QDBusPendingCallWatcher *watcher);
    void handlePropertiesChanged(const QString &interfaceName,
                                 const QVariantMap &changed,
                                 const QStringList &invalidated);
    void handleItemSignal();
    void handleOwnerChanged(const QString &service, const QString &oldOwner,
                            const QString &newOwner);

private:
    void applyProperties(const QVariantMap &properties);
    bool invokeItemMethod(const QString &method, const QVariantList &arguments) const;

    QString m_service;
    QString m_path;
    QString m_title;
    QString m_status;
    QString m_iconName;
    QString m_menuPath;
    QPixmap m_icon;
    bool m_itemIsMenu = false;
    QDBusServiceWatcher *m_serviceWatcher = nullptr;
};

/*!
 * Un watcher externo publica rutas de objetos pero no el servicio que las
 * aloja. Esta búsqueda consulta Get/Title en los nombres ya registrados en el
 * bus; solo acepta el primero que responde de verdad.
 */
class StatusNotifierDiscovery final : public QObject
{
    Q_OBJECT

public:
    StatusNotifierDiscovery(StatusNotifierManager *manager, const QString &path,
                            QObject *parent = nullptr);

private Q_SLOTS:
    void onFinished(QDBusPendingCallWatcher *watcher);

private:
    QPointer<StatusNotifierManager> m_manager;
    QString m_path;
    int m_pending = 0;
    bool m_found = false;
};

/*!
 * Dueño de la bandeja SNI: decide si hay watcher, registra el propio solo si
 * el nombre está libre y mantiene la lista real de ítems/botones.
 */
class StatusNotifierManager final : public QObject
{
    Q_OBJECT

public:
    explicit StatusNotifierManager(QObject *parent = nullptr);
    ~StatusNotifierManager() override;

    void start();
    QStringList registeredItems() const;
    bool hostRegistered() const;
    QList<StatusNotifierItemClient *> clients() const { return m_items.values(); }

    void addItem(const QString &service, const QString &path);
    void removeItem(const QString &service, const QString &path);
    void registerHost(const QString &service);

public Q_SLOTS:
    void onWatcherItemRegistered(const QString &value);
    void onWatcherItemUnregistered(const QString &value);

private Q_SLOTS:
    void onWatcherItemsFinished(QDBusPendingCallWatcher *watcher);
    void onWatcherOwnerChanged(const QString &service, const QString &oldOwner,
                               const QString &newOwner);

private:
    void connectExternalWatcher();
    void requestWatcherItems();
    void tryBecomeWatcher();
    void discoverItemService(const QString &path);
    void removeClient(StatusNotifierItemClient *client);
    void clearItems();

    StatusNotifierWatcherAdaptor *m_adaptor = nullptr;
    QDBusServiceWatcher *m_watcherOwnerWatch = nullptr;
    bool m_ownsWatcher = false;
    bool m_hostNameRegistered = false;
    QHash<QString, StatusNotifierItemClient *> m_items;
    QSet<QString> m_hostServices;

Q_SIGNALS:
    void itemsChanged();
};

/*!
 * Controla la ventana emergente de la bandeja y la superficie transparente
 * que la cierra al hacer clic fuera. Ambas son layer-shell de tipo Popup y
 * PopupCatcher.
 */
class TrayPopupController final : public QObject
{
    Q_OBJECT

public:
    TrayPopupController(SettingsController *settings, SystemManager *system,
                        SystemStatus *status, NotificationClient *notifications,
                        Clock *clock, QScreen *screen, QObject *parent = nullptr);
    ~TrayPopupController() override;

    void show(const QString &type);
    void close();
    void refresh();
    bool isOpen() const;

private:
    class PopupWindow;
    class Catcher;

    void ensureWindows();

    SettingsController *m_settings = nullptr;
    SystemManager *m_system = nullptr;
    SystemStatus *m_status = nullptr;
    NotificationClient *m_notifications = nullptr;
    Clock *m_clock = nullptr;
    QScreen *m_screen = nullptr;
    QPointer<PopupWindow> m_popup;
    QPointer<Catcher> m_catcher;
    QString m_type;
};

/*!
 * Notificación emergente (layer-shell NotificationToast). Se oculta sola a
 * los pocos segundos y conserva el mismo contenido que la vista QML.
 */
class NotificationToast final : public QWidget
{
    Q_OBJECT

public:
    NotificationToast(SettingsController *settings, QScreen *screen,
                      QWidget *parent = nullptr);

    void applySurface();
    void showNotification(const QVariantMap &notification);
    void dismiss();

protected:
    void paintEvent(QPaintEvent *event) override;
    void mousePressEvent(QMouseEvent *event) override;

private:
    SettingsController *m_settings = nullptr;
    QScreen *m_screen = nullptr;
    QVariantMap m_notification;
    QTimer *m_timer = nullptr;
};
