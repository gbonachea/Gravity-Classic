#include "shellsurface.h"

#include <QGuiApplication>
#include <QScreen>
#include <QTimer>

#if STELLAR_HAVE_LAYERSHELLQT
#include <LayerShellQt/Window>
#endif

namespace Stellar
{

namespace
{

void setupFallbackGeometry(QWindow *window, SurfaceRole role, QScreen *screen,
                           bool panelAtTop = false, int panelHeight = PanelHeight,
                           bool panelFlush = false)
{
    if (!window) {
        return;
    }

    QScreen *target = screen ? screen : window->screen();
    if (!target) {
        target = QGuiApplication::primaryScreen();
    }
    if (!target) {
        return;
    }

    const QRect available = target->availableGeometry();
    switch (role) {
    case SurfaceRole::Background:
        window->setGeometry(target->geometry());
        break;
    case SurfaceRole::Panel:
        if (panelFlush) {
            window->setGeometry(available.x(),
                                panelAtTop ? available.y()
                                           : available.y() + available.height()
                                               - window->height(),
                                available.width(),
                                window->height());
        } else {
            window->setGeometry(available.x() + PanelMargin,
                                panelAtTop
                                    ? available.y() + PanelMargin
                                    : available.y() + available.height() - window->height()
                                        - PanelMargin,
                                available.width() - (PanelMargin * 2),
                                window->height());
        }
        break;
    case SurfaceRole::Widgets:
        window->setGeometry(available.x() + available.width() - WidgetsWidth - 24,
                            available.y() + 24,
                            WidgetsWidth,
                            window->height());
        break;
    case SurfaceRole::PanelTrigger:
        window->setGeometry(available.x(),
                            panelAtTop ? available.y()
                                       : available.y() + available.height()
                                           - window->height(),
                            available.width(),
                            window->height());
        break;
    case SurfaceRole::Popup:
        window->setGeometry(available.x() + available.width() - PopupWidth - 24,
                            available.y() + available.height() - PopupHeight - panelHeight
                                - (panelFlush ? 0 : PanelMargin) - 8,
                            PopupWidth,
                            PopupHeight);
        break;
    case SurfaceRole::PopupCatcher:
        window->setGeometry(available);
        break;
    case SurfaceRole::Lock:
        window->setGeometry(target->geometry());
        break;
    case SurfaceRole::NotificationToast:
        window->setGeometry(available.x() + available.width() - ToastWidth - 24,
                            available.y() + available.height() - ToastHeight
                                - panelHeight - (panelFlush ? 0 : PanelMargin) - 8,
                            ToastWidth, ToastHeight);
        break;
    case SurfaceRole::Menu:
        window->setGeometry(target->geometry());
        break;
    }
}

} // namespace

bool applyLayerSurface(QWindow *window, SurfaceRole role, QScreen *screen,
                       bool panelAtTop, int panelHeight, bool panelFlush)
{
    if (!window) {
        return false;
    }

    const bool isWayland = QGuiApplication::platformName().startsWith(QLatin1String("wayland"));

#if STELLAR_HAVE_LAYERSHELLQT
    if (isWayland) {
        auto *layerWindow = LayerShellQt::Window::get(window);
        if (layerWindow) {
            using LS = LayerShellQt::Window;

            if (screen) {
                layerWindow->setScreen(screen);
            }

            layerWindow->setDesiredSize(window->size());
            layerWindow->setCloseOnDismissed(true);
            layerWindow->setActivateOnShow(false);
            layerWindow->setExclusiveZone(0);

            switch (role) {
            case SurfaceRole::Background:
                layerWindow->setScope(QStringLiteral("stellar-background"));
                layerWindow->setLayer(LS::LayerBackground);
                layerWindow->setAnchors(LS::Anchors(LS::AnchorTop | LS::AnchorBottom
                                                    | LS::AnchorLeft | LS::AnchorRight));
                layerWindow->setMargins(QMargins(0, 0, 0, 0));
                // El fondo debe cubrir toda la salida, incluida la franja que
                // reserva el panel: una zona exclusiva negativa hace que el
                // compositor lo trate como si no hubiera otras superficies.
                layerWindow->setExclusiveZone(-1);
                // El escritorio necesita el teclado para Ctrl+C/V, F2, Supr...
                // El foco se pide al hacer clic (on-demand), no al arrancar.
                layerWindow->setKeyboardInteractivity(LS::KeyboardInteractivityOnDemand);
                break;

            case SurfaceRole::Panel:
                layerWindow->setScope(QStringLiteral("stellar-panel"));
                layerWindow->setLayer(LS::LayerTop);
                if (panelFlush) {
                    // Ancho completo y pegado al borde; el panel decide si
                    // pinta las esquinas redondeadas o rectas (estilo XP).
                    layerWindow->setAnchors(panelAtTop
                                                ? LS::Anchors(LS::AnchorLeft | LS::AnchorRight
                                                              | LS::AnchorTop)
                                                : LS::Anchors(LS::AnchorLeft | LS::AnchorRight
                                                              | LS::AnchorBottom));
                    layerWindow->setMargins(QMargins(0, 0, 0, 0));
                } else if (panelAtTop) {
                    layerWindow->setAnchors(LS::Anchors(LS::AnchorLeft | LS::AnchorRight
                                                        | LS::AnchorTop));
                    layerWindow->setMargins(QMargins(PanelMargin, PanelMargin,
                                                     PanelMargin, 0));
                } else {
                    layerWindow->setAnchors(LS::Anchors(LS::AnchorLeft | LS::AnchorRight
                                                        | LS::AnchorBottom));
                    layerWindow->setMargins(QMargins(PanelMargin, 0, PanelMargin, PanelMargin));
                }
                layerWindow->setKeyboardInteractivity(LS::KeyboardInteractivityNone);
                // Reserva la franja del panel en el área de trabajo: así las
                // ventanas maximizadas y el Centro de configuración no quedan
                // por debajo del panel. El margen exterior ya lo aplica el
                // compositor al anclar la superficie, así que solo se suma
                // cuando el panel está arriba (el hueco queda por dentro).
                layerWindow->setExclusiveZone(window->height()
                                              + (!panelFlush && panelAtTop ? PanelMargin : 0));
                break;

            case SurfaceRole::PanelTrigger:
                // Franja fina en el borde: recibe el puntero cuando el panel
                // está oculto y lo vuelve a mostrar al acercarse.
                layerWindow->setScope(QStringLiteral("stellar-panel-trigger"));
                layerWindow->setLayer(LS::LayerTop);
                layerWindow->setAnchors(panelAtTop
                                            ? LS::Anchors(LS::AnchorLeft | LS::AnchorRight
                                                          | LS::AnchorTop)
                                            : LS::Anchors(LS::AnchorLeft | LS::AnchorRight
                                                          | LS::AnchorBottom));
                layerWindow->setMargins(QMargins(0, 0, 0, 0));
                layerWindow->setExclusiveZone(0);
                layerWindow->setKeyboardInteractivity(LS::KeyboardInteractivityNone);
                break;

            case SurfaceRole::Widgets:
                layerWindow->setScope(QStringLiteral("stellar-widgets"));
                layerWindow->setLayer(LS::LayerBottom);
                layerWindow->setAnchors(LS::Anchors(LS::AnchorTop | LS::AnchorRight));
                layerWindow->setMargins(QMargins(0, 24, 24, 0));
                layerWindow->setKeyboardInteractivity(LS::KeyboardInteractivityNone);
                break;

            case SurfaceRole::Popup:
                layerWindow->setScope(QStringLiteral("stellar-popup"));
                layerWindow->setLayer(LS::LayerTop);
                layerWindow->setAnchors(LS::Anchors(LS::AnchorBottom | LS::AnchorRight));
                layerWindow->setMargins(QMargins(0, 0, 24, 8));
                layerWindow->setKeyboardInteractivity(LS::KeyboardInteractivityOnDemand);
                break;

            case SurfaceRole::PopupCatcher:
                layerWindow->setScope(QStringLiteral("stellar-popup-catcher"));
                layerWindow->setLayer(LS::LayerTop);
                layerWindow->setAnchors(LS::Anchors(LS::AnchorTop | LS::AnchorBottom
                                                    | LS::AnchorLeft | LS::AnchorRight));
                layerWindow->setMargins(QMargins(0, 0, 0, 0));
                layerWindow->setKeyboardInteractivity(LS::KeyboardInteractivityNone);
                break;

            case SurfaceRole::Lock:
                layerWindow->setScope(QStringLiteral("stellar-lock"));
                layerWindow->setLayer(LS::LayerOverlay);
                layerWindow->setAnchors(LS::Anchors(LS::AnchorTop | LS::AnchorBottom
                                                    | LS::AnchorLeft | LS::AnchorRight));
                layerWindow->setMargins(QMargins(0, 0, 0, 0));
                layerWindow->setExclusiveZone(-1);
                layerWindow->setKeyboardInteractivity(LS::KeyboardInteractivityExclusive);
                layerWindow->setActivateOnShow(true);
                layerWindow->setCloseOnDismissed(false);
                break;

            case SurfaceRole::NotificationToast:
                layerWindow->setScope(QStringLiteral("stellar-notification-toast"));
                layerWindow->setLayer(LS::LayerTop);
                layerWindow->setAnchors(LS::Anchors(LS::AnchorBottom | LS::AnchorRight));
                layerWindow->setMargins(QMargins(0, 0, 24, 8));
                layerWindow->setKeyboardInteractivity(LS::KeyboardInteractivityNone);
                break;

            case SurfaceRole::Menu:
                // El menú de inicio ocupa toda la salida para poder cerrarse
                // al hacer clic fuera, igual que la vista QML original.
                layerWindow->setScope(QStringLiteral("gravitymenu"));
                layerWindow->setLayer(LS::LayerOverlay);
                layerWindow->setAnchors(LS::Anchors(LS::AnchorTop | LS::AnchorBottom
                                                    | LS::AnchorLeft | LS::AnchorRight));
                layerWindow->setMargins(QMargins(0, 0, 0, 0));
                layerWindow->setExclusiveZone(-1);
                layerWindow->setKeyboardInteractivity(LS::KeyboardInteractivityExclusive);
                layerWindow->setActivateOnShow(true);
                layerWindow->setCloseOnDismissed(false);
                break;
            }
            return true;
        }
    }
#endif

    // X11 / offscreen / compositor without layer-shell: keep the shell usable
    // by placing the surfaces like ordinary floating windows.
    setupFallbackGeometry(window, role, screen, panelAtTop, panelHeight, panelFlush);
    return false;
}

bool applyWidgetsSurface(QWindow *window, QScreen *screen)
{
    if (!window) {
        return false;
    }

    QScreen *target = screen ? screen : window->screen();
    if (!target) {
        target = QGuiApplication::primaryScreen();
    }
    if (!target) {
        return false;
    }

    const QRect available = target->availableGeometry();
    const int top = 11;

    const bool isWayland = QGuiApplication::platformName().startsWith(QLatin1String("wayland"));

#if STELLAR_HAVE_LAYERSHELLQT
    if (isWayland) {
        if (auto *layerWindow = LayerShellQt::Window::get(window)) {
            using LS = LayerShellQt::Window;
            if (screen) {
                layerWindow->setScreen(screen);
            }
            layerWindow->setScope(QStringLiteral("stellar-widgets"));
            layerWindow->setLayer(LS::LayerBottom);
            layerWindow->setDesiredSize(window->size());
            layerWindow->setCloseOnDismissed(true);
            layerWindow->setActivateOnShow(false);
            layerWindow->setExclusiveZone(0);
            layerWindow->setKeyboardInteractivity(LS::KeyboardInteractivityNone);
            // La columna de widgets vive siempre arriba a la derecha.
            layerWindow->setAnchors(LS::Anchors(LS::AnchorTop | LS::AnchorRight));
            layerWindow->setMargins(QMargins(0, top, WidgetsMargin, 0));
            return true;
        }
    }
#endif

    window->setGeometry(available.x() + available.width() - window->width() - WidgetsMargin,
                        available.y() + top,
                        window->width(),
                        window->height());
    return false;
}

bool applyTaskPopupSurface(QWindow *window, QScreen *screen, bool panelAtTop,
                           int panelHeight, bool panelFlush, int left)
{
    if (!window)
        return false;
    QScreen *target = screen ? screen : QGuiApplication::primaryScreen();
    if (!target)
        return false;
    const QRect geometry = target->geometry();
    left = qBound(0, left, qMax(0, geometry.width() - window->width()));
    const int edgeOffset = panelHeight + (panelFlush ? 0 : PanelMargin) + 2;

#if STELLAR_HAVE_LAYERSHELLQT
    if (QGuiApplication::platformName().startsWith(QLatin1String("wayland"))) {
        if (auto *layerWindow = LayerShellQt::Window::get(window)) {
            using LS = LayerShellQt::Window;
            layerWindow->setScreen(target);
            layerWindow->setScope(QStringLiteral("stellar-task-popup"));
            layerWindow->setLayer(LS::LayerTop);
            layerWindow->setDesiredSize(window->size());
            layerWindow->setAnchors(panelAtTop
                                        ? LS::Anchors(LS::AnchorLeft | LS::AnchorTop)
                                        : LS::Anchors(LS::AnchorLeft | LS::AnchorBottom));
            layerWindow->setMargins(panelAtTop ? QMargins(left, edgeOffset, 0, 0)
                                               : QMargins(left, 0, 0, edgeOffset));
            // La distancia se calcula desde el borde físico, no desde la zona
            // ya reducida por la reserva exclusiva del panel.
            layerWindow->setExclusiveZone(-1);
            layerWindow->setKeyboardInteractivity(LS::KeyboardInteractivityOnDemand);
            layerWindow->setActivateOnShow(false);
            layerWindow->setCloseOnDismissed(true);
            return true;
        }
    }
#endif
    window->setGeometry(geometry.x() + left,
                        panelAtTop ? geometry.y() + edgeOffset
                                   : geometry.y() + geometry.height() - edgeOffset - window->height(),
                        window->width(), window->height());
    return false;
}


} // namespace Stellar
