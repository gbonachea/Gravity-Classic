#pragma once

#include "appcontroller.h"

#include <QColor>
#include <QWidget>

class QScreen;
class MenuCard;

/*!
 * Menú de inicio de Gravity en Qt Widgets.
 *
 * Sustituye a la vista qml/Main.qml conservando su estructura: cabecera de
 * usuario, columna de favoritos, columna de accesos clásicos, pie con "Todos
 * los programas" y apagado, y los paneles emergentes de programas, búsqueda,
 * energía, ejecutar y mensajes.
 *
 * Cuando layer-shell está disponible la ventana cubre toda la pantalla y la
 * tarjeta se coloca encima del panel; en modo ventana la tarjeta ocupa toda
 * la superficie.
 */
class MenuWindow final : public QWidget
{
    Q_OBJECT

public:
    MenuWindow(AppController *controller, QScreen *screen, QWidget *parent = nullptr);

    void applySurface();
    void openMenu();
    void closeMenu();
    void openPrograms();
    void presentMessage(const QString &text);
    bool menuOpen() const { return m_open; }

protected:
    void paintEvent(QPaintEvent *event) override;
    void resizeEvent(QResizeEvent *event) override;
    void mousePressEvent(QMouseEvent *event) override;
    void keyPressEvent(QKeyEvent *event) override;
    bool event(QEvent *event) override;

private:
    friend class MenuCard;

    QSize menuSize() const;
    QRect cardGeometry() const;
    void syncPanelMetrics();

    void togglePrograms();
    void openSearch();
    void openPower();
    void openRun();
    void showMessage(const QString &text);
    void closeOverlay();
    void hideMenuRequested();
    void refreshCardGeometry();

    AppController *m_controller = nullptr;
    QScreen *m_screen = nullptr;
    MenuCard *m_card = nullptr;
    bool m_open = false;
    bool m_layerShell = false;

    // Métricas reales del panel, releídas en cada apertura para que el menú
    // siga al panel cuando se cambia su altura, posición o el modo borde a
    // borde desde el Centro de Configuración.
    int m_panelHeight = 50;
    QString m_panelEdge = QStringLiteral("bottom");
    bool m_panelFlush = true;
};

/*!
 * Utilidades de color y pintura compartidas por las piezas del menú. Se
 * mantienen en el archivo de cabecera para que MenuCard y los paneles
 * emergentes usen exactamente la misma paleta Luna.
 */
namespace MenuTheme
{
QColor frameBorder();
QColor frameBorderDark();
QColor headerTop();
QColor headerMid();
QColor headerBottom();
QColor body();
QColor text();
QColor muted();
QColor separator();
QColor hoverTop();
QColor hoverBottom();
QColor hoverBorder();
}
