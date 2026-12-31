#pragma once

#include <QObject>
#include <QString>
#include <QStringList>
#include <QVector>

#include <cstdint>

struct wl_array;
struct wl_callback;
struct wl_display;
struct wl_event_queue;
struct wl_output;
struct wl_registry;
struct ext_workspace_group_handle_v1;
struct ext_workspace_handle_v1;
struct ext_workspace_manager_v1;

class QSocketNotifier;

/*!
 * Escritorios reales del compositor, expuestos por el protocolo oficial
 * Wayland ext-workspace-v1.
 *
 * El modelo abre su propia conexión Wayland (con wl_display_connect) y su
 * propia wl_event_queue. Un QSocketNotifier sobre el fd de esa conexión es el
 * único lector del socket: no se comparte el fd de QtWayland, que ya es leído
 * por el bucle de eventos de Qt. Así el hilo de UI nunca se bloquea esperando
 * eventos del compositor.
 *
 * El estado activo y la capacidad de activación siempre vienen del compositor:
 * nunca se simula un cambio de escritorio activo. activate() sólo envía la
 * petición ext_workspace_handle_v1::activate cuando el handle ha anunciado la
 * bit EXT_WORKSPACE_HANDLE_V1_WORKSPACE_CAPABILITIES_ACTIVATE.
 */
class WorkspaceModel : public QObject
{
    Q_OBJECT

public:
    explicit WorkspaceModel(QObject *parent = nullptr);
    ~WorkspaceModel() override;

    bool available() const;
    bool canActivate() const;
    int count() const;
    int currentIndex() const;
    QStringList names() const;
    QString backend() const;

public slots:
    bool activate(int index);

signals:
    void changed();

private:
    struct Group;
    struct Workspace;

    static void registryGlobal(void *data, wl_registry *registry, uint32_t name,
                               const char *interface, uint32_t version);
    static void registryRemove(void *data, wl_registry *registry, uint32_t name);
    static void syncDone(void *data, wl_callback *callback, uint32_t callbackData);

    static void managerWorkspaceGroup(void *data, ext_workspace_manager_v1 *manager,
                                      ext_workspace_group_handle_v1 *group);
    static void managerWorkspace(void *data, ext_workspace_manager_v1 *manager,
                                 ext_workspace_handle_v1 *workspace);
    static void managerDone(void *data, ext_workspace_manager_v1 *manager);
    static void managerFinished(void *data, ext_workspace_manager_v1 *manager);

    static void groupCapabilities(void *data, ext_workspace_group_handle_v1 *group,
                                  uint32_t capabilities);
    static void groupOutputEnter(void *data, ext_workspace_group_handle_v1 *group,
                                 wl_output *output);
    static void groupOutputLeave(void *data, ext_workspace_group_handle_v1 *group,
                                 wl_output *output);
    static void groupWorkspaceEnter(void *data, ext_workspace_group_handle_v1 *group,
                                    ext_workspace_handle_v1 *workspace);
    static void groupWorkspaceLeave(void *data, ext_workspace_group_handle_v1 *group,
                                    ext_workspace_handle_v1 *workspace);
    static void groupRemoved(void *data, ext_workspace_group_handle_v1 *group);

    static void workspaceId(void *data, ext_workspace_handle_v1 *workspace, const char *id);
    static void workspaceName(void *data, ext_workspace_handle_v1 *workspace, const char *name);
    static void workspaceCoordinates(void *data, ext_workspace_handle_v1 *workspace,
                                     wl_array *coordinates);
    static void workspaceState(void *data, ext_workspace_handle_v1 *workspace, uint32_t states);
    static void workspaceCapabilities(void *data, ext_workspace_handle_v1 *workspace,
                                      uint32_t capabilities);
    static void workspaceRemoved(void *data, ext_workspace_handle_v1 *workspace);

    void setupWayland();
    void teardownWayland();
    void readEvents();
    void writeAvailable();
    bool flushOutgoing();
    void connectionLost();
    void resetWorkspaces();
    void markChanged();

    Workspace *workspaceFor(const ext_workspace_handle_v1 *handle) const;
    Group *groupFor(const ext_workspace_group_handle_v1 *handle) const;
    void removeWorkspace(Workspace *workspace);
    void removeGroup(Group *group);

    wl_display *m_display = nullptr;
    wl_event_queue *m_queue = nullptr;
    wl_registry *m_registry = nullptr;
    wl_callback *m_syncCallback = nullptr;
    ext_workspace_manager_v1 *m_manager = nullptr;
    QSocketNotifier *m_readNotifier = nullptr;
    QSocketNotifier *m_writeNotifier = nullptr;
    QVector<Group *> m_groups;
    QVector<Workspace *> m_workspaces;
    uint32_t m_managerName = 0;
    bool m_readPrepared = false;
    bool m_synced = false;
    bool m_changeQueued = false;
    bool m_dirty = false;
};
