#pragma once

#include <QHash>
#include <QPoint>
#include <QSet>
#include <QString>
#include <QStringList>
#include <QVariantMap>
#include <QVector>
#include <QWidget>

#include <functional>

class DesktopFileActions;
class QRubberBand;
class DesktopIconModel;
class SettingsController;
class SystemActions;
class WallpaperSource;
class QLabel;
class QScreen;
class QTimer;

/*!
 * Superficie inferior del escritorio en Qt Widgets: pinta el fondo, los
 * accesos directos y el menú contextual. Sustituye a la vista QML de
 * StellarBackground.
 */
class DesktopWindow final : public QWidget
{
    Q_OBJECT

public:
    explicit DesktopWindow(SettingsController *settings, DesktopIconModel *icons,
                           DesktopFileActions *files, SystemActions *actions,
                           WallpaperSource *wallpaper, QScreen *screen,
                           QWidget *parent = nullptr);

    void applySurface();

protected:
    void paintEvent(QPaintEvent *event) override;
    void mousePressEvent(QMouseEvent *event) override;
    void mouseReleaseEvent(QMouseEvent *event) override;
    void mouseDoubleClickEvent(QMouseEvent *event) override;
    void mouseMoveEvent(QMouseEvent *event) override;
    void leaveEvent(QEvent *event) override;
    void resizeEvent(QResizeEvent *event) override;
    void keyPressEvent(QKeyEvent *event) override;

private:
    struct Cell {
        QRect rect;
        QPoint origin;
    };

    QRect gridRect() const;
    QList<Cell> cells() const;
    QVector<int> visualOrder() const;
    int iconAt(const QPoint &position) const;
    QVariantMap itemAt(int row) const;
    QString itemId(int row) const;
    QList<int> selectedRows() const;
    QStringList selectedPaths() const;
    void select(int row);
    void extendSelection(int row, bool additive);
    void selectAll();
    void saveIconLayout();
    void clearIconPositions();
    void openSelected();

    void showDesktopMenu(const QPoint &globalPosition);
    void showIconMenu(int row, const QPoint &globalPosition);
    void showTrashMenu(int row, const QPoint &globalPosition);
    void handleMenuAction(int row, const QString &action);

    void showRenameDialog(int row);
    void showPropertiesDialog(int row);
    void showPropertiesInfo(const QVariantMap &info);
    void confirm(const QString &title, const QString &message,
                 const QString &acceptText, const std::function<void()> &callback);
    void showToast(const QString &message);

    void copySelection();
    void cutSelection();
    void pasteSelection();
    void deleteSelection(bool permanent);
    void renameSelection();
    void propertiesSelection();

    SettingsController *m_settings = nullptr;
    DesktopIconModel *m_icons = nullptr;
    DesktopFileActions *m_files = nullptr;
    SystemActions *m_actions = nullptr;
    WallpaperSource *m_wallpaper = nullptr;
    QScreen *m_screen = nullptr;

    int m_hovered = -1;
    int m_selected = -1;
    int m_anchor = -1;
    QSet<int> m_selection;
    QString m_menuAction;

    QString m_sortMode;
    QHash<QString, QPoint> m_iconPositions;
    QPoint m_pressPos;
    int m_pressRow = -1;
    int m_dragTargetRow = -1;
    QRubberBand *m_rubberBand = nullptr;
    bool m_rubberAdditive = false;

    QLabel *m_toast = nullptr;
    QTimer *m_toastTimer = nullptr;
};
