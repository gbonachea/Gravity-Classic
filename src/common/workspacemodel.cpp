#include "workspacemodel.h"

#include <QGuiApplication>
#include <QLatin1String>
#include <QMetaObject>
#include <QSocketNotifier>

#include <algorithm>
#include <cerrno>
#include <cstring>

// El header generado lo añade CMake a ${CMAKE_CURRENT_BINARY_DIR}/generated.
// Si la regla de generación no está activa, el modelo compila sin backend y
// expone exclusivamente el estado "sin API" (available()==false, backend()=="none").
#if defined(__has_include)
#    if __has_include("ext-workspace-v1-client-protocol.h") && __has_include(<wayland-client.h>)
#        define STELLAR_HAVE_EXT_WORKSPACE 1
#    endif
#endif
#ifndef STELLAR_HAVE_EXT_WORKSPACE
#    define STELLAR_HAVE_EXT_WORKSPACE 0
#endif

#if STELLAR_HAVE_EXT_WORKSPACE
extern "C" {
#    include <wayland-client.h>
#    include "ext-workspace-v1-client-protocol.h"
}
#endif

#if STELLAR_HAVE_EXT_WORKSPACE
namespace {

// wayland-scanner 1.24 genera los valores sin sufijo; versiones anteriores
// usan el sufijo _BIT para las enumeraciones bitfield.
#    if defined(EXT_WORKSPACE_HANDLE_V1_STATE_ACTIVE_BIT)
constexpr uint32_t kStateActive = EXT_WORKSPACE_HANDLE_V1_STATE_ACTIVE_BIT;
#    else
constexpr uint32_t kStateActive = EXT_WORKSPACE_HANDLE_V1_STATE_ACTIVE;
#    endif

#    if defined(EXT_WORKSPACE_HANDLE_V1_WORKSPACE_CAPABILITIES_ACTIVATE_BIT)
constexpr uint32_t kCapabilityActivate = EXT_WORKSPACE_HANDLE_V1_WORKSPACE_CAPABILITIES_ACTIVATE_BIT;
#    else
constexpr uint32_t kCapabilityActivate = EXT_WORKSPACE_HANDLE_V1_WORKSPACE_CAPABILITIES_ACTIVATE;
#    endif

} // namespace
#endif

struct WorkspaceModel::Group
{
    ext_workspace_group_handle_v1 *handle = nullptr;
    uint32_t capabilities = 0;
};

struct WorkspaceModel::Workspace
{
    ext_workspace_handle_v1 *handle = nullptr;
    Group *group = nullptr;
    QString id;
    QString name;
    // Bitmask de ext_workspace_handle_v1::state. El bit active es el único
    // origen del escritorio actual; nunca se deriva de la lista ni se fuerza.
    uint32_t states = 0;
    uint32_t capabilities = 0;
};

WorkspaceModel::WorkspaceModel(QObject *parent)
    : QObject(parent)
{
#if STELLAR_HAVE_EXT_WORKSPACE
    setupWayland();
#endif
}

WorkspaceModel::~WorkspaceModel()
{
#if STELLAR_HAVE_EXT_WORKSPACE
    teardownWayland();
#endif
}

bool WorkspaceModel::available() const
{
#if STELLAR_HAVE_EXT_WORKSPACE
    return m_display != nullptr && m_manager != nullptr && m_synced;
#else
    return false;
#endif
}

bool WorkspaceModel::canActivate() const
{
#if STELLAR_HAVE_EXT_WORKSPACE
    if (!available()) {
        return false;
    }
    for (const Workspace *workspace : m_workspaces) {
        if ((workspace->capabilities & kCapabilityActivate) != 0) {
            return true;
        }
    }
    return false;
#else
    return false;
#endif
}

int WorkspaceModel::count() const
{
#if STELLAR_HAVE_EXT_WORKSPACE
    return m_workspaces.size();
#else
    return 0;
#endif
}

int WorkspaceModel::currentIndex() const
{
#if STELLAR_HAVE_EXT_WORKSPACE
    for (int i = 0; i < m_workspaces.size(); ++i) {
        if ((m_workspaces.at(i)->states & kStateActive) != 0) {
            return i;
        }
    }
    // El compositor no ha marcado ningún escritorio como activo (o el que lo
    // estaba ha desaparecido). No se elige un sustituto localmente.
    return -1;
#else
    return -1;
#endif
}

QStringList WorkspaceModel::names() const
{
#if STELLAR_HAVE_EXT_WORKSPACE
    QStringList result;
    result.reserve(m_workspaces.size());
    for (const Workspace *workspace : m_workspaces) {
        // ext-workspace-v1 exige el evento name; el id se usa sólo si un
        // compositor incumplidor todavía no lo ha enviado.
        result.append(workspace->name.isEmpty() ? workspace->id : workspace->name);
    }
    return result;
#else
    return {};
#endif
}

QString WorkspaceModel::backend() const
{
    return available() ? QStringLiteral("ext-workspace-v1") : QStringLiteral("none");
}

bool WorkspaceModel::activate(int index)
{
#if STELLAR_HAVE_EXT_WORKSPACE
    if (!available() || index < 0 || index >= m_workspaces.size()) {
        return false;
    }

    Workspace *workspace = m_workspaces.at(index);
    if (!workspace->handle || (workspace->capabilities & kCapabilityActivate) == 0) {
        return false;
    }

    ext_workspace_handle_v1_activate(workspace->handle);
    // ext-workspace-v1 requiere commit() para aplicar el conjunto de peticiones.
    ext_workspace_manager_v1_commit(m_manager);
    flushOutgoing();
    // El estado activo sólo cambiará cuando llegue el evento state del compositor.
    return true;
#else
    Q_UNUSED(index)
    return false;
#endif
}

#if STELLAR_HAVE_EXT_WORKSPACE

void WorkspaceModel::setupWayland()
{
    if (!QGuiApplication::instance() ||
        !QGuiApplication::platformName().startsWith(QLatin1String("wayland"))) {
        return;
    }

    // Se abre una conexión propia en lugar de reutilizar la de QtWayland.
    // Qt lee su wl_display en su propio bucle de eventos; colgar otro
    // QSocketNotifier de ese mismo fd competiría con Qt por los bytes. Con un
    // display propio el notifier es el único lector y todo el protocolo se
    // despacha en la cola del modelo, sin bloquear el hilo de UI.
    // Requiere WAYLAND_DISPLAY (o un socket wayland-0 accesible en XDG_RUNTIME_DIR).
    m_display = wl_display_connect(nullptr);
    if (!m_display) {
        return;
    }

    m_queue = wl_display_create_queue(m_display);
    if (!m_queue) {
        teardownWayland();
        return;
    }

    m_registry = wl_display_get_registry(m_display);
    if (!m_registry) {
        teardownWayland();
        return;
    }
    wl_proxy_set_queue(reinterpret_cast<wl_proxy *>(m_registry), m_queue);

    static const wl_registry_listener registryListener = {
        &WorkspaceModel::registryGlobal,
        &WorkspaceModel::registryRemove,
    };
    wl_registry_add_listener(m_registry, &registryListener, this);

    const int fd = wl_display_get_fd(m_display);
    if (fd < 0) {
        teardownWayland();
        return;
    }

    m_readNotifier = new QSocketNotifier(fd, QSocketNotifier::Read, this);
    connect(m_readNotifier, &QSocketNotifier::activated, this, &WorkspaceModel::readEvents);

    // Sólo se activa si wl_display_flush() devuelve EAGAIN.
    m_writeNotifier = new QSocketNotifier(fd, QSocketNotifier::Write, this);
    m_writeNotifier->setEnabled(false);
    connect(m_writeNotifier, &QSocketNotifier::activated, this, &WorkspaceModel::writeAvailable);

    // Sincronización asíncrona: wl_display_sync() no bloquea como roundtrip.
    // Todos los globals iniciales se entregan antes del callback done.
    m_syncCallback = wl_display_sync(m_display);
    if (!m_syncCallback) {
        teardownWayland();
        return;
    }
    wl_proxy_set_queue(reinterpret_cast<wl_proxy *>(m_syncCallback), m_queue);

    static const wl_callback_listener callbackListener = {
        &WorkspaceModel::syncDone,
    };
    wl_callback_add_listener(m_syncCallback, &callbackListener, this);
    flushOutgoing();
}

void WorkspaceModel::teardownWayland()
{
    if (m_readNotifier) {
        m_readNotifier->setEnabled(false);
        delete m_readNotifier;
        m_readNotifier = nullptr;
    }
    if (m_writeNotifier) {
        m_writeNotifier->setEnabled(false);
        delete m_writeNotifier;
        m_writeNotifier = nullptr;
    }

    if (m_syncCallback) {
        wl_callback_destroy(m_syncCallback);
        m_syncCallback = nullptr;
    }

    resetWorkspaces();

    if (m_registry) {
        wl_registry_destroy(m_registry);
        m_registry = nullptr;
    }
    if (m_queue) {
        wl_event_queue_destroy(m_queue);
        m_queue = nullptr;
    }
    if (m_display) {
        wl_display_disconnect(m_display);
        m_display = nullptr;
    }

    m_managerName = 0;
    m_readPrepared = false;
    m_synced = false;
}

void WorkspaceModel::markChanged()
{
    m_dirty = true;
    if (m_changeQueued) {
        return;
    }
    m_changeQueued = true;
    // Unificar todos los eventos de un mismo despacho en una sola señal: la UI
    // lee siempre una instantánea coherente de count/names/currentIndex.
    QMetaObject::invokeMethod(this, [this]() {
        m_changeQueued = false;
        if (m_dirty) {
            m_dirty = false;
            emit changed();
        }
    }, Qt::QueuedConnection);
}

void WorkspaceModel::readEvents()
{
    if (!m_display || !m_queue) {
        return;
    }

    if (wl_display_dispatch_queue_pending(m_display, m_queue) < 0) {
        connectionLost();
        return;
    }

    for (;;) {
        const int prepared = wl_display_prepare_read_queue(m_display, m_queue);
        if (prepared == 0) {
            break;
        }
        if (prepared < 0) {
            connectionLost();
            return;
        }
        if (wl_display_dispatch_queue_pending(m_display, m_queue) < 0) {
            connectionLost();
            return;
        }
    }

    m_readPrepared = true;
    if (!flushOutgoing()) {
        return;
    }
    // El notifier indicó que el fd es legible; esta conexión es privada, por lo
    // que ningún otro lector puede consumir los datos antes de esta llamada.
    if (wl_display_read_events(m_display) < 0) {
        m_readPrepared = false;
        connectionLost();
        return;
    }
    m_readPrepared = false;

    if (wl_display_dispatch_queue_pending(m_display, m_queue) < 0) {
        connectionLost();
    } else {
        flushOutgoing(); // El callback del registro puede haber solicitado el manager.
    }
}

void WorkspaceModel::writeAvailable()
{
    if (m_writeNotifier) {
        m_writeNotifier->setEnabled(false);
    }
    if (!flushOutgoing()) {
        return;
    }
    if (m_display && m_queue && wl_display_dispatch_queue_pending(m_display, m_queue) < 0) {
        connectionLost();
    }
}

bool WorkspaceModel::flushOutgoing()
{
    if (!m_display) {
        return false;
    }

    for (;;) {
        if (wl_display_flush(m_display) >= 0) {
            return true;
        }
        if (errno == EINTR) {
            continue;
        }
        if (errno == EAGAIN || errno == EWOULDBLOCK) {
            if (m_readPrepared) {
                wl_display_cancel_read(m_display);
                m_readPrepared = false;
            }
            if (m_writeNotifier) {
                m_writeNotifier->setEnabled(true);
            }
            return false;
        }
        connectionLost();
        return false;
    }
}

void WorkspaceModel::connectionLost()
{
    if (m_readNotifier) {
        m_readNotifier->setEnabled(false);
    }
    if (m_writeNotifier) {
        m_writeNotifier->setEnabled(false);
    }

    if (m_syncCallback) {
        wl_callback_destroy(m_syncCallback);
        m_syncCallback = nullptr;
    }

    resetWorkspaces();

    if (m_registry) {
        wl_registry_destroy(m_registry);
        m_registry = nullptr;
    }
    if (m_queue) {
        wl_event_queue_destroy(m_queue);
        m_queue = nullptr;
    }
    if (m_display) {
        wl_display_disconnect(m_display);
        m_display = nullptr;
    }

    m_managerName = 0;
    m_readPrepared = false;
    m_synced = false;
    markChanged();
}

WorkspaceModel::Workspace *WorkspaceModel::workspaceFor(const ext_workspace_handle_v1 *handle) const
{
    for (Workspace *workspace : m_workspaces) {
        if (workspace->handle == handle) {
            return workspace;
        }
    }
    return nullptr;
}

WorkspaceModel::Group *WorkspaceModel::groupFor(const ext_workspace_group_handle_v1 *handle) const
{
    for (Group *group : m_groups) {
        if (group->handle == handle) {
            return group;
        }
    }
    return nullptr;
}

void WorkspaceModel::removeWorkspace(Workspace *workspace)
{
    if (!workspace) {
        return;
    }
    m_workspaces.removeOne(workspace);
    if (workspace->handle) {
        ext_workspace_handle_v1_destroy(workspace->handle);
        workspace->handle = nullptr;
    }
    delete workspace;
    markChanged();
}

void WorkspaceModel::removeGroup(Group *group)
{
    if (!group) {
        return;
    }
    m_groups.removeOne(group);
    if (group->handle) {
        ext_workspace_group_handle_v1_destroy(group->handle);
        group->handle = nullptr;
    }
    delete group;
}

void WorkspaceModel::resetWorkspaces()
{
    for (Workspace *workspace : m_workspaces) {
        if (workspace->handle) {
            ext_workspace_handle_v1_destroy(workspace->handle);
        }
        delete workspace;
    }
    m_workspaces.clear();

    for (Group *group : m_groups) {
        if (group->handle) {
            ext_workspace_group_handle_v1_destroy(group->handle);
        }
        delete group;
    }
    m_groups.clear();

    if (m_manager) {
        ext_workspace_manager_v1_destroy(m_manager);
        m_manager = nullptr;
    }
    m_managerName = 0;
    markChanged();
}

// ---------------------------------------------------------------------------
// Wayland callbacks (todos en el hilo de UI, dentro de readEvents())
// ---------------------------------------------------------------------------

void WorkspaceModel::registryGlobal(void *data, wl_registry *registry, uint32_t name,
                                    const char *interface, uint32_t version)
{
    auto *self = static_cast<WorkspaceModel *>(data);
    if (!interface || std::strcmp(interface, ext_workspace_manager_v1_interface.name) != 0) {
        return;
    }
    if (self->m_manager) {
        return;
    }

    // ext-workspace-v1 XML es versión 1; binding de la versión disponible como
    // máximo para no usar eventos que este código no conoce.
    const uint32_t bindVersion = std::min<uint32_t>(version, 1u);
    if (bindVersion == 0) {
        return;
    }

    self->m_manager = static_cast<ext_workspace_manager_v1 *>(wl_registry_bind(
        registry, name, &ext_workspace_manager_v1_interface, bindVersion));
    if (!self->m_manager) {
        return;
    }
    wl_proxy_set_queue(reinterpret_cast<wl_proxy *>(self->m_manager), self->m_queue);
    self->m_managerName = name;

    static const ext_workspace_manager_v1_listener listener = {
        &WorkspaceModel::managerWorkspaceGroup,
        &WorkspaceModel::managerWorkspace,
        &WorkspaceModel::managerDone,
        &WorkspaceModel::managerFinished,
    };
    ext_workspace_manager_v1_add_listener(self->m_manager, &listener, self);
    self->markChanged();
}

void WorkspaceModel::registryRemove(void *data, wl_registry *registry, uint32_t name)
{
    Q_UNUSED(registry)
    auto *self = static_cast<WorkspaceModel *>(data);
    if (self->m_manager && self->m_managerName == name) {
        self->resetWorkspaces();
    }
}

void WorkspaceModel::syncDone(void *data, wl_callback *callback, uint32_t callbackData)
{
    Q_UNUSED(callbackData)
    auto *self = static_cast<WorkspaceModel *>(data);
    if (self->m_syncCallback == callback) {
        self->m_syncCallback = nullptr;
    }
    wl_callback_destroy(callback);
    self->m_synced = true;
    self->markChanged();
}

void WorkspaceModel::managerWorkspaceGroup(void *data, ext_workspace_manager_v1 *manager,
                                           ext_workspace_group_handle_v1 *group)
{
    Q_UNUSED(manager)
    auto *self = static_cast<WorkspaceModel *>(data);
    if (!group || self->groupFor(group)) {
        return;
    }
    wl_proxy_set_queue(reinterpret_cast<wl_proxy *>(group), self->m_queue);

    static const ext_workspace_group_handle_v1_listener listener = {
        &WorkspaceModel::groupCapabilities,
        &WorkspaceModel::groupOutputEnter,
        &WorkspaceModel::groupOutputLeave,
        &WorkspaceModel::groupWorkspaceEnter,
        &WorkspaceModel::groupWorkspaceLeave,
        &WorkspaceModel::groupRemoved,
    };
    ext_workspace_group_handle_v1_add_listener(group, &listener, self);

    auto *entry = new Group;
    entry->handle = group;
    self->m_groups.append(entry);
}

void WorkspaceModel::managerWorkspace(void *data, ext_workspace_manager_v1 *manager,
                                      ext_workspace_handle_v1 *workspace)
{
    Q_UNUSED(manager)
    auto *self = static_cast<WorkspaceModel *>(data);
    if (!workspace || self->workspaceFor(workspace)) {
        return;
    }
    wl_proxy_set_queue(reinterpret_cast<wl_proxy *>(workspace), self->m_queue);

    static const ext_workspace_handle_v1_listener listener = {
        &WorkspaceModel::workspaceId,
        &WorkspaceModel::workspaceName,
        &WorkspaceModel::workspaceCoordinates,
        &WorkspaceModel::workspaceState,
        &WorkspaceModel::workspaceCapabilities,
        &WorkspaceModel::workspaceRemoved,
    };
    ext_workspace_handle_v1_add_listener(workspace, &listener, self);

    auto *entry = new Workspace;
    entry->handle = workspace;
    self->m_workspaces.append(entry);
    self->markChanged();
}

void WorkspaceModel::managerDone(void *data, ext_workspace_manager_v1 *manager)
{
    Q_UNUSED(manager)
    static_cast<WorkspaceModel *>(data)->markChanged();
}

void WorkspaceModel::managerFinished(void *data, ext_workspace_manager_v1 *manager)
{
    Q_UNUSED(manager)
    // El compositor ha destruido el manager: se libera el proxy y todo el
    // estado derivado. available() pasa a false sin inventar escritorios.
    static_cast<WorkspaceModel *>(data)->resetWorkspaces();
}

void WorkspaceModel::groupCapabilities(void *data, ext_workspace_group_handle_v1 *group,
                                        uint32_t capabilities)
{
    if (Group *entry = static_cast<WorkspaceModel *>(data)->groupFor(group)) {
        entry->capabilities = capabilities;
    }
}

void WorkspaceModel::groupOutputEnter(void *data, ext_workspace_group_handle_v1 *group,
                                      wl_output *output)
{
    Q_UNUSED(data)
    Q_UNUSED(group)
    Q_UNUSED(output)
}

void WorkspaceModel::groupOutputLeave(void *data, ext_workspace_group_handle_v1 *group,
                                      wl_output *output)
{
    Q_UNUSED(data)
    Q_UNUSED(group)
    Q_UNUSED(output)
}

void WorkspaceModel::groupWorkspaceEnter(void *data, ext_workspace_group_handle_v1 *group,
                                         ext_workspace_handle_v1 *workspace)
{
    auto *self = static_cast<WorkspaceModel *>(data);
    if (Workspace *entry = self->workspaceFor(workspace)) {
        entry->group = self->groupFor(group);
    }
}

void WorkspaceModel::groupWorkspaceLeave(void *data, ext_workspace_group_handle_v1 *group,
                                         ext_workspace_handle_v1 *workspace)
{
    auto *self = static_cast<WorkspaceModel *>(data);
    if (Workspace *entry = self->workspaceFor(workspace)) {
        if (entry->group == self->groupFor(group)) {
            entry->group = nullptr;
        }
    }
}

void WorkspaceModel::groupRemoved(void *data, ext_workspace_group_handle_v1 *group)
{
    auto *self = static_cast<WorkspaceModel *>(data);
    self->removeGroup(self->groupFor(group));
}

void WorkspaceModel::workspaceId(void *data, ext_workspace_handle_v1 *workspace, const char *id)
{
    auto *self = static_cast<WorkspaceModel *>(data);
    if (Workspace *entry = self->workspaceFor(workspace)) {
        entry->id = QString::fromUtf8(id ? id : "");
        self->markChanged();
    }
}

void WorkspaceModel::workspaceName(void *data, ext_workspace_handle_v1 *workspace, const char *name)
{
    auto *self = static_cast<WorkspaceModel *>(data);
    if (Workspace *entry = self->workspaceFor(workspace)) {
        entry->name = QString::fromUtf8(name ? name : "");
        self->markChanged();
    }
}

void WorkspaceModel::workspaceCoordinates(void *data, ext_workspace_handle_v1 *workspace,
                                          wl_array *coordinates)
{
    Q_UNUSED(data)
    Q_UNUSED(workspace)
    Q_UNUSED(coordinates)
}

void WorkspaceModel::workspaceState(void *data, ext_workspace_handle_v1 *workspace, uint32_t states)
{
    auto *self = static_cast<WorkspaceModel *>(data);
    if (Workspace *entry = self->workspaceFor(workspace)) {
        entry->states = states;
        self->markChanged();
    }
}

void WorkspaceModel::workspaceCapabilities(void *data, ext_workspace_handle_v1 *workspace,
                                           uint32_t capabilities)
{
    auto *self = static_cast<WorkspaceModel *>(data);
    if (Workspace *entry = self->workspaceFor(workspace)) {
        entry->capabilities = capabilities;
        self->markChanged();
    }
}

void WorkspaceModel::workspaceRemoved(void *data, ext_workspace_handle_v1 *workspace)
{
    auto *self = static_cast<WorkspaceModel *>(data);
    self->removeWorkspace(self->workspaceFor(workspace));
}

#endif // STELLAR_HAVE_EXT_WORKSPACE
