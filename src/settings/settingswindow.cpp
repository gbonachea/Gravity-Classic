#include "settingswindow.h"

#include "defaultappscontroller.h"
#include "devicescontroller.h"
#include "settingscontroller.h"
#include "systemmanager.h"
#include "systemstatus.h"

#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QDoubleSpinBox>
#include <QDateTime>
#include <QFileDialog>
#include <QFormLayout>
#include <QFrame>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QIcon>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMessageBox>
#include <QProcess>
#include <QPushButton>
#include <QScrollArea>
#include <QSignalBlocker>
#include <QSlider>
#include <QSpinBox>
#include <QStackedWidget>
#include <QStyle>
#include <QTimeZone>
#include <QTimer>
#include <QVBoxLayout>
#include <QVariantMap>

#include <functional>

namespace
{
QWidget *page()
{
    auto *widget = new QWidget;
    widget->setObjectName(QStringLiteral("settingsPage"));
    auto *layout = new QVBoxLayout(widget);
    layout->setContentsMargins(4, 12, 4, 16);
    layout->setSpacing(18);
    return widget;
}

QWidget *scrolledPage()
{
    auto *widget = new QWidget;
    widget->setObjectName(QStringLiteral("settingsPage"));
    auto *outer = new QVBoxLayout(widget);
    outer->setContentsMargins(0, 0, 0, 0);

    auto *scroll = new QScrollArea;
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);

    auto *content = new QWidget;
    content->setObjectName(QStringLiteral("settingsPage"));
    auto *layout = new QVBoxLayout(content);
    layout->setContentsMargins(4, 12, 4, 16);
    layout->setSpacing(18);
    scroll->setWidget(content);
    outer->addWidget(scroll);
    return widget;
}

QVBoxLayout *pageLayout(QWidget *widget)
{
    return qobject_cast<QVBoxLayout *>(widget->layout());
}

QGroupBox *section(const QString &title)
{
    auto *box = new QGroupBox(title);
    box->setLayout(new QFormLayout);
    return box;
}

QGroupBox *stackSection(const QString &title, QVBoxLayout **layout)
{
    auto *box = new QGroupBox(title);
    auto *boxLayout = new QVBoxLayout(box);
    if (layout)
        *layout = boxLayout;
    return box;
}

QCheckBox *check(const QString &text, bool checked, QObject *receiver,
                 const std::function<void(bool)> &setter)
{
    auto *box = new QCheckBox(text);
    box->setChecked(checked);
    QObject::connect(box, &QCheckBox::toggled, receiver, setter);
    return box;
}

QString describeDisk(const QVariantMap &disk)
{
    QStringList parts;
    parts.append(disk.value(QStringLiteral("shortName")).toString());
    const QString size = disk.value(QStringLiteral("size")).toString();
    if (!size.isEmpty())
        parts.append(size);
    const QString label = disk.value(QStringLiteral("label")).toString();
    if (!label.isEmpty())
        parts.append(label);
    const QString mount = disk.value(QStringLiteral("mountpoint")).toString();
    if (!mount.isEmpty())
        parts.append(mount);
    return parts.join(QStringLiteral(" · "));
}
} // namespace

SettingsWindow::SettingsWindow(SettingsController *settings, SystemManager *system,
                               SystemStatus *status, DevicesController *devices,
                               DefaultAppsController *defaultApps, QWidget *parent)
    : QMainWindow(parent)
    , m_settings(settings)
    , m_system(system)
    , m_status(status)
    , m_devices(devices)
    , m_defaultApps(defaultApps)
{
    setWindowTitle(tr("Centro de configuración"));
    setMinimumSize(760, 520);
    resize(900, 620);

    auto *central = new QWidget;
    central->setObjectName(QStringLiteral("settingsRoot"));
    auto *layout = new QHBoxLayout(central);
    layout->setContentsMargins(20, 18, 20, 18);
    layout->setSpacing(20);
    auto *pages = new QStackedWidget;
    auto *sidebar = new QWidget;
    sidebar->setObjectName(QStringLiteral("settingsSidebar"));
    sidebar->setFixedWidth(240);
    auto *sidebarLayout = new QVBoxLayout(sidebar);
    sidebarLayout->setContentsMargins(10, 12, 10, 10);
    sidebarLayout->setSpacing(6);
    auto *sidebarTitle = new QLabel(tr("Centro de configuración"));
    sidebarTitle->setObjectName(QStringLiteral("settingsSidebarTitle"));
    auto *navigation = new QListWidget;
    navigation->setObjectName(QStringLiteral("settingsNavigation"));
    navigation->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    navigation->setIconSize(QSize(22, 22));
    sidebarLayout->addWidget(sidebarTitle);
    sidebarLayout->addWidget(navigation, 1);
    auto *contentArea = new QWidget;
    contentArea->setObjectName(QStringLiteral("settingsContent"));
    auto *contentLayout = new QVBoxLayout(contentArea);
    contentLayout->setContentsMargins(0, 0, 0, 0);
    contentLayout->setSpacing(0);
    auto *header = new QHBoxLayout;
    auto *heading = new QLabel;
    heading->setObjectName(QStringLiteral("settingsHeading"));
    auto *apply = new QPushButton(tr("Aplicar"));
    connect(apply, &QPushButton::clicked, m_settings, &SettingsController::applyAll);
    header->addWidget(heading, 1);
    header->addWidget(apply);
    contentLayout->addLayout(header);
    auto *divider = new QFrame;
    divider->setObjectName(QStringLiteral("settingsDivider"));
    divider->setFrameShape(QFrame::HLine);
    contentLayout->addWidget(divider);
    contentLayout->addWidget(pages, 1);
    auto addPage = [pages, navigation](QWidget *content, const QString &title,
                                       const QString &iconName, bool scrollable) {
        if (scrollable) {
            auto *scroll = new QScrollArea;
            scroll->setWidgetResizable(true);
            scroll->setFrameShape(QFrame::NoFrame);
            scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
            scroll->setWidget(content);
            pages->addWidget(scroll);
        } else {
            pages->addWidget(content);
        }
        QIcon icon = QIcon::fromTheme(iconName);
        if (icon.isNull()) {
            static const QStyle::StandardPixmap fallbackIcons[] = {
                QStyle::SP_FileDialogDetailedView, QStyle::SP_DirIcon,
                QStyle::SP_DesktopIcon, QStyle::SP_DialogResetButton,
                QStyle::SP_ComputerIcon, QStyle::SP_DirHomeIcon,
                QStyle::SP_MessageBoxInformation, QStyle::SP_DriveHDIcon,
                QStyle::SP_FileIcon, QStyle::SP_FileDialogContentsView,
                QStyle::SP_DialogHelpButton
            };
            const auto fallback = navigation->count() < int(sizeof(fallbackIcons) / sizeof(fallbackIcons[0]))
                ? fallbackIcons[navigation->count()] : QStyle::SP_ComputerIcon;
            icon = QApplication::style()->standardIcon(fallback);
        }
        auto *item = new QListWidgetItem(icon, title);
        navigation->addItem(item);
    };
    addPage(createPanelPage(), tr("Panel"), QStringLiteral("preferences-system"), true);
    addPage(createMenuPage(), tr("Menú"), QStringLiteral("start-here"), true);
    addPage(createWidgetsPage(), tr("Widgets"), QStringLiteral("preferences-desktop-plasma"), true);
    addPage(createVolumePage(), tr("Volumen"), QStringLiteral("audio-volume-high"), true);
    addPage(createNetworkPage(), tr("Red"), QStringLiteral("network-wireless"), true);
    addPage(createPowerPage(), tr("Energía"), QStringLiteral("battery"), true);
    addPage(createDateTimePage(), tr("Fecha y hora"), QStringLiteral("preferences-system-time"), true);
    addPage(createAppearancePage(), tr("Apariencia"), QStringLiteral("preferences-desktop-theme"), true);
    addPage(createDisplayPage(), tr("Pantalla"), QStringLiteral("preferences-desktop-display"), true);
    addPage(createWorkspacesPage(), tr("Escritorios"), QStringLiteral("preferences-desktop"), true);
    addPage(createNotificationsPage(), tr("Notificaciones"), QStringLiteral("preferences-desktop-notification"), true);
    addPage(createDevicesPage(), tr("Dispositivos"), QStringLiteral("preferences-system-devices"), false);
    addPage(createDefaultAppsPage(), tr("Apps predeterminadas"), QStringLiteral("applications-other"), true);
    addPage(createKeyboardPage(), tr("Teclado"), QStringLiteral("input-keyboard"), true);
    addPage(createMousePage(), tr("Ratón"), QStringLiteral("input-mouse"), true);
    addPage(createTouchpadPage(), tr("Touchpad"), QStringLiteral("input-touchpad"), true);
    addPage(createSystemPage(), tr("Sistema"), QStringLiteral("computer"), true);
    layout->addWidget(sidebar);
    layout->addWidget(contentArea, 1);
    connect(navigation, &QListWidget::currentRowChanged, pages, &QStackedWidget::setCurrentIndex);
    connect(navigation, &QListWidget::currentRowChanged, this, [navigation, heading, apply](int row) {
        if (auto *item = navigation->item(row))
            heading->setText(item->text());
        apply->setVisible(row == 0);
    });
    navigation->setCurrentRow(0);
    setCentralWidget(central);

    applyStyle();
}

QWidget *SettingsWindow::createPanelPage()
{
    auto *result = page();
    auto *box = section(tr("Aspecto y comportamiento"));
    auto *form = qobject_cast<QFormLayout *>(box->layout());

    auto *height = new QSpinBox;
    height->setRange(36, 120);
    height->setValue(m_settings->panelHeight());
    connect(height, qOverload<int>(&QSpinBox::valueChanged), m_settings,
            &SettingsController::setPanelHeight);

    auto *position = new QComboBox;
    position->addItem(tr("Abajo"), QStringLiteral("bottom"));
    position->addItem(tr("Arriba"), QStringLiteral("top"));
    position->setCurrentIndex(m_settings->panelPosition() == QLatin1String("top") ? 1 : 0);
    connect(position, &QComboBox::currentIndexChanged, this, [this, position] {
        m_settings->setPanelPosition(position->currentData().toString());
    });

    auto *opacity = new QSlider(Qt::Horizontal);
    opacity->setRange(30, 100);
    opacity->setValue(m_settings->panelOpacity());
    connect(opacity, &QSlider::valueChanged, m_settings, &SettingsController::setPanelOpacity);

    form->addRow(tr("Altura"), height);
    form->addRow(tr("Posición"), position);
    form->addRow(tr("Opacidad"), opacity);
    form->addRow(check(tr("Ocultar automáticamente"), m_settings->panelAutoHide(), this,
                       [this](bool value) { m_settings->setPanelAutoHide(value); }));
    form->addRow(check(tr("Panel de borde a borde"), m_settings->panelFullWidth(), this,
                       [this](bool value) { m_settings->setPanelFullWidth(value); }));

    auto *layout = pageLayout(result);
    layout->addWidget(box);
    layout->addStretch();
    return result;
}

QWidget *SettingsWindow::createMenuPage()
{
    auto *result = page();
    auto *box = section(tr("Opciones del menú Inicio"));
    auto *form = qobject_cast<QFormLayout *>(box->layout());
    form->addRow(check(tr("Mostrar el buscador"), m_settings->menuShowSearch(), this,
                       [this](bool value) { m_settings->setMenuShowSearch(value); }));
    form->addRow(check(tr("Recordar comandos recientes"), m_settings->menuShowRecent(), this,
                       [this](bool value) { m_settings->setMenuShowRecent(value); }));

    QVBoxLayout *favoritesLayout = nullptr;
    auto *favorites = stackSection(tr("Favoritos del menú"), &favoritesLayout);
    auto *list = new QListWidget;
    list->setMaximumHeight(170);
    auto *chooser = new QComboBox;
    chooser->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    chooser->setMinimumContentsLength(24);
    auto *add = new QPushButton(tr("Añadir"));
    auto *remove = new QPushButton(tr("Quitar"));
    auto *up = new QPushButton(tr("Subir"));
    auto *down = new QPushButton(tr("Bajar"));

    auto *chooserRow = new QHBoxLayout;
    chooserRow->addWidget(chooser, 1);
    chooserRow->addWidget(add);
    chooserRow->addWidget(remove);
    chooserRow->addWidget(up);
    chooserRow->addWidget(down);
    favoritesLayout->addWidget(list);
    favoritesLayout->addLayout(chooserRow);

    auto refreshFavorites = [this, list, chooser]() {
        list->clear();
        const QStringList favorites = m_settings->menuFavorites();
        for (const QString &file : favorites) {
            auto *item = new QListWidgetItem(m_settings->appName(file));
            item->setData(Qt::UserRole, file);
            list->addItem(item);
        }

        chooser->clear();
        const QVariantList choices = m_settings->appChoices();
        for (const QVariant &value : choices) {
            const QVariantMap choice = value.toMap();
            chooser->addItem(choice.value(QStringLiteral("name")).toString(),
                             choice.value(QStringLiteral("file")).toString());
        }
    };
    connect(m_settings, &SettingsController::menuFavoritesChanged, this, refreshFavorites);
    connect(add, &QPushButton::clicked, this, [this, chooser] {
        const QString file = chooser->currentData().toString();
        if (!file.isEmpty() && !m_settings->isFavorite(file))
            m_settings->toggleFavorite(file);
    });
    connect(remove, &QPushButton::clicked, this, [this, list] {
        if (QListWidgetItem *item = list->currentItem())
            m_settings->toggleFavorite(item->data(Qt::UserRole).toString());
    });
    connect(up, &QPushButton::clicked, this, [this, list] {
        if (QListWidgetItem *item = list->currentItem())
            m_settings->moveFavorite(item->data(Qt::UserRole).toString(), -1);
    });
    connect(down, &QPushButton::clicked, this, [this, list] {
        if (QListWidgetItem *item = list->currentItem())
            m_settings->moveFavorite(item->data(Qt::UserRole).toString(), 1);
    });
    refreshFavorites();

    auto *apply = new QPushButton(tr("Aplicar y reiniciar el menú"));
    connect(apply, &QPushButton::clicked, m_settings, &SettingsController::applyAll);
    auto *layout = pageLayout(result);
    layout->addWidget(box);
    layout->addWidget(favorites);
    layout->addWidget(apply, 0, Qt::AlignLeft);
    layout->addStretch();
    return result;
}

QWidget *SettingsWindow::createWidgetsPage()
{
    auto *result = page();
    auto *box = section(tr("Widgets flotantes"));
    auto *form = qobject_cast<QFormLayout *>(box->layout());

    form->addRow(check(tr("Reloj y clima"), m_settings->widgetClock(), this,
                       [this](bool value) { m_settings->setWidgetClock(value); }));
    form->addRow(check(tr("Almacenamiento"), m_settings->widgetStorage(), this,
                       [this](bool value) { m_settings->setWidgetStorage(value); }));
    form->addRow(check(tr("Estado del sistema"), m_settings->widgetStatus(), this,
                       [this](bool value) { m_settings->setWidgetStatus(value); }));

    auto *weather = section(tr("Clima"));
    auto *weatherForm = qobject_cast<QFormLayout *>(weather->layout());
    auto *city = new QComboBox;
    city->setEditable(true);
    city->addItem(m_settings->weatherCity());
    city->setCurrentText(m_settings->weatherCity());
    connect(city->lineEdit(), &QLineEdit::editingFinished, this, [this, city] {
        m_settings->setWeatherCity(city->currentText());
    });
    connect(city, &QComboBox::textActivated, m_settings, &SettingsController::setWeatherCity);
    weatherForm->addRow(tr("Ciudad"), city);
    weatherForm->addRow(check(tr("Ubicación automática"), m_settings->weatherAutoLocate(), this,
                              [this](bool value) { m_settings->setWeatherAutoLocate(value); }));

    auto *layout = pageLayout(result);
    layout->addWidget(box);
    layout->addWidget(weather);
    layout->addStretch();
    return result;
}

QWidget *SettingsWindow::createVolumePage()
{
    auto *result = page();
    auto *box = section(tr("Salida de audio"));
    auto *form = qobject_cast<QFormLayout *>(box->layout());
    auto *volume = new QSlider(Qt::Horizontal);
    volume->setRange(0, 100);
    auto *value = new QLabel;
    auto *row = new QHBoxLayout;
    row->addWidget(volume, 1);
    row->addWidget(value);
    auto *mute = new QCheckBox(tr("Silenciar"));
    auto *status = new QLabel;
    form->addRow(tr("Volumen"), row);
    form->addRow(mute);
    form->addRow(status);
    auto refresh = [this, volume, value, mute, status] {
        const bool available = m_system->volumeAvailable();
        volume->setEnabled(available);
        mute->setEnabled(available);
        if (!volume->isSliderDown()) {
            const QSignalBlocker blocker(volume);
            volume->setValue(qMax(0, m_system->volume()));
        }
        const QSignalBlocker blocker(mute);
        mute->setChecked(m_system->muted());
        value->setText(available ? tr("%1 %").arg(m_system->volume()) : tr("No disponible"));
        status->setText(available ? tr("Salida de audio predeterminada")
                                  : tr("No se detectó un servicio de audio disponible."));
    };
    connect(volume, &QSlider::valueChanged, value, [value](int n) { value->setText(QString::number(n) + QStringLiteral(" %")); });
    connect(volume, &QSlider::valueChanged, this, [this, volume](int n) {
        if (!volume->isSliderDown())
            m_system->setVolume(n);
    });
    connect(volume, &QSlider::sliderReleased, this, [this, volume] { m_system->setVolume(volume->value()); });
    connect(mute, &QCheckBox::clicked, m_system, &SystemManager::toggleMute);
    connect(m_system, &SystemManager::volumeChanged, this, refresh);
    connect(m_system, &SystemManager::volumeAvailableChanged, this, refresh);
    connect(m_system, &SystemManager::mutedChanged, this, refresh);
    refresh();
    m_system->refreshVolume();
    auto *layout = pageLayout(result);
    layout->addWidget(box);
    layout->addStretch();
    return result;
}

QWidget *SettingsWindow::createNetworkPage()
{
    auto *result = page();
    QVBoxLayout *content = nullptr;
    auto *box = stackSection(tr("Conexiones de red"), &content);
    auto *status = new QLabel;
    auto *wifi = new QCheckBox(tr("Activar Wi-Fi"));
    auto *networks = new QListWidget;
    networks->setMinimumHeight(140);
    auto *scan = new QPushButton(tr("Buscar redes"));
    content->addWidget(status);
    content->addWidget(wifi);
    content->addWidget(networks);
    content->addWidget(scan, 0, Qt::AlignLeft);
    auto refresh = [this, status, wifi, networks, scan] {
        const bool available = m_system->networkManagerAvailable();
        status->setText(available ? tr("Estado: %1").arg(m_system->connectivity())
                                  : tr("NetworkManager no está disponible."));
        const QSignalBlocker blocker(wifi);
        wifi->setChecked(m_system->wifiEnabled());
        wifi->setEnabled(available);
        scan->setEnabled(available && m_system->wifiEnabled() && !m_system->scanning());
        networks->clear();
        for (const QVariant &item : m_system->wifiNetworks()) {
            const QVariantMap network = item.toMap();
            networks->addItem(tr("%1 — señal %2 %").arg(network.value(QStringLiteral("ssid")).toString())
                                  .arg(network.value(QStringLiteral("strength")).toInt()));
        }
    };
    connect(wifi, &QCheckBox::clicked, m_system, &SystemManager::setWifiEnabled);
    connect(scan, &QPushButton::clicked, m_system, &SystemManager::scanWifi);
    connect(m_system, &SystemManager::networkManagerAvailableChanged, this, refresh);
    connect(m_system, &SystemManager::wifiEnabledChanged, this, refresh);
    connect(m_system, &SystemManager::connectivityChanged, this, refresh);
    connect(m_system, &SystemManager::wifiNetworksChanged, this, refresh);
    connect(m_system, &SystemManager::scanningChanged, this, refresh);
    refresh();
    m_system->refreshNetworks();
    auto *layout = pageLayout(result);
    layout->addWidget(box);
    auto *hint = new QLabel(tr("Para conectarte a una red, utiliza el menú Wi-Fi del panel."));
    hint->setWordWrap(true);
    layout->addWidget(hint);
    layout->addStretch();
    return result;
}

QWidget *SettingsWindow::createPowerPage()
{
    auto *result = page();
    auto *box = section(tr("Batería y energía"));
    auto *form = qobject_cast<QFormLayout *>(box->layout());
    auto *battery = new QLabel;
    auto *profile = new QComboBox;
    auto *message = new QLabel(tr("Consultando perfiles de energía…"));
    message->setWordWrap(true);
    form->addRow(tr("Batería"), battery);
    form->addRow(tr("Perfil"), profile);
    form->addRow(message);
    auto refreshBattery = [this, battery] {
        battery->setText(m_status->hasBattery()
                             ? tr("%1 % — %2").arg(m_status->batteryLevel())
                                   .arg(m_status->charging() ? tr("cargando") : tr("sin cargar"))
                             : tr("No se detectó batería"));
    };
    connect(m_status, &SystemStatus::statusChanged, this, refreshBattery);
    refreshBattery();
    profile->setEnabled(false);
    auto *probe = new QProcess(result);
    connect(probe, qOverload<int, QProcess::ExitStatus>(&QProcess::finished), result,
            [probe, profile, message](int code, QProcess::ExitStatus status) {
        const QString current = QString::fromUtf8(probe->readAllStandardOutput()).trimmed();
        if (status != QProcess::NormalExit || code != 0 || current.isEmpty()) {
            message->setText(QObject::tr("El servicio de perfiles de energía no está disponible."));
            return;
        }
        const QSignalBlocker blocker(profile);
        profile->addItem(QObject::tr("Ahorro de energía"), QStringLiteral("power-saver"));
        profile->addItem(QObject::tr("Equilibrado"), QStringLiteral("balanced"));
        profile->addItem(QObject::tr("Alto rendimiento"), QStringLiteral("performance"));
        const int index = profile->findData(current);
        if (index < 0) {
            profile->addItem(current, current);
            profile->setCurrentIndex(profile->count() - 1);
        } else {
            profile->setCurrentIndex(index);
        }
        profile->setEnabled(true);
        message->setText(QObject::tr("Los perfiles disponibles dependen del equipo."));
    });
    connect(probe, &QProcess::errorOccurred, result, [message](QProcess::ProcessError) {
        message->setText(QObject::tr("El servicio de perfiles de energía no está disponible."));
    });
    connect(profile, &QComboBox::activated, result, [result, profile, message](int index) {
        auto *process = new QProcess(result);
        process->setProgram(QStringLiteral("powerprofilesctl"));
        process->setArguments({QStringLiteral("set"), profile->itemData(index).toString()});
        connect(process, qOverload<int, QProcess::ExitStatus>(&QProcess::finished), result,
                [process, message](int code, QProcess::ExitStatus status) {
            message->setText(status == QProcess::NormalExit && code == 0
                                 ? QObject::tr("Perfil actualizado.")
                                 : QObject::tr("No se pudo cambiar el perfil de energía."));
            process->deleteLater();
        });
        process->start();
    });
    probe->start(QStringLiteral("powerprofilesctl"), {QStringLiteral("get")});
    auto *layout = pageLayout(result);
    layout->addWidget(box);
    layout->addStretch();
    return result;
}

QWidget *SettingsWindow::createDateTimePage()
{
    auto *result = page();
    auto *box = section(tr("Fecha y hora del sistema"));
    auto *form = qobject_cast<QFormLayout *>(box->layout());
    auto *current = new QLabel;
    auto *zone = new QLabel;
    form->addRow(tr("Fecha y hora"), current);
    form->addRow(tr("Zona horaria"), zone);
    auto refresh = [current, zone] {
        current->setText(QLocale().toString(QDateTime::currentDateTime(), QLocale::LongFormat));
        zone->setText(QString::fromUtf8(QTimeZone::systemTimeZoneId()));
    };
    auto *timer = new QTimer(result);
    connect(timer, &QTimer::timeout, result, refresh);
    timer->start(1000);
    refresh();
    auto *layout = pageLayout(result);
    layout->addWidget(box);
    auto *hint = new QLabel(tr("La fecha, la hora y la zona horaria se configuran mediante las herramientas del sistema."));
    hint->setWordWrap(true);
    layout->addWidget(hint);
    layout->addStretch();
    return result;
}

QWidget *SettingsWindow::createAppearancePage()
{
    auto *result = page();
    auto *box = section(tr("Tema y escritorio"));
    auto *form = qobject_cast<QFormLayout *>(box->layout());

    auto *wallpaper = new QPushButton(tr("Elegir fondo de pantalla…"));
    connect(wallpaper, &QPushButton::clicked, this, [this] {
        const QString path = QFileDialog::getOpenFileName(
            this, tr("Elegir fondo"), m_settings->wallpaper(),
            tr("Imágenes (*.png *.jpg *.jpeg *.webp *.bmp)"));
        if (!path.isEmpty())
            m_settings->setWallpaper(path);
    });

    auto *icons = new QComboBox;
    icons->addItems(m_settings->listIconThemes());
    icons->setCurrentText(m_settings->iconTheme());
    connect(icons, &QComboBox::currentTextChanged, m_settings, &SettingsController::setIconTheme);
    auto *cursors = new QComboBox;
    cursors->addItems(m_settings->listCursorThemes());
    cursors->setCurrentText(m_settings->cursorTheme());
    connect(cursors, &QComboBox::currentTextChanged, m_settings,
            &SettingsController::setCursorTheme);

    form->addRow(tr("Fondo"), wallpaper);
    form->addRow(tr("Iconos"), icons);
    form->addRow(tr("Cursor"), cursors);
    form->addRow(check(tr("Mostrar Equipo"), m_settings->desktopShowComputer(), this,
                       [this](bool value) { m_settings->setDesktopShowComputer(value); }));
    form->addRow(check(tr("Mostrar carpeta personal"), m_settings->desktopShowUser(), this,
                       [this](bool value) { m_settings->setDesktopShowUser(value); }));
    form->addRow(check(tr("Mostrar papelera"), m_settings->desktopShowTrash(), this,
                       [this](bool value) { m_settings->setDesktopShowTrash(value); }));
    auto *layout = pageLayout(result);
    layout->addWidget(box);
    layout->addStretch();
    return result;
}

QWidget *SettingsWindow::createDisplayPage()
{
    auto *result = page();
    auto *box = section(tr("Pantalla"));
    auto *form = qobject_cast<QFormLayout *>(box->layout());

    auto *output = new QLabel;
    auto *currentMode = new QLabel;
    auto *modeChooser = new QComboBox;
    auto *applyMode = new QPushButton(tr("Aplicar resolución"));
    auto *modeRow = new QHBoxLayout;
    modeRow->addWidget(modeChooser, 1);
    modeRow->addWidget(applyMode);

    auto *brightness = new QSlider(Qt::Horizontal);
    brightness->setRange(5, 100);
    auto *brightnessValue = new QLabel;
    auto *brightnessRow = new QHBoxLayout;
    brightnessRow->addWidget(brightness, 1);
    brightnessRow->addWidget(brightnessValue);

    form->addRow(tr("Salida activa"), output);
    form->addRow(tr("Modo actual"), currentMode);
    form->addRow(tr("Cambiar modo"), modeRow);
    form->addRow(tr("Brillo"), brightnessRow);

    auto *refresh = new QPushButton(tr("Volver a detectar"));
    connect(refresh, &QPushButton::clicked, m_settings, &SettingsController::refreshDisplayInfo);

    auto refreshDisplay = [this, output, currentMode, modeChooser, applyMode, brightness,
                           brightnessValue]() {
        const QString outputName = m_settings->primaryDisplayOutput();
        output->setText(outputName.isEmpty() ? tr("No detectada") : outputName);
        const QString label = m_settings->currentDisplayModeLabel();
        currentMode->setText(label.isEmpty() ? tr("No disponible") : label);

        const QSignalBlocker blocker(modeChooser);
        modeChooser->clear();
        const QVariantList modes = m_settings->displayModes();
        for (const QVariant &value : modes) {
            const QVariantMap mode = value.toMap();
            modeChooser->addItem(mode.value(QStringLiteral("name")).toString(),
                                 mode.value(QStringLiteral("id")).toString());
            if (mode.value(QStringLiteral("current")).toBool())
                modeChooser->setCurrentIndex(modeChooser->count() - 1);
        }
        modeChooser->setEnabled(!modes.isEmpty());
        applyMode->setEnabled(!modes.isEmpty() && !outputName.isEmpty());

        const bool available = m_settings->brightnessAvailable();
        brightness->setEnabled(available);
        brightness->setValue(available ? m_settings->brightness() : 100);
        brightnessValue->setText(available
                                     ? tr("%1 %").arg(brightness->value())
                                     : tr("No disponible"));
    };

    connect(m_settings, &SettingsController::displayChanged, this, refreshDisplay);
    connect(m_settings, &SettingsController::brightnessChanged, this, refreshDisplay);
    connect(brightness, &QSlider::valueChanged, this, [brightnessValue](int value) {
        brightnessValue->setText(tr("%1 %").arg(value));
    });
    connect(brightness, &QSlider::sliderReleased, this, [this, brightness] {
        m_settings->setBrightness(brightness->value());
    });
    connect(applyMode, &QPushButton::clicked, this, [this, modeChooser] {
        m_settings->setDisplayMode(m_settings->primaryDisplayOutput(),
                                   modeChooser->currentData().toString());
    });

    refreshDisplay();

    auto *layout = pageLayout(result);
    layout->addWidget(box);
    layout->addWidget(refresh, 0, Qt::AlignLeft);
    layout->addStretch();
    return result;
}

QWidget *SettingsWindow::createWorkspacesPage()
{
    auto *result = page();
    auto *box = stackSection(tr("Escritorios de trabajo"), nullptr);
    auto *boxLayout = qobject_cast<QVBoxLayout *>(box->layout());

    auto *info = new QLabel;
    info->setWordWrap(true);
    auto *list = new QListWidget;
    list->setMaximumHeight(180);

    auto *create = new QPushButton(tr("Crear"));
    auto *remove = new QPushButton(tr("Eliminar"));
    auto *activate = new QPushButton(tr("Activar"));
    auto *shortcuts = new QPushButton(tr("Instalar atajos"));
    auto *buttons = new QHBoxLayout;
    buttons->addWidget(create);
    buttons->addWidget(remove);
    buttons->addWidget(activate);
    buttons->addWidget(shortcuts);
    buttons->addStretch();

    boxLayout->addWidget(info);
    boxLayout->addWidget(list);
    boxLayout->addLayout(buttons);

    auto refreshWorkspaces = [this, info, list, create, remove, activate, shortcuts]() {
        list->clear();
        const QVariantList workspaces = m_settings->workspaces();
        for (const QVariant &value : workspaces) {
            const QVariantMap workspace = value.toMap();
            QString text = workspace.value(QStringLiteral("name")).toString();
            if (workspace.value(QStringLiteral("current")).toBool())
                text += tr("  (activo)");
            auto *item = new QListWidgetItem(text);
            item->setData(Qt::UserRole, workspace.value(QStringLiteral("id")).toString());
            list->addItem(item);
            if (workspace.value(QStringLiteral("current")).toBool())
                list->setCurrentItem(item);
        }

        const bool available = m_settings->workspacesAvailable();
        if (available) {
            info->setText(tr("Backend: %1 · %2 escritorios")
                              .arg(m_settings->workspaceBackend())
                              .arg(m_settings->workspaceCount()));
        } else {
            info->setText(tr("El compositor actual (labwc) no expone una API de "
                             "escritorios. Puede cambiar de escritorio con los atajos "
                             "del propio compositor."));
        }
        create->setEnabled(available && m_settings->workspacesCreatable());
        remove->setEnabled(available && m_settings->workspacesRemovable()
                           && list->count() > 1);
        activate->setEnabled(available && list->count() > 0);
        shortcuts->setEnabled(available && m_settings->workspaceShortcutsAvailable());
    };

    connect(m_settings, &SettingsController::workspacesChanged, this, refreshWorkspaces);
    connect(create, &QPushButton::clicked, this, [this] {
        m_settings->createWorkspace();
    });
    connect(remove, &QPushButton::clicked, this, [this, list] {
        if (QListWidgetItem *item = list->currentItem())
            m_settings->removeWorkspace(item->data(Qt::UserRole).toString());
    });
    connect(activate, &QPushButton::clicked, this, [this, list] {
        if (QListWidgetItem *item = list->currentItem())
            m_settings->activateWorkspace(item->data(Qt::UserRole).toString());
    });
    connect(shortcuts, &QPushButton::clicked, this, [this] {
        if (m_settings->enableWorkspaceShortcuts()) {
            QMessageBox::information(
                this, tr("Atajos de escritorio"),
                tr("Atajos instalados:\n\n%1: escritorio siguiente\n%2: escritorio anterior")
                    .arg(m_settings->workspaceShortcutNext(),
                         m_settings->workspaceShortcutPrevious()));
        }
    });
    refreshWorkspaces();

    auto *layout = pageLayout(result);
    layout->addWidget(box);
    layout->addStretch();
    return result;
}

QWidget *SettingsWindow::createNotificationsPage()
{
    auto *result = page();
    auto *box = section(tr("Notificaciones"));
    auto *form = qobject_cast<QFormLayout *>(box->layout());
    form->addRow(check(tr("Silenciar todas las notificaciones"),
                       m_settings->notificationsMuted(), this,
                       [this](bool value) { m_settings->setNotificationsMuted(value); }));
    form->addRow(check(tr("Mostrar icono en el panel"),
                       m_settings->notificationsTrayIcon(), this,
                       [this](bool value) { m_settings->setNotificationsTrayIcon(value); }));
    form->addRow(check(tr("Mostrar ventanas emergentes"),
                       m_settings->notificationsPopup(), this,
                       [this](bool value) { m_settings->setNotificationsPopup(value); }));

    auto *hint = new QLabel(tr("El demonio de notificaciones aplica estos cambios al "
                               "instante; no es necesario reiniciar la sesión."));
    hint->setWordWrap(true);

    auto *layout = pageLayout(result);
    layout->addWidget(box);
    layout->addWidget(hint);
    layout->addStretch();
    return result;
}

QWidget *SettingsWindow::createDevicesPage()
{
    auto *result = scrolledPage();
    auto *scroll = result->findChild<QScrollArea *>();
    auto *layout = qobject_cast<QVBoxLayout *>(scroll->widget()->layout());

    QVBoxLayout *printersLayout = nullptr;
    auto *printers = stackSection(tr("Impresoras"), &printersLayout);
    auto *printerList = new QListWidget;
    printerList->setMaximumHeight(110);
    auto *printerRefresh = new QPushButton(tr("Actualizar"));
    auto *printerSettings = new QPushButton(tr("Configurar…"));
    auto *printerButtons = new QHBoxLayout;
    printerButtons->addWidget(printerRefresh);
    printerButtons->addWidget(printerSettings);
    printerButtons->addStretch();
    printersLayout->addWidget(printerList);
    printersLayout->addLayout(printerButtons);

    QVBoxLayout *bluetoothLayout = nullptr;
    auto *bluetooth = stackSection(tr("Bluetooth"), &bluetoothLayout);
    auto *bluetoothStatus = new QLabel;
    auto *bluetoothList = new QListWidget;
    bluetoothList->setMaximumHeight(130);
    auto *bluetoothToggle = new QCheckBox(tr("Activar Bluetooth"));
    auto *bluetoothScan = new QPushButton(tr("Buscar dispositivos"));
    auto *bluetoothRefresh = new QPushButton(tr("Actualizar"));
    auto *bluetoothConnect = new QPushButton(tr("Conectar"));
    auto *bluetoothDisconnect = new QPushButton(tr("Desconectar"));
    auto *bluetoothButtons = new QHBoxLayout;
    bluetoothButtons->addWidget(bluetoothToggle);
    bluetoothButtons->addWidget(bluetoothScan);
    bluetoothButtons->addWidget(bluetoothRefresh);
    bluetoothButtons->addStretch();
    auto *bluetoothButtons2 = new QHBoxLayout;
    bluetoothButtons2->addWidget(bluetoothConnect);
    bluetoothButtons2->addWidget(bluetoothDisconnect);
    bluetoothButtons2->addStretch();
    bluetoothLayout->addWidget(bluetoothStatus);
    bluetoothLayout->addWidget(bluetoothList);
    bluetoothLayout->addLayout(bluetoothButtons);
    bluetoothLayout->addLayout(bluetoothButtons2);

    QVBoxLayout *camerasLayout = nullptr;
    auto *cameras = stackSection(tr("Cámaras"), &camerasLayout);
    auto *cameraList = new QListWidget;
    cameraList->setMaximumHeight(90);
    auto *cameraRefresh = new QPushButton(tr("Actualizar"));
    auto *cameraOpen = new QPushButton(tr("Abrir cámara"));
    auto *cameraButtons = new QHBoxLayout;
    cameraButtons->addWidget(cameraRefresh);
    cameraButtons->addWidget(cameraOpen);
    cameraButtons->addStretch();
    camerasLayout->addWidget(cameraList);
    camerasLayout->addLayout(cameraButtons);

    QVBoxLayout *disksLayout = nullptr;
    auto *disks = stackSection(tr("Discos y unidades"), &disksLayout);
    auto *diskList = new QListWidget;
    diskList->setMaximumHeight(150);
    auto *diskRefresh = new QPushButton(tr("Actualizar"));
    auto *diskMount = new QPushButton(tr("Montar"));
    auto *diskUnmount = new QPushButton(tr("Desmontar"));
    auto *diskEject = new QPushButton(tr("Expulsar"));
    auto *diskButtons = new QHBoxLayout;
    diskButtons->addWidget(diskRefresh);
    diskButtons->addWidget(diskMount);
    diskButtons->addWidget(diskUnmount);
    diskButtons->addWidget(diskEject);
    diskButtons->addStretch();
    disksLayout->addWidget(diskList);
    disksLayout->addLayout(diskButtons);

    auto refreshPrinters = [this, printerList]() {
        printerList->clear();
        const QVariantList printers = m_devices->printers();
        for (const QVariant &value : printers) {
            const QVariantMap printer = value.toMap();
            QString text = printer.value(QStringLiteral("name")).toString();
            const QString status = printer.value(QStringLiteral("status")).toString();
            if (!status.isEmpty())
                text += QStringLiteral(" — ") + status;
            if (printer.value(QStringLiteral("isDefault")).toBool())
                text += tr(" (predeterminada)");
            printerList->addItem(text);
        }
    };

    auto refreshBluetooth = [this, bluetoothStatus, bluetoothList, bluetoothToggle]() {
        const bool available = m_devices->bluetoothAvailable();
        const bool enabled = m_devices->bluetoothEnabled();
        bluetoothStatus->setText(available
                                     ? (enabled ? tr("Activado") : tr("Desactivado"))
                                     : tr("Adaptador no disponible"));
        const QSignalBlocker blocker(bluetoothToggle);
        bluetoothToggle->setChecked(enabled);
        bluetoothToggle->setEnabled(available);

        bluetoothList->clear();
        const QVariantList devices = m_devices->bluetoothDevices();
        for (const QVariant &value : devices) {
            const QVariantMap device = value.toMap();
            QString text = device.value(QStringLiteral("name")).toString();
            if (text.isEmpty())
                text = device.value(QStringLiteral("address")).toString();
            if (device.value(QStringLiteral("connected")).toBool())
                text += tr("  (conectado)");
            auto *item = new QListWidgetItem(text);
            item->setData(Qt::UserRole, device.value(QStringLiteral("address")).toString());
            bluetoothList->addItem(item);
        }
    };

    auto refreshCameras = [this, cameraList]() {
        cameraList->clear();
        const QVariantList cameras = m_devices->cameras();
        for (const QVariant &value : cameras) {
            const QVariantMap camera = value.toMap();
            auto *item = new QListWidgetItem(
                camera.value(QStringLiteral("name")).toString()
                + QStringLiteral(" — ")
                + camera.value(QStringLiteral("device")).toString());
            item->setData(Qt::UserRole, camera.value(QStringLiteral("device")).toString());
            cameraList->addItem(item);
        }
    };

    auto refreshDisks = [this, diskList]() {
        diskList->clear();
        const QVariantList disks = m_devices->disks();
        for (const QVariant &value : disks) {
            const QVariantMap disk = value.toMap();
            auto *item = new QListWidgetItem(describeDisk(disk));
            item->setData(Qt::UserRole, disk.value(QStringLiteral("name")).toString());
            diskList->addItem(item);
        }
    };

    connect(m_devices, &DevicesController::printersChanged, this, refreshPrinters);
    connect(m_devices, &DevicesController::bluetoothChanged, this, refreshBluetooth);
    connect(m_devices, &DevicesController::camerasChanged, this, refreshCameras);
    connect(m_devices, &DevicesController::disksChanged, this, refreshDisks);

    connect(printerRefresh, &QPushButton::clicked, m_devices, &DevicesController::refreshPrinters);
    connect(printerSettings, &QPushButton::clicked, m_devices,
            &DevicesController::openPrinterSettings);
    connect(bluetoothToggle, &QCheckBox::toggled, m_devices,
            &DevicesController::setBluetoothEnabled);
    connect(bluetoothScan, &QPushButton::clicked, m_devices, &DevicesController::scanBluetooth);
    connect(bluetoothRefresh, &QPushButton::clicked, m_devices,
            &DevicesController::refreshBluetooth);
    connect(bluetoothConnect, &QPushButton::clicked, this, [this, bluetoothList] {
        if (QListWidgetItem *item = bluetoothList->currentItem())
            m_devices->connectBluetooth(item->data(Qt::UserRole).toString());
    });
    connect(bluetoothDisconnect, &QPushButton::clicked, this, [this, bluetoothList] {
        if (QListWidgetItem *item = bluetoothList->currentItem())
            m_devices->disconnectBluetooth(item->data(Qt::UserRole).toString());
    });
    connect(cameraRefresh, &QPushButton::clicked, m_devices, &DevicesController::refreshCameras);
    connect(cameraOpen, &QPushButton::clicked, this, [this, cameraList] {
        if (QListWidgetItem *item = cameraList->currentItem())
            m_devices->openCamera(item->data(Qt::UserRole).toString());
    });
    connect(diskRefresh, &QPushButton::clicked, m_devices, &DevicesController::refreshDisks);
    connect(diskMount, &QPushButton::clicked, this, [this, diskList] {
        if (QListWidgetItem *item = diskList->currentItem())
            m_devices->mountDisk(item->data(Qt::UserRole).toString());
    });
    connect(diskUnmount, &QPushButton::clicked, this, [this, diskList] {
        if (QListWidgetItem *item = diskList->currentItem())
            m_devices->unmountDisk(item->data(Qt::UserRole).toString());
    });
    connect(diskEject, &QPushButton::clicked, this, [this, diskList] {
        if (QListWidgetItem *item = diskList->currentItem())
            m_devices->ejectDisk(item->data(Qt::UserRole).toString());
    });

    layout->addWidget(printers);
    layout->addWidget(bluetooth);
    layout->addWidget(cameras);
    layout->addWidget(disks);
    layout->addStretch();

    refreshPrinters();
    refreshBluetooth();
    refreshCameras();
    refreshDisks();
    return result;
}

QWidget *SettingsWindow::createDefaultAppsPage()
{
    auto *result = page();
    auto *box = stackSection(tr("Aplicaciones predeterminadas"), nullptr);
    auto *boxLayout = qobject_cast<QVBoxLayout *>(box->layout());

    auto *openSystem = new QPushButton(tr("Abrir preferencias del sistema"));
    connect(openSystem, &QPushButton::clicked, m_defaultApps,
            &DefaultAppsController::openSystemSettings);

    auto rebuild = [this, boxLayout]() {
        while (QLayoutItem *item = boxLayout->takeAt(0)) {
            if (QWidget *widget = item->widget())
                delete widget;
            delete item;
        }

        auto *hint = new QLabel(tr("Elija qué aplicación abre cada tipo de archivo o enlace."));
        hint->setWordWrap(true);
        boxLayout->addWidget(hint);

        const QVariantList categories = m_defaultApps->categories();
        for (const QVariant &value : categories) {
            const QVariantMap category = value.toMap();
            auto *row = new QWidget;
            auto *rowLayout = new QHBoxLayout(row);
            rowLayout->setContentsMargins(0, 0, 0, 0);
            auto *label = new QLabel(category.value(QStringLiteral("label")).toString());
            label->setMinimumWidth(210);
            auto *combo = new QComboBox;
            combo->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
            combo->setMinimumContentsLength(24);

            const QString current = category.value(QStringLiteral("current")).toString();
            const QVariantList choices = category.value(QStringLiteral("choices")).toList();
            {
                const QSignalBlocker blocker(combo);
                for (const QVariant &choiceValue : choices) {
                    const QVariantMap choice = choiceValue.toMap();
                    const QString file = choice.value(QStringLiteral("file")).toString();
                    combo->addItem(choice.value(QStringLiteral("name")).toString(), file);
                    if (!current.isEmpty() && file == current)
                        combo->setCurrentIndex(combo->count() - 1);
                }
            }

            const QString categoryId = category.value(QStringLiteral("id")).toString();
            connect(combo, &QComboBox::currentIndexChanged, this,
                    [this, categoryId, combo](int) {
                        const QString file = combo->currentData().toString();
                        if (!file.isEmpty())
                            m_defaultApps->setDefault(categoryId, file);
                    });

            rowLayout->addWidget(label);
            rowLayout->addWidget(combo, 1);
            boxLayout->addWidget(row);
        }
        if (categories.isEmpty())
            boxLayout->addWidget(new QLabel(tr("No se detectaron aplicaciones instaladas.")));
    };

    connect(m_defaultApps, &DefaultAppsController::categoriesChanged, this, rebuild,
            Qt::QueuedConnection);
    rebuild();

    auto *layout = pageLayout(result);
    layout->addWidget(box);
    layout->addWidget(openSystem, 0, Qt::AlignLeft);
    layout->addStretch();
    return result;
}

QWidget *SettingsWindow::createKeyboardPage()
{
    auto *result = page();
    auto *keyboard = section(tr("Teclado"));
    auto *form = qobject_cast<QFormLayout *>(keyboard->layout());
    auto *delay = new QSpinBox;
    delay->setRange(100, 1000);
    delay->setValue(m_settings->repeatDelay());
    connect(delay, qOverload<int>(&QSpinBox::valueChanged), m_settings,
            &SettingsController::setRepeatDelay);
    auto *rate = new QSpinBox;
    rate->setRange(10, 100);
    rate->setValue(m_settings->repeatRate());
    connect(rate, qOverload<int>(&QSpinBox::valueChanged), m_settings,
            &SettingsController::setRepeatRate);
    form->addRow(tr("Retardo de repetición"), delay);
    form->addRow(tr("Velocidad de repetición"), rate);

    auto *layout = pageLayout(result);
    layout->addWidget(keyboard);
    auto *hint = new QLabel(tr("Estos ajustes se guardan mediante GSettings; su aplicación depende del compositor de la sesión."));
    hint->setWordWrap(true);
    layout->addWidget(hint);
    layout->addStretch();
    return result;
}

QWidget *SettingsWindow::createMousePage()
{
    auto *result = page();
    auto *mouse = section(tr("Ratón"));
    auto *form = qobject_cast<QFormLayout *>(mouse->layout());
    auto *speed = new QDoubleSpinBox;
    speed->setRange(-1.0, 1.0);
    speed->setSingleStep(0.1);
    speed->setDecimals(1);
    speed->setValue(m_settings->mouseSpeed());
    connect(speed, qOverload<double>(&QDoubleSpinBox::valueChanged),
            m_settings, &SettingsController::setMouseSpeed);
    form->addRow(tr("Velocidad del puntero"), speed);
    form->addRow(check(tr("Desplazamiento natural"), m_settings->mouseNaturalScroll(), this,
                       [this](bool value) { m_settings->setMouseNaturalScroll(value); }));
    auto *layout = pageLayout(result);
    layout->addWidget(mouse);
    auto *hint = new QLabel(tr("Estos ajustes se guardan mediante GSettings; su aplicación depende del compositor de la sesión."));
    hint->setWordWrap(true);
    layout->addWidget(hint);
    layout->addStretch();
    return result;
}

QWidget *SettingsWindow::createTouchpadPage()
{
    auto *result = page();
    auto *touchpad = section(tr("Touchpad"));
    auto *touchForm = qobject_cast<QFormLayout *>(touchpad->layout());
    touchForm->addRow(check(tr("Activado"), m_settings->touchpadEnabled(), this,
                             [this](bool value) { m_settings->setTouchpadEnabled(value); }));
    touchForm->addRow(check(tr("Tocar para hacer clic"), m_settings->touchpadTapToClick(), this,
                             [this](bool value) { m_settings->setTouchpadTapToClick(value); }));
    touchForm->addRow(check(tr("Desplazamiento natural"), m_settings->touchpadNaturalScroll(), this,
                             [this](bool value) { m_settings->setTouchpadNaturalScroll(value); }));
    auto *layout = pageLayout(result);
    layout->addWidget(touchpad);
    auto *hint = new QLabel(tr("Estos ajustes se guardan mediante GSettings; su aplicación depende del compositor de la sesión."));
    hint->setWordWrap(true);
    layout->addWidget(hint);
    layout->addStretch();
    return result;
}

QWidget *SettingsWindow::createSystemPage()
{
    auto *result = page();
    auto *box = section(tr("Información del sistema"));
    auto *form = qobject_cast<QFormLayout *>(box->layout());
    form->addRow(tr("Equipo"), new QLabel(m_settings->hostName()));
    form->addRow(tr("Kernel"), new QLabel(m_settings->kernelVersion()));
    form->addRow(tr("Sesión"), new QLabel(m_settings->sessionType()));
    form->addRow(tr("Escritorio"), new QLabel(m_settings->desktopName()));
    form->addRow(tr("Tiempo activo"), new QLabel(m_settings->uptime()));

    auto *logout = new QPushButton(tr("Cerrar sesión"));
    connect(logout, &QPushButton::clicked, m_system, &SystemManager::logout);
    auto *lock = new QPushButton(tr("Bloquear"));
    connect(lock, &QPushButton::clicked, m_system, &SystemManager::lock);
    auto *buttons = new QHBoxLayout;
    buttons->addWidget(lock);
    buttons->addWidget(logout);
    buttons->addStretch();

    auto *layout = pageLayout(result);
    layout->addWidget(box);
    layout->addLayout(buttons);
    layout->addStretch();
    return result;
}

void SettingsWindow::applyStyle()
{
    setStyleSheet(QStringLiteral(R"(
        QMainWindow { background: #102c57; }
        QWidget#settingsRoot {
            background: qlineargradient(x1:0, y1:0, x2:0, y2:1,
                stop:0 #3b659a, stop:0.35 #1a447b, stop:1 #102a53);
            color: #f5f9ff;
        }
        QWidget#settingsContent, QWidget#settingsPage, QStackedWidget,
        QScrollArea, QScrollArea > QWidget > QWidget {
            background: transparent;
        }
        QScrollArea { border: none; }
        QWidget#settingsSidebar {
            background: rgba(119, 158, 206, 45);
            border: 1px solid rgba(190, 217, 250, 60);
            border-radius: 14px;
        }
        QLabel#settingsSidebarTitle {
            color: white; font-weight: bold; font-size: 15px;
            padding: 2px 2px 5px; background: transparent;
        }
        QLabel#settingsHeading {
            color: white; font-weight: bold; font-size: 24px;
            padding: 2px 0 10px; background: transparent;
        }
        QFrame#settingsDivider { color: rgba(204, 224, 250, 80); max-height: 1px; }
        QListWidget#settingsNavigation { background: transparent; border: none; outline: 0; }
        QListWidget#settingsNavigation::item {
            padding: 9px 10px; border: none; border-radius: 8px; color: #eff6ff;
        }
        QListWidget#settingsNavigation::item:hover { background: rgba(194, 220, 255, 38); }
        QListWidget#settingsNavigation::item:selected {
            background: rgba(174, 207, 248, 100); color: white;
        }
        QGroupBox {
            background: rgba(117, 159, 211, 32);
            border: 1px solid rgba(175, 207, 245, 85);
            border-radius: 10px; margin-top: 13px; padding: 14px 12px 12px;
            font-weight: 600; color: #ffffff;
        }
        QGroupBox::title {
            subcontrol-origin: margin; left: 12px; padding: 0 6px;
            background: transparent;
        }
        QLabel, QCheckBox { color: #edf5ff; background: transparent; }
        QCheckBox { spacing: 8px; padding: 3px 0; }
        QCheckBox::indicator {
            width: 16px; height: 16px; background: #f2f6fc;
            border: 1px solid #aac1dc; border-radius: 4px;
        }
        QCheckBox::indicator:checked { image: url(:/settings/check.svg); }
        QCheckBox::indicator:disabled { background: #a8b9cb; border-color: #849bb3; }
        QPushButton {
            background: qlineargradient(x1:0, y1:0, x2:0, y2:1,
                stop:0 #5b86bb, stop:1 #365f98);
            color: white; border: 1px solid #7198c8; border-radius: 7px;
            padding: 7px 14px;
        }
        QPushButton:hover { background: #6598d3; border-color: #b5d6fa; }
        QPushButton:pressed { background: #2b568e; }
        QPushButton:disabled { color: #a1b4cc; background: #294a73; border-color: #526d8e; }
        QComboBox, QSpinBox, QDoubleSpinBox {
            background: #f2f6fc; color: #182e4c;
            border: 1px solid #9bb4d2; border-radius: 6px;
            padding: 6px 8px; min-height: 18px;
            selection-background-color: #4382cd; selection-color: white;
        }
        QComboBox:disabled, QSpinBox:disabled, QDoubleSpinBox:disabled {
            background: #a8b9cb; color: #52677f;
        }
        QComboBox::drop-down, QSpinBox::up-button, QSpinBox::down-button,
        QDoubleSpinBox::up-button, QDoubleSpinBox::down-button {
            background: #dbe7f5; border: none; width: 22px;
        }
        QComboBox::down-arrow, QSpinBox::down-arrow, QDoubleSpinBox::down-arrow {
            image: url(:/settings/down.svg); width: 12px; height: 12px;
        }
        QSpinBox::up-arrow, QDoubleSpinBox::up-arrow {
            image: url(:/settings/up.svg); width: 12px; height: 12px;
        }
        QLineEdit {
            background: #f2f6fc; color: #182e4c;
            selection-background-color: #4382cd; selection-color: white;
            border: 1px solid #9bb4d2; border-radius: 6px; padding: 6px;
        }
        QComboBox QLineEdit { border: none; padding: 0; }
        QComboBox QAbstractItemView {
            background: #f2f6fc; color: #182e4c;
            selection-background-color: #4382cd; selection-color: white;
            border: 1px solid #9bb4d2;
        }
        QListWidget {
            background: #244b7b; color: #f4f8ff;
            border: 1px solid #648bb9; border-radius: 7px; outline: 0;
        }
        QListWidget::item { padding: 5px 8px; }
        QListWidget::item:selected { background: #4a83c7; color: white; }
        QSlider::groove:horizontal {
            height: 5px; background: #a1bddc; border: none; border-radius: 2px;
        }
        QSlider::sub-page:horizontal { background: #65a8f0; border-radius: 2px; }
        QSlider::handle:horizontal {
            width: 16px; margin: -6px 0; background: #f2f7ff;
            border: 1px solid #a3bedb; border-radius: 8px;
        }
        QScrollBar:vertical { background: rgba(35, 72, 115, 90); width: 10px; border: none; }
        QScrollBar::handle:vertical { background: #83a8d3; min-height: 28px; border-radius: 5px; }
        QScrollBar::add-line:vertical, QScrollBar::sub-line:vertical { height: 0; }
        QScrollBar::add-page:vertical, QScrollBar::sub-page:vertical { background: transparent; }
        QMessageBox { background: #183b69; }
    )"));
}
