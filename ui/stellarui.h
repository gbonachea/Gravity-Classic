#pragma once

#include <QColor>
#include <QCoreApplication>
#include <QFont>
#include <QIcon>
#include <QPixmap>
#include <QRectF>
#include <QString>
#include <QVariant>

class QPainter;
class QWidget;

/*!
 * Utilidades visuales compartidas por todas las interfaces Qt Widgets.
 *
 * La migración desde QML mantiene la paleta y las formas principales del
 * shell, pero usa controles nativos y hojas de estilo en lugar de Qt Quick.
 */
namespace Stellar::Ui
{

// Tokens centralizados del tema Glass del fork Gravity Classic.
// La rama Stellar (verde azulado) se conserva por compatibilidad; la rama
// clásica usa los colores medidos en la referencia y se aplica por defecto.
namespace ClassicGlass
{
inline QColor text() { return QColor(0xf4, 0xf7, 0xff); }
inline QColor textSecondary() { return QColor(0xd4, 0xe0, 0xf3); }
inline QColor glassBase() { return QColor(0x0c, 0x20, 0x46, 210); }
inline QColor glassTop() { return QColor(0x21, 0x4e, 0x83); }
inline QColor outline() { return QColor(0x8a, 0xbd, 0xe9, 190); }
inline QColor bottomBorder() { return QColor(0x31, 0x5d, 0x98); }
inline QColor selectionStart() { return QColor(0x08, 0x6b, 0xc5); }
inline QColor selectionEnd() { return QColor(0x16, 0x4b, 0x8b); }
inline QColor indicator() { return QColor(0x00, 0xc5, 0xe6); }
inline QColor shadow() { return QColor(0x02, 0x0a, 0x21, 150); }
inline QColor track() { return QColor(0x26, 0x3a, 0x60); }

enum Radius { Panel = 15, Menu = 18, Card = 18, Button = 9 };
} // namespace ClassicGlass

// Colores base del shell.
inline bool stellarShellTheme()
{
    return QCoreApplication::instance()
        && QCoreApplication::instance()->property("gravityStellarTheme").toBool();
}
inline const QColor MenuTop() { return stellarShellTheme() ? QColor(0x29, 0x35, 0x46) : ClassicGlass::glassTop(); }
inline const QColor MenuBottom() { return stellarShellTheme() ? QColor(0x0c, 0x12, 0x1c) : ClassicGlass::glassBase(); }
inline const QColor PanelTop() { return MenuTop(); }
inline const QColor PanelBottom() { return MenuBottom(); }
inline const QColor Accent() { return stellarShellTheme() ? QColor(0x16, 0xa6, 0x9d) : ClassicGlass::selectionStart(); }
inline const QColor AccentLight() { return stellarShellTheme() ? QColor(0x78, 0xe2, 0xd3) : ClassicGlass::indicator(); }
inline const QColor TextPrimary() { return stellarShellTheme() ? QColor(0xf0, 0xf6, 0xff) : ClassicGlass::text(); }
inline const QColor TextSecondary() { return stellarShellTheme() ? QColor(0xe8, 0xf2, 0xff) : ClassicGlass::textSecondary(); }
inline const QColor TextMuted() { return TextSecondary(); }
inline const QColor TextOnLight() { return stellarShellTheme() ? QColor(0xf0, 0xf7, 0xfa) : ClassicGlass::text(); }
inline const QColor TextOnLightSecondary() { return stellarShellTheme() ? QColor(0xbb, 0xd2, 0xdc) : ClassicGlass::textSecondary(); }
inline const QColor LightTop() { return stellarShellTheme() ? QColor(0x29, 0x35, 0x46) : ClassicGlass::glassTop(); }
inline const QColor LightBottom() { return stellarShellTheme() ? QColor(0x0c, 0x12, 0x1c) : ClassicGlass::glassBase(); }
inline const QColor LightBorder() { return stellarShellTheme() ? QColor(0x54, 0xbc, 0xb5, 0xb0) : ClassicGlass::outline(); }
inline const QColor AccentStrong() { return stellarShellTheme() ? QColor(0x78, 0xe2, 0xd3) : ClassicGlass::indicator(); }
inline const QColor Divider() { return stellarShellTheme() ? QColor(0x8f, 0xc7, 0xff, 0x2e) : QColor(0x8a, 0xbd, 0xe9, 90); }
inline const QColor HoverTint() { return QColor(0xff, 0xff, 0xff, 0x26); }

QColor withAlpha(const QColor &color, int alpha);

QFont font(int pixelSize = 11, bool bold = false);
QFont monoFont(int pixelSize = 10);

// Devuelve un icono para un nombre de tema, una ruta local o un recurso qrc.
QIcon icon(const QString &name, int size = 0);
QPixmap iconPixmap(const QString &name, int size);

// Convierte file:// y qrc:/ en rutas que QPixmap puede abrir.
QString localFile(const QString &source);

QPixmap roundedPixmap(const QPixmap &source, int size, int radius);

// Dibuja el wallpaper recortado (cover) o un degradado de respaldo.
void paintWallpaper(QPainter &painter, const QRect &rect, const QString &source,
                    const QColor &top = QColor(0x0a, 0x2a, 0x5e),
                    const QColor &middle = QColor(0x1f, 0x65, 0xb8),
                    const QColor &bottom = QColor(0x8f, 0xd0, 0xf0));

// Tarjetas de cristal, sombras y texto con contorno.
void paintGlass(QPainter &painter, const QRectF &rect, qreal radius,
                const QColor &top, const QColor &bottom, const QColor &border,
                bool squareTop = false);
void paintShadow(QPainter &painter, const QRectF &rect, qreal radius, int spread = 8);
void paintOutlinedText(QPainter &painter, const QRectF &rect, int flags,
                       const QString &text, const QFont &textFont, const QColor &color,
                       const QColor &outline = QColor(0, 0, 0, 160), int outlineWidth = 3);

// Glifos dibujados con QPainter (sin depender de fuentes de emoji).
void paintXpFlag(QPainter &painter, const QRectF &rect);
// Pluma del fork Gravity Classic. Usa el recurso real cuando está disponible
// y conserva el glifo anterior como respaldo.
void paintStartLogo(QPainter &painter, const QRectF &rect);
void paintWifiGlyph(QPainter &painter, const QRectF &rect, bool online);
void paintVolumeGlyph(QPainter &painter, const QRectF &rect, int volume);
void paintBatteryGlyph(QPainter &painter, const QRectF &rect, int level, bool charging);
void paintWeatherGlyph(QPainter &painter, const QRectF &rect, const QString &kind);
void paintPadlock(QPainter &painter, const QRectF &rect);

QString panelStyleSheet();
QString popupStyleSheet();
QString widgetStyleSheet();
QString lockStyleSheet();
QString menuStyleSheet();
QString contextMenuStyleSheet();
QString dialogStyleSheet();

void applyApplicationStyle();

} // namespace Stellar::Ui
