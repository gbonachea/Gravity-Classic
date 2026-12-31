#include "classicapproles.h"
#include "classicconfig.h"
#include "menuwindow.h"
#include "pinnedapps.h"
#include "workspacemodel.h"

#include "shellsurface.h"
#include "stellarui.h"

#include <QApplication>
#include <QCheckBox>
#include <QEnterEvent>
#include <QFocusEvent>
#include <QFrame>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QLinearGradient>
#include <QMouseEvent>
#include <QMenu>
#include <QContextMenuEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPushButton>
#include <QScreen>
#include <QScrollArea>
#include <QScrollBar>
#include <QSettings>
#include <QStyle>
#include <QTimer>
#include <QToolTip>
#include <QVBoxLayout>
#include <QVariantMap>
#include <QWindow>

#include <functional>
#include <utility>

namespace MenuTheme
{

namespace Glass = Stellar::Ui::ClassicGlass;
QColor frameBorder() { return Glass::outline(); }
QColor frameBorderDark() { return Glass::bottomBorder(); }
QColor headerTop() { return Glass::glassTop(); }
QColor headerMid() { return Glass::selectionEnd(); }
QColor headerBottom() { return Glass::glassBase(); }
QColor body()
{
    QSettings settings = GravityClassic::settings();
    settings.sync();
    return Stellar::Ui::withAlpha(Glass::glassBase(),
                                  settings.value(QStringLiteral("appearance/opaque"), false).toBool()
                                      ? 255 : 210);
}
QColor text() { return Glass::text(); }
QColor muted() { return Glass::textSecondary(); }
QColor separator() { return Glass::bottomBorder(); }
QColor hoverTop() { return Glass::selectionStart(); }
QColor hoverBottom() { return Glass::selectionEnd(); }
QColor hoverBorder() { return Glass::outline(); }

} // namespace MenuTheme

namespace
{

void showAppActions(QWidget *parent, AppController *controller, const QString &id, const QPoint &pos)
{
    if (id.isEmpty()) return;
    bool favorite = false;
    for (const auto &entry : controller->systemIntegration()->favorites()) {
        if (entry.toMap().value("desktopId").toString() == id) {
            favorite = true;
            break;
        }
    }
    auto *menu = new QMenu(parent);
    menu->setAttribute(Qt::WA_DeleteOnClose);
    menu->setStyleSheet(Stellar::Ui::contextMenuStyleSheet());
    menu->addAction(QObject::tr("Abrir"), controller, [controller,id] { controller->launchDesktop(id); });
    menu->addAction(favorite ? QObject::tr("Quitar de favoritos") : QObject::tr("Añadir a favoritos"),
                    controller, [controller,id] { controller->toggleFavorite(id); });
    const bool pinned = isPanelAppPinned(id);
    menu->addAction(pinned ? QObject::tr("Desanclar del panel") : QObject::tr("Anclar al panel"),
                    controller, [parent, id, pinned] {
        if (!setPanelAppPinned(id, !pinned))
            QToolTip::showText(parent->mapToGlobal(parent->rect().center()),
                               QObject::tr("No se pudo guardar el cambio en el panel"), parent);
    });
    menu->popup(pos);
}

int scaledInt(qreal value, qreal scale)
{
    return qRound(value * scale);
}

QFont menuFont(int pixelSize, bool bold = false)
{
    QFont result = Stellar::Ui::font(pixelSize, bold);
    result.setStyleHint(QFont::SansSerif);
    return result;
}

QPainterPath topRoundedPath(const QRectF &rect, qreal radius)
{
    QPainterPath path;
    path.moveTo(rect.left() + radius, rect.top());
    path.lineTo(rect.right() - radius, rect.top());
    path.quadTo(rect.right(), rect.top(), rect.right(), rect.top() + radius);
    path.lineTo(rect.right(), rect.bottom());
    path.lineTo(rect.left(), rect.bottom());
    path.lineTo(rect.left(), rect.top() + radius);
    path.quadTo(rect.left(), rect.top(), rect.left() + radius, rect.top());
    path.closeSubpath();
    return path;
}

/*!
 * Fila del menú con icono, título y una segunda línea opcional. Se pinta a
 * mano para conservar el resaltado azul de Luna sin depender de QSS.
 */
class MenuRow final : public QWidget
{
public:
    explicit MenuRow(const QString &label, const QString &icon = QString(),
                     QWidget *parent = nullptr)
        : QWidget(parent)
        , m_label(label)
        , m_icon(icon)
    {
        setAttribute(Qt::WA_Hover);
        setCursor(Qt::PointingHandCursor);
        setFocusPolicy(Qt::NoFocus);
    }

    void setSecondary(const QString &text)
    {
        m_secondary = text;
        update();
    }

    void setScale(qreal scale) { m_scale = scale; }
    void setIconSize(int size) { m_iconSize = size; update(); }
    void setFontSize(int size) { m_fontSize = size; update(); }
    void setLeftPadding(int padding) { m_leftPadding = padding; update(); }
    void setIconVisible(bool visible) { m_iconVisible = visible; update(); }
    void setArrowVisible(bool visible) { m_arrow = visible; update(); }
    void setBold(bool bold) { m_bold = bold; update(); }
    void setNormalColor(const QColor &color) { m_normalColor = color; update(); }

    void setSelected(bool selected)
    {
        if (m_selected == selected)
            return;
        m_selected = selected;
        update();
    }

    void setRowEnabled(bool enabled)
    {
        m_enabled = enabled;
        setCursor(enabled ? Qt::PointingHandCursor : Qt::ArrowCursor);
        update();
    }

    std::function<void()> activated;
    std::function<void(const QPoint &)> contextRequested;

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        painter.setRenderHint(QPainter::SmoothPixmapTransform);

        const bool highlighted = m_enabled && (m_selected || m_hover);
        if (highlighted) {
            const qreal insetX = qMax<qreal>(2, m_scale * 3);
            const QRectF body = QRectF(rect()).adjusted(insetX, m_scale, -insetX, -m_scale);
            QLinearGradient gradient(body.topLeft(), body.bottomLeft());
            gradient.setColorAt(0.0, MenuTheme::hoverTop());
            gradient.setColorAt(1.0, MenuTheme::hoverBottom());
            painter.setBrush(gradient);
            painter.setPen(QPen(MenuTheme::hoverBorder(), 1));
            painter.drawRoundedRect(body, m_scale * 9, m_scale * 9);
        }

        painter.setOpacity(m_enabled ? 1.0 : 0.45);

        int textX = m_leftPadding + scaledInt(8, m_scale);
        if (m_iconVisible && !m_icon.isEmpty()) {
            const QPixmap pixmap = Stellar::Ui::iconPixmap(m_icon, m_iconSize);
            if (!pixmap.isNull()) {
                painter.drawPixmap(QRect(textX, (height() - m_iconSize) / 2,
                                         m_iconSize, m_iconSize),
                                   pixmap);
            }
            textX += m_iconSize + scaledInt(12, m_scale);
        } else {
            textX += scaledInt(2, m_scale);
        }

        const int rightPadding = m_arrow ? scaledInt(30, m_scale) : scaledInt(12, m_scale);
        const QRect textRect(textX, 0, qMax(0, width() - textX - rightPadding), height());

        const QFont labelFont = menuFont(m_fontSize, m_bold);
        const QFont secondaryFont = menuFont(qMax(8, m_fontSize - 2));
        QFontMetrics labelMetrics(labelFont);
        QFontMetrics secondaryMetrics(secondaryFont);

        const bool hasSecondary = !m_secondary.isEmpty();
        const int labelHeight = labelMetrics.height();
        const int secondaryHeight = hasSecondary ? secondaryMetrics.height() : 0;
        const int totalHeight = labelHeight + secondaryHeight;
        const int top = qMax(0, (height() - totalHeight) / 2);

        painter.setFont(labelFont);
        painter.setPen(highlighted ? QColor(Qt::white) : m_normalColor);
        painter.drawText(QRect(textRect.left(), top, textRect.width(), labelHeight),
                         Qt::AlignLeft | Qt::AlignVCenter,
                         labelMetrics.elidedText(m_label, Qt::ElideRight, textRect.width()));

        if (hasSecondary) {
            painter.setFont(secondaryFont);
            painter.setPen(highlighted ? QColor(0xdc, 0xee, 0xff) : MenuTheme::muted());
            painter.drawText(QRect(textRect.left(), top + labelHeight,
                                   textRect.width(), secondaryHeight),
                             Qt::AlignLeft | Qt::AlignVCenter,
                             secondaryMetrics.elidedText(m_secondary, Qt::ElideRight,
                                                         textRect.width()));
        }

        if (m_arrow) {
            painter.setFont(menuFont(qMax(8, m_fontSize - 2)));
            painter.setPen(highlighted ? QColor(Qt::white) : MenuTheme::muted());
            painter.drawText(QRect(width() - scaledInt(26, m_scale), 0,
                                   scaledInt(18, m_scale), height()),
                             Qt::AlignRight | Qt::AlignVCenter,
                             QStringLiteral("›"));
        }
    }

    void mousePressEvent(QMouseEvent *event) override
    {
        if (m_enabled && event->button() == Qt::RightButton && contextRequested) {
            contextRequested(event->globalPosition().toPoint());
            event->accept();
            return;
        }
        if (m_enabled && event->button() == Qt::LeftButton) {
            event->accept();
            return;
        }
        QWidget::mousePressEvent(event);
    }

    void mouseReleaseEvent(QMouseEvent *event) override
    {
        if (m_enabled && event->button() == Qt::LeftButton
            && rect().contains(event->position().toPoint())) {
            if (activated)
                activated();
            event->accept();
            return;
        }
        QWidget::mouseReleaseEvent(event);
    }

    void contextMenuEvent(QContextMenuEvent *event) override
    {
        // El clic derecho ya se atiende en mousePressEvent: Wayland necesita
        // abrir el popup con el serial del botón, y algunos backends no envían
        // QContextMenuEvent. Conservar el acceso mediante teclado sin duplicar.
        if (event->reason() == QContextMenuEvent::Mouse) {
            event->accept();
        } else if (m_enabled && contextRequested) {
            contextRequested(event->globalPos());
            event->accept();
        } else {
            event->ignore();
        }
    }

    void enterEvent(QEnterEvent *event) override
    {
        m_hover = true;
        update();
        QWidget::enterEvent(event);
    }

    void leaveEvent(QEvent *event) override
    {
        m_hover = false;
        update();
        QWidget::leaveEvent(event);
    }

private:
    QString m_label;
    QString m_secondary;
    QString m_icon;
    qreal m_scale = 1.0;
    int m_iconSize = 24;
    int m_fontSize = 12;
    int m_leftPadding = 6;
    bool m_iconVisible = true;
    bool m_arrow = false;
    bool m_bold = false;
    bool m_enabled = true;
    bool m_selected = false;
    bool m_hover = false;
    QColor m_normalColor = MenuTheme::text();
};

/*!
 * Lista vertical con selección y navegación por teclado. Es la base de las
 * columnas del menú, de la lista de programas y de los resultados de búsqueda.
 */
class RowList final : public QScrollArea
{
public:
    explicit RowList(QWidget *parent = nullptr)
        : QScrollArea(parent)
    {
        setWidgetResizable(true);
        setFrameShape(QFrame::NoFrame);
        setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        setFocusPolicy(Qt::StrongFocus);
        setStyleSheet(QStringLiteral(
            "QScrollArea { background: transparent; border: none; }"
            "QScrollArea > QWidget > QWidget { background: transparent; }"
            "QScrollBar:vertical { background: rgba(8, 24, 56, 170); width: 13px; margin: 0; }"
            "QScrollBar::handle:vertical { background: qlineargradient(x1:0,y1:0,x2:1,y2:0,"
            " stop:0 #086bc5, stop:1 #164b8b); border: 1px solid #315d98;"
            " border-radius: 4px; min-height: 22px; }"
            "QScrollBar::add-line:vertical, QScrollBar::sub-line:vertical { height: 0; }"
            "QScrollBar::add-page:vertical, QScrollBar::sub-page:vertical { background: transparent; }"));

        m_container = new QWidget;
        m_container->setStyleSheet(QStringLiteral("background: transparent;"));
        m_layout = new QVBoxLayout(m_container);
        m_layout->setContentsMargins(0, 0, 0, 0);
        m_layout->setSpacing(0);
        m_layout->setAlignment(Qt::AlignTop);
        setWidget(m_container);
    }

    void clearRows()
    {
        while (QLayoutItem *item = m_layout->takeAt(0)) {
            if (QWidget *widget = item->widget()) {
                widget->hide();
                widget->deleteLater();
            }
            delete item;
        }
        m_rows.clear();
        m_current = -1;
    }

    void addWidget(MenuRow *row)
    {
        m_layout->addWidget(row);
        m_rows.append(row);
        MenuRow *current = row;
        row->activated = [this, current]() {
            const int index = m_rows.indexOf(current);
            if (index < 0)
                return;
            setFocus(Qt::MouseFocusReason);
            setCurrentIndex(index);
            if (activated)
                activated(index);
        };
        row->contextRequested = [this, current](const QPoint &pos) {
            const int index = m_rows.indexOf(current);
            if (index < 0)
                return;
            setFocus(Qt::MouseFocusReason);
            setCurrentIndex(index);
            if (rightClicked)
                rightClicked(index, pos);
        };
    }

    void addSeparator(int height)
    {
        auto *line = new QFrame(m_container);
        line->setObjectName(QStringLiteral("menuSeparator"));
        line->setFixedHeight(height);
        line->setStyleSheet(QStringLiteral(
            "QFrame#menuSeparator { background: transparent; border: none;"
            " border-top: 1px solid rgba(49, 93, 152, 200); }"));
        m_layout->addWidget(line);
    }

    int rowCount() const { return m_rows.size(); }
    int currentIndex() const { return m_current; }

    void setCurrentIndex(int index)
    {
        if (m_rows.isEmpty()) {
            m_current = -1;
            return;
        }
        index = qBound(0, index, m_rows.size() - 1);
        if (m_current == index)
            return;
        if (m_current >= 0 && m_current < m_rows.size())
            m_rows.at(m_current)->setSelected(false);
        m_current = index;
        m_rows.at(index)->setSelected(true);
        ensureWidgetVisible(m_rows.at(index));
    }

    void activateCurrent()
    {
        if (m_current >= 0 && m_current < m_rows.size() && activated)
            activated(m_current);
    }

    std::function<void(int)> activated;
    std::function<void(int,const QPoint &)> rightClicked;

protected:
    void keyPressEvent(QKeyEvent *event) override
    {
        switch (event->key()) {
        case Qt::Key_Down:
            setCurrentIndex(m_current < 0 ? 0 : m_current + 1);
            event->accept();
            return;
        case Qt::Key_Up:
            setCurrentIndex(m_current < 0 ? m_rows.size() - 1 : m_current - 1);
            event->accept();
            return;
        case Qt::Key_Home:
            setCurrentIndex(0);
            event->accept();
            return;
        case Qt::Key_End:
            setCurrentIndex(m_rows.size() - 1);
            event->accept();
            return;
        case Qt::Key_Return:
        case Qt::Key_Enter:
        case Qt::Key_Space:
            activateCurrent();
            event->accept();
            return;
        default:
            break;
        }
        QScrollArea::keyPressEvent(event);
    }

    void focusInEvent(QFocusEvent *event) override
    {
        if (m_current < 0 && !m_rows.isEmpty())
            setCurrentIndex(0);
        QScrollArea::focusInEvent(event);
    }

private:
    QWidget *m_container = nullptr;
    QVBoxLayout *m_layout = nullptr;
    QVector<MenuRow *> m_rows;
    int m_current = -1;
};

/*!
 * Marco de los paneles emergentes (programas, búsqueda, energía, ejecutar y
 * mensajes) con la barra de título azul de Luna y su botón de cierre.
 */
class Flyout : public QWidget
{
public:
    Flyout(const QString &title, bool titleBar, bool showBack, qreal scale,
           QWidget *parent = nullptr)
        : QWidget(parent)
        , m_title(title)
        , m_titleBar(titleBar)
        , m_showBack(showBack)
        , m_scale(scale)
    {
        setMouseTracking(true);
        setAutoFillBackground(false);
    }

    void setTitle(const QString &title)
    {
        m_title = title;
        update();
    }

    std::function<void()> backRequested;
    std::function<void()> closedRequested;

protected:
    qreal scale() const { return m_scale; }
    int contentTop() const { return m_titleBar ? scaledInt(35, m_scale) : scaledInt(6, m_scale); }
    int contentHeight() const
    {
        return qMax(0, height() - contentTop() - scaledInt(9, m_scale));
    }

    virtual void layoutContent() {}

    void paintEvent(QPaintEvent *) override
    {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);

        const qreal s = m_scale;
        const QRectF body(0, 0, width() - s * 4, height() - s * 5);

        painter.setPen(Qt::NoPen);
        painter.setBrush(QColor(0, 0, 0, 77));
        painter.drawRoundedRect(body.translated(s * 2, s * 4).adjusted(0, 0, 0, -s * 2),
                                s * 9, s * 9);

        painter.setBrush(QColor(0xf4, 0xf8, 0xfe));
        painter.drawRoundedRect(body, s * 7, s * 7);

        if (m_titleBar) {
            const QRectF titleRect(0, 0, body.width(), s * 29);
            QLinearGradient gradient(titleRect.topLeft(), titleRect.bottomLeft());
            gradient.setColorAt(0.0, Stellar::Ui::stellarShellTheme() ? MenuTheme::headerTop() : QColor(0x2e, 0x8a, 0xec));
            gradient.setColorAt(0.55, Stellar::Ui::stellarShellTheme() ? MenuTheme::headerMid() : QColor(0x12, 0x63, 0xd2));
            gradient.setColorAt(1.0, Stellar::Ui::stellarShellTheme() ? MenuTheme::headerBottom() : QColor(0x0a, 0x4f, 0xbc));
            painter.setBrush(gradient);
            painter.setPen(Qt::NoPen);
            painter.drawPath(topRoundedPath(titleRect, s * 7));

            QLinearGradient gloss(titleRect.topLeft(),
                                  QPointF(titleRect.left(), titleRect.top() + s * 13));
            gloss.setColorAt(0.0, QColor(0xff, 0xff, 0xff, 0x55));
            gloss.setColorAt(1.0, QColor(0xff, 0xff, 0xff, 0x00));
            painter.fillRect(QRectF(s, s, titleRect.width() - s * 2, s * 12), gloss);

            painter.setFont(menuFont(scaledInt(11, s), true));
            painter.setPen(Qt::white);
            const int textX = m_showBack ? scaledInt(30, s) : scaledInt(10, s);
            const int rightPad = scaledInt(m_showBack ? 68 : 46, s);
            const QRect textRect(textX, 0, qMax(0, int(titleRect.width()) - textX - rightPad),
                                 int(titleRect.height()));
            painter.drawText(textRect, Qt::AlignLeft | Qt::AlignVCenter,
                             painter.fontMetrics().elidedText(m_title, Qt::ElideRight,
                                                              textRect.width()));

            if (m_showBack) {
                const QRect back = backRect();
                if (m_hover == HoverBack) {
                    painter.setBrush(QColor(0xff, 0xff, 0xff, 0x55));
                    painter.setPen(Qt::NoPen);
                    painter.drawRoundedRect(back, s * 3, s * 3);
                }
                painter.setFont(menuFont(scaledInt(10, s), true));
                painter.setPen(Qt::white);
                painter.drawText(back, Qt::AlignCenter, QStringLiteral("\u25C0"));
            }

            const QRect close = closeRect();
            if (m_hover == HoverClose) {
                painter.setBrush(QColor(0xd2, 0x4b, 0x3f));
                painter.setPen(QPen(QColor(0xff, 0xb3, 0xa8), 1));
                painter.drawRoundedRect(close, s * 3, s * 3);
            }
            painter.setFont(menuFont(scaledInt(11, s), true));
            painter.setPen(Qt::white);
            painter.drawText(close, Qt::AlignCenter, QStringLiteral("\u2715"));
        }

        painter.setBrush(Qt::NoBrush);
        painter.setPen(QPen(MenuTheme::frameBorder(), 1));
        painter.drawRoundedRect(body.adjusted(0.5, 0.5, -0.5, -0.5), s * 7, s * 7);
    }

    void mousePressEvent(QMouseEvent *event) override
    {
        if (event->button() == Qt::LeftButton && m_titleBar) {
            if (closeRect().contains(event->position().toPoint())) {
                if (closedRequested)
                    closedRequested();
                event->accept();
                return;
            }
            if (m_showBack && backRect().contains(event->position().toPoint())) {
                if (backRequested)
                    backRequested();
                event->accept();
                return;
            }
        }
        QWidget::mousePressEvent(event);
    }

    void mouseMoveEvent(QMouseEvent *event) override
    {
        Hover hover = HoverNone;
        if (m_titleBar && closeRect().contains(event->position().toPoint()))
            hover = HoverClose;
        else if (m_titleBar && m_showBack && backRect().contains(event->position().toPoint()))
            hover = HoverBack;
        if (hover != m_hover) {
            m_hover = hover;
            update();
        }
        QWidget::mouseMoveEvent(event);
    }

    void leaveEvent(QEvent *event) override
    {
        if (m_hover != HoverNone) {
            m_hover = HoverNone;
            update();
        }
        QWidget::leaveEvent(event);
    }

    void resizeEvent(QResizeEvent *event) override
    {
        QWidget::resizeEvent(event);
        layoutContent();
    }

private:
    enum Hover {
        HoverNone,
        HoverBack,
        HoverClose,
    };

    QRect backRect() const
    {
        return QRect(scaledInt(3, m_scale), (scaledInt(29, m_scale) - scaledInt(24, m_scale)) / 2,
                     scaledInt(24, m_scale), scaledInt(24, m_scale));
    }

    QRect closeRect() const
    {
        return QRect(width() - scaledInt(4, m_scale) - scaledInt(22, m_scale) - scaledInt(4, m_scale),
                     (scaledInt(29, m_scale) - scaledInt(22, m_scale)) / 2,
                     scaledInt(22, m_scale), scaledInt(22, m_scale));
    }

    QString m_title;
    bool m_titleBar = true;
    bool m_showBack = false;
    qreal m_scale = 1.0;
    Hover m_hover = HoverNone;
};

/*!
 * Borde azul fino dibujado por encima del contenido, como el marco de Luna.
 */
class FrameOverlay final : public QWidget
{
public:
    explicit FrameOverlay(qreal scale, QWidget *parent = nullptr)
        : QWidget(parent)
        , m_scale(scale)
    {
        setAttribute(Qt::WA_TransparentForMouseEvents);
        setAttribute(Qt::WA_NoSystemBackground);
    }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        const qreal s = m_scale;
        painter.setBrush(Qt::NoBrush);
        painter.setPen(QPen(MenuTheme::frameBorder(), 1));
        painter.drawRoundedRect(QRectF(rect()).adjusted(0.5, 0.5, -s * 4 - 0.5, -s * 5 - 0.5),
                                s * 18, s * 18);
    }

private:
    qreal m_scale = 1.0;
};

class DimWidget final : public QWidget
{
public:
    explicit DimWidget(QWidget *parent = nullptr)
        : QWidget(parent)
    {
        setAttribute(Qt::WA_StyledBackground, true);
        setStyleSheet(QStringLiteral("background: rgba(0, 0, 0, 60);"));
        setCursor(Qt::ArrowCursor);
    }

    std::function<void()> clicked;

protected:
    void mousePressEvent(QMouseEvent *event) override
    {
        if (clicked)
            clicked();
        event->accept();
    }
};

/*!
 * Cabecera azul con avatar, nombre del usuario y sesión actual.
 */
class MenuHeader final : public QWidget
{
public:
    MenuHeader(AppController *controller, qreal scale, QWidget *parent = nullptr)
        : QWidget(parent)
        , m_controller(controller)
        , m_scale(scale)
    {
        connect(controller->systemIntegration(), &SystemIntegration::userInfoChanged,
                this, qOverload<>(&QWidget::update));
    }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        painter.setRenderHint(QPainter::SmoothPixmapTransform);

        const qreal s = m_scale;
        const QRectF body(rect());

        QLinearGradient gradient(body.topLeft(), body.bottomRight());
        gradient.setColorAt(0, QColor(30, 78, 129, 175));
        gradient.setColorAt(0.55, QColor(9, 38, 82, 190));
        gradient.setColorAt(1, QColor(35, 104, 158, 165));
        painter.fillPath(topRoundedPath(body, 18*s), gradient);
        painter.setPen(MenuTheme::separator());
        painter.drawLine(body.bottomLeft(), body.bottomRight());
        SystemIntegration *system = m_controller->systemIntegration();

        const QRectF avatarRect(s * 16, s * 12, s * 50, s * 50);
        painter.setBrush(QColor(0x0a, 0x4d, 0xb5));
        painter.setPen(QPen(Qt::white, s * 2));
        painter.drawEllipse(avatarRect);

        QString avatarSource = system->avatarSource();
        if (avatarSource.isEmpty())
            avatarSource = QStringLiteral("qrc:/resources/icons/avatar.svg");
        const QPixmap avatar = Stellar::Ui::iconPixmap(avatarSource, qRound(s * 60));
        if (!avatar.isNull()) {
            QPainterPath clip;
            clip.addEllipse(avatarRect.adjusted(s * 3, s * 3, -s * 3, -s * 3));
            painter.save();
            painter.setClipPath(clip);
            painter.drawPixmap(avatarRect.adjusted(s * 3, s * 3, -s * 3, -s * 3).toRect(),
                               avatar);
            painter.restore();
        }
        painter.setBrush(Qt::NoBrush);
        painter.setPen(QPen(QColor(0xdc, 0xeb, 0xff), s * 2));
        painter.drawEllipse(avatarRect);

        QString name = system->fullName();
        if (name.isEmpty())
            name = system->userName();

        const QFont nameFont = menuFont(scaledInt(18, s), true);
        QFontMetrics nameMetrics(nameFont);
        const QRect nameRect(scaledInt(78, s), scaledInt(24, s),
                             width() - scaledInt(120, s), scaledInt(24, s));
        const QString elided = nameMetrics.elidedText(name, Qt::ElideRight, nameRect.width());
        painter.setFont(nameFont);
        painter.setPen(QColor(0x00, 0x1a, 0x4d, 160));
        painter.drawText(nameRect.translated(scaledInt(1, s), scaledInt(1, s)),
                         Qt::AlignLeft | Qt::AlignVCenter, elided);
        painter.setPen(Qt::white);
        painter.drawText(nameRect, Qt::AlignLeft | Qt::AlignVCenter, elided);


    }

private:
    AppController *m_controller = nullptr;
    qreal m_scale = 1.0;
};

/*!
 * Pie del menú: "Todos los programas" a la izquierda y el botón de apagado a
 * la derecha.
 */
class AllProgramsPanel final : public Flyout
{
public:
    AllProgramsPanel(AppController *controller, qreal scale, QWidget *parent = nullptr)
        : Flyout(tr("Todos los programas"), false, false, scale, parent)
        , m_controller(controller)
    {
        m_categoryBack = new QWidget(this);
        m_categoryBack->setStyleSheet(QStringLiteral(
            "background: rgba(12, 32, 70, 170); border: 1px solid rgba(138, 189, 233, 90);"
            " border-radius: 9px;"));

        m_categories = new RowList(this);
        m_categories->setObjectName(QStringLiteral("programCategories"));
        m_categories->setStyleSheet(m_categories->styleSheet() + QStringLiteral(
            "QScrollArea { background: rgba(12, 32, 70, 170);"
            " border: 1px solid rgba(138, 189, 233, 90); border-radius: 9px; }"));
        m_categories->setAutoFillBackground(false);
        m_categories->viewport()->setAutoFillBackground(false);
        m_apps = new RowList(this);
        m_apps->setObjectName(QStringLiteral("categoryApplications"));
        m_apps->setStyleSheet(m_apps->styleSheet() + QStringLiteral(
            "QScrollArea { background: rgba(8, 24, 56, 170);"
            " border: 1px solid rgba(138, 189, 233, 90); border-radius: 9px; }"));
        m_empty = new QLabel(tr("No hay aplicaciones en esta categoría."), this);
        m_empty->setAlignment(Qt::AlignCenter);
        m_empty->setStyleSheet(QStringLiteral("color: #d4e0f3; font-size: 10px;"));
        m_empty->hide();

        m_categories->activated = [this](int index) {
            if (index < 0 || index >= m_categoryNames.size())
                return;
            m_currentCategory = m_categoryNames.at(index);
            reloadApplications();
            m_apps->setFocus();
        };
        m_apps->activated = [this](int index) {
            if (index < 0 || index >= m_appList.size())
                return;
            const QVariantMap entry = m_appList.at(index).toMap();
            m_controller->launchDesktop(entry.value(QStringLiteral("desktopId")).toString());
        };
        m_apps->rightClicked = [this](int index, const QPoint &pos) {
            if (index < 0 || index >= m_appList.size())
                return;
            const QVariantMap entry = m_appList.at(index).toMap();
            showAppActions(this, m_controller, entry.value("desktopId").toString(), pos);
        };

        connect(controller->appModel(), &AppModel::appsChanged,
                this, &AllProgramsPanel::reload);

        reload();
    }

    void focusFirst()
    {
        m_categories->setFocus();
        m_categories->setCurrentIndex(qMax(0, m_categoryNames.indexOf(m_currentCategory)));
    }

    void reload()
    {
        m_categoryNames.clear();
        m_categoryLabels.clear();

        const QString previous = m_currentCategory;
        m_categories->clearRows();

        QStringList names{QStringLiteral("Todas")};
        QStringList labels{tr("Todas")};
        const QVariantList categories = m_controller->appModel()->categories();
        for (const QVariant &value : categories) {
            const QVariantMap category = value.toMap();
            names.append(category.value(QStringLiteral("name")).toString());
            labels.append(category.value(QStringLiteral("label")).toString());
        }

        if (!names.contains(previous))
            m_currentCategory = QStringLiteral("Todas");

        for (int index = 0; index < names.size(); ++index) {
            auto *row = new MenuRow(labels.at(index),
                                    QStringLiteral("qrc:/resources/icons/folder.svg"));
            row->setScale(scale());
            row->setIconSize(scaledInt(16, scale()));
            row->setFontSize(scaledInt(10, scale()));
            row->setLeftPadding(scaledInt(2, scale()));
            row->setNormalColor(MenuTheme::text());
            row->setFixedHeight(scaledInt(32, scale()));
            m_categories->addWidget(row);
        }
        m_categoryNames = names;
        m_categoryLabels = labels;

        const int current = m_categoryNames.indexOf(m_currentCategory);
        if (current >= 0)
            m_categories->setCurrentIndex(current);

        reloadApplications();
    }

    void reloadApplications()
    {
        m_apps->clearRows();
        m_appList = m_controller->appModel()->appsByCategory(m_currentCategory);
        for (const QVariant &value : m_appList) {
            const QVariantMap entry = value.toMap();
            auto *row = new MenuRow(entry.value(QStringLiteral("name")).toString(),
                                    m_controller->systemIntegration()->iconSource(
                                        entry.value(QStringLiteral("icon")).toString()));
            row->setScale(scale());
            row->setIconSize(scaledInt(22, scale()));
            row->setFontSize(scaledInt(10, scale()));
            row->setLeftPadding(scaledInt(2, scale()));
            row->setNormalColor(MenuTheme::text());
            QString secondary = entry.value(QStringLiteral("comment")).toString();
            if (secondary.isEmpty())
                secondary = entry.value(QStringLiteral("genericName")).toString();
            row->setSecondary(secondary);
            row->setFixedHeight(scaledInt(36, scale()));
            m_apps->addWidget(row);
        }
        if (!m_appList.isEmpty())
            m_apps->setCurrentIndex(0);
        m_empty->setVisible(m_appList.isEmpty());
        m_empty->raise();
    }

protected:
    void layoutContent() override
    {
        const int top = contentTop();
        const int h = contentHeight();
        const QRect categoryRect(scaledInt(8, scale()), top, scaledInt(123, scale()), h - 1);
        const QRect appsRect(scaledInt(137, scale()), top,
                             qMax(0, width() - scaledInt(158, scale())), h - 1);
        m_categoryBack->setGeometry(categoryRect);
        m_categories->setGeometry(categoryRect);
        m_apps->setGeometry(appsRect);
        m_empty->setGeometry(appsRect.adjusted(scaledInt(10, scale()), 0,
                                               -scaledInt(10, scale()), 0));
        m_categoryBack->lower();
        m_categories->raise();
    }

private:
    AppController *m_controller = nullptr;
    RowList *m_categories = nullptr;
    RowList *m_apps = nullptr;
    QWidget *m_categoryBack = nullptr;
    QLabel *m_empty = nullptr;
    QVariantList m_appList;
    QStringList m_categoryNames;
    QStringList m_categoryLabels;
    QString m_currentCategory = QStringLiteral("Todas");
};

/*!
 * Panel de búsqueda de aplicaciones y archivos.
 */
class SearchPanel final : public Flyout
{
public:
    SearchPanel(AppController *controller, qreal scale, QWidget *parent = nullptr)
        : Flyout(tr("Buscar"), true, true, scale, parent)
        , m_controller(controller)
    {
        m_field = new QLineEdit(this);
        m_field->setPlaceholderText(tr("Buscar programas, documentos y archivos…"));
        m_field->setClearButtonEnabled(true);

        m_appsButton = new QPushButton(tr("Programas"), this);
        m_appsButton->setCheckable(true);
        m_appsButton->setCursor(Qt::PointingHandCursor);
        m_filesButton = new QPushButton(tr("Archivos"), this);
        m_filesButton->setCheckable(true);
        m_filesButton->setCursor(Qt::PointingHandCursor);
        const QString checkedStyle = QStringLiteral(
            "QPushButton:checked { background: #086bc5; color: #f4f7ff;"
            " border: 1px solid #8abde9; }");
        m_appsButton->setStyleSheet(checkedStyle);
        m_filesButton->setStyleSheet(checkedStyle);

        m_modeLabel = new QLabel(tr("Aplicaciones instaladas"), this);
        m_modeLabel->setObjectName(QStringLiteral("panelMuted"));

        m_results = new RowList(this);
        m_results->setStyleSheet(m_results->styleSheet() + QStringLiteral(
            "QScrollArea { background: rgba(8, 24, 56, 170);"
            " border: 1px solid rgba(138, 189, 233, 90); border-radius: 9px; }"));

        m_empty = new QLabel(tr("Escriba al menos dos caracteres para buscar."), this);
        m_empty->setAlignment(Qt::AlignCenter);
        m_empty->setWordWrap(true);
        m_empty->setStyleSheet(QStringLiteral("color: #d4e0f3; font-size: 10px;"));

        m_hint = new QLabel(tr("Intro abre el primer resultado · Esc cierra"), this);
        m_hint->setObjectName(QStringLiteral("panelMuted"));

        m_results->activated = [this](int index) {
            if (m_mode == QLatin1String("apps")) {
                if (index >= 0 && index < m_appResults.size()) {
                    const QVariantMap entry = m_appResults.at(index).toMap();
                    m_controller->launchDesktop(
                        entry.value(QStringLiteral("desktopId")).toString());
                }
            } else if (index >= 0 && index < m_fileResults.size()) {
                const QVariantMap entry = m_fileResults.at(index).toMap();
                m_controller->openPath(entry.value(QStringLiteral("path")).toString());
            }
        };
        m_results->rightClicked = [this](int index, const QPoint &pos) {
            if (m_mode != QLatin1String("apps"))
                return;
            if (index >= 0 && index < m_appResults.size()) {
                const QVariantMap entry = m_appResults.at(index).toMap();
                showAppActions(this, m_controller, entry.value("desktopId").toString(), pos);
            }
        };

        connect(m_field, &QLineEdit::textChanged, this, [this] { queryChanged(); });
        connect(m_field, &QLineEdit::returnPressed, this, [this] {
            if (m_results->rowCount() > 0) {
                if (m_results->currentIndex() < 0)
                    m_results->setCurrentIndex(0);
                m_results->activateCurrent();
            }
        });
        connect(m_appsButton, &QPushButton::clicked, this, [this] {
            setMode(QStringLiteral("apps"));
            m_field->setFocus();
        });
        connect(m_filesButton, &QPushButton::clicked, this, [this] {
            setMode(QStringLiteral("files"));
            m_field->setFocus();
        });
        connect(controller->appModel(), &AppModel::appsChanged,
                this, &SearchPanel::refreshApps);
        connect(controller->fileSearchModel(), &FileSearchModel::resultsChanged,
                this, &SearchPanel::refreshFiles);
        connect(controller->fileSearchModel(), &FileSearchModel::searchingChanged,
                this, &SearchPanel::refreshFiles);

        updateMode();
    }

    void reset()
    {
        m_mode = QStringLiteral("apps");
        m_appResults.clear();
        m_fileResults.clear();
        m_field->clear();
        m_results->clearRows();
        m_controller->clearFileSearch();
        updateMode();
        updateEmptyState();
    }

    void focusSearch()
    {
        m_field->setFocus();
        m_field->selectAll();
    }

protected:
    void layoutContent() override
    {
        const qreal s = scale();
        m_field->setGeometry(scaledInt(10, s), scaledInt(38, s),
                             qMax(0, width() - scaledInt(24, s)), scaledInt(26, s));
        m_appsButton->setGeometry(scaledInt(10, s), scaledInt(70, s),
                                  scaledInt(96, s), scaledInt(25, s));
        m_filesButton->setGeometry(scaledInt(112, s), scaledInt(70, s),
                                   scaledInt(96, s), scaledInt(25, s));
        m_modeLabel->setGeometry(scaledInt(10, s), scaledInt(101, s),
                                 qMax(0, width() - scaledInt(24, s)), scaledInt(15, s));
        m_results->setGeometry(scaledInt(10, s), scaledInt(116, s),
                               qMax(0, width() - scaledInt(37, s)),
                               qMax(0, height() - scaledInt(168, s)));
        m_empty->setGeometry(scaledInt(20, s), scaledInt(140, s),
                             qMax(0, width() - scaledInt(60, s)), scaledInt(60, s));
        m_hint->setGeometry(scaledInt(10, s), height() - scaledInt(42, s),
                            qMax(0, width() - scaledInt(24, s)), scaledInt(15, s));
        m_empty->raise();
    }

private:
    void setMode(const QString &mode)
    {
        if (m_mode == mode)
            return;
        m_mode = mode;
        if (m_mode == QLatin1String("apps"))
            m_controller->clearFileSearch();
        else
            m_controller->searchFiles(m_field->text().trimmed());
        updateMode();
        queryChanged();
    }

    void updateMode()
    {
        const bool apps = m_mode == QLatin1String("apps");
        m_appsButton->setChecked(apps);
        m_filesButton->setChecked(!apps);
        m_modeLabel->setText(apps ? tr("Aplicaciones instaladas")
                                  : tr("Resultados en su carpeta personal"));
        m_hint->setText(tr("Intro abre el primer resultado · Esc cierra"));
        refreshResults();
    }

    void queryChanged()
    {
        const QString query = m_field->text().trimmed();
        if (m_mode == QLatin1String("apps")) {
            m_appResults = query.length() >= 2
                ? m_controller->appModel()->search(query, 40)
                : QVariantList{};
            m_controller->clearFileSearch();
            populateResults();
        } else if (query.length() >= 2) {
            m_controller->searchFiles(query);
        } else {
            m_fileResults.clear();
            m_results->clearRows();
        }
        updateEmptyState();
    }

    void refreshApps()
    {
        if (m_mode != QLatin1String("apps"))
            return;
        queryChanged();
    }

    void refreshFiles()
    {
        if (m_mode != QLatin1String("files"))
            return;
        m_fileResults = m_controller->fileSearchModel()->results();
        populateResults();
        updateEmptyState();
    }

    void refreshResults()
    {
        if (m_mode == QLatin1String("apps"))
            populateResults();
        else
            refreshFiles();
    }

    void populateResults()
    {
        m_results->clearRows();
        const QVariantList items = m_mode == QLatin1String("apps") ? m_appResults : m_fileResults;
        for (const QVariant &value : items) {
            const QVariantMap entry = value.toMap();
            QString icon;
            QString secondary;
            if (m_mode == QLatin1String("apps")) {
                icon = m_controller->systemIntegration()->iconSource(
                    entry.value(QStringLiteral("icon")).toString());
                secondary = entry.value(QStringLiteral("comment")).toString();
                if (secondary.isEmpty())
                    secondary = entry.value(QStringLiteral("genericName")).toString();
            } else {
                const bool isDir = entry.value(QStringLiteral("isDir")).toBool();
                icon = m_controller->systemIntegration()->iconSource(
                    isDir ? QStringLiteral("folder")
                          : entry.value(QStringLiteral("icon")).toString());
                secondary = entry.value(QStringLiteral("path")).toString();
            }
            auto *row = new MenuRow(entry.value(QStringLiteral("name")).toString(), icon);
            row->setScale(scale());
            row->setIconSize(scaledInt(22, scale()));
            row->setFontSize(scaledInt(10, scale()));
            row->setLeftPadding(scaledInt(2, scale()));
            row->setNormalColor(MenuTheme::text());
            row->setSecondary(secondary);
            row->setFixedHeight(scaledInt(35, scale()));
            m_results->addWidget(row);
        }
        if (!items.isEmpty())
            m_results->setCurrentIndex(0);
        m_empty->raise();
    }

    void updateEmptyState()
    {
        const bool empty = m_results->rowCount() == 0;
        m_empty->setVisible(empty);
        if (!empty)
            return;
        if (m_field->text().trimmed().length() < 2) {
            m_empty->setText(tr("Escriba al menos dos caracteres para buscar."));
        } else if (m_mode == QLatin1String("files")
                   && m_controller->fileSearchModel()->searching()) {
            m_empty->setText(tr("Buscando…"));
        } else {
            m_empty->setText(tr("No se encontraron resultados."));
        }
    }

    AppController *m_controller = nullptr;
    QLineEdit *m_field = nullptr;
    QPushButton *m_appsButton = nullptr;
    QPushButton *m_filesButton = nullptr;
    QLabel *m_modeLabel = nullptr;
    QLabel *m_hint = nullptr;
    QLabel *m_empty = nullptr;
    RowList *m_results = nullptr;
    QString m_mode = QStringLiteral("apps");
    QVariantList m_appResults;
    QVariantList m_fileResults;
};

/*!
 * Menú de apagado con las acciones de systemd-logind.
 */
class PowerMenu final : public Flyout
{
public:
    PowerMenu(AppController *controller, qreal scale, QWidget *parent = nullptr)
        : Flyout(tr("Apagar equipo"), false, false, scale, parent)
        , m_controller(controller)
    {
        m_list = new RowList(this);
        m_list->setStyleSheet(m_list->styleSheet() + QStringLiteral(
            "QScrollArea { background: rgba(8, 24, 56, 170);"
            " border: 1px solid rgba(138, 189, 233, 90); border-radius: 9px; }"));

        m_hint = new QLabel(
            tr("Las acciones usan logind y pueden pedir confirmación."), this);
        m_hint->setObjectName(QStringLiteral("panelMuted"));

        m_list->activated = [this](int index) {
            switch (index) {
            case 0:
                m_controller->powerManager()->powerOff();
                break;
            case 1:
                m_controller->powerManager()->reboot();
                break;
            case 2:
                m_controller->powerManager()->suspend();
                break;
            case 3:
                m_controller->powerManager()->logout();
                break;
            case 4:
                m_controller->powerManager()->lock();
                break;
            default:
                return;
            }
            if (closedRequested)
                closedRequested();
            m_controller->hideMenu();
        };

        connect(controller->powerManager(), &PowerManager::capabilitiesChanged,
                this, &PowerMenu::refreshEnabled);
        refreshEnabled();
    }

    void focusFirst()
    {
        m_list->setFocus();
        m_list->setCurrentIndex(0);
    }

protected:
    void layoutContent() override
    {
        const qreal s = scale();
        m_list->setGeometry(scaledInt(4, s), contentTop(),
                            qMax(0, width() - scaledInt(12, s)),
                            qMax(0, height() - contentTop() - scaledInt(24, s)));
        m_hint->setGeometry(scaledInt(8, s), height() - scaledInt(22, s),
                            qMax(0, width() - scaledInt(24, s)), scaledInt(14, s));
    }

private:
    void refreshEnabled()
    {
        PowerManager *power = m_controller->powerManager();
        const QVector<bool> enabled = {power->canPowerOff(), power->canReboot(),
                                       power->canSuspend(), power->canLogout(), power->canLock()};
        // Las filas se recrean al cambiar las capacidades para reflejar el
        // estado habilitado sin conservar punteros frágiles.
        const int current = m_list->currentIndex();
        m_list->clearRows();
        struct Action {
            QString label;
            QStringList icons;
            QString fallback;
        };
        const QVector<Action> actions = {
            {tr("Apagar equipo"),
             {QStringLiteral("system-shutdown"), QStringLiteral("application-exit")},
             QStringLiteral("qrc:/resources/icons/shutdown.svg")},
            {tr("Reiniciar el equipo"),
             {QStringLiteral("system-reboot"), QStringLiteral("view-refresh")},
             QStringLiteral("qrc:/resources/icons/restart.svg")},
            {tr("Suspender el equipo"),
             {QStringLiteral("system-suspend"), QStringLiteral("media-playback-pause")},
             QStringLiteral("qrc:/resources/icons/suspend.svg")},
            {tr("Cerrar sesión"),
             {QStringLiteral("system-log-out"), QStringLiteral("application-exit")},
             QStringLiteral("qrc:/resources/icons/logout.svg")},
        };
        auto availableActions = actions;
        availableActions.append({tr("Bloquear"), {QStringLiteral("system-lock-screen")}, {}});
        for (int index = 0; index < availableActions.size(); ++index) {
            const Action &action = availableActions.at(index);
            auto *row = new MenuRow(
                action.label,
                m_controller->systemIntegration()->themedIcon(action.icons, action.fallback));
            row->setScale(scale());
            row->setIconSize(scaledInt(24, scale()));
            row->setFontSize(scaledInt(11, scale()));
            row->setLeftPadding(scaledInt(6, scale()));
            row->setNormalColor(MenuTheme::text());
            row->setFixedHeight(scaledInt(40, scale()));
            row->setRowEnabled(index < enabled.size() && enabled.at(index));
            m_list->addWidget(row);
        }
        if (current >= 0)
            m_list->setCurrentIndex(current);
    }

    AppController *m_controller = nullptr;
    RowList *m_list = nullptr;
    QLabel *m_hint = nullptr;
};

/*!
 * Diálogo "Ejecutar" con historial de comandos recientes.
 */
class RunDialog final : public Flyout
{
public:
    RunDialog(AppController *controller, qreal scale, QWidget *parent = nullptr)
        : Flyout(tr("Ejecutar"), true, false, scale, parent)
        , m_controller(controller)
    {
        m_description = new QLabel(
            tr("Escriba el nombre de un programa, una carpeta o un documento y el sistema lo abrirá por usted."),
            this);
        m_description->setWordWrap(true);
        m_description->setStyleSheet(QStringLiteral("color: #d4e0f3; font-size: 10px;"));

        m_openLabel = new QLabel(tr("Abrir:"), this);
        m_openLabel->setStyleSheet(QStringLiteral("color: #f4f7ff; font-size: 10px;"));

        m_field = new QLineEdit(this);
        m_field->setPlaceholderText(tr("firefox, dolphin, ~/Documentos…"));

        m_terminal = new QCheckBox(tr("Ejecutar en una terminal"), this);

        m_recentLabel = new QLabel(tr("Comandos recientes"), this);
        m_recentLabel->setObjectName(QStringLiteral("panelMuted"));

        m_recent = new RowList(this);
        m_recent->setStyleSheet(m_recent->styleSheet() + QStringLiteral(
            "QScrollArea { background: rgba(8, 24, 56, 170);"
            " border: 1px solid rgba(138, 189, 233, 90); border-radius: 9px; }"));
        m_recentEmpty = new QLabel(tr("Todavía no hay comandos ejecutados."), this);
        m_recentEmpty->setObjectName(QStringLiteral("panelMuted"));

        m_cancel = new QPushButton(tr("Cancelar"), this);
        m_accept = new QPushButton(tr("Aceptar"), this);
        m_accept->setDefault(true);

        connect(m_field, &QLineEdit::returnPressed, this, &RunDialog::accept);
        connect(m_cancel, &QPushButton::clicked, this, [this] {
            if (closedRequested)
                closedRequested();
        });
        connect(m_accept, &QPushButton::clicked, this, &RunDialog::accept);
        connect(controller->systemIntegration(), &SystemIntegration::recentCommandsChanged,
                this, &RunDialog::refreshRecent);

        m_recent->activated = [this](int index) {
            if (index < 0 || index >= m_recentCommands.size())
                return;
            m_field->setText(m_recentCommands.at(index));
            m_field->setFocus();
        };

        refreshRecent();
    }

    void focusFirst() { m_field->setFocus(); m_field->selectAll(); }

protected:
    void layoutContent() override
    {
        const qreal s = scale();
        m_description->setGeometry(scaledInt(56, s), scaledInt(40, s),
                                   qMax(0, width() - scaledInt(72, s)), scaledInt(36, s));
        m_openLabel->setGeometry(scaledInt(14, s), scaledInt(82, s),
                                 scaledInt(38, s), scaledInt(18, s));
        m_field->setGeometry(scaledInt(56, s), scaledInt(78, s),
                             qMax(0, width() - scaledInt(72, s)), scaledInt(26, s));
        m_terminal->setGeometry(scaledInt(56, s), scaledInt(108, s),
                                scaledInt(220, s), scaledInt(20, s));
        m_recentLabel->setGeometry(scaledInt(14, s), scaledInt(136, s),
                                   scaledInt(120, s), scaledInt(15, s));
        m_recent->setGeometry(scaledInt(14, s), scaledInt(152, s),
                              qMax(0, width() - scaledInt(30, s)), scaledInt(52, s));
        m_recentEmpty->setGeometry(scaledInt(14, s), scaledInt(152, s),
                                   qMax(0, width() - scaledInt(30, s)), scaledInt(15, s));
        const int buttonH = scaledInt(25, s);
        const int buttonW = scaledInt(88, s);
        m_accept->setGeometry(width() - scaledInt(14, s) - buttonW,
                              height() - scaledInt(14, s) - buttonH,
                              buttonW, buttonH);
        m_cancel->setGeometry(m_accept->x() - scaledInt(8, s) - buttonW,
                              m_accept->y(), buttonW, buttonH);
    }

private:
    void accept()
    {
        const QString command = m_field->text().trimmed();
        if (command.isEmpty())
            return;
        if (m_controller->launchCommand(command, m_terminal->isChecked())) {
            if (closedRequested)
                closedRequested();
        }
    }

    void refreshRecent()
    {
        m_recentCommands = m_controller->systemIntegration()->recentCommands();
        m_recent->clearRows();
        for (const QString &command : m_recentCommands) {
            auto *row = new MenuRow(command);
            row->setScale(scale());
            row->setIconVisible(false);
            row->setFontSize(scaledInt(9, scale()));
            row->setLeftPadding(scaledInt(2, scale()));
            row->setNormalColor(MenuTheme::muted());
            row->setFixedHeight(scaledInt(16, scale()));
            m_recent->addWidget(row);
        }
        m_recentEmpty->setVisible(m_recentCommands.isEmpty());
        m_recentEmpty->raise();
    }

    AppController *m_controller = nullptr;
    QLabel *m_description = nullptr;
    QLabel *m_openLabel = nullptr;
    QLineEdit *m_field = nullptr;
    QCheckBox *m_terminal = nullptr;
    QLabel *m_recentLabel = nullptr;
    RowList *m_recent = nullptr;
    QLabel *m_recentEmpty = nullptr;
    QPushButton *m_cancel = nullptr;
    QPushButton *m_accept = nullptr;
    QStringList m_recentCommands;
};

/*!
 * Diálogo de mensajes de error del menú.
 */
class MessageDialog final : public Flyout
{
public:
    explicit MessageDialog(qreal scale, QWidget *parent = nullptr)
        : Flyout(tr("GravityMenu"), true, false, scale, parent)
    {
        m_label = new QLabel(this);
        m_label->setWordWrap(true);
        m_label->setAlignment(Qt::AlignTop | Qt::AlignLeft);
        m_label->setStyleSheet(QStringLiteral("color: #f4f7ff; font-size: 10px;"));

        m_ok = new QPushButton(tr("Aceptar"), this);
        m_ok->setDefault(true);
        connect(m_ok, &QPushButton::clicked, this, [this] {
            if (closedRequested)
                closedRequested();
        });
    }

    void setMessage(const QString &text)
    {
        m_label->setText(text);
    }

    void focusDefault() { m_ok->setFocus(); }

protected:
    void layoutContent() override
    {
        const qreal s = scale();
        m_label->setGeometry(scaledInt(66, s), scaledInt(40, s),
                             qMax(0, width() - scaledInt(84, s)), scaledInt(80, s));
        m_ok->setGeometry(width() - scaledInt(16, s) - scaledInt(88, s),
                          height() - scaledInt(15, s) - scaledInt(25, s),
                          scaledInt(88, s), scaledInt(25, s));
    }

private:
    QLabel *m_label = nullptr;
    QPushButton *m_ok = nullptr;
};

} // namespace

/*!
 * Tarjeta del menú: fondo glass, cabecera, columnas, pie y paneles.
 */
class MenuCard final : public QWidget
{
public:
    MenuCard(MenuWindow *owner, AppController *controller, qreal scale,
             QWidget *parent = nullptr)
        : QWidget(parent)
        , m_owner(owner)
        , m_controller(controller)
        , m_scale(scale)
    {
        setFocusPolicy(Qt::StrongFocus);

        m_header = new MenuHeader(controller, m_scale, this);
        m_separator = new QFrame(this);
        m_separator->setFrameShape(QFrame::NoFrame);
        m_separator->setStyleSheet(QStringLiteral("background: rgba(49, 93, 152, 200);"));

        m_leftList = new RowList(this);
        m_rightList = new RowList(this);

        m_searchButton = new QPushButton(Stellar::Ui::icon(":/gravity-classic/search"), tr("  Buscar aplicaciones…"), this);
        m_searchButton->setIconSize(QSize(24,24));
        m_searchButton->setStyleSheet("QPushButton { text-align:left; padding-left:14px; color:white; background:rgba(142,174,212,110); border:1px solid #607fa2; border-radius:18px; font-size:16px; }");
        connect(m_searchButton, &QPushButton::clicked, this, &MenuCard::openSearch);
        const auto action = [this](QString label, QString icon) {
            auto *button = new QPushButton(this);
            button->setAccessibleName(label);
            button->setToolTip(label);
            button->setIcon(Stellar::Ui::icon(":/gravity-classic/" + icon));
            button->setIconSize(QSize(24,24));
            button->setFlat(true);
            button->setStyleSheet("QPushButton {background:transparent;border:none;} QPushButton:hover {background:#214e83;}");
            m_actions.append(button);
            return button;
        };
        connect(action(tr("Energía"), "system-shutdown"), &QPushButton::clicked, this, &MenuCard::openPower);
        auto *lock = action(tr("Bloquear"), "system-lock-screen");
        lock->setEnabled(controller->powerManager()->canLock());
        connect(lock, &QPushButton::clicked, controller->powerManager(), &PowerManager::lock);
        auto *logout = action(tr("Cerrar sesión"), "system-log-out");
        logout->setEnabled(controller->powerManager()->canLogout());
        connect(logout, &QPushButton::clicked, controller->powerManager(), &PowerManager::logout);
        m_workspaces = new WorkspaceModel(this);
        for (int i = 0; i < 4; ++i) {
            auto *button = new QPushButton(QString::number(i + 1), this);
            button->setObjectName(QStringLiteral("workspaceButton%1").arg(i + 1));
            button->setAccessibleName(tr("Escritorio %1").arg(i + 1));
            button->setCursor(Qt::PointingHandCursor);
            button->setStyleSheet(QStringLiteral(
                "QPushButton { color: #f4f7ff; font-size: 17px; border-radius: 7px;"
                " border: 1px solid #547ba8; background: #0a1e40; }"
                "QPushButton:hover { border-color: #00c5e6; }"
                "QPushButton[workspaceActive=\"true\"] {"
                " background: qlineargradient(x1:0,y1:0,x2:0,y2:1,"
                " stop:0 #17c9ff, stop:1 #164b8b); border-color: #8abde9; }"));
            button->hide();
            connect(button, &QPushButton::clicked, this, [this, i] {
                m_workspaces->activate(i);
            });
            m_workspaceButtons.append(button);
        }
        connect(m_workspaces, &WorkspaceModel::changed, this, &MenuCard::refreshWorkspaces);
        refreshWorkspaces();
        m_frameOverlay = new FrameOverlay(m_scale, this);
        m_frameOverlay->show();

        m_programs = new AllProgramsPanel(controller, m_scale, this);
        m_programs->setObjectName(QStringLiteral("allProgramsPanel"));
        m_search = new SearchPanel(controller, m_scale, this);
        m_power = new PowerMenu(controller, m_scale, this);
        m_dim = new DimWidget(this);
        m_run = new RunDialog(controller, m_scale, this);
        m_message = new MessageDialog(m_scale, this);

        m_programs->closedRequested = [this] { closeOverlay(); };
        m_search->closedRequested = [this] { closeOverlay(); };
        m_search->backRequested = [this] { closeOverlay(); };
        m_power->closedRequested = [this] { closeOverlay(); };
        m_run->closedRequested = [this] { closeOverlay(); };
        m_message->closedRequested = [this] { closeOverlay(); };
        m_dim->clicked = [this] { closeOverlay(); };

        m_leftList->activated = [this](int index) { selectCategory(index); };
        m_rightList->activated = [this](int index) {
            if (m_category == 0) activateFavorite(index);
            else if (m_category == 7 && index == 0) openRun();
            else m_controller->launchDesktop(m_entries.at(index).toMap().value("desktopId").toString());
        };
        m_rightList->rightClicked = [this](int index, const QPoint &pos) {
            const QString id = m_entries.value(index).toMap().value("desktopId").toString();
            if (!id.isEmpty()) showAppActions(this, m_controller, id, pos);
            else showMenuActions(pos);
        };
        connect(controller->systemIntegration(), &SystemIntegration::favoritesChanged, this, [this] { selectCategory(m_category); });
        connect(controller->appModel(), &AppModel::appsChanged, this, [this] { selectCategory(m_category); });
        const QStringList labels{tr("Favoritos"), tr("Aplicaciones"), tr("Accesorios"), tr("Multimedia"), tr("Internet"), tr("Oficina"), tr("Sistema"), tr("Configuración")};
        const QStringList icons{"favorites","applications-all","applications-accessories","folder-videos","web-browser","applications-office","applications-system","preferences-system"};
        for (int i = 0; i < labels.size(); ++i) {
            auto *row = makeRow(labels[i], ":/gravity-classic/" + icons[i], 31, 43);
            row->setArrowVisible(i < 4 || i == 7);
            m_leftList->addWidget(row);
        }
        selectCategory(0);
        closeOverlay();
    }

    void open()
    {
        closeOverlay();
        selectCategory(0);
        setFocus(Qt::OtherFocusReason);
        if (m_leftList->rowCount() > 0) {
            m_leftList->setCurrentIndex(0);
            m_leftList->setFocus(Qt::OtherFocusReason);
        }
    }

    bool hasOverlay() const { return m_overlay != OverlayNone; }

    void togglePrograms()
    {
        if (m_overlay == OverlayPrograms) {
            closeOverlay();
            return;
        }
        showOverlay(OverlayPrograms);
    }

    void openSearch()
    {
        if (m_overlay == OverlaySearch) {
            closeOverlay();
            return;
        }
        showOverlay(OverlaySearch);
    }

    void openPower()
    {
        if (m_overlay == OverlayPower) {
            closeOverlay();
            return;
        }
        showOverlay(OverlayPower);
    }

    void openRun()
    {
        if (m_overlay == OverlayRun) {
            closeOverlay();
            return;
        }
        showOverlay(OverlayRun);
    }

    void presentMessage(const QString &text)
    {
        m_message->setMessage(text);
        showOverlay(OverlayMessage);
        m_message->focusDefault();
    }

    void closeOverlay()
    {
        m_overlay = OverlayNone;
        m_programs->hide();
        m_search->hide();
        m_power->hide();
        m_run->hide();
        m_message->hide();
        m_dim->hide();
        if (m_frameOverlay)
            m_frameOverlay->raise();
    }

protected:
    void contextMenuEvent(QContextMenuEvent *event) override
    {
        showMenuActions(event->globalPos());
        event->accept();
    }

    void paintEvent(QPaintEvent *) override
    {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);

        const qreal s = m_scale;
        const QRectF body(0, 0, width() - s * 4, height() - s * 5);

        painter.setPen(Qt::NoPen);
        painter.setBrush(QColor(0, 0, 0, 77));
        painter.drawRoundedRect(body.translated(s * 2, s * 4).adjusted(0, 0, 0, -s * 2),
                                s * 10, s * 10);

        painter.setBrush(MenuTheme::body());
        painter.drawRoundedRect(body, s * 18, s * 18);

        painter.setPen(QPen(QColor(0x8f, 0xc0, 0xf5, 204), 1));
        painter.drawLine(QPointF(body.left() + s * 3, body.top() + s),
                         QPointF(body.right() - s * 3, body.top() + s));
    }

    void resizeEvent(QResizeEvent *event) override
    {
        QWidget::resizeEvent(event);
        layoutAll();
    }

    void mousePressEvent(QMouseEvent *event) override
    {
        if (hasOverlay()) {
            closeOverlay();
            event->accept();
            return;
        }
        QWidget::mousePressEvent(event);
    }

private:
    enum Overlay {
        OverlayNone,
        OverlayPrograms,
        OverlaySearch,
        OverlayPower,
        OverlayRun,
        OverlayMessage,
    };

    void showMenuActions(const QPoint &pos)
    {
        auto *menu = new QMenu(this);
        menu->setAttribute(Qt::WA_DeleteOnClose);
        menu->setStyleSheet(Stellar::Ui::contextMenuStyleSheet());
        menu->addAction(tr("Buscar…"), this, &MenuCard::openSearch);
        menu->addAction(tr("Ejecutar…"), this, &MenuCard::openRun);
        menu->addAction(tr("Configuración"), m_controller, &AppController::launchSettings);
        menu->popup(pos);
    }

    void refreshWorkspaces()
    {
        const bool available = m_workspaces->available();
        const QStringList names = m_workspaces->names();
        for (int i = 0; i < m_workspaceButtons.size(); ++i) {
            auto *button = m_workspaceButtons.at(i);
            const bool exists = available && i < m_workspaces->count();
            button->setVisible(exists);
            button->setEnabled(exists && m_workspaces->canActivate());
            button->setToolTip(i < names.size() && !names.at(i).isEmpty()
                                   ? names.at(i) : tr("Escritorio %1").arg(i + 1));
            button->setProperty("workspaceActive", exists && i == m_workspaces->currentIndex());
            button->style()->unpolish(button);
            button->style()->polish(button);
        }
    }

    void layoutAll()
    {
        const qreal s = m_scale;
        const int bodyW = width() - scaledInt(4, s);
        const int bodyH = height() - scaledInt(5, s);
        const int headerH = scaledInt(66, s);
        const int footerH = scaledInt(98, s);
        const int footerY = bodyH - footerH;
        const int leftW = qRound(bodyW * 234.0 / 540.0);
        const int rightW = bodyW - leftW;

        m_header->setGeometry(0, 0, bodyW, headerH);
        m_separator->setGeometry(leftW - 1, headerH, 1, qMax(0, footerY - headerH));
        m_leftList->setGeometry(scaledInt(8,s), headerH+scaledInt(13,s), leftW-scaledInt(20,s), footerY-headerH-scaledInt(13,s));
        m_rightList->setGeometry(leftW+scaledInt(20,s), headerH+scaledInt(6,s), rightW-scaledInt(26,s), footerY-headerH-scaledInt(6,s));
        m_searchButton->setGeometry(scaledInt(14,s),footerY+scaledInt(8,s),bodyW-scaledInt(28,s),scaledInt(39,s));
        for (int i=0; i<m_actions.size(); ++i)
            m_actions[i]->setGeometry(bodyW-scaledInt(165-53*i,s),bodyH-scaledInt(43,s),scaledInt(45,s),scaledInt(36,s));
        for (int i = 0; i < m_workspaceButtons.size(); ++i)
            m_workspaceButtons[i]->setGeometry(scaledInt(14+40*i,s),
                                                bodyH-scaledInt(43,s),
                                                scaledInt(36,s), scaledInt(36,s));
        m_frameOverlay->setGeometry(rect());

        m_programs->setGeometry(0, headerH, bodyW, qMax(0, footerY - headerH));
        m_search->setGeometry(scaledInt(7, s), headerH,
                              qMax(0, bodyW - scaledInt(15, s)),
                              qMax(0, footerY - headerH));
        m_power->setGeometry(qMax(0, bodyW - scaledInt(247, s)),
                             qMax(0, footerY - scaledInt(201, s)),
                             scaledInt(240, s), scaledInt(196, s));
        m_run->setGeometry(qMax(0, (bodyW - scaledInt(384, s)) / 2),
                           qMax(0, (bodyH - scaledInt(248, s)) / 2),
                           scaledInt(384, s), scaledInt(248, s));
        m_message->setGeometry(qMax(0, (bodyW - scaledInt(370, s)) / 2),
                               qMax(0, (bodyH - scaledInt(186, s)) / 2),
                               scaledInt(370, s), scaledInt(186, s));
        m_dim->setGeometry(0, 0, bodyW, bodyH);

    }

    MenuRow *makeRow(const QString &label, const QString &icon, int iconSize, int height) {
        auto *row = new MenuRow(label, icon);
        row->setScale(m_scale);
        row->setFontSize(scaledInt(16,m_scale));
        row->setIconSize(scaledInt(iconSize,m_scale));
        row->setLeftPadding(scaledInt(4,m_scale));
        row->setFixedHeight(scaledInt(height,m_scale));
        return row;
    }

    void selectCategory(int index) {
        m_category = index;
        m_rightList->clearRows();
        const QStringList filters{"", "Todas", "Utilidades", "Multimedia", "Internet", "Oficina", "Sistema", "Settings"};
        if (index == 0) m_entries = m_controller->systemIntegration()->favorites();
        else if (index == 7) {
            m_entries = m_controller->appModel()->appsWithCategory(filters[index]);
            m_entries.prepend(QVariantMap{{"name",tr("Ejecutar…")},{"icon","system-run"}});
        } else m_entries = m_controller->appModel()->appsByCategory(filters[index]);
        for (const QVariant &value : m_entries) {
            const QVariantMap entry = value.toMap();
            QString name = entry.value("name").toString();
            QString icon = m_controller->systemIntegration()->iconSource(entry.value("icon").toString());
            if (index == 0) {
                for (const auto &role : classicAppRoles) {
                    if (role.desktopIds.contains(entry.value("desktopId").toString())) {
                        name = role.label;
                        icon = role.icon;
                        break;
                    }
                }
            }
            m_rightList->addWidget(makeRow(name, icon, 36, 47));
        }
        m_leftList->setCurrentIndex(index);
    }

    void activateFavorite(int index)
    {
        const QVariantList favorites = m_controller->systemIntegration()->favorites();
        if (index < 0 || index >= favorites.size())
            return;
        const QVariantMap favorite = favorites.at(index).toMap();
        const QString desktopId = favorite.value(QStringLiteral("desktopId")).toString();
        if (!desktopId.isEmpty()) {
            m_controller->launchDesktop(desktopId);
            return;
        }
        const QString action = favorite.value(QStringLiteral("action")).toString();
        if (action == QLatin1String("browser"))
            m_controller->launchBrowser();
        else if (action == QLatin1String("terminal"))
            m_controller->launchTerminal();
        else if (action == QLatin1String("windowmanager"))
            m_controller->launchWindowManager();
    }

    void showOverlay(Overlay overlay)
    {
        closeOverlay();
        m_overlay = overlay;
        switch (overlay) {
        case OverlayPrograms:
            m_programs->show();
            m_programs->raise();
            m_programs->focusFirst();
            break;
        case OverlaySearch:
            m_search->show();
            m_search->raise();
            m_search->reset();
            m_search->focusSearch();
            break;
        case OverlayPower:
            m_power->show();
            m_power->raise();
            m_power->focusFirst();
            break;
        case OverlayRun:
            m_dim->show();
            m_dim->raise();
            m_run->show();
            m_run->raise();
            m_run->focusFirst();
            break;
        case OverlayMessage:
            m_dim->show();
            m_dim->raise();
            m_message->show();
            m_message->raise();
            break;
        case OverlayNone:
            break;
        }
    }

    MenuWindow *m_owner = nullptr;
    AppController *m_controller = nullptr;
    qreal m_scale = 1.0;

    MenuHeader *m_header = nullptr;
    QFrame *m_separator = nullptr;
    RowList *m_leftList = nullptr;
    RowList *m_rightList = nullptr;
    QPushButton *m_searchButton = nullptr;
    QVector<QPushButton *> m_actions;
    WorkspaceModel *m_workspaces = nullptr;
    QVector<QPushButton *> m_workspaceButtons;
    QWidget *m_frameOverlay = nullptr;
    AllProgramsPanel *m_programs = nullptr;
    SearchPanel *m_search = nullptr;
    PowerMenu *m_power = nullptr;
    DimWidget *m_dim = nullptr;
    RunDialog *m_run = nullptr;
    MessageDialog *m_message = nullptr;

    int m_category = 0;
    QVariantList m_entries;
    Overlay m_overlay = OverlayNone;
};

// ===========================================================================
// MenuWindow
// ===========================================================================

MenuWindow::MenuWindow(AppController *controller, QScreen *screen, QWidget *parent)
    : QWidget(parent)
    , m_controller(controller)
    , m_screen(screen)
{
    setWindowFlags(Qt::FramelessWindowHint | Qt::Tool | Qt::NoDropShadowWindowHint
                   | Qt::WindowStaysOnTopHint);
    setAttribute(Qt::WA_TranslucentBackground);
    setAttribute(Qt::WA_NoSystemBackground);
    setWindowTitle(QStringLiteral("GravityMenu"));
    setFocusPolicy(Qt::StrongFocus);
    setStyleSheet(Stellar::Ui::menuStyleSheet());

    m_layerShell = m_controller->config().layerShellActive;
    m_card = new MenuCard(this, m_controller, m_controller->config().scale, this);

    syncPanelMetrics();
    if (m_screen)
        setScreen(m_screen);
    applySurface();
}

QSize MenuWindow::menuSize() const
{
    const MenuConfig &config = m_controller->config();
    const qreal scale = config.scale > 0.0 ? config.scale : 1.0;
    return QSize(qRound(544 * scale), qRound(542 * scale));
}

QRect MenuWindow::cardGeometry() const
{
    const QSize size = menuSize();
    if (!m_layerShell)
        return QRect(QPoint(0, 0), size);

    const MenuConfig &config = m_controller->config();
    const qreal scale = config.scale > 0.0 ? config.scale : 1.0;
    // La tarjeta dibuja su cuerpo hasta 5*scale px antes del borde inferior del
    // widget: esa franja es sombra y no debe contarse como separación. El hueco
    // visible con el panel es siempre pequeño (2 px).
    const int bodyBottomInset = qRound(5.0 * scale);
    const int gap = config.marginBottom + 2;

    const int x = config.marginLeft;
    int y = 0;
    if (m_panelEdge == QLatin1String("top")) {
        // Panel arriba: el menú cuelga justo debajo.
        y = m_panelHeight + gap;
    } else {
        // Panel abajo: el menú se apoya justo encima.
        y = height() - size.height() - m_panelHeight - gap + bodyBottomInset;
    }
    return QRect(x, qMax(0, y), size.width(), size.height());
}

void MenuWindow::syncPanelMetrics()
{
    // El menú es un demonio residente, así que las métricas del panel se
    // releen al abrir: cambiar la altura, la posición o el borde a borde en el
    // Centro de Configuración debe notarse sin reiniciar el menú.
    const MenuConfig &config = m_controller->config();
    QSettings settings = GravityClassic::settings();
    settings.sync();
    const bool stellar = settings.value(QStringLiteral("colorScheme")).toString() == QLatin1String("stellar");
    if (qApp->property("gravityStellarTheme").toBool() != stellar) {
        qApp->setProperty("gravityStellarTheme", stellar);
        for (QWidget *widget : findChildren<QWidget *>())
            widget->update();
    }
    m_panelFlush = settings.value(QStringLiteral("panelFullWidth"), true).toBool()
        || settings.value(QStringLiteral("panelSquareEnds"), false).toBool();

    QString position = settings
        .value(QStringLiteral("panelPosition"), QStringLiteral("bottom")).toString();
    if (config.edgeFromCli)
        position = config.edge;
    m_panelEdge = position == QLatin1String("top") ? QStringLiteral("top")
                                                   : QStringLiteral("bottom");

    const int rawHeight = config.panelHeightFromCli
        ? config.panelHeightRaw
        : settings.value(QStringLiteral("panelHeight"), 62).toInt();
    // Con el panel separado del borde, el compositor lo desplaza PanelMargin
    // px; el menú debe descontarlo para quedar pegado a su borde real.
    m_panelHeight = qBound(0, rawHeight, 400) + (m_panelFlush ? 0 : Stellar::PanelMargin);
}

void MenuWindow::applySurface()
{
    if (m_screen)
        setScreen(m_screen);

    if (m_layerShell) {
        if (m_screen)
            resize(m_screen->geometry().size());
        winId();
        if (QWindow *handle = windowHandle()) {
            if (m_screen)
                handle->setScreen(m_screen);
            Stellar::applyLayerSurface(handle, Stellar::SurfaceRole::Menu, m_screen);
        }
    } else {
        resize(menuSize());
    }
    refreshCardGeometry();
}

void MenuWindow::refreshCardGeometry()
{
    if (!m_card)
        return;
    m_card->setGeometry(cardGeometry());
    m_card->raise();
}

void MenuWindow::openMenu()
{
    if (m_open)
        return;
    m_open = true;
    m_controller->systemIntegration()->reloadPreferences();
    syncPanelMetrics();
    refreshCardGeometry();
    show();
    raise();
    activateWindow();
    if (m_card) {
        m_card->open();
        m_card->raise();
    }
    setFocus(Qt::OtherFocusReason);
}

void MenuWindow::closeMenu()
{
    if (!m_open)
        return;
    m_open = false;
    if (m_card)
        m_card->closeOverlay();
    hide();
}

void MenuWindow::presentMessage(const QString &text)
{
    if (!m_open) {
        m_controller->showMenu();
        QTimer::singleShot(180, this, [this, text] {
            if (!m_open)
                return;
            showMessage(text);
        });
        return;
    }
    showMessage(text);
}

void MenuWindow::togglePrograms()
{
    if (m_card)
        m_card->togglePrograms();
}

void MenuWindow::openPrograms()
{
    if (m_card)
        m_card->togglePrograms();
}

void MenuWindow::openSearch()
{
    if (m_card)
        m_card->openSearch();
}

void MenuWindow::openPower()
{
    if (m_card)
        m_card->openPower();
}

void MenuWindow::openRun()
{
    if (m_card)
        m_card->openRun();
}

void MenuWindow::showMessage(const QString &text)
{
    if (m_card)
        m_card->presentMessage(text);
}

void MenuWindow::closeOverlay()
{
    if (m_card)
        m_card->closeOverlay();
}

void MenuWindow::hideMenuRequested()
{
    m_controller->hideMenu();
}

void MenuWindow::paintEvent(QPaintEvent *)
{
    // La ventana es transparente: la tarjeta y el fondo del escritorio se ven
    // a través de ella.
}

void MenuWindow::resizeEvent(QResizeEvent *event)
{
    QWidget::resizeEvent(event);
    refreshCardGeometry();
}

void MenuWindow::mousePressEvent(QMouseEvent *event)
{
    if (m_layerShell && m_card) {
        if (!m_card->geometry().contains(event->position().toPoint())) {
            if (m_card->hasOverlay())
                m_card->closeOverlay();
            else
                hideMenuRequested();
            event->accept();
            return;
        }
    }
    QWidget::mousePressEvent(event);
}

void MenuWindow::keyPressEvent(QKeyEvent *event)
{
    switch (event->key()) {
    case Qt::Key_Escape:
        if (m_card && m_card->hasOverlay())
            m_card->closeOverlay();
        else
            hideMenuRequested();
        event->accept();
        return;
    case Qt::Key_F10:
        if (m_open)
            togglePrograms();
        event->accept();
        return;
    default:
        break;
    }
    QWidget::keyPressEvent(event);
}

bool MenuWindow::event(QEvent *event)
{
    return QWidget::event(event);
}
