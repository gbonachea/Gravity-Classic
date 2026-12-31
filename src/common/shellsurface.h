#pragma once

#include <QWindow>

class QScreen;

namespace Stellar
{

enum class SurfaceRole {
    Background,
    Panel,
    PanelTrigger,
    Widgets,
    Popup,
    PopupCatcher,
    Lock,
    NotificationToast,
    Menu,
};

inline constexpr int PopupWidth = 460;
inline constexpr int PopupHeight = 570;

inline constexpr int PanelHeight = 50;
inline constexpr int PanelMargin = 12;

inline constexpr int WidgetsWidth = 360;
inline constexpr int WidgetsHeight = 520;
inline constexpr int WidgetsMargin = 6;

inline constexpr int ToastWidth = 400;
inline constexpr int ToastHeight = 176;

/*!
 * Applies wlr-layer-shell properties to a window. Returns true when the
 * layer-shell backend was actually used. On X11/offscreen the window is
 * positioned as a useful floating fallback.
 */
bool applyLayerSurface(QWindow *window, SurfaceRole role, QScreen *screen = nullptr,
                       bool panelAtTop = false, int panelHeight = PanelHeight,
                       bool panelFlush = false);

/*!
 * Aplica la superficie de las tarjetas, siempre anclada arriba a la derecha.
 */
bool applyWidgetsSurface(QWindow *window, QScreen *screen = nullptr);

// Menú compacto de tareas, anclado al borde completo de la pantalla.
bool applyTaskPopupSurface(QWindow *window, QScreen *screen, bool panelAtTop,
                           int panelHeight, bool panelFlush, int left);

} // namespace Stellar
