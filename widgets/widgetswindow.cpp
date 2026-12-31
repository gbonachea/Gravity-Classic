#include "widgetswindow.h"

#include "applauncher.h"
#include "clock.h"
#include "classicconfig.h"
#include "desktopentrymodel.h"
#include "notificationclient.h"
#include "performancemonitor.h"
#include "settingscontroller.h"
#include "shellsurface.h"
#include "stellarui.h"
#include "storagemonitor.h"
#include "systemhealth.h"
#include "systemmanager.h"
#include <QProcess>
#include <QStandardPaths>
#include <QTimer>
#include <QStyle>
#include "weatherservice.h"

#include <QDateTime>
#include <QDir>
#include <QFileDialog>
#include <QFileInfo>
#include <QFontMetrics>
#include <QGridLayout>
#include <QIcon>
#include <QImage>
#include <QImageReader>
#include <QLocale>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPixmap>
#include <QPushButton>
#include <QScreen>
#include <QSize>
#include <QSvgRenderer>
#include <QToolButton>
#include <QVBoxLayout>
#include <QVector>
#include <QWindow>

namespace
{

constexpr qreal WidgetScale = 0.85;
constexpr int WidgetWidth = 278;
constexpr int WidgetSpacing = 0;
constexpr int QuickAppsPerRow = 3;
constexpr int QuickButtonLogicalHeight = 44;

// Fondo de cristal compartido por las tarjetas nuevas, en coordenadas lógicas
// (el painter ya viene escalado por WidgetScale).
void paintCardGlass(QPainter &painter, int logicalWidth, int logicalHeight)
{
    Stellar::Ui::paintGlass(painter,
                            QRectF(0, 0, logicalWidth, logicalHeight).adjusted(1, 1, -1, -1),
                            18, QColor(19, 39, 79, 224), QColor(10, 24, 57, 216),
                            Stellar::Ui::LightBorder());
}

// -1 es "no disponible" en PerformanceMonitor: nunca se debe pintar como 0%.
QString percentText(int percent)
{
    return percent < 0 ? QStringLiteral("N/D") : QStringLiteral("%1%").arg(percent);
}

// Resuelve un appId o una ruta .desktop absoluta a una entrada real. Las
// entradas sin Name/Exec válidos se descartan para no crear botones falsos.
DesktopEntry resolveQuickEntry(const QString &spec)
{
    const QString value = spec.trimmed();
    if (value.isEmpty())
        return {};

    const DesktopEntryIndex &index = DesktopEntryIndex::instance();
    const DesktopEntry *found = nullptr;
    if (QFileInfo::exists(value) && value.contains(QLatin1Char('/'))) {
        found = index.findByDesktopFile(value);
        if (!found) {
            const DesktopEntry parsed = parseDesktopFile(value);
            return isValidApplication(parsed) ? parsed : DesktopEntry{};
        }
    } else {
        found = index.findByAppId(value);
        if (!found)
            found = index.findByDesktopFile(value);
    }

    if (!found || !isValidApplication(*found))
        return {};
    return *found;
}

class ClockCard final : public QWidget
{
public:
    ClockCard(Clock *clock, WeatherService *weather, QWidget *parent = nullptr)
        : QWidget(parent), m_clock(clock), m_weather(weather)
    {
        setFixedHeight(122);
        connect(m_clock, &Clock::timeChanged, this, qOverload<>(&QWidget::update));
        connect(weather, &WeatherService::weatherChanged, this, [this] {
            setToolTip(m_weather->city() + " · " + m_weather->condition() + " " + m_weather->temperature());
        });
    }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        paintCardGlass(painter, width(), height());
        painter.setPen(Stellar::Ui::ClassicGlass::text());
        painter.setFont(Stellar::Ui::font(50, true));
        painter.drawText(QRect(2, 13, width()-4, 66), Qt::AlignCenter,
                         (m_clock->timeText() + " " + m_clock->periodText()).trimmed());
        painter.setFont(Stellar::Ui::font(16));
        const QString date = QLocale().toString(QDate::currentDate(), "ddd, d MMMM");
        painter.drawText(QRect(8, 76, width()-16, 30), Qt::AlignCenter, date);
    }

private:
    Clock *m_clock = nullptr;
    WeatherService *m_weather = nullptr;
};

class StorageCard final : public QWidget
{
public:
    explicit StorageCard(StorageMonitor *storage, QWidget *parent = nullptr)
        : QWidget(parent), m_storage(storage)
    {
        setFixedHeight(qRound(150 * WidgetScale));
        connect(m_storage, &StorageMonitor::statsChanged, this, qOverload<>(&QWidget::update));
    }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        painter.scale(WidgetScale, WidgetScale);
        const int width = qRound(this->width() / WidgetScale);
        Stellar::Ui::paintGlass(painter, QRectF(0, 0, width, height() / WidgetScale).adjusted(1, 1, -1, -1), 16,
                                Stellar::Ui::LightTop(), Stellar::Ui::LightBottom(),
                                Stellar::Ui::LightBorder());

        const QRect iconFrame(18, 18, 38, 38);
        painter.setBrush(QColor(0x2a, 0x7c, 0xf0, 0x2a));
        painter.setPen(QPen(QColor(0x2a, 0x7c, 0xf0, 0x55), 1));
        painter.drawRoundedRect(iconFrame, 10, 10);
        painter.drawPixmap(QRect(25, 25, 24, 24),
                           Stellar::Ui::iconPixmap(QStringLiteral("drive-harddisk"), 24));

        painter.setFont(Stellar::Ui::font(13, true));
        painter.setPen(Stellar::Ui::TextOnLight());
        painter.drawText(QRect(66, 20, width - 150, 20), Qt::AlignLeft | Qt::AlignVCenter,
                         m_storage->name());

        painter.setFont(Stellar::Ui::font(10));
        painter.setPen(Stellar::Ui::TextOnLightSecondary());
        painter.drawText(QRect(66, 40, width - 84, 18), Qt::AlignLeft | Qt::AlignVCenter,
                         tr("Almacenamiento · %1").arg(m_storage->mountPath()));

        painter.setFont(Stellar::Ui::font(13, true));
        painter.setPen(Stellar::Ui::AccentStrong());
        painter.drawText(QRect(width - 80, 20, 62, 20), Qt::AlignRight | Qt::AlignVCenter,
                         QStringLiteral("%1%").arg(qRound(m_storage->percentUsed())));

        const QRectF track(18, 78, width - 36, 12);
        painter.setBrush(QColor(0x2a, 0x5d, 0x9c, 0x33));
        painter.setPen(QPen(QColor(0xff, 0xff, 0xff, 0x22), 1));
        painter.drawRoundedRect(track, 6, 6);

        const qreal fraction = qBound<qreal>(0.0, m_storage->percentUsed() / 100.0, 1.0);
        const QRectF fill(track.left() + 1, track.top() + 1,
                          qMax<qreal>(6, (track.width() - 2) * fraction), track.height() - 2);
        QLinearGradient gradient(fill.topLeft(), fill.topRight());
        const bool stellar = Stellar::Ui::stellarShellTheme();
        gradient.setColorAt(0.0, stellar ? QColor(0x78, 0xe2, 0xd3) : QColor(0x8d, 0xc9, 0xff));
        gradient.setColorAt(0.5, stellar ? QColor(0x16, 0xa6, 0x9d) : QColor(0x3d, 0x8b, 0xfd));
        gradient.setColorAt(1.0, stellar ? QColor(0x08, 0x5f, 0x68) : QColor(0x1f, 0x5f, 0xc9));
        painter.setBrush(gradient);
        painter.setPen(Qt::NoPen);
        painter.drawRoundedRect(fill, fill.height() / 2, fill.height() / 2);

        painter.setFont(Stellar::Ui::font(11));
        painter.setPen(Stellar::Ui::TextOnLight());
        painter.drawText(QRect(18, 106, width - 36, 18), Qt::AlignLeft | Qt::AlignVCenter,
                         tr("%1 libres de %2").arg(m_storage->freeText(),
                                                   m_storage->totalText()));

        painter.setFont(Stellar::Ui::font(10));
        painter.setPen(Stellar::Ui::TextOnLightSecondary());
        painter.drawText(QRect(width - 190, 106, 172, 18),
                         Qt::AlignRight | Qt::AlignVCenter,
                         tr("%1 usados").arg(m_storage->usedText()));
    }

private:
    StorageMonitor *m_storage = nullptr;
};

// CPU/RAM/Disco reales. PerformanceMonitor ya separa las métricas de CPU/RAM
// (cada 2 s) y disco (cada 30 s); -1 se pinta como N/D, nunca como 0%.
class PerformanceCard final : public QWidget
{
public:
    explicit PerformanceCard(QWidget *parent = nullptr)
        : QWidget(parent)
    {
        setFixedHeight(185);
        connect(&m_monitor, &PerformanceMonitor::metricsChanged,
                this, qOverload<>(&QWidget::update));

        QSettings config = GravityClassic::settings();
        m_monitor.setDiskMountPath(config.value(QStringLiteral("widgets/performanceMount"),
                                               QStringLiteral("/")).toString());
        m_monitor.start();
    }

    ~PerformanceCard() override
    {
        m_monitor.stop();
    }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        paintCardGlass(painter, width(), height());
        drawMetric(painter, 15, "cpu", tr("CPU"), m_monitor.cpuPercent());
        drawMetric(painter, 71, "ram", tr("RAM"), m_monitor.ramPercent());
        drawMetric(painter, 127, "disk", tr("Disco"), m_monitor.diskPercent());
    }

private:
    void drawMetric(QPainter &painter, int y, const QString &icon, const QString &label, int percent)
    {
        painter.drawPixmap(17, y+4, Stellar::Ui::iconPixmap(":/gravity-classic/" + icon, 38));
        const QRect labels(68, y, width()-88, 25);
        painter.setPen(Stellar::Ui::ClassicGlass::text());
        painter.setFont(Stellar::Ui::font(16));
        painter.drawText(labels, Qt::AlignLeft | Qt::AlignVCenter, label);
        painter.drawText(labels, Qt::AlignRight | Qt::AlignVCenter, percentText(percent));
        const QRectF track(68, y+26, labels.width(), 15);
        painter.setPen(Qt::NoPen);
        painter.setBrush(QColor("#263A60"));
        painter.drawRoundedRect(track, 7, 7);
        if (percent <= 0) return;
        QRectF fill = track;
        fill.setWidth(track.width()*qBound(0,percent,100)/100.0);
        QLinearGradient gradient(fill.topLeft(), fill.bottomLeft());
        gradient.setColorAt(0, QColor("#20e3ed"));
        gradient.setColorAt(1, QColor("#029ec5"));
        painter.setBrush(gradient);
        painter.drawRoundedRect(fill, 7, 7);
    }

    PerformanceMonitor m_monitor;
};

// Accesos rápidos configurados en widgets/quickApps. Cada botón corresponde a
// una entrada .desktop real; AppLauncher lanza su Exec sin shell implícito.
class QuickControlsCard final : public QWidget
{
public:
    ~QuickControlsCard() override
    {
        // También se destruye al reconstruir las tarjetas con ajustes nuevos.
        for (QProcess *process : {m_bluetoothProbe, m_bluetoothChange}) {
            if (process && process->state() != QProcess::NotRunning) {
                process->blockSignals(true);
                process->kill();
                process->waitForFinished();
            }
        }
    }

    explicit QuickControlsCard(SettingsController *settings, QWidget *parent = nullptr)
        : QWidget(parent)
        , m_launcher(this)
    {
        QSettings config = GravityClassic::settings();
        const QStringList configured =
            config.value(QStringLiteral("widgets/quickApps")).toStringList();
        if (configured.isEmpty()) {
            buildSystemControls(settings);
            return;
        }

        QVector<DesktopEntry> apps;
        QStringList seen;
        for (const QString &spec : configured) {
            const DesktopEntry entry = resolveQuickEntry(spec);
            if (entry.sourceFile.isEmpty() || seen.contains(entry.sourceFile))
                continue;
            seen.append(entry.sourceFile);
            apps.append(entry);
            if (apps.size() == MaxQuickApps)
                break;
        }

        m_subtitle = configured.isEmpty()
            ? tr("Abre tus aplicaciones favoritas")
            : tr("%1 de %2 accesos").arg(apps.size()).arg(configured.size());
        m_message = apps.isEmpty()
            ? (configured.isEmpty() ? tr("Sin accesos configurados")
                                    : tr("No hay accesos válidos"))
            : QString();

        const int rows = qMax(1, int((apps.size() + QuickAppsPerRow - 1) / QuickAppsPerRow));
        setFixedHeight(qRound(logicalHeight(rows) * WidgetScale));

        if (apps.isEmpty())
            return;

        auto *grid = new QGridLayout(this);
        grid->setContentsMargins(qRound(18 * WidgetScale), qRound(56 * WidgetScale),
                                 qRound(18 * WidgetScale), qRound(12 * WidgetScale));
        grid->setHorizontalSpacing(qRound(8 * WidgetScale));
        grid->setVerticalSpacing(qRound(8 * WidgetScale));

        for (int i = 0; i < apps.size(); ++i) {
            const DesktopEntry &entry = apps.at(i);
            auto *button = new QToolButton(this);
            button->setFont(Stellar::Ui::font(10));
            button->setToolButtonStyle(Qt::ToolButtonTextUnderIcon);
            button->setIcon(Stellar::Ui::icon(
                entry.icon.isEmpty() ? QStringLiteral("application-x-executable") : entry.icon,
                20));
            button->setIconSize(QSize(qRound(20 * WidgetScale), qRound(20 * WidgetScale)));
            button->setText(QFontMetrics(button->font()).elidedText(
                entry.name.isEmpty() ? entry.id : entry.name, Qt::ElideRight,
                qRound(76 * WidgetScale)));
            button->setToolTip(entry.sourceFile);
            button->setCursor(Qt::PointingHandCursor);
            button->setFixedSize(qRound(84 * WidgetScale),
                                 qRound(QuickButtonLogicalHeight * WidgetScale));
            button->setStyleSheet(buttonStyle());
            connect(button, &QToolButton::clicked, this, [this, file = entry.sourceFile] {
                m_launcher.launchDesktopFile(file);
            });
            grid->addWidget(button, i / QuickAppsPerRow, i % QuickAppsPerRow);
        }
    }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        painter.scale(WidgetScale, WidgetScale);
        const int width = qRound(this->width() / WidgetScale);
        const int height = qRound(this->height() / WidgetScale);
        paintCardGlass(painter, width, height);

        if (m_systemControls) return;
        painter.setFont(Stellar::Ui::font(13, true));
        painter.setPen(Stellar::Ui::TextOnLight());
        painter.drawText(QRect(18, 12, width - 36, 20), Qt::AlignLeft | Qt::AlignVCenter,
                         tr("Accesos rápidos"));

        painter.setFont(Stellar::Ui::font(10));
        painter.setPen(Stellar::Ui::TextOnLightSecondary());
        painter.drawText(QRect(18, 32, width - 36, 16), Qt::AlignLeft | Qt::AlignVCenter,
                         m_subtitle);

        if (!m_message.isEmpty()) {
            painter.setFont(Stellar::Ui::font(11));
            painter.drawText(QRect(18, 56, width - 36, height - 68),
                             Qt::AlignCenter, m_message);
        }
    }

private:
    bool m_systemControls = false;
    QProcess *m_bluetoothProbe = nullptr;
    QProcess *m_bluetoothChange = nullptr;

    void buildSystemControls(SettingsController *settings)
    {
        m_systemControls = true;
        setFixedHeight(78);
        auto *row = new QHBoxLayout(this);
        row->setContentsMargins(14, 8, 14, 8);
        row->setSpacing(8);
        const auto add = [&](const QString &name, const QString &icon) {
            auto *button = new QToolButton(this);
            button->setAccessibleName(name);
            button->setToolTip(name);
            button->setFixedSize(55,55);
            button->setIcon(Stellar::Ui::icon(":/gravity-classic/" + icon));
            button->setIconSize(QSize(32,32));
            button->setStyleSheet("QToolButton {border:1px solid #476184;border-radius:9px;background:qlineargradient(x1:0,y1:0,x2:0,y2:1,stop:0 #3b5279,stop:1 #182b50);}"
                                  "QToolButton[active=true] {border-color:#5fc3ff;background:qlineargradient(x1:0,y1:0,x2:0,y2:1,stop:0 #0bbaff,stop:1 #0767de);}");
            row->addWidget(button);
            return button;
        };
        auto *wifi = add(tr("Wi-Fi"), "network-wireless");
        auto *system = new SystemManager(this);
        const auto updateWifi = [wifi,system] {
            wifi->setEnabled(system->networkManagerAvailable());
            setActive(wifi,system->wifiEnabled() && system->networkManagerAvailable());
        };
        connect(system,&SystemManager::wifiEnabledChanged,this,updateWifi);
        connect(system,&SystemManager::networkManagerAvailableChanged,this,updateWifi);
        connect(wifi,&QToolButton::clicked,system,&SystemManager::toggleWifi);
        updateWifi();
        auto *bluetooth = add(tr("Bluetooth"), "bluetooth");
        bluetooth->setEnabled(false);
        const QString ctl = QStandardPaths::findExecutable("bluetoothctl");
        if (!ctl.isEmpty()) {
            auto *probe = new QProcess(this);
            m_bluetoothProbe = probe;
            auto *timer = new QTimer(this);
            const auto refresh = [probe,ctl] {
                if (probe->state() == QProcess::NotRunning) probe->start(ctl,{"--timeout","3","show"});
            };
            connect(probe,&QProcess::finished,bluetooth,[bluetooth,probe](int code) {
                const QByteArray info = probe->readAllStandardOutput();
                bluetooth->setEnabled(code == 0 && info.contains("Powered:"));
                setActive(bluetooth,info.contains("Powered: yes"));
            });
            auto *change = new QProcess(this);
            m_bluetoothChange = change;
            connect(bluetooth,&QToolButton::clicked,this,[bluetooth,change,ctl,timer] {
                timer->stop();
                bluetooth->setEnabled(false);
                change->start(ctl,{"--timeout","3","power",bluetooth->property("active").toBool() ? "off" : "on"});
            });
            connect(change,&QProcess::finished,this,[timer,refresh] { refresh(); timer->start(); });
            connect(timer,&QTimer::timeout,this,refresh);
            timer->start(5000);
            refresh();
        }
        auto *display = add(tr("Pantalla"), "display");
        connect(display,&QToolButton::clicked,this,[] {
            QProcess::startDetached(QCoreApplication::applicationDirPath()+"/gravity-classic-settings", {"--display-settings"});
        });
        auto *moon = add(tr("No molestar"), "night-light");
        setActive(moon,settings->notificationsMuted());
        connect(moon,&QToolButton::clicked,this,[moon,settings] {
            settings->setNotificationsMuted(!settings->notificationsMuted());
            setActive(moon,settings->notificationsMuted());
        });
    }

    static void setActive(QToolButton *button, bool active)
    {
        button->setProperty("active",active);
        button->style()->unpolish(button);
        button->style()->polish(button);
    }

    static constexpr int MaxQuickApps = 9;

    static int logicalHeight(int rows)
    {
        return 56 + rows * QuickButtonLogicalHeight + (rows - 1) * 8 + 12;
    }

    static QString buttonStyle()
    {
        return Stellar::Ui::stellarShellTheme()
            ? QStringLiteral(
                "QToolButton { background: rgba(22,166,157,0.14); color: #dff3f2; "
                "border: 1px solid rgba(84,188,181,0.45); border-radius: 9px; padding: 3px; }"
                "QToolButton:hover { background: rgba(22,166,157,0.30); "
                "border-color: rgba(120,226,211,0.75); }")
            : QStringLiteral(
                "QToolButton { background: rgba(42,124,240,0.14); color: #e8f2ff; "
                "border: 1px solid rgba(138,189,233,0.45); border-radius: 9px; padding: 3px; }"
                "QToolButton:hover { background: rgba(42,124,240,0.30); "
                "border-color: rgba(0,197,230,0.75); }");
    }

    AppLauncher m_launcher;
    QString m_subtitle;
    QString m_message;
};

// Imagen configurada en widgets/photoPath. Sin configuración se usa el marco
// real del QRC; si el archivo no se puede leer se muestra un placeholder.
class PhotoCard final : public QWidget
{
public:
    explicit PhotoCard(QWidget *parent = nullptr)
        : QWidget(parent)
    {
        setFixedHeight(171);
        setCursor(Qt::PointingHandCursor);
        setToolTip(tr("Cambiar imagen"));
        reloadImage();
    }

protected:
    void mousePressEvent(QMouseEvent *event) override
    {
        if (event->button() != Qt::LeftButton) {
            QWidget::mousePressEvent(event);
            return;
        }

        const QString filter = tr("Imágenes (*.png *.jpg *.jpeg *.bmp *.gif *.webp *.svg *.svgz);;"
                                  "Todos los archivos (*)");
        const QString initialDir = m_path.startsWith(QLatin1Char(':'))
            ? QDir::homePath()
            : QFileInfo(m_path).absolutePath();
        const QString chosen = QFileDialog::getOpenFileName(
            this, tr("Elegir imagen"), initialDir, filter, nullptr,
            QFileDialog::DontUseNativeDialog);
        if (chosen.isEmpty())
            return;

        QSettings config = GravityClassic::settings();
        config.setValue(QStringLiteral("widgets/photoPath"), chosen);
        config.sync();
        reloadImage();
        update();
        event->accept();
    }

    void paintEvent(QPaintEvent *) override
    {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        painter.scale(WidgetScale, WidgetScale);
        const int width = qRound(this->width() / WidgetScale);
        const int height = qRound(this->height() / WidgetScale);
        paintCardGlass(painter, width, height);

        const QRectF area(14, 14, width - 28, height - 28);
        painter.setBrush(QColor(0x06, 0x14, 0x30, 0x99));
        painter.setPen(QPen(Stellar::Ui::Divider(), 1));
        painter.drawRoundedRect(area, 14, 14);

        painter.save();
        QPainterPath clip;
        clip.addRoundedRect(area, 14, 14);
        painter.setClipPath(clip);

        if (m_available) {
            if (m_isSvg) {
                m_svg.render(&painter, area);
            } else {
                const QSize scaled = m_pixmap.size().scaled(area.size().toSize(),
                                                            Qt::KeepAspectRatioByExpanding);
                const QPointF origin = area.center()
                    - QPointF(scaled.width() / 2.0, scaled.height() / 2.0);
                painter.drawPixmap(QRect(origin.toPoint(), scaled), m_pixmap);
            }
        } else {
            painter.setFont(Stellar::Ui::font(12));
            painter.setPen(Stellar::Ui::TextOnLightSecondary());
            painter.drawText(area, Qt::AlignCenter, tr("Imagen no disponible"));
        }
        painter.restore();


    }

private:
    void reloadImage()
    {
        QSettings config = GravityClassic::settings();
        const QString configured =
            config.value(QStringLiteral("widgets/photoPath"), QString()).toString();
        m_path = configured.isEmpty() ? QStringLiteral(":/gravity-classic/classic-lake.png")
                                      : configured;

        m_pixmap = QPixmap();
        m_isSvg = m_path.endsWith(QStringLiteral(".svg"), Qt::CaseInsensitive)
            || m_path.endsWith(QStringLiteral(".svgz"), Qt::CaseInsensitive);
        m_available = false;
        if (m_isSvg) {
            m_available = m_svg.load(m_path);
        } else {
            const QImage image = QImageReader(m_path).read();
            if (!image.isNull()) {
                m_pixmap = QPixmap::fromImage(image);
                m_available = !m_pixmap.isNull();
            }
        }
    }

    QSvgRenderer m_svg;
    QPixmap m_pixmap;
    QString m_path;
    bool m_isSvg = false;
    bool m_available = false;
};

class StatusCard final : public QWidget
{
public:
    StatusCard(SystemHealth *health, NotificationClient *notifications,
               QWidget *parent = nullptr)
        : QWidget(parent)
        , m_health(health)
        , m_notifications(notifications)
    {
        setFixedHeight(qRound(150 * WidgetScale));
        setCursor(Qt::PointingHandCursor);

        m_clear = new QToolButton(this);
        m_clear->setText(QStringLiteral("✕"));
        m_clear->setToolTip(tr("Limpiar todas las notificaciones"));
        m_clear->setCursor(Qt::PointingHandCursor);
        m_clear->setFixedSize(qRound(26 * WidgetScale), qRound(24 * WidgetScale));
        m_clear->setStyleSheet(Stellar::Ui::stellarShellTheme() ? QStringLiteral(
            "QToolButton { background: transparent; color: #b7d9dd; border: none; }"
            "QToolButton:hover { background: rgba(22,166,157,0.25); border-radius: 7px; }") : QStringLiteral(
            "QToolButton { background: transparent; color: #3f638c; border: none; }"
            "QToolButton:hover { background: rgba(42,124,240,0.16); border-radius: 7px; }"));
        connect(m_clear, &QToolButton::clicked, this, [this] {
            if (m_notifications->count() > 0)
                m_notifications->clear();
        });

        const auto updateCard = [this] {
            m_clear->setVisible(m_notifications->count() > 0);
            update();
        };
        connect(m_health, &SystemHealth::healthChanged, this, updateCard);
        connect(m_notifications, &NotificationClient::changed, this, updateCard);
        connect(m_notifications, &NotificationClient::currentChanged, this, updateCard);
        updateCard();
    }

protected:
    void resizeEvent(QResizeEvent *) override
    {
        m_clear->move(qRound(4 * WidgetScale), height() - qRound(30 * WidgetScale));
    }

    void mousePressEvent(QMouseEvent *event) override
    {
        if (event->button() == Qt::LeftButton && m_notifications->count() > 1) {
            const int logicalWidth = qRound(width() / WidgetScale);
            const int logicalHeight = qRound(height() / WidgetScale);
            const int columns = qMax(1, (logicalWidth - 78) / 9);
            for (int i = 0; i < m_notifications->count(); ++i) {
                const int row = i / columns;
                const int column = i % columns;
                const QRect marker(logicalWidth - 14 - (column + 1) * 9,
                                   logicalHeight - 14 - (row + 1) * 12, 9, 12);
                if (marker.contains((event->position() / WidgetScale).toPoint())) {
                    m_notifications->select(i);
                    event->accept();
                    return;
                }
            }
            const int next = (m_notifications->currentIndex() + 1) % m_notifications->count();
            m_notifications->select(next);
            event->accept();
            return;
        }
        QWidget::mousePressEvent(event);
    }

    void paintEvent(QPaintEvent *) override
    {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        painter.scale(WidgetScale, WidgetScale);
        const int width = qRound(this->width() / WidgetScale);
        const int height = qRound(this->height() / WidgetScale);
        Stellar::Ui::paintGlass(painter, QRectF(0, 0, width, height).adjusted(1, 1, -1, -1), 16,
                                Stellar::Ui::LightTop(), Stellar::Ui::LightBottom(),
                                Stellar::Ui::LightBorder());

        if (m_notifications->count() == 0) {
            const bool healthy = m_health->healthy();
            const QRectF circle(18, 22, 52, 52);
            painter.setBrush(healthy ? QColor(0x42, 0xc4, 0x6e, 0x2e)
                                     : QColor(0xef, 0x7b, 0x8a, 0x2e));
            painter.setPen(QPen(healthy ? QColor(0x42, 0xc4, 0x6e, 0x66)
                                         : QColor(0xef, 0x7b, 0x8a, 0x66), 1));
            painter.drawEllipse(circle);

            const QRectF inner = circle.adjusted(9, 9, -9, -9);
            QLinearGradient gradient(inner.topLeft(), inner.bottomLeft());
            gradient.setColorAt(0.0, healthy ? QColor(0x7a, 0xe6, 0xa4) : QColor(0xff, 0x9a, 0xa8));
            gradient.setColorAt(1.0, healthy ? QColor(0x2f, 0xa8, 0x5b) : QColor(0xd9, 0x44, 0x58));
            painter.setBrush(gradient);
            painter.setPen(Qt::NoPen);
            painter.drawEllipse(inner);
            painter.setPen(Qt::white);
            painter.setFont(Stellar::Ui::font(19, true));
            painter.drawText(inner, Qt::AlignCenter, healthy ? QStringLiteral("✓")
                                                             : QStringLiteral("!"));

            painter.setFont(Stellar::Ui::font(13, true));
            painter.setPen(Stellar::Ui::TextOnLight());
            painter.drawText(QRect(84, 26, width - 102, 20), Qt::AlignLeft | Qt::AlignVCenter,
                             m_health->title());

            painter.setFont(Stellar::Ui::font(10));
            painter.setPen(Stellar::Ui::TextOnLightSecondary());
            painter.drawText(QRect(84, 48, width - 102, 52),
                             Qt::AlignLeft | Qt::AlignTop | Qt::TextWordWrap,
                             m_health->detail());
            return;
        }

        const QVariantMap current = m_notifications->current();
        const QPixmap icon = Stellar::Ui::iconPixmap(
            current.value(QStringLiteral("appIcon"),
                          QStringLiteral("preferences-desktop-notification-bell")).toString(), 28);
        painter.drawPixmap(QRect(34, 12, 28, 28), icon);

        painter.setFont(Stellar::Ui::font(9, true));
        painter.setPen(Stellar::Ui::TextOnLightSecondary());
        painter.drawText(QRect(72, 9, width - 150, 14), Qt::AlignLeft | Qt::AlignVCenter,
                         current.value(QStringLiteral("appName")).toString().isEmpty()
                             ? tr("Notificación")
                             : current.value(QStringLiteral("appName")).toString());

        painter.setFont(Stellar::Ui::font(9));
        const qint64 timestamp = current.value(QStringLiteral("timestamp")).toLongLong();
        const QString time = timestamp > 0
            ? QLocale().toString(QDateTime::fromMSecsSinceEpoch(timestamp), QStringLiteral("hh:mm"))
            : QString();
        painter.drawText(QRect(width - 70, 9, 42, 14), Qt::AlignRight | Qt::AlignVCenter, time);

        painter.setFont(Stellar::Ui::font(13, true));
        painter.setPen(Stellar::Ui::TextOnLight());
        painter.drawText(QRect(72, 24, width - 86, 18), Qt::AlignLeft | Qt::AlignVCenter,
                         current.value(QStringLiteral("summary")).toString());

        painter.setFont(Stellar::Ui::font(10));
        painter.setPen(Stellar::Ui::TextOnLightSecondary());
        const int columns = qMax(1, (width - 78) / 9);
        const int rows = (m_notifications->count() + columns - 1) / columns;
        const int markersTop = height - 14 - rows * 12;
        painter.drawText(QRect(72, 44, width - 86, qMax(0, markersTop - 48)),
                         Qt::AlignLeft | Qt::AlignTop | Qt::TextWordWrap,
                         current.value(QStringLiteral("body")).toString());

        if (m_notifications->count() > 1) {
            painter.setPen(Qt::NoPen);
            for (int i = 0; i < m_notifications->count(); ++i) {
                const int row = i / columns;
                const int column = i % columns;
                const QRectF marker(width - 14 - (column + 1) * 9,
                                    height - 14 - (row + 1) * 12, 9, 12);
                painter.setBrush(i == m_notifications->currentIndex()
                                     ? Stellar::Ui::AccentStrong()
                                     : QColor(0x87, 0xa9, 0xcc));
                painter.drawEllipse(marker.center(), 3, 3);
            }
        }
    }

private:
    SystemHealth *m_health = nullptr;
    NotificationClient *m_notifications = nullptr;
    QToolButton *m_clear = nullptr;
};

} // namespace

WidgetsWindow::WidgetsWindow(SettingsController *settings, Clock *clock,
                             WeatherService *weather, StorageMonitor *storage,
                             SystemHealth *health, NotificationClient *notifications,
                             QScreen *screen, QWidget *parent)
    : QWidget(parent)
    , m_settings(settings)
    , m_clock(clock)
    , m_weather(weather)
    , m_storage(storage)
    , m_health(health)
    , m_notifications(notifications)
    , m_screen(screen)
{
    setWindowFlags(Qt::FramelessWindowHint | Qt::Tool | Qt::NoDropShadowWindowHint);
    setAttribute(Qt::WA_TranslucentBackground);
    setAttribute(Qt::WA_NoSystemBackground);
    setWindowTitle(QStringLiteral("Stellar Widgets"));
    resize(WidgetWidth, qRound(520 * WidgetScale));

    m_layout = new QVBoxLayout(this);
    m_layout->setContentsMargins(0, 0, 0, 0);
    m_layout->setSpacing(WidgetSpacing);

    connect(m_settings, &SettingsController::widgetsChanged, this, &WidgetsWindow::rebuild);
    rebuild();
}

void WidgetsWindow::applySurface()
{
    winId();
    if (QWindow *handle = windowHandle())
        Stellar::applyWidgetsSurface(handle, m_screen);
}

void WidgetsWindow::rebuild()
{
    while (QLayoutItem *item = m_layout->takeAt(0)) {
        if (QWidget *widget = item->widget()) {
            widget->hide();
            delete widget;
        }
        delete item;
    }

    const QStringList visible = m_settings->visibleWidgets();
    QVector<QWidget *> cards;
    cards.reserve(visible.size());
    for (const QString &name : visible) {
        QWidget *card = nullptr;
        if (name == QLatin1String("clock"))
            card = new ClockCard(m_clock, m_weather, this);
        else if (name == QLatin1String("performance"))
            card = new PerformanceCard(this);
        else if (name == QLatin1String("quick"))
            card = new QuickControlsCard(m_settings,this);
        else if (name == QLatin1String("photo"))
            card = new PhotoCard(this);
        else if (name == QLatin1String("storage"))
            card = new StorageCard(m_storage, this);
        else if (name == QLatin1String("status"))
            card = new StatusCard(m_health, m_notifications, this);
        if (!card)
            continue;

        if (!cards.isEmpty() && cards.last()->objectName() == "clock") m_layout->addSpacing(11);
        card->setObjectName(name);
        cards.append(card);
        m_layout->addWidget(card);
    }
    m_layout->addStretch(1);

    resize(WidgetWidth, qMax(1, m_layout->sizeHint().height()));
    applySurface();
}
