#include "stellarui.h"
#include "classicconfig.h"

#include <QApplication>
#include <QFileInfo>
#include <QFontDatabase>
#include <QLinearGradient>
#include <QPainter>
#include <QPainterPath>
#include <QPixmap>
#include <QRadialGradient>
#include <QStyle>
#include <QStyleFactory>
#include <QUrl>
#include <QWidget>
#include <QtMath>

namespace Stellar::Ui
{

QColor withAlpha(const QColor &color, int alpha)
{
    QColor result = color;
    result.setAlpha(qBound(0, alpha, 255));
    return result;
}

QFont font(int pixelSize, bool bold)
{
    QFont result(QStringLiteral("Noto Sans"));
    result.setStyleHint(QFont::SansSerif);
    result.setPixelSize(pixelSize);
    result.setBold(bold);
    return result;
}

QFont monoFont(int pixelSize)
{
    QFont result = QFontDatabase::systemFont(QFontDatabase::FixedFont);
    result.setPixelSize(pixelSize);
    return result;
}

QString localFile(const QString &source)
{
    if (source.isEmpty())
        return {};

    if (source.startsWith(QLatin1String("qrc:/")))
        return QLatin1Char(':') + source.mid(4);
    if (source.startsWith(QLatin1String(":/")))
        return source;

    const QUrl url(source);
    if (url.isLocalFile())
        return url.toLocalFile();
    if (url.scheme().isEmpty())
        return source;
    return {};
}

QIcon icon(const QString &name, int size)
{
    Q_UNUSED(size);
    if (name.isEmpty())
        return {};

    // Los iconos del propio menú se empaquetan como recursos Qt.
    if (name.startsWith(QLatin1String("qrc:")))
        return QIcon(localFile(name));

    const QString path = localFile(name);
    if (!path.isEmpty() && QFileInfo::exists(path))
        return QIcon(path);

    QIcon result = QIcon::fromTheme(name);
    if (result.isNull())
        result = QIcon::fromTheme(name, QIcon::fromTheme(QStringLiteral("application-x-executable")));
    return result;
}

QPixmap iconPixmap(const QString &name, int size)
{
    const QIcon candidate = icon(name);
    if (!candidate.isNull()) {
        const QPixmap pixmap = candidate.pixmap(size, size);
        if (!pixmap.isNull())
            return pixmap;
    }
    return QApplication::style()->standardIcon(QStyle::SP_FileIcon).pixmap(size, size);
}

QPixmap roundedPixmap(const QPixmap &source, int size, int radius)
{
    if (source.isNull() || size <= 0)
        return {};

    QPixmap scaled = source.scaled(size, size, Qt::KeepAspectRatioByExpanding,
                                   Qt::SmoothTransformation);
    if (scaled.width() > size || scaled.height() > size) {
        scaled = scaled.copy((scaled.width() - size) / 2, (scaled.height() - size) / 2,
                             size, size);
    }

    QPixmap result(size, size);
    result.fill(Qt::transparent);
    QPainter painter(&result);
    painter.setRenderHint(QPainter::Antialiasing);
    QPainterPath path;
    path.addRoundedRect(QRectF(0, 0, size, size), radius, radius);
    painter.setClipPath(path);
    painter.drawPixmap(0, 0, scaled);
    return result;
}

void paintWallpaper(QPainter &painter, const QRect &rect, const QString &source,
                    const QColor &top, const QColor &middle, const QColor &bottom)
{
    QLinearGradient fallback(rect.topLeft(), rect.bottomLeft());
    fallback.setColorAt(0.0, top);
    fallback.setColorAt(0.48, middle);
    fallback.setColorAt(1.0, bottom);
    painter.fillRect(rect, fallback);

    const QString path = localFile(source);
    if (path.isEmpty())
        return;

    QPixmap wallpaper(path);
    if (wallpaper.isNull())
        return;

    const QSize target = rect.size().expandedTo(QSize(1, 1));
    wallpaper = wallpaper.scaled(target, Qt::KeepAspectRatioByExpanding,
                                 Qt::SmoothTransformation);
    const QPoint origin(rect.x() + (wallpaper.width() - rect.width()) / 2,
                        rect.y() + (wallpaper.height() - rect.height()) / 2);
    painter.drawPixmap(origin, wallpaper);
}

void paintGlass(QPainter &painter, const QRectF &rect, qreal radius,
                const QColor &top, const QColor &bottom, const QColor &border,
                bool squareTop)
{
    if (rect.isEmpty())
        return;

    const qreal r = qBound<qreal>(0, radius, qMin(rect.width(), rect.height()) / 2);
    QPainterPath path;
    if (squareTop) {
        path.moveTo(rect.left(), rect.top());
        path.lineTo(rect.right(), rect.top());
        path.lineTo(rect.right(), rect.bottom() - r);
        path.arcTo(QRectF(rect.right() - 2 * r, rect.bottom() - 2 * r, 2 * r, 2 * r),
                   0, -90);
        path.lineTo(rect.left() + r, rect.bottom());
        path.arcTo(QRectF(rect.left(), rect.bottom() - 2 * r, 2 * r, 2 * r), 270, -90);
        path.closeSubpath();
    } else {
        path.addRoundedRect(rect, r, r);
    }

    painter.save();
    painter.setRenderHint(QPainter::Antialiasing);
    QLinearGradient gradient(rect.topLeft(), rect.bottomLeft());
    QSettings preferences = GravityClassic::settings();
    preferences.sync();
    const bool opaque = preferences.value("appearance/opaque", false).toBool();
    gradient.setColorAt(0.0, withAlpha(top, opaque ? 255 : qMin(255, top.alpha() + 40)));
    gradient.setColorAt(0.26, opaque ? withAlpha(top, 255) : top);
    gradient.setColorAt(1.0, opaque ? withAlpha(bottom, 255) : bottom);
    painter.fillPath(path, gradient);

    if (!squareTop && rect.height() > 10) {
        QPainterPath gloss;
        gloss.addRoundedRect(QRectF(rect.left() + 1.5, rect.top() + 1.5,
                                    rect.width() - 3, rect.height() * 0.44),
                             qMax<qreal>(0, r - 1.5), qMax<qreal>(0, r - 1.5));
        QLinearGradient glossGradient(rect.topLeft(),
                                      QPointF(rect.left(), rect.top() + rect.height() * 0.44));
        glossGradient.setColorAt(0.0, QColor(255, 255, 255, 54));
        glossGradient.setColorAt(1.0, QColor(255, 255, 255, 0));
        painter.fillPath(gloss, glossGradient);
    }

    painter.setPen(QPen(border, 1.0));
    painter.setBrush(Qt::NoBrush);
    painter.drawPath(path);
    painter.restore();
}

void paintShadow(QPainter &painter, const QRectF &rect, qreal radius, int spread)
{
    painter.save();
    painter.setRenderHint(QPainter::Antialiasing);
    painter.setPen(Qt::NoPen);
    for (int i = spread; i > 0; --i) {
        const qreal alpha = 4.0 + (spread - i) * 1.8;
        painter.setBrush(QColor(0, 0, 0, int(alpha)));
        painter.drawRoundedRect(rect.adjusted(-i, -i + 3, i, i + 3),
                                radius + i, radius + i);
    }
    painter.restore();
}

void paintOutlinedText(QPainter &painter, const QRectF &rect, int flags,
                       const QString &text, const QFont &textFont, const QColor &color,
                       const QColor &outline, int outlineWidth)
{
    if (text.isEmpty())
        return;

    painter.save();
    painter.setFont(textFont);
    if (outline.alpha() > 0 && outlineWidth > 0) {
        QPainterPath path;
        const QFontMetricsF metrics(textFont);
        const QRectF bounds = metrics.boundingRect(rect, flags, text);
        qreal x = rect.left();
        if (flags & Qt::AlignHCenter)
            x = rect.center().x() - bounds.width() / 2;
        else if (flags & Qt::AlignRight)
            x = rect.right() - bounds.width();
        const qreal y = rect.center().y() + metrics.ascent() / 2 - metrics.descent() / 2;
        path.addText(QPointF(x - bounds.left(), y), textFont, text);
        painter.setPen(QPen(outline, outlineWidth, Qt::SolidLine, Qt::RoundCap,
                            Qt::RoundJoin));
        painter.setBrush(Qt::NoBrush);
        painter.drawPath(path);
        painter.setPen(Qt::NoPen);
        painter.setBrush(color);
        painter.drawPath(path);
    } else {
        painter.setPen(color);
        painter.drawText(rect, flags, text);
    }
    painter.restore();
}

void paintStartLogo(QPainter &painter, const QRectF &rect)
{
    static const QPixmap feather(QStringLiteral(":/gravity-classic/feather.png"));
    if (!feather.isNull()) {
        const QPixmap scaled = feather.scaled(rect.size().toSize(), Qt::KeepAspectRatio,
                                              Qt::SmoothTransformation);
        const QRectF target(rect.center().x() - scaled.width() / 2.0,
                            rect.center().y() - scaled.height() / 2.0,
                            scaled.width(), scaled.height());
        painter.drawPixmap(target, scaled, QRectF(0, 0, scaled.width(), scaled.height()));
        return;
    }
    paintXpFlag(painter, rect);
}

void paintXpFlag(QPainter &painter, const QRectF &rect)
{
    painter.save();
    painter.setRenderHint(QPainter::Antialiasing);
    const qreal w = rect.width() / 2.0;
    const qreal h = rect.height() / 2.0;
    const qreal gap = rect.width() * 0.07;
    const QColor colors[4] = {
        QColor(0xff, 0x5a, 0x4e), QColor(0x73, 0xc4, 0x4a),
        QColor(0xff, 0xc8, 0x3c), QColor(0x3f, 0x9b, 0xf5)
    };
    for (int i = 0; i < 4; ++i) {
        const qreal x = rect.left() + (i % 2) * (w + gap * 0.25);
        const qreal y = rect.top() + (i / 2) * (h + gap * 0.25);
        const QRectF cell(x, y, w - gap * 0.5, h - gap * 0.5);
        QPainterPath path;
        path.addRoundedRect(cell.adjusted(0, 0, -1, -1), 2.5, 2.5);
        painter.fillPath(path, colors[i]);
        painter.setPen(QPen(QColor(255, 255, 255, 90), 0.8));
        painter.setBrush(Qt::NoBrush);
        painter.drawPath(path);
    }
    painter.restore();
}

void paintWifiGlyph(QPainter &painter, const QRectF &rect, bool online)
{
    painter.save();
    painter.setRenderHint(QPainter::Antialiasing);
    const QColor color = online ? QColor(0xe6, 0xf3, 0xff) : QColor(0xff, 0x9a, 0xa8);
    const qreal cx = rect.center().x();
    const qreal cy = rect.top() + rect.height() * 0.74;
    const qreal line = qMax<qreal>(1.6, rect.width() * 0.075);
    painter.setPen(QPen(color, line, Qt::SolidLine, Qt::RoundCap));
    painter.setBrush(color);
    painter.drawEllipse(QPointF(cx, cy), rect.width() * 0.075, rect.width() * 0.075);
    painter.setBrush(Qt::NoBrush);
    for (int i = 1; i <= 3; ++i) {
        const qreal radius = rect.width() * (0.11 + i * 0.115);
        const QRectF arcRect(cx - radius, cy - radius, radius * 2, radius * 2);
        painter.drawArc(arcRect, 45 * 16, 90 * 16);
    }
    if (!online) {
        painter.setPen(QPen(color, qMax<qreal>(1.8, rect.width() * 0.08),
                            Qt::SolidLine, Qt::RoundCap));
        painter.drawLine(QPointF(rect.left() + rect.width() * 0.2,
                                 rect.top() + rect.height() * 0.2),
                         QPointF(rect.left() + rect.width() * 0.8,
                                 rect.top() + rect.height() * 0.8));
    }
    painter.restore();
}

void paintVolumeGlyph(QPainter &painter, const QRectF &rect, int volume)
{
    painter.save();
    painter.setRenderHint(QPainter::Antialiasing);
    const QColor color = volume < 0 ? QColor(0x8f, 0xb5, 0xe6) : QColor(0xe6, 0xf3, 0xff);
    painter.setPen(QPen(color, qMax<qreal>(1.5, rect.width() * 0.07),
                        Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    painter.setBrush(color);
    QPolygonF speaker;
    speaker << QPointF(rect.left() + rect.width() * 0.12, rect.top() + rect.height() * 0.40)
            << QPointF(rect.left() + rect.width() * 0.28, rect.top() + rect.height() * 0.40)
            << QPointF(rect.left() + rect.width() * 0.46, rect.top() + rect.height() * 0.24)
            << QPointF(rect.left() + rect.width() * 0.46, rect.top() + rect.height() * 0.76)
            << QPointF(rect.left() + rect.width() * 0.28, rect.top() + rect.height() * 0.60)
            << QPointF(rect.left() + rect.width() * 0.12, rect.top() + rect.height() * 0.60);
    painter.drawPolygon(speaker);

    const int level = volume < 0 ? 2 : (volume == 0 ? 0 : (volume < 40 ? 1 : (volume < 75 ? 2 : 3)));
    painter.setBrush(Qt::NoBrush);
    for (int i = 1; i <= level; ++i) {
        const qreal radius = rect.width() * (0.06 + i * 0.095);
        const QRectF arcRect(rect.left() + rect.width() * 0.48 - radius,
                             rect.center().y() - radius, radius * 2, radius * 2);
        painter.drawArc(arcRect, int(-24 * 16), int(48 * 16));
    }

    if (volume == 0) {
        painter.setPen(QPen(QColor(0xff, 0x9a, 0xa8),
                            qMax<qreal>(1.6, rect.width() * 0.075),
                            Qt::SolidLine, Qt::RoundCap));
        painter.drawLine(QPointF(rect.left() + rect.width() * 0.66,
                                 rect.top() + rect.height() * 0.34),
                         QPointF(rect.left() + rect.width() * 0.86,
                                 rect.top() + rect.height() * 0.66));
        painter.drawLine(QPointF(rect.left() + rect.width() * 0.86,
                                 rect.top() + rect.height() * 0.34),
                         QPointF(rect.left() + rect.width() * 0.66,
                                 rect.top() + rect.height() * 0.66));
    }
    painter.restore();
}

void paintBatteryGlyph(QPainter &painter, const QRectF &rect, int level, bool charging)
{
    painter.save();
    painter.setRenderHint(QPainter::Antialiasing);
    const QColor outline(0xd9, 0xed, 0xff);
    QRectF body = rect.adjusted(0, 0, -4, 0);
    painter.setPen(QPen(outline, 1.4));
    painter.setBrush(Qt::NoBrush);
    painter.drawRoundedRect(body, 4, 4);

    QRectF terminal(body.right() + 1, body.center().y() - body.height() * 0.19,
                    3, body.height() * 0.38);
    painter.setPen(Qt::NoPen);
    painter.setBrush(outline);
    painter.drawRoundedRect(terminal, 1, 1);

    const qreal fillWidth = qMax<qreal>(2, (body.width() - 5) * qBound(0, level, 100) / 100.0);
    QLinearGradient fill(body.topLeft(), body.bottomLeft());
    if (level <= 15) {
        fill.setColorAt(0, QColor(0xff, 0x8b, 0x8b));
        fill.setColorAt(1, QColor(0xe1, 0x4e, 0x5e));
    } else {
        fill.setColorAt(0, QColor(0x8f, 0xe8, 0xb0));
        fill.setColorAt(1, QColor(0x39, 0xb9, 0x6a));
    }
    painter.setBrush(fill);
    painter.drawRoundedRect(QRectF(body.left() + 2.5, body.top() + 2.5,
                                   fillWidth, body.height() - 5), 2, 2);

    if (charging) {
        painter.setPen(QColor(0x0b, 0x2b, 0x50));
        painter.setFont(font(int(rect.height() * 0.9), true));
        painter.drawText(body, Qt::AlignCenter, QStringLiteral("ϟ"));
    }
    painter.restore();
}

namespace
{
void drawSun(QPainter &painter, const QPointF &center, qreal radius, qreal width)
{
    painter.save();
    painter.setPen(QPen(QColor(0xff, 0xcf, 0x3f), qMax<qreal>(1.8, width * 0.035),
                        Qt::SolidLine, Qt::RoundCap));
    painter.setBrush(QColor(0xff, 0xd5, 0x4f));
    for (int i = 0; i < 8; ++i) {
        const qreal angle = (M_PI * 2 * i) / 8;
        painter.drawLine(QPointF(center.x() + qCos(angle) * radius * 1.35,
                                 center.y() + qSin(angle) * radius * 1.35),
                         QPointF(center.x() + qCos(angle) * radius * 1.75,
                                 center.y() + qSin(angle) * radius * 1.75));
    }
    painter.drawEllipse(center, radius, radius);
    painter.restore();
}

void drawCloud(QPainter &painter, qreal x, qreal y, qreal scale, qreal width)
{
    painter.save();
    painter.setPen(QPen(QColor(0xbf, 0xe3, 0xff), qMax<qreal>(1.2, width * 0.02)));
    painter.setBrush(QColor(0xf4, 0xfb, 0xff));
    QPainterPath path;
    path.moveTo(x + 0.18 * scale, y + 0.62 * scale);
    path.cubicTo(x + 0.04 * scale, y + 0.62 * scale,
                 x + 0.04 * scale, y + 0.40 * scale,
                 x + 0.24 * scale, y + 0.42 * scale);
    path.cubicTo(x + 0.27 * scale, y + 0.18 * scale,
                 x + 0.62 * scale, y + 0.14 * scale,
                 x + 0.68 * scale, y + 0.38 * scale);
    path.cubicTo(x + 0.90 * scale, y + 0.34 * scale,
                 x + 0.94 * scale, y + 0.64 * scale,
                 x + 0.76 * scale, y + 0.64 * scale);
    path.closeSubpath();
    painter.drawPath(path);
    painter.restore();
}

void drawRain(QPainter &painter, qreal x, qreal y, qreal scale, qreal width)
{
    painter.save();
    painter.setPen(QPen(QColor(0x62, 0xb8, 0xff), qMax<qreal>(1.6, width * 0.028),
                        Qt::SolidLine, Qt::RoundCap));
    for (int i = 0; i < 3; ++i) {
        painter.drawLine(QPointF(x + (0.28 + i * 0.16) * scale, y + 0.66 * scale),
                         QPointF(x + (0.23 + i * 0.16) * scale, y + 0.82 * scale));
    }
    painter.restore();
}
} // namespace

void paintWeatherGlyph(QPainter &painter, const QRectF &rect, const QString &kind)
{
    painter.save();
    painter.setRenderHint(QPainter::Antialiasing);
    painter.translate(rect.topLeft());
    const qreal s = qMin(rect.width(), rect.height());
    const qreal width = rect.width();

    if (kind == QLatin1String("sun")) {
        drawSun(painter, QPointF(width * 0.5, rect.height() * 0.5), s * 0.20, width);
    } else if (kind == QLatin1String("partly")) {
        drawSun(painter, QPointF(width * 0.40, rect.height() * 0.36),
                s * 0.15, width);
        drawCloud(painter, width * 0.26, rect.height() * 0.37, s * 0.70, width);
    } else if (kind == QLatin1String("cloud")) {
        drawCloud(painter, width * 0.16, rect.height() * 0.26, s * 0.80, width);
    } else if (kind == QLatin1String("fog")) {
        drawCloud(painter, width * 0.16, rect.height() * 0.20, s * 0.72, width);
        painter.setPen(QPen(QColor(0xb9, 0xd8, 0xef), qMax<qreal>(1.4, s * 0.025),
                            Qt::SolidLine, Qt::RoundCap));
        for (int i = 0; i < 3; ++i) {
            painter.drawLine(QPointF(width * 0.22, rect.height() * (0.68 + i * 0.08)),
                             QPointF(width * 0.78, rect.height() * (0.68 + i * 0.08)));
        }
    } else if (kind == QLatin1String("rain")) {
        drawCloud(painter, width * 0.14, rect.height() * 0.18, s * 0.74, width);
        drawRain(painter, width * 0.14, rect.height() * 0.18, s * 0.74, width);
    } else if (kind == QLatin1String("snow")) {
        drawCloud(painter, width * 0.14, rect.height() * 0.18, s * 0.74, width);
        painter.setPen(Qt::NoPen);
        painter.setBrush(QColor(0xe8, 0xf7, 0xff));
        for (int i = 0; i < 3; ++i)
            painter.drawEllipse(QPointF(width * (0.34 + i * 0.15), rect.height() * 0.76),
                                s * 0.035, s * 0.035);
    } else if (kind == QLatin1String("storm")) {
        drawCloud(painter, width * 0.14, rect.height() * 0.16, s * 0.74, width);
        painter.setPen(Qt::NoPen);
        painter.setBrush(QColor(0xff, 0xd5, 0x4f));
        QPolygonF bolt;
        bolt << QPointF(width * 0.52, rect.height() * 0.58)
             << QPointF(width * 0.42, rect.height() * 0.78)
             << QPointF(width * 0.52, rect.height() * 0.78)
             << QPointF(width * 0.46, rect.height() * 0.94)
             << QPointF(width * 0.64, rect.height() * 0.69)
             << QPointF(width * 0.54, rect.height() * 0.69);
        painter.drawPolygon(bolt);
    } else {
        drawCloud(painter, width * 0.16, rect.height() * 0.26, s * 0.80, width);
    }
    painter.restore();
}

void paintPadlock(QPainter &painter, const QRectF &rect)
{
    painter.save();
    painter.setRenderHint(QPainter::Antialiasing);
    const qreal w = rect.width();
    const qreal h = rect.height();

    painter.setPen(QPen(QColor(0xbf, 0xe3, 0xff), 5));
    painter.setBrush(Qt::NoBrush);
    const QRectF shackle(rect.left() + w * 0.27, rect.top(), w * 0.46, h * 0.52);
    painter.drawArc(shackle, 0, 180 * 16);

    QLinearGradient bodyGradient(0, rect.top() + h * 0.38, 0, rect.bottom());
    bodyGradient.setColorAt(0, QColor(0x9f, 0xd0, 0xff));
    bodyGradient.setColorAt(1, QColor(0x3f, 0x8f, 0xe0));
    painter.setPen(QPen(QColor(0xd8, 0xef, 0xff), 1));
    painter.setBrush(bodyGradient);
    painter.drawRoundedRect(QRectF(rect.left() + w * 0.08, rect.top() + h * 0.38,
                                   w * 0.84, h * 0.58), 9, 9);

    painter.setPen(Qt::NoPen);
    painter.setBrush(QColor(0x0b, 0x2a, 0x52));
    painter.drawRoundedRect(QRectF(rect.center().x() - w * 0.055,
                                   rect.top() + h * 0.53, w * 0.11, h * 0.23),
                            3.5, 3.5);
    painter.restore();
}

QString panelStyleSheet()
{
    return QStringLiteral(R"(
        QPushButton#startButton {
            background: qlineargradient(x1:0, y1:0, x2:0, y2:1,
                        stop:0 #73b9ff, stop:0.46 #2a7cf0, stop:1 #0d449e);
            border: 1px solid #668fc8ff;
            border-radius: 11px;
            color: white;
            font-weight: 700;
            padding: 4px 10px;
            text-align: center;
        }
        QPushButton#startButton:hover { border-color: #a9d7ff; }
        QPushButton#startButton:pressed { background: #0d449e; }
        QPushButton.trayButton {
            background: transparent;
            border: 1px solid transparent;
            border-radius: 10px;
            color: #e8f2ff;
            padding: 2px 4px;
        }
        QPushButton.trayButton:hover {
            background: rgba(255, 255, 255, 0.14);
            border-color: rgba(255, 255, 255, 0.24);
        }
        QLabel#trayToast {
            background: #e60b2452;
            border: 1px solid #66cfe7ff;
            border-radius: 9px;
            color: #e8f3ff;
            font-weight: 600;
            padding: 7px 12px;
        }
        QMenu {
            background: #f21b3c69;
            border: 1px solid #73cfe7ff;
            border-radius: 9px;
            color: #f0f6ff;
            padding: 5px;
        }
        QMenu::item { padding: 6px 26px 6px 30px; border-radius: 6px; }
        QMenu::item:selected { background: rgba(255, 255, 255, 0.20); }
        QMenu::item:disabled { color: rgba(240, 246, 255, 0.45); }
        QMenu::separator { height: 1px; background: rgba(255, 255, 255, 0.22); margin: 4px 8px; }
        QMenu::icon { left: 8px; }
    )");
}

QString popupStyleSheet()
{
    QString style = QStringLiteral(R"(
        QWidget#popupRoot, QWidget#popupContent {
            background: transparent;
        }
        QLabel { color: #e8f2ff; background: transparent; }
        QLabel#popupTitle { color: white; font-size: 19px; font-weight: 600; }
        QLabel.sectionLabel { color: #c6dcf7; font-size: 10px; font-weight: 600; letter-spacing: 1px; }
        QPushButton {
            background: rgba(255, 255, 255, 0.12);
            border: 1px solid rgba(255, 255, 255, 0.32);
            border-radius: 8px;
            color: white;
            padding: 6px 12px;
        }
        QPushButton:hover { background: rgba(255, 255, 255, 0.24); }
        QPushButton:pressed { background: rgba(0, 0, 0, 0.20); }
        QPushButton:disabled { color: #8fa6c2; }
        QPushButton#primaryButton {
            background: #2a7cf0;
            border: 1px solid #8fcfe7;
            font-weight: 600;
        }
        QPushButton#primaryButton:hover { background: #4b95f5; }
        QListWidget {
            background: rgba(255, 255, 255, 0.06);
            border: 1px solid rgba(255, 255, 255, 0.12);
            border-radius: 8px;
            color: #e8f2ff;
            outline: none;
        }
        QListWidget::item { padding: 4px; border-radius: 6px; }
        QListWidget::item:selected { background: rgba(90, 168, 255, 0.35); }
        QListWidget::item:hover { background: rgba(255, 255, 255, 0.10); }
        QLineEdit, QSpinBox, QComboBox, QDoubleSpinBox {
            background: rgba(255, 255, 255, 0.10);
            border: 1px solid rgba(255, 255, 255, 0.22);
            border-radius: 7px;
            color: white;
            padding: 6px;
            selection-background-color: #2a7cf0;
        }
        QSlider::groove:horizontal {
            background: rgba(255, 255, 255, 0.15);
            height: 10px;
            border-radius: 5px;
        }
        QSlider::sub-page:horizontal {
            background: qlineargradient(x1:0, y1:0, x2:1, y2:0,
                        stop:0 #59aaff, stop:1 #2a7cf0);
            border-radius: 5px;
        }
        QSlider::handle:horizontal {
            background: white;
            width: 18px;
            margin: -5px 0;
            border-radius: 9px;
        }
        QProgressBar {
            background: rgba(255, 255, 255, 0.15);
            border: 1px solid rgba(255, 255, 255, 0.22);
            border-radius: 5px;
            color: white;
            text-align: center;
        }
        QProgressBar::chunk {
            background: qlineargradient(x1:0, y1:0, x2:1, y2:0,
                        stop:0 #59aaff, stop:1 #2a7cf0);
            border-radius: 5px;
        }
        QCheckBox { color: #e8f2ff; spacing: 7px; }
        QCheckBox::indicator {
            width: 18px; height: 18px; border-radius: 5px;
            background: rgba(255, 255, 255, 0.12);
            border: 1px solid rgba(255, 255, 255, 0.35);
        }
        QCheckBox::indicator:checked { background: #3f8fe0; border-color: #b9ddff; }
        QCalendarWidget QWidget { alternate-background-color: #123a70; }
        QCalendarWidget QAbstractItemView {
            background: rgba(255, 255, 255, 0.06);
            color: #e8f2ff;
            selection-background-color: #3f8fe0;
            selection-color: white;
        }
        QCalendarWidget QToolButton {
            color: white; background: transparent; border: none; padding: 4px;
        }
        QCalendarWidget QMenu { background: #0b2452; color: white; }
        QCalendarWidget QSpinBox { background: #174a8b; color: white; }
        QToolTip {
            background: #0b2452; color: #e8f2ff; border: 1px solid #8fcfe7;
            padding: 4px;
        }
    )");
    if (stellarShellTheme()) {
        style.replace(QStringLiteral("#2a7cf0"), QStringLiteral("#168c88"));
        style.replace(QStringLiteral("#4b95f5"), QStringLiteral("#22aca2"));
        style.replace(QStringLiteral("#59aaff"), QStringLiteral("#78e2d3"));
        style.replace(QStringLiteral("#3f8fe0"), QStringLiteral("#168c88"));
        style.replace(QStringLiteral("#123a70"), QStringLiteral("#202e3d"));
        style.replace(QStringLiteral("#174a8b"), QStringLiteral("#293546"));
        style.replace(QStringLiteral("#0b2452"), QStringLiteral("#0c121c"));
        style.replace(QStringLiteral("rgba(90, 168, 255, 0.35)"),
                      QStringLiteral("rgba(22, 166, 157, 0.35)"));
    }
    return style;
}

QString widgetStyleSheet()
{
    return QStringLiteral(R"(
        QWidget#widgetRoot { background: transparent; }
        QLabel#cardLabel { color: #102a49; background: transparent; }
        QPushButton {
            background: rgba(42, 124, 240, 0.12);
            border: 1px solid rgba(42, 124, 240, 0.35);
            border-radius: 7px;
            color: #2a5d9c;
            padding: 3px 7px;
        }
        QPushButton:hover { background: rgba(42, 124, 240, 0.22); }
    )");
}

QString lockStyleSheet()
{
    QString style = QStringLiteral(R"(
        QLabel { color: white; background: transparent; }
        QLabel#lockClock { font-size: 58px; font-weight: 300; }
        QLabel#lockDate { color: #d7e8ff; font-size: 15px; }
        QLabel#lockUser { font-size: 18px; font-weight: 600; }
        QLabel#lockSubtitle { color: #e8f2ff; font-size: 12px; }
        QLabel#lockStatus { color: #ffb3bd; font-size: 12px; }
        QLineEdit {
            background: rgba(255, 255, 255, 0.10);
            border: 1px solid rgba(255, 255, 255, 0.30);
            border-radius: 24px;
            color: white;
            padding: 10px 20px;
            font-size: 15px;
            selection-background-color: #3f8fe0;
        }
        QLineEdit:focus { border-color: #a7d6ff; background: rgba(255, 255, 255, 0.16); }
        QPushButton {
            background: qlineargradient(x1:0, y1:0, x2:0, y2:1,
                        stop:0 #59aaff, stop:1 #2a7cf0);
            border: 1px solid #a9d7ff;
            border-radius: 10px;
            color: white;
            font-weight: 600;
            padding: 10px;
        }
        QPushButton:hover { background: #4b95f5; }
        QPushButton:disabled { background: #2b466c; color: #a8bdd6; }
    )");
    if (stellarShellTheme()) {
        style.replace(QStringLiteral("#3f8fe0"), QStringLiteral("#168c88"));
        style.replace(QStringLiteral("#a7d6ff"), QStringLiteral("#78e2d3"));
        style.replace(QStringLiteral("#59aaff"), QStringLiteral("#61d3c6"));
        style.replace(QStringLiteral("#2a7cf0"), QStringLiteral("#087c7b"));
        style.replace(QStringLiteral("#a9d7ff"), QStringLiteral("#9ae9dc"));
        style.replace(QStringLiteral("#4b95f5"), QStringLiteral("#18a69d"));
    }
    return style;
}

QString menuStyleSheet()
{
    // Tema Glass oscuro del menú. La tarjeta se dibuja con QPainter en
    // MenuWindow; aquí solo se estilizan los controles estándar incrustados.
    return QStringLiteral(R"(
        QWidget#menuPanel {
            background: rgba(12, 32, 70, 210);
            border: 1px solid rgba(138, 189, 233, 190);
            border-radius: 18px;
        }
        QLabel { color: #f4f7ff; background: transparent; }
        QLabel#menuUserName { color: #f4f7ff; font-weight: 600; font-size: 16px; }
        QLabel#menuWelcome, QLabel#menuSession { color: #d4e0f3; }
        QLabel#menuSection { color: #d4e0f3; font-size: 10px; font-weight: 600; }
        QLabel#panelTitle { color: #f4f7ff; font-weight: 600; font-size: 13px; }
        QLabel#panelMuted { color: #d4e0f3; font-size: 10px; }
        QListWidget#menuList, QListWidget#appList, QListWidget#categoryList,
        QListWidget#resultList {
            background: transparent;
            border: none;
            outline: none;
            color: #f4f7ff;
        }
        QListWidget#categoryList {
            background: rgba(12, 32, 70, 170);
            border: none;
        }
        QListWidget#appList, QListWidget#resultList {
            background: rgba(8, 24, 56, 170);
            border: 1px solid rgba(138, 189, 233, 90);
            border-radius: 9px;
        }
        QListWidget#menuList::item {
            border: 1px solid transparent;
            border-radius: 9px;
            padding: 5px 7px;
            color: #f4f7ff;
        }
        QListWidget#menuList::item:hover, QListWidget#menuList::item:selected {
            background: qlineargradient(x1:0, y1:0, x2:0, y2:1,
                        stop:0 #086bc5, stop:1 #164b8b);
            border-color: #8abde9;
            color: #f4f7ff;
        }
        QListWidget#appList::item, QListWidget#categoryList::item,
        QListWidget#resultList::item {
            padding: 4px 6px;
            border-radius: 9px;
            color: #f4f7ff;
        }
        QListWidget#appList::item:selected, QListWidget#categoryList::item:selected,
        QListWidget#resultList::item:selected {
            background: qlineargradient(x1:0, y1:0, x2:0, y2:1,
                        stop:0 #086bc5, stop:1 #164b8b);
            color: #f4f7ff;
        }
        QListWidget#appList::item:hover, QListWidget#categoryList::item:hover,
        QListWidget#resultList::item:hover { background: rgba(0, 197, 230, 0.14); }
        QLineEdit {
            background: rgba(38, 58, 96, 190);
            border: 1px solid rgba(138, 189, 233, 120);
            border-radius: 9px;
            color: #f4f7ff;
            padding: 5px;
            selection-background-color: #086bc5;
        }
        QLineEdit:focus { border: 1px solid #00c5e6; }
        QPushButton {
            background: rgba(33, 78, 131, 190);
            border: 1px solid rgba(138, 189, 233, 150);
            border-radius: 9px;
            color: #f4f7ff;
            padding: 5px 11px;
        }
        QPushButton:hover { background: rgba(8, 107, 197, 210); }
        QPushButton:pressed { background: #164b8b; }
        QPushButton:disabled { color: rgba(212, 224, 243, 120); background: rgba(12, 32, 70, 160); }
        QPushButton:focus { border: 1px solid #00c5e6; }
        QPushButton#menuFooterButton {
            background: transparent;
            border: 1px solid transparent;
            border-radius: 9px;
            color: #f4f7ff;
            font-weight: 600;
            text-align: left;
            padding: 4px 9px;
        }
        QPushButton#menuFooterButton:hover { background: rgba(0, 197, 230, 0.16); border-color: #8abde9; }
        QPushButton#powerButton {
            background: transparent;
            border: 1px solid transparent;
            border-radius: 9px;
            color: #f4f7ff;
            padding: 4px;
        }
        QPushButton#powerButton:hover { background: rgba(8, 107, 197, 0.55); border-color: #8abde9; }
        QCheckBox { color: #f4f7ff; spacing: 6px; }
    )");
}

QString contextMenuStyleSheet()
{
    return QStringLiteral(R"(
        QMenu {
            background-color: #f21b3c69;
            border: 1px solid #73cfe7ff;
            border-radius: 9px;
            color: #f0f6ff;
            padding: 6px;
        }
        QMenu::item {
            padding: 6px 30px 6px 34px;
            border-radius: 6px;
            min-width: 190px;
        }
        QMenu::item:selected { background-color: rgba(255, 255, 255, 0.20); }
        QMenu::item:disabled { color: rgba(240, 246, 255, 0.45); }
        QMenu::separator { height: 1px; background: rgba(255, 255, 255, 0.22);
                           margin: 4px 8px; }
        QMenu::icon { left: 8px; }
        QMenu::indicator { width: 0; }
    )");
}

QString dialogStyleSheet()
{
    return popupStyleSheet() + QStringLiteral(R"(
        QDialog, QWidget#dialogRoot {
            background: qlineargradient(x1:0, y1:0, x2:0, y2:1,
                        stop:0 #174a8b, stop:1 #0b2452);
            border: 1px solid #8fcfe7ff;
            border-radius: 14px;
        }
        QLabel#dialogTitle { color: white; font-size: 16px; font-weight: 600; }
        QLabel#dialogText { color: #e8f2ff; }
        QLabel#dialogMuted { color: #c6dcf7; }
    )");
}

void applyApplicationStyle()
{
    if (QApplication *app = qobject_cast<QApplication *>(QCoreApplication::instance())) {
        if (QStyle *fusion = QStyleFactory::create(QStringLiteral("Fusion")))
            app->setStyle(fusion);
        QPalette palette = app->palette();
        palette.setColor(QPalette::Window, ClassicGlass::glassBase());
        palette.setColor(QPalette::WindowText, TextPrimary());
        palette.setColor(QPalette::Base, ClassicGlass::glassBase());
        palette.setColor(QPalette::AlternateBase, ClassicGlass::glassTop());
        palette.setColor(QPalette::Text, TextPrimary());
        palette.setColor(QPalette::Button, ClassicGlass::glassTop());
        palette.setColor(QPalette::ButtonText, TextPrimary());
        palette.setColor(QPalette::Highlight, Accent());
        palette.setColor(QPalette::HighlightedText, Qt::white);
        palette.setColor(QPalette::ToolTipBase, ClassicGlass::glassBase());
        palette.setColor(QPalette::ToolTipText, TextSecondary());
        app->setPalette(palette);

        QFont defaultFont = font(11);
        app->setFont(defaultFont);
    }
}

} // namespace Stellar::Ui
