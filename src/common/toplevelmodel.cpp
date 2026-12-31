#include "toplevelmodel.h"

#include "desktopentrymodel.h"

#include <QGuiApplication>
#include <QTimer>

#include <algorithm>
#include <cstring>

#if STELLAR_HAVE_FOREIGN_TOPLEVEL

#include <QtGui/qguiapplication_platform.h>

#include <wayland-client.h>

extern "C" {
#include "wlr-foreign-toplevel-management-unstable-v1-client-protocol.h"
}

#endif

struct ToplevelModel::Top
{
    zwlr_foreign_toplevel_handle_v1 *handle = nullptr;
    QString title;
    QString appId;
    QString icon;
    bool active = false;
    bool minimized = false;
    bool maximized = false;
    bool fullscreen = false;
    // Marcado localmente como minimizado mientras el compositor confirma el
    // estado. El compositor puede seguir reportándolo como activo; el panel
    // debe mostrarlo como inactivo.
    bool hiddenLocally = false;
};

ToplevelModel::ToplevelModel(QObject *parent)
    : QAbstractListModel(parent)
{
    m_pollTimer.setInterval(40);
    connect(&m_pollTimer, &QTimer::timeout, this, &ToplevelModel::dispatchPending);
    m_pollTimer.start();

    setupWayland();
}

ToplevelModel::~ToplevelModel()
{
    teardownWayland();
    qDeleteAll(m_tops);
    m_tops.clear();
}

int ToplevelModel::rowCount(const QModelIndex &parent) const
{
    if (parent.isValid()) {
        return 0;
    }
    return int(m_tops.size());
}

QVariant ToplevelModel::data(const QModelIndex &index, int role) const
{
    if (!index.isValid() || index.row() < 0 || index.row() >= m_tops.size()) {
        return {};
    }

    const Top *top = m_tops.at(index.row());
    switch (role) {
    case TitleRole:
        return top->title;
    case AppIdRole:
        return top->appId;
    case IconRole:
        return top->icon.isEmpty() ? QStringLiteral("application-x-executable") : top->icon;
    case ActiveRole:
        return top->active && !top->hiddenLocally;
    case MinimizedRole:
        return top->minimized || top->hiddenLocally;
    case MaximizedRole:
        return top->maximized;
    case FullscreenRole:
        return top->fullscreen;
    default:
        return {};
    }
}

QHash<int, QByteArray> ToplevelModel::roleNames() const
{
    return {
        {TitleRole, "title"},
        {AppIdRole, "appId"},
        {IconRole, "icon"},
        {ActiveRole, "active"},
        {MinimizedRole, "minimized"},
        {MaximizedRole, "maximized"},
        {FullscreenRole, "fullscreen"},
    };
}

void ToplevelModel::setupWayland()
{
#if STELLAR_HAVE_FOREIGN_TOPLEVEL
    if (!QGuiApplication::platformName().startsWith(QLatin1String("wayland"))) {
        return;
    }

    auto *wayland = qGuiApp->nativeInterface<QNativeInterface::QWaylandApplication>();
    if (!wayland) {
        return;
    }

    m_display = wayland->display();
    m_seat = wayland->seat();
    if (!m_display) {
        return;
    }

    m_queue = wl_display_create_queue(m_display);
    if (!m_queue) {
        return;
    }

    m_registry = wl_display_get_registry(m_display);
    if (!m_registry) {
        return;
    }
    wl_proxy_set_queue(reinterpret_cast<wl_proxy *>(m_registry), m_queue);

    static const wl_registry_listener registryListener = {
        &ToplevelModel::registryGlobal,
        &ToplevelModel::registryRemove,
    };
    wl_registry_add_listener(m_registry, &registryListener, this);
#endif
}

void ToplevelModel::teardownWayland()
{
#if STELLAR_HAVE_FOREIGN_TOPLEVEL
    for (Top *top : std::as_const(m_tops)) {
        if (top->handle) {
            zwlr_foreign_toplevel_handle_v1_destroy(top->handle);
            top->handle = nullptr;
        }
    }

    if (m_manager) {
        zwlr_foreign_toplevel_manager_v1_destroy(m_manager);
        m_manager = nullptr;
    }

    if (m_registry) {
        wl_registry_destroy(m_registry);
        m_registry = nullptr;
    }

    if (m_queue) {
        wl_event_queue_destroy(m_queue);
        m_queue = nullptr;
    }

    m_display = nullptr;
#endif
}

void ToplevelModel::dispatchPending()
{
#if STELLAR_HAVE_FOREIGN_TOPLEVEL
    if (!m_display) {
        return;
    }

    // Wake the compositor if a request is waiting in the outgoing buffer and
    // then process events that Qt already read from the socket into our queue.
    wl_display_flush(m_display);
    if (m_queue) {
        wl_display_dispatch_queue_pending(m_display, m_queue);
    }
#endif
}

int ToplevelModel::rowFor(const zwlr_foreign_toplevel_handle_v1 *handle) const
{
    for (int i = 0; i < m_tops.size(); ++i) {
        if (m_tops.at(i)->handle == handle) {
            return i;
        }
    }
    return -1;
}

void ToplevelModel::emitRowChanged(int row)
{
    if (row < 0 || row >= m_tops.size()) {
        return;
    }
    const QModelIndex modelIndex = index(row, 0);
    emit dataChanged(modelIndex, modelIndex);
}

void ToplevelModel::removeTop(zwlr_foreign_toplevel_handle_v1 *handle)
{
    const int row = rowFor(handle);
    if (row < 0) {
        return;
    }

    beginRemoveRows(QModelIndex(), row, row);
    Top *top = m_tops.takeAt(row);
    if (top->handle) {
        zwlr_foreign_toplevel_handle_v1_destroy(top->handle);
    }
    delete top;
    endRemoveRows();

    emit countChanged();
}

void ToplevelModel::activate(int row)
{
#if STELLAR_HAVE_FOREIGN_TOPLEVEL
    if (row < 0 || row >= m_tops.size() || !m_tops.at(row)->handle) {
        return;
    }
    if (m_seat) {
        zwlr_foreign_toplevel_handle_v1_activate(m_tops.at(row)->handle, m_seat);
    }
#else
    Q_UNUSED(row)
#endif
}

void ToplevelModel::toggleMinimize(int row)
{
#if STELLAR_HAVE_FOREIGN_TOPLEVEL
    if (row < 0 || row >= m_tops.size() || !m_tops.at(row)->handle) {
        return;
    }

    Top *top = m_tops.at(row);

    if (top->minimized || top->hiddenLocally) {
        zwlr_foreign_toplevel_handle_v1_unset_minimized(top->handle);
        top->hiddenLocally = false;
        emitRowChanged(row);
        if (m_seat) {
            zwlr_foreign_toplevel_handle_v1_activate(top->handle, m_seat);
        }
    } else if (top->active) {
        zwlr_foreign_toplevel_handle_v1_set_minimized(top->handle);
        top->hiddenLocally = true;
        top->active = false;
        emitRowChanged(row);
    } else {
        top->hiddenLocally = false;
        emitRowChanged(row);
        if (m_seat) {
            zwlr_foreign_toplevel_handle_v1_activate(top->handle, m_seat);
        }
    }
#else
    Q_UNUSED(row)
#endif
}

void ToplevelModel::closeWindow(int row)
{
#if STELLAR_HAVE_FOREIGN_TOPLEVEL
    if (row < 0 || row >= m_tops.size() || !m_tops.at(row)->handle) {
        return;
    }
    zwlr_foreign_toplevel_handle_v1_close(m_tops.at(row)->handle);
#else
    Q_UNUSED(row)
#endif
}

void ToplevelModel::toggleMaximize(int row)
{
#if STELLAR_HAVE_FOREIGN_TOPLEVEL
    if (row < 0 || row >= m_tops.size() || !m_tops.at(row)->handle) {
        return;
    }
    Top *top = m_tops.at(row);
    if (top->maximized) {
        zwlr_foreign_toplevel_handle_v1_unset_maximized(top->handle);
    } else {
        zwlr_foreign_toplevel_handle_v1_set_maximized(top->handle);
    }
#else
    Q_UNUSED(row)
#endif
}

void ToplevelModel::minimize(int row)
{
#if STELLAR_HAVE_FOREIGN_TOPLEVEL
    if (row < 0 || row >= m_tops.size() || !m_tops.at(row)->handle) {
        return;
    }
    zwlr_foreign_toplevel_handle_v1_set_minimized(m_tops.at(row)->handle);
#else
    Q_UNUSED(row)
#endif
}

// ---------------------------------------------------------------------------
// Wayland callbacks
// ---------------------------------------------------------------------------

void ToplevelModel::registryGlobal(void *data, wl_registry *registry, uint32_t name,
                                   const char *interface, uint32_t version)
{
#if STELLAR_HAVE_FOREIGN_TOPLEVEL
    auto *self = static_cast<ToplevelModel *>(data);
    if (std::strcmp(interface, zwlr_foreign_toplevel_manager_v1_interface.name) != 0) {
        return;
    }

    if (self->m_manager) {
        return;
    }

    const uint32_t bindVersion = std::min<uint32_t>(version, 3u);
    self->m_manager = static_cast<zwlr_foreign_toplevel_manager_v1 *>(wl_registry_bind(
        registry, name, &zwlr_foreign_toplevel_manager_v1_interface, bindVersion));
    if (!self->m_manager) {
        return;
    }

    wl_proxy_set_queue(reinterpret_cast<wl_proxy *>(self->m_manager), self->m_queue);

    static const zwlr_foreign_toplevel_manager_v1_listener listener = {
        &ToplevelModel::managerToplevel,
        &ToplevelModel::managerFinished,
    };
    zwlr_foreign_toplevel_manager_v1_add_listener(self->m_manager, &listener, self);

    self->m_available = true;
    emit self->availableChanged();
#else
    Q_UNUSED(data)
    Q_UNUSED(registry)
    Q_UNUSED(name)
    Q_UNUSED(interface)
    Q_UNUSED(version)
#endif
}

void ToplevelModel::registryRemove(void *data, wl_registry *registry, uint32_t name)
{
    Q_UNUSED(data)
    Q_UNUSED(registry)
    Q_UNUSED(name)
}

void ToplevelModel::managerToplevel(void *data, zwlr_foreign_toplevel_manager_v1 *manager,
                                    zwlr_foreign_toplevel_handle_v1 *handle)
{
#if STELLAR_HAVE_FOREIGN_TOPLEVEL
    Q_UNUSED(manager)

    auto *self = static_cast<ToplevelModel *>(data);
    if (!handle) {
        return;
    }

    wl_proxy_set_queue(reinterpret_cast<wl_proxy *>(handle), self->m_queue);

    static const zwlr_foreign_toplevel_handle_v1_listener listener = {
        &ToplevelModel::topTitle,
        &ToplevelModel::topAppId,
        &ToplevelModel::topOutputEnter,
        &ToplevelModel::topOutputLeave,
        &ToplevelModel::topState,
        &ToplevelModel::topDone,
        &ToplevelModel::topClosed,
        &ToplevelModel::topParent,
    };
    zwlr_foreign_toplevel_handle_v1_add_listener(handle, &listener, self);

    auto *top = new Top;
    top->handle = handle;

    const int row = int(self->m_tops.size());
    self->beginInsertRows(QModelIndex(), row, row);
    self->m_tops.append(top);
    self->endInsertRows();
    emit self->countChanged();
#else
    Q_UNUSED(data)
    Q_UNUSED(manager)
    Q_UNUSED(handle)
#endif
}

void ToplevelModel::managerFinished(void *data, zwlr_foreign_toplevel_manager_v1 *manager)
{
#if STELLAR_HAVE_FOREIGN_TOPLEVEL
    Q_UNUSED(manager)

    auto *self = static_cast<ToplevelModel *>(data);

    self->beginResetModel();
    while (!self->m_tops.isEmpty()) {
        Top *top = self->m_tops.takeLast();
        if (top->handle) {
            zwlr_foreign_toplevel_handle_v1_destroy(top->handle);
        }
        delete top;
    }
    self->endResetModel();
    emit self->countChanged();

    if (self->m_manager) {
        zwlr_foreign_toplevel_manager_v1_destroy(self->m_manager);
        self->m_manager = nullptr;
    }

    if (self->m_available) {
        self->m_available = false;
        emit self->availableChanged();
    }
#else
    Q_UNUSED(data)
    Q_UNUSED(manager)
#endif
}

void ToplevelModel::topTitle(void *data, zwlr_foreign_toplevel_handle_v1 *handle,
                             const char *title)
{
#if STELLAR_HAVE_FOREIGN_TOPLEVEL
    auto *self = static_cast<ToplevelModel *>(data);
    const int row = self->rowFor(handle);
    if (row < 0) {
        return;
    }
    self->m_tops.at(row)->title = QString::fromUtf8(title ? title : "");
#else
    Q_UNUSED(data)
    Q_UNUSED(handle)
    Q_UNUSED(title)
#endif
}

void ToplevelModel::topAppId(void *data, zwlr_foreign_toplevel_handle_v1 *handle,
                             const char *appId)
{
#if STELLAR_HAVE_FOREIGN_TOPLEVEL
    auto *self = static_cast<ToplevelModel *>(data);
    const int row = self->rowFor(handle);
    if (row < 0) {
        return;
    }
    self->m_tops.at(row)->appId = QString::fromUtf8(appId ? appId : "");
#else
    Q_UNUSED(data)
    Q_UNUSED(handle)
    Q_UNUSED(appId)
#endif
}

void ToplevelModel::topOutputEnter(void *data, zwlr_foreign_toplevel_handle_v1 *handle,
                                   wl_output *output)
{
    Q_UNUSED(data)
    Q_UNUSED(handle)
    Q_UNUSED(output)
}

void ToplevelModel::topOutputLeave(void *data, zwlr_foreign_toplevel_handle_v1 *handle,
                                   wl_output *output)
{
    Q_UNUSED(data)
    Q_UNUSED(handle)
    Q_UNUSED(output)
}

void ToplevelModel::topState(void *data, zwlr_foreign_toplevel_handle_v1 *handle,
                             wl_array *state)
{
#if STELLAR_HAVE_FOREIGN_TOPLEVEL
    auto *self = static_cast<ToplevelModel *>(data);
    const int row = self->rowFor(handle);
    if (row < 0) {
        return;
    }

    Top *top = self->m_tops.at(row);
    top->active = false;
    top->minimized = false;
    top->maximized = false;
    top->fullscreen = false;

    const auto *states = static_cast<const uint32_t *>(state->data);
    const int count = int(state->size / sizeof(uint32_t));
    for (int i = 0; i < count; ++i) {
        switch (states[i]) {
        case ZWLR_FOREIGN_TOPLEVEL_HANDLE_V1_STATE_ACTIVATED:
            top->active = true;
            break;
        case ZWLR_FOREIGN_TOPLEVEL_HANDLE_V1_STATE_MINIMIZED:
            top->minimized = true;
            break;
        case ZWLR_FOREIGN_TOPLEVEL_HANDLE_V1_STATE_MAXIMIZED:
            top->maximized = true;
            break;
        case ZWLR_FOREIGN_TOPLEVEL_HANDLE_V1_STATE_FULLSCREEN:
            top->fullscreen = true;
            break;
        default:
            break;
        }
    }
#else
    Q_UNUSED(data)
    Q_UNUSED(handle)
    Q_UNUSED(state)
#endif
}

void ToplevelModel::topDone(void *data, zwlr_foreign_toplevel_handle_v1 *handle)
{
#if STELLAR_HAVE_FOREIGN_TOPLEVEL
    auto *self = static_cast<ToplevelModel *>(data);
    const int row = self->rowFor(handle);
    if (row < 0) {
        return;
    }

    Top *top = self->m_tops.at(row);
    top->icon = DesktopEntryIndex::instance().iconForAppId(top->appId);
    self->emitRowChanged(row);
#else
    Q_UNUSED(data)
    Q_UNUSED(handle)
#endif
}

void ToplevelModel::topClosed(void *data, zwlr_foreign_toplevel_handle_v1 *handle)
{
#if STELLAR_HAVE_FOREIGN_TOPLEVEL
    auto *self = static_cast<ToplevelModel *>(data);
    self->removeTop(handle);
#else
    Q_UNUSED(data)
    Q_UNUSED(handle)
#endif
}

void ToplevelModel::topParent(void *data, zwlr_foreign_toplevel_handle_v1 *handle,
                              zwlr_foreign_toplevel_handle_v1 *parent)
{
    Q_UNUSED(data)
    Q_UNUSED(handle)
    Q_UNUSED(parent)
}
