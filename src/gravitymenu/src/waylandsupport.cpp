#include "waylandsupport.h"

#include <QtGlobal>

#ifdef HAVE_WAYLAND_CLIENT
#include <wayland-client.h>

#include <cstring>
#endif

namespace WaylandSupport {

bool isWaylandSession()
{
    return !qEnvironmentVariableIsEmpty("WAYLAND_DISPLAY")
        || !qEnvironmentVariableIsEmpty("WAYLAND_SOCKET");
}

#ifdef HAVE_WAYLAND_CLIENT
namespace {
struct GlobalProbe { const char *name; bool found; };

void registryGlobal(void *data, wl_registry *, uint32_t, const char *interface, uint32_t)
{
    auto *probe = static_cast<GlobalProbe *>(data);
    if (std::strcmp(interface, probe->name) == 0)
        probe->found = true;
}

void registryGlobalRemove(void *, wl_registry *, uint32_t)
{
}
} // namespace
#endif

static bool hasGlobal(const char *name)
{
#ifdef HAVE_WAYLAND_CLIENT
    if (!isWaylandSession())
        return false;

    wl_display *display = wl_display_connect(nullptr);
    if (!display)
        return false;

    GlobalProbe probe{name, false};
    wl_registry *registry = wl_display_get_registry(display);
    static const wl_registry_listener listener = {
        registryGlobal,
        registryGlobalRemove
    };
    wl_registry_add_listener(registry, &listener, &probe);
    wl_display_roundtrip(display);
    wl_registry_destroy(registry);
    wl_display_disconnect(display);
    return probe.found;
#else
    Q_UNUSED(name)
    return false;
#endif
}

bool hasWlrLayerShell() { return hasGlobal("zwlr_layer_shell_v1"); }
bool hasSessionLock() { return hasGlobal("ext_session_lock_manager_v1"); }

} // namespace WaylandSupport
