#include <QCollator>
#include "desktopwindow.h"

#include "classicconfig.h"
#include "desktopfileactions.h"
#include "desktopiconmodel.h"
#include "glassdialog.h"
#include "settingscontroller.h"
#include "shellsurface.h"
#include "stellarui.h"
#include "systemactions.h"
#include "wallpapersource.h"

#include <QAction>
#include <QApplication>
#include <QDateTime>
#include <QDir>
#include <QFileInfo>
#include <QGuiApplication>
#include <QKeyEvent>
#include <QLocale>
#include <QKeySequence>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPushButton>
#include <QRubberBand>
#include <QScreen>
#include <QWindow>
#include <QShortcut>
#include <QTimer>
#include <QHBoxLayout>
#include <QVBoxLayout>
#include <QVariantList>
#include <QWheelEvent>

#include <algorithm>

namespace
{
constexpr int CellWidth = 106;
constexpr int CellHeight = 116;
constexpr int GridMargin = 18;

QIcon menuIcon(const QString &name)
{
    return Stellar::Ui::icon(name);
}
} // namespace

DesktopWindow::DesktopWindow(SettingsController *settings, DesktopIconModel *icons,
                             DesktopFileActions *files, SystemActions *actions,
                             WallpaperSource *wallpaper, QScreen *screen, QWidget *parent)
    : QWidget(parent)
    , m_settings(settings)
    , m_icons(icons)
    , m_files(files)
    , m_actions(actions)
    , m_wallpaper(wallpaper)
    , m_screen(screen)
{
    setWindowFlags(Qt::FramelessWindowHint);
    setAttribute(Qt::WA_TranslucentBackground);
    setAttribute(Qt::WA_NoSystemBackground);
    setFocusPolicy(Qt::StrongFocus);
    setMouseTracking(true);
    setWindowTitle(QStringLiteral("Gravity Classic Background"));

    QSettings classic = GravityClassic::settings();
    m_sortMode = classic.value(QStringLiteral("desktop/sortMode"),
                               QStringLiteral("custom")).toString();
    const QVariantMap stored = classic.value(QStringLiteral("desktop/iconPositions")).toMap();
    for (auto it = stored.constBegin(); it != stored.constEnd(); ++it)
        m_iconPositions.insert(it.key(), it.value().toPoint());

    m_rubberBand = new QRubberBand(QRubberBand::Rectangle, this);
    m_rubberBand->hide();

    m_toast = new QLabel(this);
    m_toast->setObjectName(QStringLiteral("trayToast"));
    m_toast->setAlignment(Qt::AlignCenter);
    m_toast->setStyleSheet(Stellar::Ui::panelStyleSheet());
    m_toast->hide();

    m_toastTimer = new QTimer(this);
    m_toastTimer->setSingleShot(true);
    m_toastTimer->setInterval(2600);
    connect(m_toastTimer, &QTimer::timeout, m_toast, &QLabel::hide);

    connect(m_icons, &DesktopIconModel::actionFailed, this, &DesktopWindow::showToast);
    connect(m_icons, &QAbstractItemModel::modelAboutToBeReset, this, [this] { select(-1); });
    connect(m_icons, &QAbstractItemModel::dataChanged, this, qOverload<>(&QWidget::update));
    connect(m_icons, &QAbstractItemModel::modelReset, this, qOverload<>(&QWidget::update));
    connect(m_icons, &QAbstractItemModel::rowsInserted, this, qOverload<>(&QWidget::update));
    connect(m_icons, &QAbstractItemModel::rowsRemoved, this, qOverload<>(&QWidget::update));
    connect(m_files, &DesktopFileActions::actionFailed, this, &DesktopWindow::showToast);
    connect(m_files, &DesktopFileActions::actionFinished, this, &DesktopWindow::showToast);
    connect(m_actions, &SystemActions::failed, this, &DesktopWindow::showToast);
    connect(m_settings, &SettingsController::panelPositionChanged, this, qOverload<>(&QWidget::update));
    connect(m_settings, &SettingsController::panelHeightChanged, this, qOverload<>(&QWidget::update));
    connect(m_settings, &SettingsController::wallpaperChanged, this, qOverload<>(&QWidget::update));
    connect(m_wallpaper, &WallpaperSource::sourceChanged, this, qOverload<>(&QWidget::update));

    const auto shortcut = [this](const QKeySequence &sequence, auto slot) {
        auto *shortcut = new QShortcut(sequence, this);
        shortcut->setContext(Qt::WidgetWithChildrenShortcut);
        connect(shortcut, &QShortcut::activated, this, slot);
    };
    shortcut(QKeySequence::Copy, &DesktopWindow::copySelection);
    shortcut(QKeySequence::Cut, &DesktopWindow::cutSelection);
    shortcut(QKeySequence::Paste, &DesktopWindow::pasteSelection);
    shortcut(QKeySequence(Qt::Key_Delete), [this] { deleteSelection(false); });
    shortcut(QKeySequence(Qt::SHIFT | Qt::Key_Delete), [this] { deleteSelection(true); });
    shortcut(QKeySequence(Qt::Key_F2), &DesktopWindow::renameSelection);
    shortcut(QKeySequence(Qt::Key_F5), [this] { m_icons->reload(); });
    shortcut(QKeySequence(QKeySequence::SelectAll), [this] { selectAll(); });
    shortcut(QKeySequence(Qt::ALT | Qt::Key_Return), &DesktopWindow::propertiesSelection);
    shortcut(QKeySequence(Qt::Key_Return), &DesktopWindow::openSelected);
    shortcut(QKeySequence(Qt::Key_Enter), &DesktopWindow::openSelected);

    if (m_screen) {
        setScreen(m_screen);
        resize(m_screen->geometry().size());
    }
}

void DesktopWindow::applySurface()
{
    winId();
    if (QWindow *handle = windowHandle())
        Stellar::applyLayerSurface(handle, Stellar::SurfaceRole::Background, m_screen);
}

QRect DesktopWindow::gridRect() const
{
    const int top = m_settings->panelPosition() == QLatin1String("top")
        ? m_settings->panelHeight() + GridMargin
        : GridMargin;
    const int bottom = m_settings->panelPosition() == QLatin1String("top")
        ? 26
        : m_settings->panelHeight() + 26;
    return rect().adjusted(GridMargin, top, -GridMargin, -bottom);
}

QList<DesktopWindow::Cell> DesktopWindow::cells() const
{
    QList<Cell> result;
    const QRect area = gridRect();
    if (area.width() <= 0 || area.height() <= 0)
        return result;

    const int columns = qMax(1, area.width() / CellWidth);
    const int rows = qMax(1, area.height() / CellHeight);
    const auto order = visualOrder();
    const int count = qMin(qsizetype(columns * rows), order.size());
    QVector<int> slotsUsed(count, -1);
    QSet<int> occupied;
    for (int i = 0; i < count; ++i) {
        QPoint pos = m_iconPositions.value(itemId(order[i]), QPoint(-1, -1));
        if (pos.x() < 0 && m_sortMode == "custom" && itemAt(order[i]).value("path") == "trash")
            pos = QPoint(0, rows - 1);
        if (pos.x() < 0 || pos.x() >= columns || pos.y() < 0 || pos.y() >= rows)
            continue;
        const int slot = pos.y() * columns + pos.x();
        if (!occupied.contains(slot)) {
            slotsUsed[i] = slot;
            occupied.insert(slot);
        }
    }
    int next = 0;
    for (int slot : slotsUsed) {
        if (slot < 0) {
            while (occupied.contains(next))
                ++next;
            slot = next++;
        }
        const QPoint origin = area.topLeft() + QPoint((slot % columns) * CellWidth,
                                                      (slot / columns) * CellHeight);
        result.append({QRect(origin, QSize(CellWidth, CellHeight)), origin});
    }
    return result;
}

int DesktopWindow::iconAt(const QPoint &position) const
{
    const QList<Cell> layoutCells = cells();
    const QVector<int> order = visualOrder();
    const int count = qMin(order.size(), layoutCells.size());
    for (int i = 0; i < count; ++i) {
        if (layoutCells.at(i).rect.contains(position))
            return order.at(i);
    }
    return -1;
}

QVariantMap DesktopWindow::itemAt(int row) const
{
    if (row < 0 || row >= m_icons->count())
        return {};
    return m_icons->itemAt(row);
}

QString DesktopWindow::itemId(int row) const
{
    const QVariantMap item = itemAt(row);
    const QString path = item.value(QStringLiteral("path")).toString();
    if (!path.isEmpty() && path != QLatin1String("trash"))
        return QStringLiteral("file:%1").arg(path);
    return QStringLiteral("%1:%2").arg(item.value(QStringLiteral("kind")).toString(),
                                       item.value(QStringLiteral("name")).toString());
}

QVector<int> DesktopWindow::visualOrder() const
{
    QVector<int> order;
    const int count = m_icons->count();
    order.reserve(count);
    for (int i = 0; i < count; ++i)
        order.append(i);

    if (m_sortMode == "custom")
        return order;
    QCollator collator;
    collator.setCaseSensitivity(Qt::CaseInsensitive);
    collator.setNumericMode(true);
    std::stable_sort(order.begin(), order.end(), [this, &collator](int a, int b) {
        const QVariantMap itemA = itemAt(a);
        const QVariantMap itemB = itemAt(b);
        const QString nameA = itemA.value(QStringLiteral("name")).toString();
        const QString nameB = itemB.value(QStringLiteral("name")).toString();
        if (m_sortMode == QLatin1String("type")) {
            const QString kindA = itemA.value(QStringLiteral("kind")).toString();
            const QString kindB = itemB.value(QStringLiteral("kind")).toString();
            if (kindA != kindB)
                return kindA < kindB;
        } else if (m_sortMode == QLatin1String("size")) {
            const QFileInfo infoA(itemA.value(QStringLiteral("path")).toString());
            const QFileInfo infoB(itemB.value(QStringLiteral("path")).toString());
            if (infoA.size() != infoB.size())
                return infoA.size() < infoB.size();
        } else if (m_sortMode == QLatin1String("date")) {
            const QFileInfo infoA(itemA.value(QStringLiteral("path")).toString());
            const QFileInfo infoB(itemB.value(QStringLiteral("path")).toString());
            if (infoA.lastModified() != infoB.lastModified())
                return infoA.lastModified() < infoB.lastModified();
        }
        return collator.compare(nameA, nameB) < 0;
    });
    return order;
}

QList<int> DesktopWindow::selectedRows() const
{
    QList<int> rows(m_selection.cbegin(), m_selection.cend());
    std::sort(rows.begin(), rows.end());
    return rows;
}

QStringList DesktopWindow::selectedPaths() const
{
    QStringList paths;
    for (int row : selectedRows()) {
        const QVariantMap item = itemAt(row);
        if (item.value(QStringLiteral("kind")).toString() == QLatin1String("special"))
            continue;
        const QString path = item.value(QStringLiteral("path")).toString();
        if (!path.isEmpty())
            paths.append(path);
    }
    return paths;
}

void DesktopWindow::select(int row)
{
    m_selection.clear();
    if (row >= 0 && row < m_icons->count())
        m_selection.insert(row);
    m_selected = row;
    m_anchor = row;
    update();
}

void DesktopWindow::extendSelection(int row, bool additive)
{
    if (row < 0 || row >= m_icons->count())
        return;
    const int from = m_anchor >= 0 ? m_anchor : row;
    QSet<int> range;
    const auto order = visualOrder();
    const int first = order.indexOf(from);
    const int last = order.indexOf(row);
    for (int i = qMin(first, last); i <= qMax(first, last); ++i)
        range.insert(order[i]);
    if (!additive)
        m_selection.clear();
    m_selection.unite(range);
    m_selected = row;
    if (!additive)
        m_anchor = from;
    update();
}

void DesktopWindow::selectAll()
{
    m_selection.clear();
    for (int i = 0; i < m_icons->count(); ++i)
        m_selection.insert(i);
    m_anchor = m_selection.isEmpty() ? -1 : 0;
    m_selected = m_anchor;
    update();
}

void DesktopWindow::saveIconLayout()
{
    QVariantMap stored;
    for (auto it = m_iconPositions.constBegin(); it != m_iconPositions.constEnd(); ++it)
        stored.insert(it.key(), it.value());
    QSettings classic = GravityClassic::settings();
    classic.setValue(QStringLiteral("desktop/iconPositions"), stored);
    classic.sync();
}

void DesktopWindow::clearIconPositions()
{
    m_iconPositions.clear();
    QSettings classic = GravityClassic::settings();
    classic.remove(QStringLiteral("desktop/iconPositions"));
    classic.sync();
    update();
}

void DesktopWindow::openSelected()
{
    if (m_selected >= 0)
        m_icons->open(m_selected);
}

void DesktopWindow::paintEvent(QPaintEvent *event)
{
    Q_UNUSED(event);
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing);
    painter.setRenderHint(QPainter::SmoothPixmapTransform);

    const QString source = m_settings->wallpaper().isEmpty()
        ? m_wallpaper->source()
        : m_settings->wallpaper();
    Stellar::Ui::paintWallpaper(painter, rect(), source);

    // Sombreado superior e inferior para conservar el contraste del panel.
    QLinearGradient shade(rect().topLeft(), rect().bottomLeft());
    shade.setColorAt(0.0, QColor(0x04, 0x0f, 0x22, 0x33));
    shade.setColorAt(0.28, QColor(0x04, 0x0f, 0x22, 0x00));
    shade.setColorAt(0.72, QColor(0x04, 0x0f, 0x22, 0x00));
    shade.setColorAt(1.0, QColor(0x08, 0x17, 0x33, 0x4d));
    painter.fillRect(rect(), shade);

    const QList<Cell> layoutCells = cells();
    const QVector<int> order = visualOrder();
    const int count = qMin(order.size(), layoutCells.size());
    const QFont nameFont = Stellar::Ui::font(11, true);
    painter.setFont(nameFont);

    for (int i = 0; i < count; ++i) {
        const int row = order.at(i);
        const Cell &cell = layoutCells.at(i);
        const QVariantMap item = m_icons->itemAt(row);
        const bool hovered = row == m_hovered;
        const bool selected = m_selection.contains(row);

        if (hovered || selected) {
            QPainterPath path;
            path.addRoundedRect(QRectF(cell.origin + QPoint(1, 1),
                                       QSize(CellWidth - 2, CellHeight - 2)),
                                Stellar::Ui::ClassicGlass::Button,
                                Stellar::Ui::ClassicGlass::Button);
            if (selected) {
                QLinearGradient fill(cell.origin, cell.origin + QPoint(0, CellHeight));
                fill.setColorAt(0.0, Stellar::Ui::ClassicGlass::selectionStart());
                fill.setColorAt(1.0, Stellar::Ui::ClassicGlass::selectionEnd());
                painter.fillPath(path, fill);
            } else {
                painter.fillPath(path, QColor(0xff, 0xff, 0xff, 0x2b));
            }
            painter.setPen(QPen(selected ? Stellar::Ui::ClassicGlass::outline()
                                         : QColor(0xbf, 0xe3, 0xff, 0x4d), 1));
            painter.setBrush(Qt::NoBrush);
            painter.drawPath(path);
        }

        const int iconSize = 50;
        const QRect iconRect(cell.origin.x() + (CellWidth - iconSize) / 2,
                             cell.origin.y() + 8, iconSize, iconSize);
        const QPixmap pixmap = Stellar::Ui::iconPixmap(
            item.value(QStringLiteral("icon")).toString(), iconSize);
        if (!pixmap.isNull())
            painter.drawPixmap(iconRect, pixmap);

        const QRect textRect(cell.origin.x() + 6, iconRect.bottom() + 6,
                             CellWidth - 12, 34);
        const QString name = item.value(QStringLiteral("name")).toString();
        for (const QPoint &offset : {QPoint(-1, 0), QPoint(1, 0), QPoint(0, -1),
                                     QPoint(0, 1), QPoint(1, 1)}) {
            painter.setPen(QColor(0x00, 0x16, 0x2e, 0xbb));
            painter.drawText(textRect.translated(offset),
                             Qt::AlignHCenter | Qt::AlignTop | Qt::TextWordWrap, name);
        }
        painter.setPen(QColor(0xf4, 0xf9, 0xff));
        painter.drawText(textRect, Qt::AlignHCenter | Qt::AlignTop | Qt::TextWordWrap, name);
    }
}

void DesktopWindow::mousePressEvent(QMouseEvent *event)
{
    setFocus(Qt::MouseFocusReason);
    const QPoint position = event->position().toPoint();
    const bool additive = event->modifiers() & Qt::ControlModifier;
    const bool shift = event->modifiers() & Qt::ShiftModifier;

    if (event->button() == Qt::RightButton) {
        const int row = iconAt(position);
        if (row >= 0) {
            if (!m_selection.contains(row))
                select(row);
            const QVariantMap item = itemAt(row);
            if (item.value(QStringLiteral("path")).toString() == QLatin1String("trash"))
                showTrashMenu(row, event->globalPosition().toPoint());
            else
                showIconMenu(row, event->globalPosition().toPoint());
        } else {
            select(-1);
            showDesktopMenu(event->globalPosition().toPoint());
        }
        event->accept();
        return;
    }

    if (event->button() == Qt::LeftButton) {
        m_pressPos = position;
        m_pressRow = iconAt(position);
        m_dragTargetRow = -1;
        if (m_pressRow >= 0) {
            if (shift)
                extendSelection(m_pressRow, additive);
            else if (additive) {
                if (m_selection.contains(m_pressRow))
                    m_selection.remove(m_pressRow);
                else
                    m_selection.insert(m_pressRow);
                m_anchor = m_pressRow;
                m_selected = m_selection.contains(m_pressRow) ? m_pressRow : -1;
                update();
            }
            else if (!m_selection.contains(m_pressRow))
                select(m_pressRow);
            else
                m_selected = m_pressRow;
        } else {
            if (!additive)
                select(-1);
            m_rubberAdditive = additive;
            if (m_rubberBand) {
                m_rubberBand->setGeometry(QRect(position, QSize(1, 1)));
                m_rubberBand->show();
            }
        }
    }

    QWidget::mousePressEvent(event);
}

void DesktopWindow::mouseReleaseEvent(QMouseEvent *event)
{
    if (event->button() != Qt::LeftButton) {
        QWidget::mouseReleaseEvent(event);
        return;
    }

    const QPoint position = event->position().toPoint();
    if (m_rubberBand && m_rubberBand->isVisible()) {
        const QRect band = m_rubberBand->geometry().normalized();
        QSet<int> hits;
        const QList<Cell> layoutCells = cells();
        const QVector<int> order = visualOrder();
        for (int i = 0; i < qMin(order.size(), layoutCells.size()); ++i) {
            if (layoutCells.at(i).rect.intersects(band))
                hits.insert(order.at(i));
        }
        if (!m_rubberAdditive)
            m_selection.clear();
        m_selection.unite(hits);
        if (!m_selection.isEmpty())
            m_anchor = *m_selection.cbegin();
        m_rubberBand->hide();
        update();
    } else if (m_pressRow >= 0 && !m_selection.isEmpty()
               && (position - m_pressPos).manhattanLength() >= QApplication::startDragDistance()) {
        const QRect area = gridRect();
        const QPoint dest = position - area.topLeft();
        if (area.contains(position)) {
            const auto layout = cells();
            const auto order = visualOrder();
            const auto coords = [&](int i) {
                const QPoint p = layout[i].origin - area.topLeft();
                return QPoint(p.x() / CellWidth, p.y() / CellHeight);
            };
            const QPoint delta = QPoint(dest.x() / CellWidth, dest.y() / CellHeight)
                - coords(order.indexOf(m_pressRow));
            QHash<QString, QPoint> moved;
            for (int i = 0; i < layout.size(); ++i) {
                if (!m_selection.contains(order[i]))
                    continue;
                const QPoint p = coords(i) + delta;
                if (p.x() < 0 || p.y() < 0 || p.x() >= area.width() / CellWidth
                    || p.y() >= area.height() / CellHeight) {
                    moved.clear();
                    break;
                }
                moved.insert(itemId(order[i]), p);
            }
            for (auto it = m_iconPositions.begin(); it != m_iconPositions.end();) {
                if (moved.values().contains(it.value()))
                    it = m_iconPositions.erase(it);
                else
                    ++it;
            }
            m_iconPositions.insert(moved);
            saveIconLayout();
            update();
        }
    }

    m_pressRow = -1;
    m_dragTargetRow = -1;
    QWidget::mouseReleaseEvent(event);
}

void DesktopWindow::mouseDoubleClickEvent(QMouseEvent *event)
{
    if (event->button() != Qt::LeftButton) {
        QWidget::mouseDoubleClickEvent(event);
        return;
    }
    const int row = iconAt(event->position().toPoint());
    if (row >= 0) {
        select(row);
        m_icons->open(row);
    }
    event->accept();
}

void DesktopWindow::mouseMoveEvent(QMouseEvent *event)
{
    const QPoint position = event->position().toPoint();
    const int row = iconAt(position);
    if (row != m_hovered) {
        m_hovered = row;
        setCursor(row >= 0 ? Qt::PointingHandCursor : Qt::ArrowCursor);
        update();
    }
    if (m_rubberBand && m_rubberBand->isVisible())
        m_rubberBand->setGeometry(QRect(m_pressPos, position).normalized());
    QWidget::mouseMoveEvent(event);
}

void DesktopWindow::leaveEvent(QEvent *event)
{
    if (m_hovered != -1) {
        m_hovered = -1;
        setCursor(Qt::ArrowCursor);
        update();
    }
    QWidget::leaveEvent(event);
}

void DesktopWindow::resizeEvent(QResizeEvent *event)
{
    QWidget::resizeEvent(event);
    if (m_toast) {
        const int bottom = m_settings->panelPosition() == QLatin1String("bottom")
            ? m_settings->panelHeight() + 28
            : 28;
        m_toast->adjustSize();
        m_toast->setGeometry((width() - qMin(420, m_toast->width())) / 2,
                             height() - bottom - m_toast->height(),
                             qMin(420, m_toast->width()), 38);
    }
}

void DesktopWindow::keyPressEvent(QKeyEvent *event)
{
    if (event->key() == Qt::Key_Escape) {
        select(-1);
        event->accept();
        return;
    }
    QWidget::keyPressEvent(event);
}

void DesktopWindow::showDesktopMenu(const QPoint &globalPosition)
{
    QMenu menu(this);
    menu.setStyleSheet(Stellar::Ui::contextMenuStyleSheet());

    auto add = [&menu](const QString &label, const QString &icon,
                       const QString &action, const QString &shortcut = QString(),
                       bool enabled = true, bool danger = false) {
        auto *item = menu.addAction(menuIcon(icon), label);
        item->setData(action);
        item->setEnabled(enabled);
        if (!shortcut.isEmpty())
            item->setShortcut(QKeySequence(shortcut));
        if (danger)
            item->setIcon(menuIcon(icon));
        return item;
    };

    add(tr("Nueva carpeta"), QStringLiteral("folder-new"), QStringLiteral("new-folder"));
    add(tr("Abrir carpeta del escritorio"), QStringLiteral("folder-open"),
        QStringLiteral("open-desktop"));
    add(tr("Abrir terminal aquí"), QStringLiteral("utilities-terminal"),
        QStringLiteral("terminal"));
    menu.addSeparator();
    add(tr("Pegar"), QStringLiteral("edit-paste"), QStringLiteral("paste"),
        QStringLiteral("Ctrl+V"), m_files->canPaste());
    add(tr("Actualizar"), QStringLiteral("view-refresh"), QStringLiteral("refresh"),
        QStringLiteral("F5"));
    menu.addSeparator();

    QMenu *sort = menu.addMenu(menuIcon(QStringLiteral("view-sort-ascending")),
                               tr("Ordenar por"));
    sort->setStyleSheet(Stellar::Ui::contextMenuStyleSheet());
    const QVector<QPair<QString, QString>> sortModes{
        {tr("Nombre"), QStringLiteral("sort:name")},
        {tr("Tipo"), QStringLiteral("sort:type")},
        {tr("Tamaño"), QStringLiteral("sort:size")},
        {tr("Fecha"), QStringLiteral("sort:date")},
    };
    for (const auto &mode : sortModes) {
        QAction *action = sort->addAction(mode.first);
        action->setData(mode.second);
        action->setCheckable(true);
        action->setChecked(m_sortMode == mode.second.mid(5));
    }

    QMenu *show = menu.addMenu(menuIcon(QStringLiteral("view-list-details")),
                               tr("Mostrar iconos"));
    show->setStyleSheet(Stellar::Ui::contextMenuStyleSheet());
    const QVector<QPair<QString, QString>> specialIcons{
        {tr("Equipo"), QStringLiteral("toggle-computer")},
        {tr("Carpeta personal"), QStringLiteral("toggle-user")},
        {tr("Papelera"), QStringLiteral("toggle-trash")},
    };
    for (const auto &entry : specialIcons) {
        QAction *action = show->addAction(entry.first);
        action->setData(entry.second);
        action->setCheckable(true);
        action->setChecked(entry.second == QLatin1String("toggle-computer")
                           ? m_settings->desktopShowComputer()
                           : entry.second == QLatin1String("toggle-user")
                               ? m_settings->desktopShowUser()
                               : m_settings->desktopShowTrash());
    }

    add(tr("Alinear a cuadrícula"), QStringLiteral("edit-clear"),
        QStringLiteral("align-grid"));
    add(tr("Restablecer posiciones"), QStringLiteral("edit-undo"),
        QStringLiteral("reset-positions"));
    menu.addSeparator();
    add(tr("Cambiar fondo"), QStringLiteral("preferences-desktop-wallpaper"),
        QStringLiteral("wallpaper"));
    add(tr("Centro de configuración"), QStringLiteral("preferences-system"),
        QStringLiteral("control-panel"));

    QAction *chosen = menu.exec(globalPosition);
    if (chosen)
        handleMenuAction(-1, chosen->data().toString());
}

void DesktopWindow::showTrashMenu(int row, const QPoint &globalPosition)
{
    const QVariantMap item = itemAt(row);
    const int count = m_files->trashCount();

    QMenu menu(this);
    menu.setStyleSheet(Stellar::Ui::contextMenuStyleSheet());

    auto *open = menu.addAction(menuIcon(item.value(QStringLiteral("icon")).toString()),
                                tr("Abrir"));
    open->setData(QStringLiteral("open"));
    auto *empty = menu.addAction(menuIcon(QStringLiteral("edit-clear")),
                                 count > 0 ? tr("Vaciar papelera (%1)").arg(count)
                                           : tr("Vaciar papelera"));
    empty->setData(QStringLiteral("empty-trash"));
    empty->setEnabled(count > 0);
    menu.addSeparator();
    auto *properties = menu.addAction(menuIcon(QStringLiteral("document-properties")),
                                      tr("Propiedades"));
    properties->setData(QStringLiteral("properties"));
    properties->setShortcut(QKeySequence(QStringLiteral("Alt+Return")));
    menu.addSeparator();
    auto *remove = menu.addAction(menuIcon(QStringLiteral("edit-delete")),
                                  tr("Ocultar del escritorio"));
    remove->setData(QStringLiteral("remove"));

    QAction *chosen = menu.exec(globalPosition);
    if (chosen)
        handleMenuAction(row, chosen->data().toString());
}

void DesktopWindow::showIconMenu(int row, const QPoint &globalPosition)
{
    const QVariantMap item = itemAt(row);
    const QString kind = item.value(QStringLiteral("kind")).toString();
    const QString path = item.value(QStringLiteral("path")).toString();

    QMenu menu(this);
    menu.setStyleSheet(Stellar::Ui::contextMenuStyleSheet());

    auto add = [&menu](QMenu *target, const QString &label, const QString &icon,
                       const QString &action, const QString &shortcut = QString(),
                       bool enabled = true) {
        auto *entry = target->addAction(menuIcon(icon), label);
        entry->setData(action);
        entry->setEnabled(enabled);
        if (!shortcut.isEmpty())
            entry->setShortcut(QKeySequence(shortcut));
        return entry;
    };

    add(&menu, tr("Abrir"), item.value(QStringLiteral("icon")).toString(),
        QStringLiteral("open"), QStringLiteral("Return"));
    if (kind == QLatin1String("folder") || kind == QLatin1String("file"))
        add(&menu, tr("Abrir terminal aquí"), QStringLiteral("utilities-terminal"),
            QStringLiteral("terminal"));

    if (kind != QLatin1String("special")) {
        menu.addSeparator();
        add(&menu, tr("Copiar"), QStringLiteral("edit-copy"), QStringLiteral("copy"),
            QStringLiteral("Ctrl+C"));
        add(&menu, tr("Cortar"), QStringLiteral("edit-cut"), QStringLiteral("cut"),
            QStringLiteral("Ctrl+X"));
        add(&menu, tr("Pegar"), QStringLiteral("edit-paste"), QStringLiteral("paste"),
            QStringLiteral("Ctrl+V"), m_files->canPaste());
        if (kind == QLatin1String("folder") || kind == QLatin1String("file"))
            add(&menu, tr("Renombrar"), QStringLiteral("edit-rename"),
                QStringLiteral("rename"), QStringLiteral("F2"));
    }

    if (kind == QLatin1String("folder") || kind == QLatin1String("file")) {
        QMenu *compress = menu.addMenu(menuIcon(QStringLiteral("archive-insert")),
                                       tr("Comprimir"));
        const QVariantList formats = m_files->compressionFormats();
        for (const QVariant &value : formats) {
            const QVariantMap format = value.toMap();
            add(compress, tr("Comprimir en %1").arg(format.value(QStringLiteral("label")).toString()),
                QStringLiteral("archive-insert"),
                QStringLiteral("compress:") + format.value(QStringLiteral("id")).toString());
        }
        if (m_files->isArchiveFile(path)) {
            if (!formats.isEmpty())
                compress->addSeparator();
            add(compress, tr("Extraer aquí"), QStringLiteral("archive-extract"),
                QStringLiteral("extract-here"));
            add(compress, tr("Extraer en una carpeta"), QStringLiteral("archive-extract"),
                QStringLiteral("extract-folder"));
        }
    }

    menu.addSeparator();
    if (kind == QLatin1String("special")) {
        add(&menu, tr("Propiedades"), QStringLiteral("document-properties"),
            QStringLiteral("properties"), QStringLiteral("Alt+Return"));
        menu.addSeparator();
        add(&menu, tr("Ocultar del escritorio"), QStringLiteral("edit-delete"),
            QStringLiteral("remove"));
    } else if (kind == QLatin1String("application")) {
        add(&menu, tr("Quitar del escritorio"), QStringLiteral("edit-delete"),
            QStringLiteral("remove"));
        add(&menu, tr("Propiedades"), QStringLiteral("document-properties"),
            QStringLiteral("properties"), QStringLiteral("Alt+Return"));
    } else {
        add(&menu, tr("Mover a la papelera"), QStringLiteral("user-trash"),
            QStringLiteral("trash"), tr("Supr"));
        add(&menu, tr("Eliminar permanentemente"), QStringLiteral("edit-delete"),
            QStringLiteral("delete-permanent"), tr("Mayús+Supr"));
        menu.addSeparator();
        add(&menu, tr("Propiedades"), QStringLiteral("document-properties"),
            QStringLiteral("properties"), QStringLiteral("Alt+Return"));
    }

    QAction *chosen = menu.exec(globalPosition);
    if (chosen)
        handleMenuAction(row, chosen->data().toString());
}

void DesktopWindow::handleMenuAction(int row, const QString &action)
{
    const QVariantMap item = itemAt(row);
    const QString path = item.value(QStringLiteral("path")).toString();
    const QString directory = m_icons->desktopDirectory();

    if (action.startsWith(QLatin1String("compress:"))) {
        if (!path.isEmpty())
            m_files->compressPaths({path}, action.mid(9), directory);
    } else if (action == QLatin1String("open")) {
        m_icons->open(row);
    } else if (action == QLatin1String("terminal")) {
        m_icons->openTerminal(row);
    } else if (action == QLatin1String("remove")) {
        m_icons->remove(row);
    } else if (action == QLatin1String("copy")) {
        if (!path.isEmpty())
            m_files->copyPath(path);
    } else if (action == QLatin1String("cut")) {
        if (!path.isEmpty())
            m_files->cutPath(path);
    } else if (action == QLatin1String("paste")) {
        m_files->paste(directory);
    } else if (action == QLatin1String("rename")) {
        showRenameDialog(row);
    } else if (action == QLatin1String("trash")) {
        if (!path.isEmpty())
            m_files->moveToTrash(path);
    } else if (action == QLatin1String("delete-permanent")) {
        if (!path.isEmpty()) {
            confirm(tr("Eliminar permanentemente"),
                    tr("¿Eliminar «%1» de forma permanente? Esta acción no se puede deshacer.")
                        .arg(item.value(QStringLiteral("name")).toString()),
                    tr("Eliminar"), [this, path] { m_files->deletePermanently(path); });
        }
    } else if (action == QLatin1String("empty-trash")) {
        const int count = m_files->trashCount();
        if (count > 0) {
            confirm(tr("Vaciar papelera"),
                    tr("¿Vaciar la papelera? Se eliminarán %1 elementos de forma permanente.")
                        .arg(count),
                    tr("Vaciar"), [this] { m_files->emptyTrash(); });
        }
    } else if (action == QLatin1String("properties")) {
        showPropertiesDialog(row);
    } else if (action == QLatin1String("extract-here")) {
        if (!path.isEmpty())
            m_files->extractArchive(path, directory, false);
    } else if (action == QLatin1String("extract-folder")) {
        if (!path.isEmpty())
            m_files->extractArchive(path, directory, true);
    } else if (action == QLatin1String("new-folder")) {
        m_icons->createFolder();
    } else if (action == QLatin1String("open-desktop")) {
        m_icons->openDesktopFolder();
    } else if (action == QLatin1String("refresh")) {
        m_icons->reload();
    } else if (action == QLatin1String("control-panel")
               || action == QLatin1String("wallpaper")) {
        m_actions->openControlPanel();
    } else if (action.startsWith(QLatin1String("sort:"))) {
        m_sortMode = action.mid(5);
        QSettings classic = GravityClassic::settings();
        classic.setValue(QStringLiteral("desktop/sortMode"), m_sortMode);
        classic.sync();
        clearIconPositions();
    } else if (action == QLatin1String("align-grid")
               || action == QLatin1String("reset-positions")) {
        clearIconPositions();
    } else if (action == QLatin1String("toggle-computer")) {
        m_settings->setDesktopShowComputer(!m_settings->desktopShowComputer());
    } else if (action == QLatin1String("toggle-user")) {
        m_settings->setDesktopShowUser(!m_settings->desktopShowUser());
    } else if (action == QLatin1String("toggle-trash")) {
        m_settings->setDesktopShowTrash(!m_settings->desktopShowTrash());
    }

    select(-1);
}

void DesktopWindow::showRenameDialog(int row)
{
    const QVariantMap item = itemAt(row);
    const QString path = item.value(QStringLiteral("path")).toString();
    const QString name = item.value(QStringLiteral("name")).toString();
    if (path.isEmpty())
        return;

    GlassDialog dialog(tr("Renombrar"), this);
    dialog.resize(430, 194);

    auto *hint = new QLabel(tr("Nuevo nombre para «%1»").arg(name));
    hint->setObjectName(QStringLiteral("dialogMuted"));
    auto *input = new QLineEdit(name);
    input->selectAll();
    dialog.contentLayout()->addWidget(hint);
    dialog.contentLayout()->addWidget(input);

    auto *cancel = dialog.addButton(tr("Cancelar"));
    auto *accept = dialog.addButton(tr("Renombrar"), true);
    connect(cancel, &QPushButton::clicked, &dialog, &QDialog::reject);
    connect(input, &QLineEdit::returnPressed, accept, &QPushButton::click);
    connect(accept, &QPushButton::clicked, &dialog, [&] {
        const QString value = input->text().trimmed();
        if (value.isEmpty())
            return;
        if (value != name)
            m_files->renamePath(path, value);
        dialog.accept();
    });

    input->setFocus();
    dialog.exec();
}

void DesktopWindow::showPropertiesDialog(int row)
{
    const QVariantMap item = itemAt(row);
    if (item.isEmpty())
        return;
    const QString path = item.value(QStringLiteral("path")).toString();
    QPointer<DesktopWindow> window(this);
    m_files->requestProperties(path, [window](const QVariantMap &info) {
        if (window)
            window->showPropertiesInfo(info);
    });
}

void DesktopWindow::showPropertiesInfo(const QVariantMap &info)
{
    if (info.isEmpty())
        return;

    GlassDialog dialog(tr("Propiedades"), this);
    dialog.resize(480, 300);

    auto *header = new QWidget;
    auto *headerLayout = new QHBoxLayout(header);
    headerLayout->setContentsMargins(0, 0, 0, 0);
    auto *icon = new QLabel;
    icon->setPixmap(Stellar::Ui::iconPixmap(
        info.value(QStringLiteral("icon"), QStringLiteral("text-x-generic")).toString(), 40));
    icon->setFixedSize(40, 40);
    auto *names = new QVBoxLayout;
    auto *name = new QLabel(info.value(QStringLiteral("name")).toString());
    name->setObjectName(QStringLiteral("dialogTitle"));
    auto *type = new QLabel(info.value(QStringLiteral("type")).toString());
    type->setObjectName(QStringLiteral("dialogMuted"));
    names->addWidget(name);
    names->addWidget(type);
    headerLayout->addWidget(icon);
    headerLayout->addLayout(names, 1);
    dialog.contentLayout()->addWidget(header);

    const QList<QPair<QString, QString>> definitions = {
        {QStringLiteral("type"), tr("Tipo")},
        {QStringLiteral("items"), tr("Elementos")},
        {QStringLiteral("size"), tr("Tamaño")},
        {QStringLiteral("path"), tr("Ubicación")},
        {QStringLiteral("target"), tr("Destino")},
        {QStringLiteral("modified"), tr("Modificado")},
        {QStringLiteral("permissions"), tr("Permisos")},
        {QStringLiteral("owner"), tr("Propietario")},
        {QStringLiteral("group"), tr("Grupo")},
        {QStringLiteral("mime"), tr("Tipo MIME")},
    };

    for (const auto &definition : definitions) {
        const QString value = info.value(definition.first).toString();
        if (value.isEmpty() || (definition.first == QLatin1String("type")
                                && value == type->text()))
            continue;
        auto *line = new QLabel(QStringLiteral("<b>%1:</b> %2")
                                    .arg(definition.second.toHtmlEscaped(),
                                         value.toHtmlEscaped()));
        line->setWordWrap(true);
        line->setTextInteractionFlags(Qt::TextSelectableByMouse);
        dialog.contentLayout()->addWidget(line);
    }

    auto *close = dialog.addButton(tr("Cerrar"), true);
    connect(close, &QPushButton::clicked, &dialog, &QDialog::accept);
    dialog.exec();
}

void DesktopWindow::confirm(const QString &title, const QString &message,
                            const QString &acceptText,
                            const std::function<void()> &callback)
{
    GlassDialog dialog(title, this);
    dialog.resize(430, 208);
    auto *text = new QLabel(message);
    text->setWordWrap(true);
    text->setObjectName(QStringLiteral("dialogText"));
    dialog.contentLayout()->addWidget(text);

    auto *cancel = dialog.addButton(tr("Cancelar"));
    auto *accept = dialog.addButton(acceptText, true);
    connect(cancel, &QPushButton::clicked, &dialog, &QDialog::reject);
    connect(accept, &QPushButton::clicked, &dialog, [&] {
        dialog.accept();
        if (callback)
            callback();
    });
    dialog.exec();
}

void DesktopWindow::copySelection()
{
    if (QApplication::activeModalWidget())
        return;
    const QStringList paths = selectedPaths();
    if (!paths.isEmpty())
        m_files->copyPaths(paths);
}

void DesktopWindow::cutSelection()
{
    if (QApplication::activeModalWidget())
        return;
    const QStringList paths = selectedPaths();
    if (!paths.isEmpty())
        m_files->cutPaths(paths);
}

void DesktopWindow::pasteSelection()
{
    if (QApplication::activeModalWidget())
        return;
    m_files->paste(m_icons->desktopDirectory());
}

void DesktopWindow::deleteSelection(bool permanent)
{
    if (QApplication::activeModalWidget())
        return;

    QVector<int> rows;
    QStringList paths;
    for (int row : selectedRows()) {
        const QVariantMap item = itemAt(row);
        if (item.value(QStringLiteral("kind")).toString() == QLatin1String("special"))
            continue;
        const QString path = item.value(QStringLiteral("path")).toString();
        if (path.isEmpty())
            continue;
        rows.append(row);
        paths.append(path);
    }
    if (paths.isEmpty())
        return;

    const QString label = paths.size() == 1
        ? itemAt(rows.first()).value(QStringLiteral("name")).toString()
        : tr("%1 elementos").arg(paths.size());
    if (permanent) {
        confirm(tr("Eliminar permanentemente"),
                tr("¿Eliminar «%1» de forma permanente? Esta acción no se puede deshacer.")
                    .arg(label),
                tr("Eliminar"), [this, paths] {
                    for (const QString &path : paths)
                        m_files->deletePermanently(path);
                });
        return;
    }

    // Delete normal va a la papelera XDG; no se pide confirmación adicional.
    for (const QString &path : paths)
        m_files->moveToTrash(path);
}

void DesktopWindow::renameSelection()
{
    if (QApplication::activeModalWidget() || m_selection.size() != 1)
        return;
    const int row = *m_selection.cbegin();
    const QString kind = itemAt(row).value(QStringLiteral("kind")).toString();
    if (kind != QLatin1String("folder") && kind != QLatin1String("file"))
        return;
    showRenameDialog(row);
}

void DesktopWindow::propertiesSelection()
{
    if (QApplication::activeModalWidget() || m_selection.size() != 1)
        return;
    showPropertiesDialog(*m_selection.cbegin());
}

void DesktopWindow::showToast(const QString &message)
{
    if (message.isEmpty())
        return;
    m_toast->setText(message);
    m_toast->adjustSize();
    const int bottom = m_settings->panelPosition() == QLatin1String("bottom")
        ? m_settings->panelHeight() + 28
        : 28;
    m_toast->setGeometry((width() - qMin(420, m_toast->width())) / 2,
                         height() - bottom - 38,
                         qMin(420, m_toast->width()), 38);
    m_toast->show();
    m_toast->raise();
    m_toastTimer->start();
}
