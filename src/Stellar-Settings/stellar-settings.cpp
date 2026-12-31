// ============================================================================
//  stellar-settings — páginas y diálogo de configuración
//  ---------------------------------------------------------------------------
//  Páginas de configuración (Apariencia, Iconos y cursor, Teclado, Ratón,
//  Desktop, Widget, Energía, Redes, Sonido, Bluetooth, Fecha y Hora,
//  Aplicaciones, Dispositivos, Información) y SettingsDialog con barra lateral.
//
//  Se compila en dos aplicaciones:
//    · stellar-settings        (modo System)         configurador del sistema
//    · stellarbox-windesktop   (modo DesktopManager) diálogo del escritorio
// ============================================================================

#include "stellar-settings.h"
#include "stellar-settings-core.h"
#include "classicconfig.h"
#include "desktopentrymodel.h"
#include "settingscontroller.h"
#include "stellarwimconfigwidget.h"
#include "xdgautostartmodel.h"

#include <QtWidgets>
#include <QProcess>
#include <QSignalBlocker>
#include <QRegularExpression>
#include <QStandardPaths>
#include <QSettings>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QTextStream>
#include <QStorageInfo>
#include <QScreen>
#include <QDesktopServices>
#include <QFileDialog>
#include <QInputDialog>
#include <QFutureWatcher>
#include <QtConcurrentRun>
#include <QMessageBox>

#include <functional>
#include <algorithm>

// ============================================================================
//  Iconos de la barra lateral del tema de iconos activo
//  ============================================================================
static QIcon configIcon(const QStringList &names)
{
    for (const QString &name : names) {
        const QIcon icon = QIcon::fromTheme(name);
        if (!icon.isNull())
            return icon;
    }
    return QIcon::fromTheme(QStringLiteral("preferences-system"),
                            QApplication::style()->standardIcon(QStyle::SP_ComputerIcon));
}

// ============================================================================
//  Preferencias propias de Gravity Classic
//  ---------------------------------------------------------------------------
//  Todas las claves de esta sección se escriben en el perfil aislado del fork
//  (GravityClassic/GravityClassic-v1); nunca en el perfil original ni en la
//  configuración global del compositor.
// ============================================================================
namespace {

constexpr int kWidgetCardCount = 6;
const char *const kWidgetCardNames[kWidgetCardCount] = {
    "clock", "performance", "quick", "photo", "storage", "status"
};

QStringList widgetCardNames()
{
    QStringList names;
    for (const char *name : kWidgetCardNames)
        names.append(QString::fromLatin1(name));
    return names;
}

bool isWidgetCardName(const QString &name)
{
    for (const char *candidate : kWidgetCardNames) {
        if (name == QLatin1String(candidate))
            return true;
    }
    return false;
}

bool widgetCardEnabled(const SettingsController *controller, const QString &name)
{
    if (!controller)
        return false;
    if (name == QLatin1String("clock"))
        return controller->widgetClock();
    if (name == QLatin1String("performance"))
        return controller->widgetPerformance();
    if (name == QLatin1String("quick"))
        return controller->widgetQuick();
    if (name == QLatin1String("photo"))
        return controller->widgetPhoto();
    if (name == QLatin1String("storage"))
        return controller->widgetStorage();
    if (name == QLatin1String("status"))
        return controller->widgetStatus();
    return false;
}

void setWidgetCardEnabled(SettingsController *controller, const QString &name, bool enabled)
{
    if (!controller || !isWidgetCardName(name))
        return;
    if (name == QLatin1String("clock"))
        controller->setWidgetClock(enabled);
    else if (name == QLatin1String("performance"))
        controller->setWidgetPerformance(enabled);
    else if (name == QLatin1String("quick"))
        controller->setWidgetQuick(enabled);
    else if (name == QLatin1String("photo"))
        controller->setWidgetPhoto(enabled);
    else if (name == QLatin1String("storage"))
        controller->setWidgetStorage(enabled);
    else if (name == QLatin1String("status"))
        controller->setWidgetStatus(enabled);
}

QString classicString(const QString &key, const QString &fallback = QString())
{
    return GravityClassic::settings().value(key, fallback).toString();
}

void saveClassicString(const QString &key, const QString &value)
{
    QSettings settings = GravityClassic::settings();
    settings.setValue(key, value);
    settings.sync();
}

QStringList classicStringList(const QString &key)
{
    return GravityClassic::settings().value(key).toStringList();
}

void saveClassicStringList(const QString &key, const QStringList &value)
{
    QSettings settings = GravityClassic::settings();
    settings.setValue(key, value);
    settings.sync();
}

// Etiqueta legible de una entrada guardada como ruta .desktop o appId.
QString appLabelForDesktopFile(const QString &value)
{
    const DesktopEntry *entry = DesktopEntryIndex::instance().findByDesktopFile(value);
    if (entry && !entry->name.isEmpty())
        return entry->name;
    const QString fileName = QFileInfo(value).fileName();
    return fileName.isEmpty() ? value : fileName;
}

QStringList stringListFromWidget(const QListWidget *list)
{
    QStringList values;
    if (!list)
        return values;
    for (int i = 0; i < list->count(); ++i)
        values.append(list->item(i)->data(Qt::UserRole).toString());
    return values;
}

void fillDesktopFileList(QListWidget *list, const QStringList &values)
{
    if (!list)
        return;
    const QSignalBlocker blocker(list);
    list->clear();
    const QIcon fallback = QIcon::fromTheme(QStringLiteral("application-x-executable"));
    for (const QString &value : values) {
        const DesktopEntry *entry = DesktopEntryIndex::instance().findByDesktopFile(value);
        auto *item = new QListWidgetItem(
            QIcon::fromTheme(entry ? entry->icon : QString(), fallback),
            appLabelForDesktopFile(value), list);
        item->setData(Qt::UserRole, value);
        item->setToolTip(value);
    }
}

// Selector de aplicaciones instaladas (índice XDG ya usado por el menú). Permite
// también elegir a mano un archivo .desktop con un QFileDialog no nativo.
QString chooseApplicationDesktopFile(QWidget *parent, const QString &title)
{
    QDialog dialog(parent);
    dialog.setWindowTitle(title);
    dialog.resize(520, 420);

    auto *filter = new QLineEdit(&dialog);
    filter->setPlaceholderText(QStringLiteral("Buscar aplicación…"));
    auto *list = new QListWidget(&dialog);
    list->setSelectionMode(QAbstractItemView::SingleSelection);
    const QIcon fallback = QIcon::fromTheme(QStringLiteral("application-x-executable"));
    for (const DesktopEntry &entry : DesktopEntryIndex::instance().entries()) {
        if (!isValidApplication(entry) || entry.sourceFile.isEmpty())
            continue;
        const QString name = entry.name.isEmpty() ? entry.fileName : entry.name;
        auto *item = new QListWidgetItem(QIcon::fromTheme(entry.icon, fallback), name, list);
        item->setData(Qt::UserRole, entry.sourceFile);
        item->setToolTip(entry.comment.isEmpty() ? entry.sourceFile : entry.comment);
    }
    list->sortItems();

    QString selected;
    QObject::connect(filter, &QLineEdit::textChanged, &dialog, [list](const QString &text) {
        for (int i = 0; i < list->count(); ++i) {
            QListWidgetItem *item = list->item(i);
            item->setHidden(!item->text().contains(text, Qt::CaseInsensitive));
        }
    });
    QObject::connect(list, &QListWidget::itemDoubleClicked, &dialog,
            [&dialog, &selected](QListWidgetItem *item) {
                selected = item->data(Qt::UserRole).toString();
                dialog.accept();
            });

    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel,
                                         &dialog);
    auto *fileButton = new QPushButton(QStringLiteral("Elegir archivo .desktop…"), &dialog);
    QObject::connect(fileButton, &QPushButton::clicked, &dialog, [&dialog, &selected] {
        QFileDialog fileDialog(&dialog, QStringLiteral("Seleccionar archivo .desktop"));
        fileDialog.setOption(QFileDialog::DontUseNativeDialog, true);
        fileDialog.setFileMode(QFileDialog::ExistingFile);
        fileDialog.setNameFilter(QStringLiteral("Aplicaciones (*.desktop)"));
        if (fileDialog.exec() == QDialog::Accepted && !fileDialog.selectedFiles().isEmpty()) {
            selected = fileDialog.selectedFiles().constFirst();
            dialog.accept();
        }
    });
    QObject::connect(buttons, &QDialogButtonBox::accepted, &dialog, [&dialog, &selected, list] {
        if (list->currentItem())
            selected = list->currentItem()->data(Qt::UserRole).toString();
        dialog.accept();
    });
    QObject::connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);

    auto *layout = new QVBoxLayout(&dialog);
    layout->addWidget(filter);
    layout->addWidget(list, 1);
    auto *bottom = new QHBoxLayout;
    bottom->addWidget(fileButton);
    bottom->addStretch();
    bottom->addWidget(buttons);
    layout->addLayout(bottom);

    if (dialog.exec() != QDialog::Accepted)
        return QString();
    return selected;
}

} // namespace

// ============================================================================
//  Temas de iconos / cursor y ajustes de teclado y ratón
//  --------------------------------------------------------------------------
//  Todo es "best-effort": si una herramienta (xinput, setxkbmap, xset, xrdb)
//  no está disponible, el ajuste simplemente se guarda y se ignora.
// ============================================================================

// Directorios donde se buscan los temas de iconos y cursor instalados.
static QStringList themeSearchDirs()
{
    return { QDir::homePath() + QStringLiteral("/.icons"),
             QDir::homePath() + QStringLiteral("/.local/share/icons"),
             QStringLiteral("/usr/local/share/icons"),
             QStringLiteral("/usr/share/icons") };
}

// Nombre legible de un tema a partir de su index.theme ([Icon Theme] Name).
static QString themeDisplayName(const QString &indexThemePath, const QString &fallback)
{
    QSettings ini(indexThemePath, QSettings::IniFormat);
    const QString name = ini.value(QStringLiteral("Icon Theme/Name")).toString().trimmed();
    return name.isEmpty() ? fallback : name;
}

// Lista de temas de iconos instalados como pares (id, nombre legible).
static QList<QPair<QString, QString>> installedIconThemes()
{
    QList<QPair<QString, QString>> out;
    QSet<QString> seen;
    for (const QString &base : themeSearchDirs()) {
        const QDir dir(base);
        if (!dir.exists())
            continue;
        const QStringList subs = dir.entryList(QDir::Dirs | QDir::NoDotAndDotDot);
        for (const QString &sub : subs) {
            if (seen.contains(sub))
                continue;
            const QString index = base + QLatin1Char('/') + sub + QStringLiteral("/index.theme");
            if (!QFile::exists(index))
                continue;
            out.append({ sub, themeDisplayName(index, sub) });
            seen.insert(sub);
        }
    }
    std::sort(out.begin(), out.end(), [](const QPair<QString, QString> &a,
                                         const QPair<QString, QString> &b) {
        return a.second.compare(b.second, Qt::CaseInsensitive) < 0;
    });
    return out;
}

// Lista de temas de cursor instalados como pares (id, nombre legible). Un tema
// de cursor es un directorio con index.theme y una carpeta cursors/ (o cursor.theme).
static QList<QPair<QString, QString>> installedCursorThemes()
{
    QList<QPair<QString, QString>> out;
    QSet<QString> seen;
    for (const QString &base : themeSearchDirs()) {
        const QDir dir(base);
        if (!dir.exists())
            continue;
        const QStringList subs = dir.entryList(QDir::Dirs | QDir::NoDotAndDotDot);
        for (const QString &sub : subs) {
            if (seen.contains(sub))
                continue;
            const QString root = base + QLatin1Char('/') + sub;
            const QString index = root + QStringLiteral("/index.theme");
            if (!QFile::exists(index))
                continue;
            if (!QDir(root + QStringLiteral("/cursors")).exists()
                && !QFile::exists(root + QStringLiteral("/cursor.theme")))
                continue;
            out.append({ sub, themeDisplayName(index, sub) });
            seen.insert(sub);
        }
    }
    std::sort(out.begin(), out.end(), [](const QPair<QString, QString> &a,
                                         const QPair<QString, QString> &b) {
        return a.second.compare(b.second, Qt::CaseInsensitive) < 0;
    });
    return out;
}

// Detecta la distribución/variante/modelo de teclado actuales (setxkbmap -query).
static void detectKeyboard(QString &layout, QString &variant, QString &model)
{
    if (QGuiApplication::platformName().startsWith(QLatin1String("wayland"))) {
        if (layout.isEmpty())
            layout = qEnvironmentVariable("XKB_DEFAULT_LAYOUT");
        if (variant.isEmpty())
            variant = qEnvironmentVariable("XKB_DEFAULT_VARIANT");
        if (model.isEmpty())
            model = qEnvironmentVariable("XKB_DEFAULT_MODEL");
        return;
    }
    QProcess p;
    p.setStandardErrorFile(QProcess::nullDevice());
    p.start(QStringLiteral("setxkbmap"), { QStringLiteral("-query") });
    if (!p.waitForStarted(1500) || !p.waitForFinished(2000))
        return;
    const QStringList lines = QString::fromLocal8Bit(p.readAll()).split(QLatin1Char('\n'));
    for (const QString &line : lines) {
        const int colon = line.indexOf(QLatin1Char(':'));
        if (colon < 0)
            continue;
        const QString key = line.left(colon).trimmed();
        const QString value = line.mid(colon + 1).trimmed();
        if (value.isEmpty())
            continue;
        if (key == QLatin1String("layout"))
            layout = value;
        else if (key == QLatin1String("variant"))
            variant = value;
        else if (key == QLatin1String("model"))
            model = value;
    }
}

// Detecta el retardo (ms) y el intervalo (ms) de repetición actuales (xset q).
static void detectRepeat(int &delayMs, int &intervalMs)
{
    if (QGuiApplication::platformName().startsWith(QLatin1String("wayland")))
        return; // Se conservan los valores guardados; xset solo consulta XWayland.
    QProcess p;
    p.setStandardErrorFile(QProcess::nullDevice());
    p.start(QStringLiteral("xset"), { QStringLiteral("q") });
    if (!p.waitForStarted(1500) || !p.waitForFinished(2000))
        return;
    const QString out = QString::fromLocal8Bit(p.readAll());
    const QRegularExpression re(
        QStringLiteral("auto repeat delay:\\s*(\\d+)\\s+repeat rate:\\s*(\\d+)"));
    const QRegularExpressionMatch m = re.match(out);
    if (!m.hasMatch())
        return;
    const int delay = m.captured(1).toInt();
    const int rate  = m.captured(2).toInt();
    if (delay > 0)
        delayMs = delay;
    if (rate > 0)
        intervalMs = qMax(1, qRound(1000.0 / rate));
}

// ============================================================================
//  Pantalla: consulta y aplicación de resolución / tasa / rotación (xrandr)
//  ============================================================================
struct XrandrInfo
{
    QString output;                      // nombre de la salida (p. ej. "eDP-1")
    QList<QSize> modes;                  // resoluciones disponibles
    QHash<QSize, QList<double>> rates;   // tasas disponibles por resolución
};

static QSize parseModeSize(const QString &mode)
{
    const int x = mode.indexOf(QLatin1Char('x'));
    if (x <= 0)
        return QSize();
    bool okW = false;
    bool okH = false;
    const int w = mode.left(x).toInt(&okW);
    const int h = mode.mid(x + 1).toInt(&okH);
    return (okW && okH && w > 0 && h > 0) ? QSize(w, h) : QSize();
}

static XrandrInfo initialScreenInfo()
{
    XrandrInfo info;
    const QScreen *screen = QGuiApplication::primaryScreen();
    if (screen) {
        info.output = screen->name();
        const QSize current = screen->geometry().size();
        if (current.width() > 0 && current.height() > 0) {
            info.modes << current;
            info.rates[current] << screen->refreshRate();
        }
    }
    return info;
}

static XrandrInfo queryOutputModes(XrandrInfo info, bool wayland)
{
    if (wayland) {
        QProcess proc;
        proc.start(QStringLiteral("wlr-randr"), {});
        if (!proc.waitForStarted(1500) || !proc.waitForFinished(3000)
            || proc.exitCode() != 0)
            return info;
        const QString output = QString::fromUtf8(proc.readAllStandardOutput());
        const QRegularExpression head(QStringLiteral("^(\\S+)\\s+\""));
        const QRegularExpression mode(QStringLiteral("^\\s+(\\d+)x(\\d+)\\s+px(?:,\\s*([\\d.]+)\\s+Hz)?"));
        QString currentOutput;
        for (const QString &line : output.split(QLatin1Char('\n'))) {
            const auto h = head.match(line);
            if (h.hasMatch()) {
                currentOutput = h.captured(1);
                if (info.output.isEmpty())
                    info.output = currentOutput;
                continue;
            }
            if (currentOutput != info.output)
                continue;
            const auto m = mode.match(line);
            if (!m.hasMatch())
                continue;
            const QSize size(m.captured(1).toInt(), m.captured(2).toInt());
            if (!info.modes.contains(size))
                info.modes.append(size);
            const double rate = m.captured(3).toDouble();
            if (rate > 0 && !info.rates[size].contains(rate))
                info.rates[size].append(rate);
        }
        return info;
    }

    QProcess proc;
    proc.start(QStringLiteral("xrandr"), { QStringLiteral("--query") });
    if (!proc.waitForStarted(1500) || !proc.waitForFinished(3000))
        return info;

    const QStringList lines = QString::fromUtf8(proc.readAll()).split(QLatin1Char('\n'));
    QString currentOutput;
    for (const QString &raw : lines) {
        const QString line = raw.trimmed();
        if (line.contains(QStringLiteral(" connected"))) {
            currentOutput = line.left(line.indexOf(QLatin1Char(' ')));
            if (info.output.isEmpty())
                info.output = currentOutput;
            continue;
        }
        if (currentOutput.isEmpty() || line.isEmpty()
            || line.startsWith(QStringLiteral("Screen")))
            continue;

        // "1920x1080     60.03*+  59.94  50.00"
        const int sp = line.indexOf(QLatin1Char(' '));
        const QString modeStr = line.left(sp).trimmed();
        if (modeStr.contains(QLatin1Char(',')))
            continue;   // línea de geometría de la salida
        const QSize size = parseModeSize(modeStr);
        if (!size.isValid())
            continue;
        if (!info.modes.contains(size))
            info.modes << size;

        QList<double> rates;
        const QStringList tokens = line.mid(sp).split(QLatin1Char(' '),
                                                      Qt::SkipEmptyParts);
        for (const QString &token : tokens) {
            QString t = token;
            t.remove(QLatin1Char('*')).remove(QLatin1Char('+'));
            bool ok = false;
            const double r = t.toDouble(&ok);
            if (ok && r > 0.0)
                rates << r;
        }
        if (!rates.isEmpty())
            info.rates[size] = rates;
    }
    return info;
}

static XrandrInfo queryXrandr()
{
    return queryOutputModes(initialScreenInfo(),
                            QGuiApplication::platformName().startsWith(QLatin1String("wayland")));
}

static const char *rotationName(int rotation)
{
    switch (rotation) {
    case 1: return "left";
    case 2: return "inverted";
    case 3: return "right";
    }
    return "normal";
}

static bool applyXrandr(const XrandrInfo &info, const QSize &mode,
                        double rate, int rotation)
{
    if (info.output.isEmpty() || !mode.isValid())
        return false;

    if (QGuiApplication::platformName().startsWith(QLatin1String("wayland"))) {
        const char *transforms[] = {"normal", "90", "180", "270"};
        QString modeArg = QStringLiteral("%1x%2").arg(mode.width()).arg(mode.height());
        if (rate > 0.0)
            modeArg += QStringLiteral("@%1Hz").arg(rate, 0, 'f', 3);
        QProcess process;
        process.start(QStringLiteral("wlr-randr"),
                      {QStringLiteral("--output"), info.output,
                       QStringLiteral("--mode"), modeArg,
                       QStringLiteral("--transform"), QString::fromLatin1(transforms[qBound(0, rotation, 3)])});
        return process.waitForStarted(1500) && process.waitForFinished(4000)
            && process.exitStatus() == QProcess::NormalExit && process.exitCode() == 0;
    }
    QStringList args = {
        QStringLiteral("--output"), info.output,
        QStringLiteral("--mode"),
        QString::number(mode.width()) + QLatin1Char('x') + QString::number(mode.height())
    };
    if (rate > 0.0)
        args << QStringLiteral("--rate") << QString::number(rate, 'f', 2);
    args << QStringLiteral("--rotate") << QString::fromLatin1(rotationName(rotation));

    QProcess proc;
    proc.start(QStringLiteral("xrandr"), args);
    if (!proc.waitForStarted(1500) || !proc.waitForFinished(4000))
        return false;
    return proc.exitStatus() == QProcess::NormalExit && proc.exitCode() == 0;
}

// ============================================================================
//  ElidedLabel : QLabel — recorta el texto con "…" si no cabe
// ============================================================================
//  Se usa para el fondo actual: en vez de la ruta completa (que desbordaba el
//  cuadro), muestra solo el nombre del archivo; el texto completo queda en el
//  tooltip y se recorta con puntos suspensivos según el ancho disponible.
class ElidedLabel : public QLabel
{
public:
    explicit ElidedLabel(QWidget *parent = nullptr) : QLabel(parent)
    {
        setWordWrap(false);
        // No impone ancho: se ajusta al espacio que le deja la fila
        setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    }

    // Texto a mostrar (se recortará al pintar). El tooltip lo fija el llamante
    void setFullText(const QString &text)
    {
        m_full = text;
        elideNow();
    }

protected:
    void resizeEvent(QResizeEvent *event) override
    {
        QLabel::resizeEvent(event);
        elideNow();
    }

private:
    void elideNow()
    {
        QLabel::setText(fontMetrics().elidedText(m_full, Qt::ElideMiddle,
                                                 qMax(0, width())));
    }

    QString m_full;
};

// Etiqueta legible para los tipos de conexión de NetworkManager.
static QString tipoRedLegible(const QString &tipo)
{
    if (tipo == QLatin1String("wifi") || tipo.startsWith(QLatin1String("802-11-wireless")))
        return QStringLiteral("Wi-Fi");
    if (tipo == QLatin1String("ethernet") || tipo.startsWith(QLatin1String("802-3-ethernet")))
        return QStringLiteral("Ethernet");
    if (tipo.startsWith(QLatin1String("vpn")) || tipo == QLatin1String("wireguard"))
        return QStringLiteral("VPN");
    if (tipo == QLatin1String("bridge"))
        return QStringLiteral("Puente");
    if (tipo == QLatin1String("bond"))
        return QStringLiteral("Bond");
    if (tipo == QLatin1String("tun"))
        return QStringLiteral("Túnel");
    if (tipo == QLatin1String("loopback"))
        return QStringLiteral("Loopback");
    return tipo;
}

// ============================================================================
//  Utilidades compartidas por las páginas de Configuración
// ============================================================================

// Resultado de un comando externo.
struct CmdOut {
    int     code = -1;   // código de salida (-2 = no se pudo lanzar)
    QString out;         // stdout
    QString err;         // stderr
};

// Ejecuta un programa sin shell (seguro con datos del usuario) y devuelve el
// resultado de forma asíncrona. LC_ALL=C.UTF-8 fija los mensajes al inglés y
// conserva el UTF-8 (para no depender del idioma del sistema).
static void ejecutarComando(QObject *ctx, const QString &programa,
                            const QStringList &args,
                            const std::function<void(const CmdOut &)> &cb,
                            int timeoutMs = 0)
{
    auto *p = new QProcess(ctx);
    QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
    env.insert(QStringLiteral("LC_ALL"), QStringLiteral("C.UTF-8"));
    p->setProcessEnvironment(env);
    p->start(programa, args);
    auto emitido = QSharedPointer<bool>::create(false);
    auto emitir = [p, cb, emitido](int code) {
        if (*emitido)
            return;
        *emitido = true;
        CmdOut r;
        r.code = code;
        r.out = QString::fromUtf8(p->readAllStandardOutput());
        r.err = QString::fromUtf8(p->readAllStandardError());
        p->deleteLater();
        if (cb)
            cb(r);
    };
    QObject::connect(p, QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished),
                     ctx, [emitir](int code, QProcess::ExitStatus) { emitir(code); });
    QObject::connect(p, &QProcess::errorOccurred, ctx,
                     [emitir](QProcess::ProcessError e) {
        if (e == QProcess::FailedToStart)
            emitir(-2);
    });
    if (timeoutMs > 0) {
        auto *t = new QTimer(p);
        t->setSingleShot(true);
        t->setInterval(timeoutMs);
        QObject::connect(t, &QTimer::timeout, p, [p, emitir] {
            emitir(-3);
            if (p->state() != QProcess::NotRunning)
                p->kill();
        });
        t->start();
    }
}

// Igual que ejecutarComando, pero a través de /bin/sh (solo para tuberías y
// consultas de solo lectura; nunca con datos introducidos por el usuario).
static void ejecutarShellComando(QObject *ctx, const QString &cmd,
                                 const std::function<void(const CmdOut &)> &cb,
                                 int timeoutMs = 0)
{
    ejecutarComando(ctx, QStringLiteral("/bin/sh"),
                    {QStringLiteral("-c"), cmd}, cb, timeoutMs);
}

// Variante bloqueante (para aplicar ajustes al aceptar el diálogo).
static CmdOut ejecutarComandoSync(const QString &programa, const QStringList &args,
                                  int timeoutMs = 6000)
{
    CmdOut r;
    QProcess p;
    QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
    env.insert(QStringLiteral("LC_ALL"), QStringLiteral("C.UTF-8"));
    p.setProcessEnvironment(env);
    p.start(programa, args);
    if (!p.waitForStarted(1500)) {
        r.code = -2;
        r.err = p.errorString();
        return r;
    }
    if (!p.waitForFinished(timeoutMs)) {
        p.kill();
        p.waitForFinished(500);
        r.code = -3;
        return r;
    }
    r.code = p.exitCode();
    r.out = QString::fromUtf8(p.readAllStandardOutput());
    r.err = QString::fromUtf8(p.readAllStandardError());
    return r;
}

// ============================================================================
//  NetworkPage : QWidget — página "Redes" de Configuración
// ----------------------------------------------------------------------------
//  Gestiona las conexiones con NetworkManager a través de nmcli:
//    · estado (radio Wi-Fi y conexión activa, con su IP),
//    · redes inalámbricas (encender/apagar, escanear, conectar/desconectar),
//    · conexiones guardadas (activar, desactivar, olvidar).
//  Todo se ejecuta siempre con LC_ALL=C.UTF-8 para que las palabras clave de
//  nmcli ("connected", "enabled"…) no dependan del idioma del sistema.
//  Si nmcli no está (sin NetworkManager) la página lo avisa y se desactiva.
// ============================================================================
class NetworkPage : public QWidget
{
    Q_OBJECT

public:
    explicit NetworkPage(QWidget *parent = nullptr);

private slots:
    void refrescar();
    void escanear();

private:
    void construirUi();
    void actualizarEstado();
    void actualizarWifi();
    void actualizarGuardadas();
    void actualizarSsidsGuardados();
    void poblarWifi(const QString &out);
    void poblarGuardadas(const QString &out);
    void conectarItem(QListWidgetItem *it);
    void desconectarWifi();
    void activarSeleccionada();
    void desactivarSeleccionada();
    void olvidarSeleccionada();
    void setWifiHabilitado(bool on);
    void ejecutar(const QStringList &args,
                  const std::function<void(int, const QString &)> &cb);
    void ejecutarShell(const QString &cmd,
                       const std::function<void(int, const QString &)> &cb);
    bool nmcliDisponible() const;
    static QIcon iconoSenal(int senal);

    QLabel      *m_estado          = nullptr;
    QCheckBox   *m_wifi            = nullptr;
    QPushButton *m_btnEscanear     = nullptr;
    QListWidget *m_listaWifi       = nullptr;
    QPushButton *m_btnConectar     = nullptr;
    QPushButton *m_btnDesconectar  = nullptr;
    QListWidget *m_listaGuardadas  = nullptr;
    QPushButton *m_btnActivar      = nullptr;
    QPushButton *m_btnDesactivar   = nullptr;
    QPushButton *m_btnOlvidar      = nullptr;
    QTimer      *m_timer           = nullptr;

    QString        m_dispositivoWifi;    // p. ej. wlan0
    QString        m_dispositivoActivo;  // dispositivo con la conexión activa
    QSet<QString>  m_ssidsGuardados;     // SSID con perfil (para no pedir clave dos veces)
    QString        m_firmaWifi;          // huella de la lista Wi-Fi (evita repintados)
};

NetworkPage::NetworkPage(QWidget *parent)
    : QWidget(parent)
{
    construirUi();

    if (!nmcliDisponible()) {
        m_estado->setText(QStringLiteral(
            "NetworkManager no está disponible: no se encontró el comando "
            "«nmcli». Instala el paquete «network-manager» para poder gestionar "
            "las conexiones desde aquí."));
        m_wifi->setEnabled(false);
        m_btnEscanear->setEnabled(false);
        m_listaWifi->setEnabled(false);
        m_listaGuardadas->setEnabled(false);
        m_btnConectar->setEnabled(false);
        m_btnDesconectar->setEnabled(false);
        m_btnActivar->setEnabled(false);
        m_btnDesactivar->setEnabled(false);
        m_btnOlvidar->setEnabled(false);
        return;
    }

    // El escritorio en modo instantánea no debe tocar la red del equipo.
    if (qEnvironmentVariableIsSet("STELLARBOX_CONFIG_SNAP"))
        return;

    m_timer = new QTimer(this);
    m_timer->setInterval(6000);
    connect(m_timer, &QTimer::timeout, this, [this] {
        if (isVisible())
            refrescar();
    });
    m_timer->start();
    QTimer::singleShot(0, this, [this] { refrescar(); escanear(); });
}

void NetworkPage::construirUi()
{
    m_estado = new QLabel(this);
    m_estado->setWordWrap(true);
    m_estado->setTextInteractionFlags(Qt::TextSelectableByMouse);

    // --- Wi-Fi ------------------------------------------------------------
    m_wifi = new QCheckBox(QStringLiteral("Wi-Fi activado"), this);
    m_btnEscanear = new QPushButton(QStringLiteral("Escanear"), this);
    m_btnEscanear->setToolTip(QStringLiteral(
        "Busca de nuevo las redes inalámbricas disponibles."));

    m_listaWifi = new QListWidget(this);
    m_listaWifi->setIconSize(QSize(20, 20));
    m_listaWifi->setSelectionMode(QAbstractItemView::SingleSelection);
    m_listaWifi->setAlternatingRowColors(true);
    m_listaWifi->setMinimumHeight(120);
    m_listaWifi->setToolTip(QStringLiteral(
        "Haz doble clic en una red para conectarte."));

    m_btnConectar = new QPushButton(QStringLiteral("Conectar"), this);
    m_btnDesconectar = new QPushButton(QStringLiteral("Desconectar"), this);

    auto *filaWifi = new QHBoxLayout;
    filaWifi->addWidget(m_wifi);
    filaWifi->addStretch(1);
    filaWifi->addWidget(m_btnEscanear);

    auto *filaBotonesWifi = new QHBoxLayout;
    filaBotonesWifi->addWidget(m_btnConectar);
    filaBotonesWifi->addWidget(m_btnDesconectar);
    filaBotonesWifi->addStretch(1);

    auto *grupoWifi = new QGroupBox(QStringLiteral("Redes inalámbricas"), this);
    auto *layoutWifi = new QVBoxLayout(grupoWifi);
    layoutWifi->addLayout(filaWifi);
    layoutWifi->addWidget(m_listaWifi, 1);
    layoutWifi->addLayout(filaBotonesWifi);

    // --- Conexiones guardadas --------------------------------------------
    m_listaGuardadas = new QListWidget(this);
    m_listaGuardadas->setIconSize(QSize(20, 20));
    m_listaGuardadas->setAlternatingRowColors(true);
    m_listaGuardadas->setMinimumHeight(80);

    m_btnActivar = new QPushButton(QStringLiteral("Activar"), this);
    m_btnDesactivar = new QPushButton(QStringLiteral("Desactivar"), this);
    m_btnOlvidar = new QPushButton(QStringLiteral("Olvidar"), this);
    m_btnOlvidar->setToolTip(QStringLiteral(
        "Elimina el perfil guardado (y su contraseña) de NetworkManager."));

    auto *filaBotonesGuardadas = new QHBoxLayout;
    filaBotonesGuardadas->addWidget(m_btnActivar);
    filaBotonesGuardadas->addWidget(m_btnDesactivar);
    filaBotonesGuardadas->addWidget(m_btnOlvidar);
    filaBotonesGuardadas->addStretch(1);

    auto *grupoGuardadas = new QGroupBox(QStringLiteral("Conexiones guardadas"), this);
    auto *layoutGuardadas = new QVBoxLayout(grupoGuardadas);
    layoutGuardadas->addWidget(m_listaGuardadas, 1);
    layoutGuardadas->addLayout(filaBotonesGuardadas);

    auto *layout = new QVBoxLayout(this);
    layout->addWidget(m_estado);
    layout->addSpacing(6);
    layout->addWidget(grupoWifi, 1);
    layout->addSpacing(6);
    layout->addWidget(grupoGuardadas, 1);

    connect(m_wifi, &QCheckBox::toggled, this, [this](bool on) {
        if (m_wifi->signalsBlocked())
            return;
        setWifiHabilitado(on);
    });
    connect(m_btnEscanear, &QPushButton::clicked, this, &NetworkPage::escanear);
    connect(m_listaWifi, &QListWidget::itemDoubleClicked, this,
            [this](QListWidgetItem *it) { conectarItem(it); });
    connect(m_btnConectar, &QPushButton::clicked, this,
            [this] { conectarItem(m_listaWifi->currentItem()); });
    connect(m_btnDesconectar, &QPushButton::clicked, this,
            &NetworkPage::desconectarWifi);
    connect(m_btnActivar, &QPushButton::clicked, this,
            &NetworkPage::activarSeleccionada);
    connect(m_btnDesactivar, &QPushButton::clicked, this,
            &NetworkPage::desactivarSeleccionada);
    connect(m_btnOlvidar, &QPushButton::clicked, this,
            &NetworkPage::olvidarSeleccionada);
}

// --- utilidades -------------------------------------------------------------

bool NetworkPage::nmcliDisponible() const
{
    return !QStandardPaths::findExecutable(QStringLiteral("nmcli")).isEmpty();
}

QIcon NetworkPage::iconoSenal(int senal)
{
    const char *nombre = senal >= 75 ? "network-wireless-signal-excellent"
                       : senal >= 50 ? "network-wireless-signal-good"
                       : senal >= 25 ? "network-wireless-signal-ok"
                       : senal > 0   ? "network-wireless-signal-weak"
                                     : "network-wireless-signal-none";
    QIcon icono = QIcon::fromTheme(QString::fromLatin1(nombre));
    if (icono.isNull())
        icono = QIcon::fromTheme(QStringLiteral("network-wireless"));
    return icono;
}

void NetworkPage::ejecutar(const QStringList &args,
                           const std::function<void(int, const QString &)> &cb)
{
    auto *p = new QProcess(this);
    QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
    env.insert(QStringLiteral("LC_ALL"), QStringLiteral("C.UTF-8"));
    p->setProcessEnvironment(env);
    connect(p, QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished),
            this, [p, cb](int code, QProcess::ExitStatus) {
        const QString out = QString::fromUtf8(p->readAllStandardOutput());
        p->deleteLater();
        if (cb)
            cb(code, out);
    });
    p->start(QStringLiteral("nmcli"), args);
}

void NetworkPage::ejecutarShell(const QString &cmd,
                                const std::function<void(int, const QString &)> &cb)
{
    auto *p = new QProcess(this);
    QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
    env.insert(QStringLiteral("LC_ALL"), QStringLiteral("C.UTF-8"));
    p->setProcessEnvironment(env);
    connect(p, QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished),
            this, [p, cb](int code, QProcess::ExitStatus) {
        const QString out = QString::fromUtf8(p->readAllStandardOutput());
        p->deleteLater();
        if (cb)
            cb(code, out);
    });
    p->start(QStringLiteral("/bin/sh"), {QStringLiteral("-c"), cmd});
}

// --- refresco ---------------------------------------------------------------

void NetworkPage::refrescar()
{
    if (!nmcliDisponible())
        return;
    actualizarEstado();
    actualizarWifi();
    actualizarGuardadas();
}

void NetworkPage::escanear()
{
    if (!nmcliDisponible())
        return;
    m_estado->setText(QStringLiteral("Buscando redes inalámbricas…"));
    actualizarSsidsGuardados();
    m_firmaWifi.clear();   // forzar el repintado con el resultado del escaneo
    ejecutar({QStringLiteral("-t"), QStringLiteral("-f"),
              QStringLiteral("IN-USE,SSID,SIGNAL,SECURITY"),
              QStringLiteral("dev"), QStringLiteral("wifi"), QStringLiteral("list"),
              QStringLiteral("--rescan"), QStringLiteral("yes")},
             [this](int, const QString &out) {
        poblarWifi(out);
        actualizarEstado();
    });
}

void NetworkPage::actualizarEstado()
{
    // Radio Wi-Fi
    ejecutar({QStringLiteral("radio"), QStringLiteral("wifi")},
             [this](int, const QString &out) {
        const QString v = out.trimmed();
        if (v.isEmpty())
            return;
        const bool activo = (v.compare(QLatin1String("enabled"), Qt::CaseInsensitive) == 0);
        const QSignalBlocker blocker(m_wifi);
        m_wifi->setChecked(activo);
    });

    // Dispositivos y conexión activa
    ejecutar({QStringLiteral("-t"), QStringLiteral("-f"),
              QStringLiteral("DEVICE,TYPE,STATE,CONNECTION"),
              QStringLiteral("device"), QStringLiteral("status")},
             [this](int, const QString &out) {
        QString nombre;
        QString tipo;
        QString dispositivo;
        for (const QString &linea : out.split(QLatin1Char('\n'), Qt::SkipEmptyParts)) {
            const QStringList campos = linea.split(QLatin1Char(':'));
            if (campos.size() < 3)
                continue;
            const QString dev    = campos.at(0);
            const QString ty     = campos.at(1);
            const QString estado = campos.at(2);
            const QString conexion = campos.mid(3).join(QLatin1Char(':'));
            if (ty == QLatin1String("wifi") && m_dispositivoWifi.isEmpty())
                m_dispositivoWifi = dev;
            if (estado == QLatin1String("connected") && dispositivo.isEmpty()
                && ty != QLatin1String("loopback")) {
                nombre = conexion.isEmpty() ? dev : conexion;
                tipo = ty;
                dispositivo = dev;
            }
        }
        m_dispositivoActivo = dispositivo;
        if (dispositivo.isEmpty()) {
            m_estado->setText(QStringLiteral("Sin conexión a la red."));
            return;
        }
        m_estado->setText(QStringLiteral("Conectado a «%1» (%2) en %3.")
                              .arg(nombre, tipoRedLegible(tipo), dispositivo));
        ejecutar({QStringLiteral("-g"), QStringLiteral("IP4.ADDRESS"),
                  QStringLiteral("device"), QStringLiteral("show"), dispositivo},
                 [this](int, const QString &salida) {
            const QStringList lineas = salida.split(QLatin1Char('\n'), Qt::SkipEmptyParts);
            if (lineas.isEmpty())
                return;
            const QString ip = lineas.first().trimmed().section(QLatin1Char('/'), 0, 0);
            if (!ip.isEmpty())
                m_estado->setText(m_estado->text()
                                  + QStringLiteral("  IP: %1").arg(ip));
        });
    });
}

void NetworkPage::actualizarWifi()
{
    ejecutar({QStringLiteral("-t"), QStringLiteral("-f"),
              QStringLiteral("IN-USE,SSID,SIGNAL,SECURITY"),
              QStringLiteral("dev"), QStringLiteral("wifi"), QStringLiteral("list"),
              QStringLiteral("--rescan"), QStringLiteral("no")},
             [this](int, const QString &out) { poblarWifi(out); });
}

void NetworkPage::poblarWifi(const QString &out)
{
    struct Red { QString ssid; int senal; bool segura; bool activa; };
    QHash<QString, Red> mejor;
    for (const QString &linea : out.split(QLatin1Char('\n'))) {
        const QString l = linea.trimmed();
        if (l.isEmpty())
            continue;
        // Formato terse IN-USE:SSID:SIGNAL:SECURITY; el SSID puede contener ':',
        // así que se separa desde el final.
        const int iSec = l.lastIndexOf(QLatin1Char(':'));
        if (iSec <= 0)
            continue;
        const QString seguridad = l.mid(iSec + 1);
        const QString pre = l.left(iSec);
        const int iSig = pre.lastIndexOf(QLatin1Char(':'));
        if (iSig <= 0)
            continue;
        const bool activa = pre.startsWith(QLatin1Char('*'));
        QString ssid = pre.left(iSig);
        if (activa)
            ssid.remove(0, 1);
        if (ssid.startsWith(QLatin1Char(':')))
            ssid.remove(0, 1);
        bool ok = false;
        const int senal = pre.mid(iSig + 1).toInt(&ok);
        if (!ok || ssid.isEmpty())
            continue;
        const bool segura = !seguridad.isEmpty();
        if (!mejor.contains(ssid) || mejor.value(ssid).senal < senal
            || (activa && !mejor.value(ssid).activa))
            mejor.insert(ssid, {ssid, senal, segura, activa});
    }

    QList<Red> redes;
    for (auto it = mejor.cbegin(); it != mejor.cend(); ++it)
        redes.append(it.value());
    std::sort(redes.begin(), redes.end(),
              [](const Red &a, const Red &b) { return a.senal > b.senal; });

    // Huella de la lista: si no cambió, no se repuebla (conserva el scroll y
    // evita parpadeos en el refresco periódico).
    QString firma;
    for (const Red &r : redes)
        firma += QStringLiteral("%1|%2|%3|%4;").arg(r.ssid).arg(r.senal)
                     .arg(r.segura ? 1 : 0).arg(r.activa ? 1 : 0);
    if (firma == m_firmaWifi)
        return;
    m_firmaWifi = firma;

    const QString seleccionado = m_listaWifi->currentItem()
        ? m_listaWifi->currentItem()->data(Qt::UserRole).toString() : QString();
    m_listaWifi->clear();

    if (redes.isEmpty()) {
        auto *item = new QListWidgetItem(QStringLiteral("(Sin redes detectadas)"),
                                         m_listaWifi);
        item->setFlags(Qt::NoItemFlags);
        return;
    }

    for (const Red &r : redes) {
        QString texto = r.ssid;
        if (r.segura)
            texto.prepend(QStringLiteral("🔒 "));
        if (r.activa)
            texto.prepend(QStringLiteral("● "));
        texto += QStringLiteral("    %1%").arg(r.senal);
        auto *item = new QListWidgetItem(iconoSenal(r.senal), texto, m_listaWifi);
        item->setData(Qt::UserRole, r.ssid);
        item->setData(Qt::UserRole + 1, r.segura);
        item->setData(Qt::UserRole + 2, r.activa);
        item->setToolTip(r.segura
            ? QStringLiteral("%1\nRed protegida · señal %2%").arg(r.ssid).arg(r.senal)
            : QStringLiteral("%1\nRed abierta · señal %2%").arg(r.ssid).arg(r.senal));
        if (r.ssid == seleccionado)
            m_listaWifi->setCurrentItem(item);
    }
}

void NetworkPage::actualizarGuardadas()
{
    ejecutar({QStringLiteral("-t"), QStringLiteral("-f"),
              QStringLiteral("NAME,UUID,TYPE,ACTIVE"),
              QStringLiteral("connection"), QStringLiteral("show")},
             [this](int, const QString &out) { poblarGuardadas(out); });
}

void NetworkPage::poblarGuardadas(const QString &out)
{
    const QString seleccionadoUuid = m_listaGuardadas->currentItem()
        ? m_listaGuardadas->currentItem()->data(Qt::UserRole).toString() : QString();
    m_listaGuardadas->clear();

    for (const QString &linea : out.split(QLatin1Char('\n'), Qt::SkipEmptyParts)) {
        const QStringList campos = linea.split(QLatin1Char(':'));
        if (campos.size() < 4)
            continue;
        const QString activo = campos.last();
        const QString tipo   = campos.at(campos.size() - 2);
        const QString uuid   = campos.at(campos.size() - 3);
        QString nombre = campos.mid(0, campos.size() - 3).join(QLatin1Char(':'));
        nombre.replace(QStringLiteral("\\:"), QStringLiteral(":"));
        if (tipo == QLatin1String("loopback"))
            continue;

        const bool activa = (activo == QLatin1String("yes"));
        QIcon icono = (tipo == QLatin1String("802-11-wireless"))
            ? QIcon::fromTheme(QStringLiteral("network-wireless"))
            : QIcon::fromTheme(QStringLiteral("network-wired"));
        if (icono.isNull())
            icono = QIcon::fromTheme(QStringLiteral("network-workgroup"));

        QString texto = nombre;
        if (activa)
            texto.prepend(QStringLiteral("● "));
        texto += QStringLiteral("    (%1)").arg(tipoRedLegible(tipo));

        auto *item = new QListWidgetItem(icono, texto, m_listaGuardadas);
        item->setData(Qt::UserRole, uuid);
        item->setData(Qt::UserRole + 1, activa);
        item->setData(Qt::UserRole + 2, tipo);
        item->setData(Qt::UserRole + 3, nombre);
        if (uuid == seleccionadoUuid)
            m_listaGuardadas->setCurrentItem(item);
    }

    if (m_listaGuardadas->count() == 0) {
        auto *item = new QListWidgetItem(QStringLiteral("(Sin conexiones guardadas)"),
                                         m_listaGuardadas);
        item->setFlags(Qt::NoItemFlags);
    }
}

void NetworkPage::actualizarSsidsGuardados()
{
    // SSID de cada perfil Wi-Fi guardado (para saber si la clave ya está
    // almacenada y no volver a pedirla). Una sola tubería de shell: es lectura
    // y no interviene ninguna entrada del usuario.
    ejecutarShell(QStringLiteral(
        "nmcli -t -f NAME,TYPE connection show | "
        "while IFS= read -r linea; do "
        "t=\"${linea##*:}\"; n=\"${linea%:*}\"; "
        "[ \"$t\" = \"802-11-wireless\" ] && "
        "nmcli -g 802-11-wireless.ssid connection show \"$n\" 2>/dev/null; "
        "done"),
        [this](int, const QString &out) {
            m_ssidsGuardados.clear();
            for (const QString &l : out.split(QLatin1Char('\n'), Qt::SkipEmptyParts))
                m_ssidsGuardados.insert(l.trimmed());
        });
}

// --- acciones ---------------------------------------------------------------

void NetworkPage::setWifiHabilitado(bool on)
{
    m_estado->setText(on ? QStringLiteral("Activando el Wi-Fi…")
                         : QStringLiteral("Desactivando el Wi-Fi…"));
    ejecutar({QStringLiteral("radio"), QStringLiteral("wifi"),
              on ? QStringLiteral("on") : QStringLiteral("off")},
             [this](int, const QString &) {
        refrescar();
        if (m_wifi->isChecked())
            escanear();
    });
}

void NetworkPage::conectarItem(QListWidgetItem *it)
{
    if (!it || !(it->flags() & Qt::ItemIsEnabled))
        return;
    const QString ssid  = it->data(Qt::UserRole).toString();
    const bool    segura = it->data(Qt::UserRole + 1).toBool();
    const bool    activa = it->data(Qt::UserRole + 2).toBool();
    if (ssid.isEmpty())
        return;
    if (activa) {
        m_estado->setText(QStringLiteral("Ya estás conectado a «%1».").arg(ssid));
        return;
    }

    QString clave;
    if (segura && !m_ssidsGuardados.contains(ssid)) {
        // Red protegida sin perfil: hay que pedir la contraseña ANTES de
        // invocar a nmcli (si no, se queda esperando al agente de secretos).
        bool ok = false;
        clave = QInputDialog::getText(this, QStringLiteral("Red segura"),
            QStringLiteral("Contraseña de «%1»:").arg(ssid),
            QLineEdit::Password, QString(), &ok);
        if (!ok || clave.isEmpty()) {
            m_estado->setText(QStringLiteral("Conexión a «%1» cancelada.").arg(ssid));
            return;
        }
    }

    QStringList args{QStringLiteral("--wait"), QStringLiteral("30"),
                     QStringLiteral("device"), QStringLiteral("wifi"),
                     QStringLiteral("connect"), ssid};
    if (!clave.isEmpty())
        args << QStringLiteral("password") << clave;

    m_estado->setText(QStringLiteral("Conectando a «%1»…").arg(ssid));
    ejecutar(args, [this, ssid](int code, const QString &) {
        if (code != 0) {
            m_estado->setText(QStringLiteral(
                "No se pudo conectar a «%1». Comprueba la contraseña o que el "
                "Wi-Fi esté activado.").arg(ssid));
        } else {
            m_estado->setText(QStringLiteral("Conectado a «%1».").arg(ssid));
        }
        refrescar();
    });
}

void NetworkPage::desconectarWifi()
{
    if (m_dispositivoWifi.isEmpty()) {
        m_estado->setText(QStringLiteral("No se detecta ninguna interfaz Wi-Fi."));
        return;
    }
    m_estado->setText(QStringLiteral("Desconectando…"));
    ejecutar({QStringLiteral("device"), QStringLiteral("disconnect"),
              m_dispositivoWifi},
             [this](int, const QString &) { refrescar(); });
}

void NetworkPage::activarSeleccionada()
{
    QListWidgetItem *it = m_listaGuardadas->currentItem();
    if (!it || !(it->flags() & Qt::ItemIsEnabled))
        return;
    const QString uuid = it->data(Qt::UserRole).toString();
    if (uuid.isEmpty())
        return;
    m_estado->setText(QStringLiteral("Activando la conexión…"));
    ejecutar({QStringLiteral("connection"), QStringLiteral("up"), uuid},
             [this](int code, const QString &) {
        if (code != 0)
            m_estado->setText(QStringLiteral("No se pudo activar la conexión."));
        refrescar();
    });
}

void NetworkPage::desactivarSeleccionada()
{
    QListWidgetItem *it = m_listaGuardadas->currentItem();
    if (!it || !(it->flags() & Qt::ItemIsEnabled))
        return;
    const QString uuid = it->data(Qt::UserRole).toString();
    if (uuid.isEmpty())
        return;
    ejecutar({QStringLiteral("connection"), QStringLiteral("down"), uuid},
             [this](int, const QString &) { refrescar(); });
}

void NetworkPage::olvidarSeleccionada()
{
    QListWidgetItem *it = m_listaGuardadas->currentItem();
    if (!it || !(it->flags() & Qt::ItemIsEnabled))
        return;
    const QString uuid = it->data(Qt::UserRole).toString();
    if (uuid.isEmpty())
        return;
    const QString nombre = it->data(Qt::UserRole + 3).toString();
    if (QMessageBox::question(this, QStringLiteral("Olvidar conexión"),
            QStringLiteral("¿Eliminar el perfil guardado «%1»? Se borrarán "
                           "también sus contraseñas.").arg(nombre),
            QMessageBox::Yes | QMessageBox::No, QMessageBox::No) != QMessageBox::Yes)
        return;
    ejecutar({QStringLiteral("connection"), QStringLiteral("delete"), uuid},
             [this](int, const QString &) {
        actualizarSsidsGuardados();
        refrescar();
    });
}

// ============================================================================
//  Páginas: Sonido · Bluetooth · Fecha y Hora · Aplicaciones · Dispositivos ·
//  Información — controles reales sobre el sistema
// ----------------------------------------------------------------------------
//  Siguen el patrón de NetworkPage: QWidget con Q_OBJECT que consulta y aplica
//  cambios en vivo con herramientas externas (pactl/amixer, bluetoothctl,
//  timedatectl, xdg-mime, lsblk/udisksctl, lpstat). Ninguna página toca el
//  sistema en modo instantánea (STELLARBOX_CONFIG_SNAP); todos los comandos
//  llevan tiempo de espera para no bloquear la interfaz.
// ============================================================================

// Primera línea no vacía de la salida de un comando (para mensajes de error)
static QString stellarPrimeraLinea(const QString &texto)
{
    const QStringList lineas = texto.split(QLatin1Char('\n'));
    for (const QString &linea : lineas) {
        const QString t = linea.trimmed();
        if (!t.isEmpty())
            return t;
    }
    return QString();
}

// Tamaño legible en KiB/MiB/GiB a partir de bytes.
static QString stellarFormatoBytes(quint64 bytes)
{
    if (bytes >= 1024ULL * 1024 * 1024)
        return QStringLiteral("%1 GiB")
            .arg(double(bytes) / (1024.0 * 1024 * 1024), 0, 'f', 1);
    if (bytes >= 1024ULL * 1024)
        return QStringLiteral("%1 MiB")
            .arg(double(bytes) / (1024.0 * 1024), 0, 'f', 0);
    return QStringLiteral("%1 KiB")
        .arg(double(bytes) / 1024.0, 0, 'f', 0);
}

// Ejecuta un comando de sistema que necesita privilegios (timedatectl
// set-timezone, set-ntp y set-time): primero intenta directo —el polkit
// permite al usuario activo cambiar la hora— y si falla, con pkexec.
static CmdOut ejecutarConPrivilegios(const QString &programa,
                                     const QStringList &args,
                                     int timeoutMs = 8000)
{
    CmdOut r = ejecutarComandoSync(programa, args, timeoutMs);
    if (r.code == 0)
        return r;
    if (!stellarHasExecutable(QStringLiteral("pkexec")))
        return r;
    QStringList pargs{ programa };
    pargs.append(args);
    return ejecutarComandoSync(QStringLiteral("pkexec"), pargs, timeoutMs);
}

// --- página "Sonido" -------------------------------------------------------
// Controla el volumen, el silencio y el dispositivo de salida/entrada con
// pactl (PulseAudio/PipeWire). Si solo hay amixer, se limita al control
// "Master" (salida) y "Capture" (micrófono).
class SoundPage : public QWidget
{
    Q_OBJECT

public:
    explicit SoundPage(QWidget *parent = nullptr);

private slots:
    void refrescar();

private:
    void construirUi();
    void aplicarVolumen();
    void aplicarSilencio(bool silenciado);
    void aplicarMicVolumen();
    void aplicarMicSilencio(bool silenciado);
    void informarError(const QString &accion, const CmdOut &r);

    QString m_backend;          // "pactl" · "amixer" · vacío = sin audio
    bool    m_cargando = false; // evita bucles al refrescar los controles
    bool    m_consultando = false;

    QWidget     *m_filaDispositivo = nullptr;
    QComboBox   *m_dispositivo = nullptr;
    QSlider     *m_volumen = nullptr;
    QLabel      *m_valorVolumen = nullptr;
    QCheckBox   *m_silencio = nullptr;
    QSlider     *m_mic = nullptr;
    QLabel      *m_valorMic = nullptr;
    QCheckBox   *m_silencioMic = nullptr;
    QLabel      *m_estado = nullptr;
    QTimer      *m_retardoVol = nullptr;   // aplaca los cambios del deslizador
    QTimer      *m_retardoMic = nullptr;
};

SoundPage::SoundPage(QWidget *parent) : QWidget(parent)
{
    construirUi();

    if (stellarHasExecutable(QStringLiteral("pactl")))
        m_backend = QStringLiteral("pactl");
    else if (stellarHasExecutable(QStringLiteral("amixer")))
        m_backend = QStringLiteral("amixer");

    if (m_backend.isEmpty()) {
        m_estado->setText(QStringLiteral(
            "No se encontró pactl ni amixer: no hay gestión de audio disponible."));
        m_filaDispositivo->setVisible(false);
        m_volumen->setEnabled(false);
        m_silencio->setEnabled(false);
        m_mic->setEnabled(false);
        m_silencioMic->setEnabled(false);
        return;
    }

    if (m_backend == QLatin1String("amixer"))
        m_filaDispositivo->setVisible(false);   // amixer no lista salidas

    refrescar();

    // El volumen puede cambiar desde fuera (teclas multimedia, OSD): sondeo.
    if (!qEnvironmentVariableIsSet("STELLARBOX_CONFIG_SNAP")) {
        auto *sondeo = new QTimer(this);
        connect(sondeo, &QTimer::timeout, this, [this] {
            if (isVisible())
                refrescar();
        });
        sondeo->start(5000);
    }
}

void SoundPage::construirUi()
{
    auto *salida = new QGroupBox(QStringLiteral("Salida"), this);
    auto *formSalida = new QFormLayout(salida);

    m_filaDispositivo = new QWidget(salida);
    auto *filaDisp = new QHBoxLayout(m_filaDispositivo);
    filaDisp->setContentsMargins(0, 0, 0, 0);
    m_dispositivo = new QComboBox(m_filaDispositivo);
    m_dispositivo->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    m_dispositivo->setMinimumContentsLength(24);
    filaDisp->addWidget(m_dispositivo, 1);
    connect(m_dispositivo, &QComboBox::currentIndexChanged, this, [this] {
        if (m_cargando || m_backend != QLatin1String("pactl"))
            return;
        const QString sink = m_dispositivo->currentData().toString();
        if (!sink.isEmpty())
            ejecutarComando(this, QStringLiteral("pactl"),
                            { QStringLiteral("set-default-sink"), sink },
                            [this](const CmdOut &r) {
                if (r.code != 0)
                    informarError(QStringLiteral("cambiar el dispositivo de salida"), r);
                refrescar();
            });
    });
    formSalida->addRow(QStringLiteral("Dispositivo:"), m_filaDispositivo);

    auto *filaVol = new QWidget(salida);
    auto *layVol = new QHBoxLayout(filaVol);
    layVol->setContentsMargins(0, 0, 0, 0);
    m_volumen = new QSlider(Qt::Horizontal, filaVol);
    m_volumen->setRange(0, 100);
    m_volumen->setMinimumWidth(160);
    m_valorVolumen = new QLabel(QStringLiteral("0 %"), filaVol);
    m_valorVolumen->setMinimumWidth(44);
    m_valorVolumen->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
    m_silencio = new QCheckBox(QStringLiteral("Silenciado"), filaVol);
    layVol->addWidget(m_volumen, 1);
    layVol->addWidget(m_valorVolumen);
    layVol->addWidget(m_silencio);
    formSalida->addRow(QStringLiteral("Volumen:"), filaVol);

    m_retardoVol = new QTimer(this);
    m_retardoVol->setSingleShot(true);
    m_retardoVol->setInterval(200);
    connect(m_retardoVol, &QTimer::timeout, this, &SoundPage::aplicarVolumen);
    connect(m_volumen, &QSlider::valueChanged, this, [this](int v) {
        m_valorVolumen->setText(QStringLiteral("%1 %").arg(v));
        if (!m_cargando)
            m_retardoVol->start();
    });
    connect(m_silencio, &QCheckBox::toggled, this, [this](bool on) {
        if (!m_cargando)
            aplicarSilencio(on);
    });

    auto *entrada = new QGroupBox(QStringLiteral("Entrada (micrófono)"), this);
    auto *formEntrada = new QFormLayout(entrada);

    auto *filaMic = new QWidget(entrada);
    auto *layMic = new QHBoxLayout(filaMic);
    layMic->setContentsMargins(0, 0, 0, 0);
    m_mic = new QSlider(Qt::Horizontal, filaMic);
    m_mic->setRange(0, 100);
    m_mic->setMinimumWidth(160);
    m_valorMic = new QLabel(QStringLiteral("0 %"), filaMic);
    m_valorMic->setMinimumWidth(44);
    m_valorMic->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
    m_silencioMic = new QCheckBox(QStringLiteral("Silenciado"), filaMic);
    layMic->addWidget(m_mic, 1);
    layMic->addWidget(m_valorMic);
    layMic->addWidget(m_silencioMic);
    formEntrada->addRow(QStringLiteral("Micrófono:"), filaMic);

    m_retardoMic = new QTimer(this);
    m_retardoMic->setSingleShot(true);
    m_retardoMic->setInterval(200);
    connect(m_retardoMic, &QTimer::timeout, this, &SoundPage::aplicarMicVolumen);
    connect(m_mic, &QSlider::valueChanged, this, [this](int v) {
        m_valorMic->setText(QStringLiteral("%1 %").arg(v));
        if (!m_cargando)
            m_retardoMic->start();
    });
    connect(m_silencioMic, &QCheckBox::toggled, this, [this](bool on) {
        if (!m_cargando)
            aplicarMicSilencio(on);
    });

    m_estado = new QLabel(this);
    m_estado->setWordWrap(true);
    m_estado->setTextInteractionFlags(Qt::TextSelectableByMouse);

    auto *btnRefrescar = new QPushButton(QStringLiteral("Actualizar"), this);
    connect(btnRefrescar, &QPushButton::clicked, this, &SoundPage::refrescar);
    auto *filaEstado = new QHBoxLayout;
    filaEstado->addWidget(m_estado, 1);
    filaEstado->addWidget(btnRefrescar);

    auto *lay = new QVBoxLayout(this);
    lay->addWidget(salida);
    lay->addWidget(entrada);
    lay->addLayout(filaEstado);
    lay->addStretch();
}

void SoundPage::refrescar()
{
    if (m_backend.isEmpty() || m_consultando)
        return;
    m_consultando = true;
    const QString backend = m_backend;
    const bool listar = m_dispositivo->count() == 0;
    auto *watcher = new QFutureWatcher<QVector<CmdOut>>(this);
    connect(watcher, &QFutureWatcher<QVector<CmdOut>>::finished, this,
            [this, watcher, backend, listar] {
    const QVector<CmdOut> results = watcher->result();
    watcher->deleteLater();
    m_consultando = false;
    m_cargando = true;

    if (backend == QLatin1String("pactl")) {
        // --- lista de salidas (solo la primera vez) ---------------------------
        if (listar && m_dispositivo->count() == 0) {
            const CmdOut &lista = results.at(0);
            QString nombre, desc;
            const auto guardar = [this, &nombre, &desc] {
                if (!nombre.isEmpty())
                    m_dispositivo->addItem(desc.isEmpty() ? nombre : desc, nombre);
                nombre.clear();
                desc.clear();
            };
            const QStringList lineas = lista.out.split(QLatin1Char('\n'));
            for (const QString &linea : lineas) {
                const QString t = linea.trimmed();
                if (t.startsWith(QLatin1String("Sink #"))) {
                    guardar();
                } else if (t.startsWith(QLatin1String("Name:"))) {
                    nombre = t.mid(5).trimmed();
                } else if (t.startsWith(QLatin1String("Description:"))) {
                    desc = t.mid(12).trimmed();
                }
            }
            guardar();
        }

        // selecciona la salida predeterminada
        const CmdOut &info = results.at(1);
        static const QRegularExpression reDef(
            QStringLiteral("^Default Sink:\\s*(\\S+)"),
            QRegularExpression::MultilineOption);
        const QRegularExpressionMatch mDef = reDef.match(info.out);
        if (mDef.hasMatch()) {
            const int idx = m_dispositivo->findData(mDef.captured(1));
            if (idx >= 0)
                m_dispositivo->setCurrentIndex(idx);
        }

        const CmdOut &vol = results.at(2);
        static const QRegularExpression rePct(QStringLiteral("(\\d+)%"));
        const QRegularExpressionMatch mVol = rePct.match(vol.out);
        if (mVol.hasMatch() && !m_volumen->isSliderDown() && !m_retardoVol->isActive())
            m_volumen->setValue(mVol.captured(1).toInt());

        const CmdOut &mute = results.at(3);
        m_silencio->setChecked(mute.out.contains(QStringLiteral("yes")));

        const CmdOut &mvol = results.at(4);
        const QRegularExpressionMatch mMvol = rePct.match(mvol.out);
        if (mMvol.hasMatch() && !m_mic->isSliderDown() && !m_retardoMic->isActive())
            m_mic->setValue(mMvol.captured(1).toInt());

        const CmdOut &mmute = results.at(5);
        m_silencioMic->setChecked(mmute.out.contains(QStringLiteral("yes")));

        m_estado->setText(vol.code == 0
            ? QStringLiteral("Audio: PulseAudio/PipeWire (pactl).")
            : QStringLiteral("Sin servidor de audio activo (pactl no responde)."));
    } else {
        // --- amixer: solo los controles Master y Capture ---------------------
        const CmdOut &master = results.at(0);
        static const QRegularExpression reAmp(QStringLiteral("\\[(\\d+)%\\]"));
        const QRegularExpressionMatch mM = reAmp.match(master.out);
        if (mM.hasMatch() && !m_volumen->isSliderDown() && !m_retardoVol->isActive())
            m_volumen->setValue(mM.captured(1).toInt());
        m_silencio->setChecked(master.out.contains(QStringLiteral("[off]")));

        const CmdOut &capt = results.at(1);
        const QRegularExpressionMatch mC = reAmp.match(capt.out);
        if (mC.hasMatch() && !m_mic->isSliderDown() && !m_retardoMic->isActive())
            m_mic->setValue(mC.captured(1).toInt());
        m_silencioMic->setChecked(capt.out.contains(QStringLiteral("[off]")));

        m_estado->setText(QStringLiteral("Audio: ALSA (amixer), controles "
                                         "Master y Capture."));
    }

    m_cargando = false;
    });
    watcher->setFuture(QtConcurrent::run([backend, listar] {
        QVector<CmdOut> results;
        if (backend == QLatin1String("pactl")) {
            results.append(listar ? ejecutarComandoSync(QStringLiteral("pactl"),
                {QStringLiteral("list"), QStringLiteral("sinks")}, 3000) : CmdOut{});
            results.append(ejecutarComandoSync(QStringLiteral("pactl"), {QStringLiteral("info")}, 2500));
            for (const QString &action : {QStringLiteral("get-sink-volume"), QStringLiteral("get-sink-mute"),
                                          QStringLiteral("get-source-volume"), QStringLiteral("get-source-mute")}) {
                const QString target = action.contains(QLatin1String("sink"))
                    ? QStringLiteral("@DEFAULT_SINK@") : QStringLiteral("@DEFAULT_SOURCE@");
                results.append(ejecutarComandoSync(QStringLiteral("pactl"), {action, target}, 2500));
            }
        } else {
            results.append(ejecutarComandoSync(QStringLiteral("amixer"),
                {QStringLiteral("-M"), QStringLiteral("get"), QStringLiteral("Master")}, 2500));
            results.append(ejecutarComandoSync(QStringLiteral("amixer"),
                {QStringLiteral("-M"), QStringLiteral("get"), QStringLiteral("Capture")}, 2500));
        }
        return results;
    }));
}

void SoundPage::aplicarVolumen()
{
    const int v = m_volumen->value();
    if (m_backend == QLatin1String("pactl")) {
        const QString sink = m_dispositivo->currentData().toString();
        ejecutarComando(this, QStringLiteral("pactl"),
                        { QStringLiteral("set-sink-volume"),
                          sink.isEmpty() ? QStringLiteral("@DEFAULT_SINK@") : sink,
                          QStringLiteral("%1%").arg(v) },
                        [this](const CmdOut &r) {
            if (r.code != 0)
                informarError(QStringLiteral("ajustar el volumen"), r);
        });
    } else {
        ejecutarComando(this, QStringLiteral("amixer"),
                        { QStringLiteral("-q"), QStringLiteral("-M"),
                          QStringLiteral("set"), QStringLiteral("Master"),
                          QStringLiteral("%1%").arg(v) },
                        [this](const CmdOut &r) {
            if (r.code != 0)
                informarError(QStringLiteral("ajustar el volumen"), r);
        });
    }
}

void SoundPage::aplicarSilencio(bool silenciado)
{
    if (m_backend == QLatin1String("pactl")) {
        const QString sink = m_dispositivo->currentData().toString();
        ejecutarComando(this, QStringLiteral("pactl"),
                        { QStringLiteral("set-sink-mute"),
                          sink.isEmpty() ? QStringLiteral("@DEFAULT_SINK@") : sink,
                          silenciado ? QStringLiteral("1") : QStringLiteral("0") },
                        [this](const CmdOut &r) {
            if (r.code != 0)
                informarError(QStringLiteral("silenciar la salida"), r);
        });
    } else {
        ejecutarComando(this, QStringLiteral("amixer"),
                        { QStringLiteral("-q"), QStringLiteral("set"),
                          QStringLiteral("Master"),
                          silenciado ? QStringLiteral("mute")
                                     : QStringLiteral("unmute") },
                        [this](const CmdOut &r) {
            if (r.code != 0)
                informarError(QStringLiteral("silenciar la salida"), r);
        });
    }
}

void SoundPage::aplicarMicVolumen()
{
    const int v = m_mic->value();
    if (m_backend == QLatin1String("pactl")) {
        ejecutarComando(this, QStringLiteral("pactl"),
                        { QStringLiteral("set-source-volume"),
                          QStringLiteral("@DEFAULT_SOURCE@"),
                          QStringLiteral("%1%").arg(v) },
                        [this](const CmdOut &r) {
            if (r.code != 0)
                informarError(QStringLiteral("ajustar el micrófono"), r);
        });
    } else {
        ejecutarComando(this, QStringLiteral("amixer"),
                        { QStringLiteral("-q"), QStringLiteral("-M"),
                          QStringLiteral("set"), QStringLiteral("Capture"),
                          QStringLiteral("%1%").arg(v) },
                        [this](const CmdOut &r) {
            if (r.code != 0)
                informarError(QStringLiteral("ajustar el micrófono"), r);
        });
    }
}

void SoundPage::aplicarMicSilencio(bool silenciado)
{
    if (m_backend == QLatin1String("pactl")) {
        ejecutarComando(this, QStringLiteral("pactl"),
                        { QStringLiteral("set-source-mute"),
                          QStringLiteral("@DEFAULT_SOURCE@"),
                          silenciado ? QStringLiteral("1") : QStringLiteral("0") },
                        [this](const CmdOut &r) {
            if (r.code != 0)
                informarError(QStringLiteral("silenciar el micrófono"), r);
        });
    } else {
        ejecutarComando(this, QStringLiteral("amixer"),
                        { QStringLiteral("-q"), QStringLiteral("set"),
                          QStringLiteral("Capture"),
                          silenciado ? QStringLiteral("mute")
                                     : QStringLiteral("unmute") },
                        [this](const CmdOut &r) {
            if (r.code != 0)
                informarError(QStringLiteral("silenciar el micrófono"), r);
        });
    }
}

void SoundPage::informarError(const QString &accion, const CmdOut &r)
{
    const QString detalle = stellarPrimeraLinea(r.err.isEmpty() ? r.out : r.err);
    m_estado->setText(QStringLiteral("No se pudo %1%2")
                          .arg(accion,
                               detalle.isEmpty() ? QString()
                                                 : QStringLiteral(": %1").arg(detalle)));
}

// --- página "Bluetooth" ----------------------------------------------------
// Muestra el controlador y los dispositivos con bluetoothctl: encendido,
// búsqueda, emparejar, conectar, desconectar y olvidar. Se consulta el estado
// cada pocos segundos para reflejar cambios hechos desde otras herramientas.
class BluetoothPage : public QWidget
{
    Q_OBJECT

public:
    explicit BluetoothPage(QWidget *parent = nullptr);

private slots:
    void refrescar();
    void escanear();
    void emparejar();
    void conectar();
    void desconectar();
    void olvidar();

private:
    void construirUi();
    void poblarDispositivos(const QString &salida);
    void actualizarBotones();
    void informarError(const QString &accion, const CmdOut &r);
    QString macSeleccionada() const;

    QCheckBox      *m_encendido = nullptr;
    QPushButton    *m_btnEscanear = nullptr;
    QListWidget    *m_lista = nullptr;
    QPushButton    *m_btnEmparejar = nullptr;
    QPushButton    *m_btnConectar = nullptr;
    QPushButton    *m_btnDesconectar = nullptr;
    QPushButton    *m_btnOlvidar = nullptr;
    QLabel         *m_estado = nullptr;
    bool            m_hayBluetooth = false;
    bool            m_actualizando = false;
};

BluetoothPage::BluetoothPage(QWidget *parent) : QWidget(parent)
{
    construirUi();

    m_hayBluetooth = stellarHasExecutable(QStringLiteral("bluetoothctl"));
    if (!m_hayBluetooth) {
        m_encendido->setEnabled(false);
        m_btnEscanear->setEnabled(false);
        m_lista->setEnabled(false);
        m_estado->setText(QStringLiteral(
            "No se encontró «bluetoothctl»: instala el paquete «bluez» para "
            "gestionar dispositivos Bluetooth."));
        actualizarBotones();
        return;
    }

    refrescar();

    if (!qEnvironmentVariableIsSet("STELLARBOX_CONFIG_SNAP")) {
        auto *sondeo = new QTimer(this);
        connect(sondeo, &QTimer::timeout, this, [this] {
            if (isVisible())
                refrescar();
        });
        sondeo->start(6000);
    }
}

void BluetoothPage::construirUi()
{
    auto *filaSup = new QHBoxLayout;
    m_encendido = new QCheckBox(QStringLiteral("Bluetooth activado"), this);
    m_btnEscanear = new QPushButton(QStringLiteral("Buscar dispositivos"), this);
    connect(m_encendido, &QCheckBox::toggled, this, [this](bool on) {
        ejecutarComando(this, QStringLiteral("bluetoothctl"),
                        { QStringLiteral("power"),
                          on ? QStringLiteral("on") : QStringLiteral("off") },
                        [this](const CmdOut &r) {
            if (r.code != 0)
                informarError(QStringLiteral("encender/apagar Bluetooth"), r);
            refrescar();
        });
    });
    connect(m_btnEscanear, &QPushButton::clicked, this, &BluetoothPage::escanear);
    filaSup->addWidget(m_encendido);
    filaSup->addStretch();
    filaSup->addWidget(m_btnEscanear);

    m_lista = new QListWidget(this);
    m_lista->setMinimumHeight(140);
    connect(m_lista, &QListWidget::itemSelectionChanged,
            this, &BluetoothPage::actualizarBotones);

    auto *filaBotones = new QHBoxLayout;
    m_btnEmparejar   = new QPushButton(QStringLiteral("Emparejar"), this);
    m_btnConectar    = new QPushButton(QStringLiteral("Conectar"), this);
    m_btnDesconectar = new QPushButton(QStringLiteral("Desconectar"), this);
    m_btnOlvidar     = new QPushButton(QStringLiteral("Olvidar"), this);
    connect(m_btnEmparejar,   &QPushButton::clicked, this, &BluetoothPage::emparejar);
    connect(m_btnConectar,    &QPushButton::clicked, this, &BluetoothPage::conectar);
    connect(m_btnDesconectar, &QPushButton::clicked, this, &BluetoothPage::desconectar);
    connect(m_btnOlvidar,     &QPushButton::clicked, this, &BluetoothPage::olvidar);
    filaBotones->addWidget(m_btnEmparejar);
    filaBotones->addWidget(m_btnConectar);
    filaBotones->addWidget(m_btnDesconectar);
    filaBotones->addWidget(m_btnOlvidar);
    filaBotones->addStretch();

    m_estado = new QLabel(this);
    m_estado->setWordWrap(true);
    m_estado->setTextInteractionFlags(Qt::TextSelectableByMouse);

    auto *lay = new QVBoxLayout(this);
    lay->addLayout(filaSup);
    lay->addWidget(m_lista, 1);
    lay->addLayout(filaBotones);
    lay->addWidget(m_estado);

    actualizarBotones();
}

void BluetoothPage::refrescar()
{
    if (!m_hayBluetooth || m_actualizando)
        return;
    m_actualizando = true;
    ejecutarComando(this, QStringLiteral("bluetoothctl"), {QStringLiteral("show")},
                    [this](const CmdOut &show) {
        static const QRegularExpression rePow(QStringLiteral("^Powered:\\s*(\\w+)"),
                                              QRegularExpression::MultilineOption);
        const auto match = rePow.match(show.out);
        if (match.hasMatch()) {
            const QSignalBlocker blocker(m_encendido);
            m_encendido->setChecked(match.captured(1) == QLatin1String("yes"));
        }
        ejecutarComando(this, QStringLiteral("bluetoothctl"), {QStringLiteral("devices")},
                        [this](const CmdOut &devs) {
            const QString previous = macSeleccionada();
            poblarDispositivos(devs.out);
            for (int i = 0; !previous.isEmpty() && i < m_lista->count(); ++i) {
                auto *item = m_lista->item(i);
                if (item->data(Qt::UserRole).toString() == previous) {
                    m_lista->setCurrentItem(item);
                    break;
                }
            }
            m_actualizando = false;
            actualizarBotones();
        }, 3000);
    }, 3000);
}

void BluetoothPage::poblarDispositivos(const QString &salida)
{
    static const QRegularExpression reDev(
        QStringLiteral("^Device\\s+(\\S+)\\s+(.+)$"),
        QRegularExpression::MultilineOption);

    QHash<QString, QString> previos;   // mac → texto mostrado
    for (int i = 0; i < m_lista->count(); ++i) {
        QListWidgetItem *it = m_lista->item(i);
        previos.insert(it->data(Qt::UserRole).toString(), it->text());
    }

    m_lista->clear();
    QRegularExpressionMatchIterator it = reDev.globalMatch(salida);
    while (it.hasNext()) {
        const QRegularExpressionMatch m = it.next();
        const QString mac = m.captured(1);
        auto *item = new QListWidgetItem(previos.value(mac, m.captured(2)), m_lista);
        item->setData(Qt::UserRole, mac);
        item->setToolTip(mac);
    }

    // el estado (emparejado/conectado) llega de forma asíncrona, dispositivo
    // a dispositivo, para no bloquear la interfaz
    for (int i = 0; i < m_lista->count(); ++i) {
        QListWidgetItem *item = m_lista->item(i);
        const QString mac = item->data(Qt::UserRole).toString();
        QString base = item->text();
        if (base.contains(QLatin1String(" — ")))
            base = base.left(base.indexOf(QLatin1String(" — ")));
        ejecutarComando(this, QStringLiteral("bluetoothctl"),
                        { QStringLiteral("info"), mac },
                        [this, item, mac, base](const CmdOut &r) {
            if (item->data(Qt::UserRole).toString() != mac)
                return;   // la lista cambió mientras esperábamos
            const bool emparejado = r.out.contains(QStringLiteral("Paired: yes"));
            const bool conectado  = r.out.contains(QStringLiteral("Connected: yes"));
            item->setData(Qt::UserRole + 1, emparejado);
            item->setData(Qt::UserRole + 2, conectado);
            QString texto = base + QStringLiteral(" — ");
            if (conectado)
                texto += QStringLiteral("conectado");
            else if (emparejado)
                texto += QStringLiteral("emparejado");
            else
                texto += QStringLiteral("no emparejado");
            item->setText(texto);
            actualizarBotones();
        }, 4000);
    }
}

void BluetoothPage::actualizarBotones()
{
    QListWidgetItem *it = m_lista->currentItem();
    const bool hay = it != nullptr && m_hayBluetooth;
    const bool emparejado = hay && it->data(Qt::UserRole + 1).toBool();
    const bool conectado  = hay && it->data(Qt::UserRole + 2).toBool();
    m_btnEmparejar->setEnabled(hay && !emparejado);
    m_btnConectar->setEnabled(hay && emparejado && !conectado);
    m_btnDesconectar->setEnabled(hay && conectado);
    m_btnOlvidar->setEnabled(hay && emparejado);
}

QString BluetoothPage::macSeleccionada() const
{
    QListWidgetItem *it = m_lista->currentItem();
    return it ? it->data(Qt::UserRole).toString() : QString();
}

void BluetoothPage::escanear()
{
    m_btnEscanear->setEnabled(false);
    m_estado->setText(QStringLiteral("Buscando dispositivos cercanos (8 s)…"));
    // bluetoothctl --timeout sale solo; el tiempo extra cubre versiones viejas
    ejecutarComando(this, QStringLiteral("bluetoothctl"),
                    { QStringLiteral("--timeout"), QStringLiteral("8"),
                      QStringLiteral("scan"), QStringLiteral("on") },
                    [this](const CmdOut &) {
        m_btnEscanear->setEnabled(true);
        refrescar();
    }, 12000);
}

void BluetoothPage::emparejar()
{
    const QString mac = macSeleccionada();
    if (mac.isEmpty())
        return;
    m_estado->setText(QStringLiteral("Emparejando con %1 (confirma en el "
                                     "dispositivo si te lo pide)…").arg(mac));
    ejecutarComando(this, QStringLiteral("bluetoothctl"),
                    { QStringLiteral("pair"), mac },
                    [this, mac](const CmdOut &r) {
        if (r.code == 0)
            m_estado->setText(QStringLiteral("Dispositivo %1 emparejado.").arg(mac));
        else
            informarError(QStringLiteral("emparejar ") + mac, r);
        refrescar();
    }, 40000);
}

void BluetoothPage::conectar()
{
    const QString mac = macSeleccionada();
    if (mac.isEmpty())
        return;
    m_estado->setText(QStringLiteral("Conectando con %1…").arg(mac));
    ejecutarComando(this, QStringLiteral("bluetoothctl"),
                    { QStringLiteral("connect"), mac },
                    [this, mac](const CmdOut &r) {
        if (r.code == 0)
            m_estado->setText(QStringLiteral("Conectado a %1.").arg(mac));
        else
            informarError(QStringLiteral("conectar a ") + mac, r);
        refrescar();
    }, 25000);
}

void BluetoothPage::desconectar()
{
    const QString mac = macSeleccionada();
    if (mac.isEmpty())
        return;
    ejecutarComando(this, QStringLiteral("bluetoothctl"),
                    { QStringLiteral("disconnect"), mac },
                    [this, mac](const CmdOut &r) {
        if (r.code == 0)
            m_estado->setText(QStringLiteral("Desconectado de %1.").arg(mac));
        else
            informarError(QStringLiteral("desconectar de ") + mac, r);
        refrescar();
    }, 15000);
}

void BluetoothPage::olvidar()
{
    const QString mac = macSeleccionada();
    if (mac.isEmpty())
        return;
    if (QMessageBox::question(this, QStringLiteral("Olvidar dispositivo"),
            QStringLiteral("¿Eliminar el dispositivo %1 de la lista de "
                           "dispositivos pareados?").arg(mac),
            QMessageBox::Yes | QMessageBox::No, QMessageBox::No) != QMessageBox::Yes)
        return;
    ejecutarComando(this, QStringLiteral("bluetoothctl"),
                    { QStringLiteral("remove"), mac },
                    [this, mac](const CmdOut &r) {
        if (r.code == 0)
            m_estado->setText(QStringLiteral("Dispositivo %1 eliminado.").arg(mac));
        else
            informarError(QStringLiteral("eliminar ") + mac, r);
        refrescar();
    }, 15000);
}

void BluetoothPage::informarError(const QString &accion, const CmdOut &r)
{
    const QString detalle = stellarPrimeraLinea(r.err.isEmpty() ? r.out : r.err);
    m_estado->setText(QStringLiteral("No se pudo %1%2")
                          .arg(accion,
                               detalle.isEmpty() ? QString()
                                                 : QStringLiteral(": %1").arg(detalle)));
}

// --- página "Fecha y Hora" -------------------------------------------------
// Consulta y ajusta la zona horaria, la sincronización NTP y la fecha/hora
// manual con timedatectl (con pkexec como respaldo si el polkit lo exige).
// El formato de 24 h es un ajuste de la aplicación: lo lee SettingsDialog al
// aceptar y se guarda en settings.ini.
class DateTimePage : public QWidget
{
    Q_OBJECT

public:
    explicit DateTimePage(QWidget *parent = nullptr);

    bool uses24h() const { return m_formato->currentIndex() == 0; }
    void setUses24h(bool on) { m_formato->setCurrentIndex(on ? 0 : 1); }

private slots:
    void refrescar();

private:
    void construirUi();
    void cargarZonas();
    void aplicarZona(const QString &zona);
    void alternarNtp(bool activo);
    void aplicarFechaHora();
    void informarError(const QString &accion, const CmdOut &r);

    QLabel         *m_reloj = nullptr;
    QComboBox      *m_zona = nullptr;
    QCheckBox      *m_ntp = nullptr;
    QDateTimeEdit  *m_fechaHora = nullptr;
    QComboBox      *m_formato = nullptr;
    QLabel         *m_estado = nullptr;
};

DateTimePage::DateTimePage(QWidget *parent) : QWidget(parent)
{
    construirUi();

    if (!stellarHasExecutable(QStringLiteral("timedatectl"))) {
        m_zona->setEnabled(false);
        m_ntp->setEnabled(false);
        m_fechaHora->setEnabled(false);
        m_estado->setText(QStringLiteral(
            "No se encontró «timedatectl» (systemd): la fecha y la hora no "
            "pueden cambiarse desde aquí."));
        return;
    }

    cargarZonas();
    refrescar();

    auto *relojTimer = new QTimer(this);
    connect(relojTimer, &QTimer::timeout, this, [this] {
        m_reloj->setText(QDateTime::currentDateTime().toString(
            QStringLiteral("dddd, d 'de' MMMM yyyy, HH:mm:ss")));
    });
    relojTimer->start(1000);
    m_reloj->setText(QDateTime::currentDateTime().toString(
        QStringLiteral("dddd, d 'de' MMMM yyyy, HH:mm:ss")));
}

void DateTimePage::construirUi()
{
    m_reloj = new QLabel(this);
    m_reloj->setStyleSheet(QStringLiteral("font-size: 16pt; font-weight: 600;"));

    auto *zona = new QGroupBox(QStringLiteral("Zona horaria"), this);
    auto *formZona = new QFormLayout(zona);
    m_zona = new QComboBox(zona);
    m_zona->setEditable(true);
    m_zona->setInsertPolicy(QComboBox::NoInsert);
    m_zona->setCompleter(new QCompleter(m_zona->model(), m_zona));
    m_zona->setMinimumContentsLength(24);
    m_zona->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    formZona->addRow(QStringLiteral("Zona horaria:"), m_zona);
    connect(m_zona, &QComboBox::textActivated, this, &DateTimePage::aplicarZona);

    m_ntp = new QCheckBox(
        QStringLiteral("Sincronizar la hora con servidores de red (NTP)"), this);
    connect(m_ntp, &QCheckBox::toggled, this, &DateTimePage::alternarNtp);
    auto *layNtp = new QVBoxLayout;
    layNtp->addWidget(m_ntp);
    formZona->addRow(QString(), layNtp);

    auto *manual = new QGroupBox(QStringLiteral("Ajuste manual"), this);
    auto *formManual = new QFormLayout(manual);
    m_fechaHora = new QDateTimeEdit(QDateTime::currentDateTime(), manual);
    m_fechaHora->setCalendarPopup(true);
    m_fechaHora->setDisplayFormat(QStringLiteral("dd/MM/yyyy HH:mm:ss"));
    auto *btnAplicar = new QPushButton(QStringLiteral("Establecer fecha y hora"), manual);
    connect(btnAplicar, &QPushButton::clicked, this, &DateTimePage::aplicarFechaHora);
    auto *filaManual = new QHBoxLayout;
    filaManual->addWidget(m_fechaHora);
    filaManual->addWidget(btnAplicar);
    filaManual->addStretch();
    formManual->addRow(QStringLiteral("Fecha y hora:"), filaManual);

    auto *formato = new QGroupBox(QStringLiteral("Formato del reloj"), this);
    auto *formFormato = new QFormLayout(formato);
    m_formato = new QComboBox(formato);
    m_formato->addItem(QStringLiteral("24 horas (14:30)"));
    m_formato->addItem(QStringLiteral("12 horas (2:30 PM)"));
    formFormato->addRow(QStringLiteral("Formato de hora:"), m_formato);
    auto *notaFormato = new QLabel(
        QStringLiteral("Se aplica al reloj del escritorio al pulsar Aceptar."),
        formato);
    notaFormato->setStyleSheet(QStringLiteral("color: gray;"));
    formFormato->addRow(QString(), notaFormato);

    m_estado = new QLabel(this);
    m_estado->setWordWrap(true);
    m_estado->setTextInteractionFlags(Qt::TextSelectableByMouse);

    auto *btnRefrescar = new QPushButton(QStringLiteral("Actualizar"), this);
    connect(btnRefrescar, &QPushButton::clicked, this, &DateTimePage::refrescar);
    auto *filaEstado = new QHBoxLayout;
    filaEstado->addWidget(m_estado, 1);
    filaEstado->addWidget(btnRefrescar);

    auto *lay = new QVBoxLayout(this);
    lay->addWidget(m_reloj, 0, Qt::AlignHCenter);
    lay->addSpacing(8);
    lay->addWidget(zona);
    lay->addWidget(manual);
    lay->addWidget(formato);
    lay->addLayout(filaEstado);
    lay->addStretch();
}

void DateTimePage::cargarZonas()
{
    ejecutarComando(this, QStringLiteral("timedatectl"),
                    {QStringLiteral("list-timezones")}, [this](const CmdOut &r) {
    if (r.code != 0)
        return;
    QStringList zonas = r.out.split(QLatin1Char('\n'), Qt::SkipEmptyParts);
    for (QString &z : zonas)
        z = z.trimmed();
    zonas.removeAll(QString());
    std::sort(zonas.begin(), zonas.end());
    const QString previous = m_zona->currentText();
    const QSignalBlocker blocker(m_zona);
    m_zona->addItems(zonas);
    if (!previous.isEmpty())
        m_zona->setCurrentText(previous);
    }, 5000);
}

void DateTimePage::refrescar()
{
    ejecutarComando(this, QStringLiteral("timedatectl"),
                    {QStringLiteral("status")}, [this](const CmdOut &r) {
    static const QRegularExpression reZona(
        QStringLiteral("^Time zone:\\s*(\\S+)"),
        QRegularExpression::MultilineOption);
    static const QRegularExpression reNtp(
        QStringLiteral("^NTP (?:active|synchronized):\\s*(\\w+)"),
        QRegularExpression::MultilineOption);

    const QRegularExpressionMatch mZona = reZona.match(r.out);
    if (mZona.hasMatch()) {
        const QString zona = mZona.captured(1);
        const int idx = m_zona->findText(zona);
        if (idx >= 0) {
            const QSignalBlocker blocker(m_zona);
            m_zona->setCurrentIndex(idx);
        } else if (!zona.isEmpty()) {
            const QSignalBlocker blocker(m_zona);
            m_zona->setEditText(zona);
        }
    }

    QRegularExpressionMatchIterator it = reNtp.globalMatch(r.out);
    while (it.hasNext()) {
        const QRegularExpressionMatch m = it.next();
        if (m.captured(1) == QLatin1String("yes")) {
            const QSignalBlocker blocker(m_ntp);
            m_ntp->setChecked(true);
            break;
        }
        if (m.captured(1) == QLatin1String("no")) {
            const QSignalBlocker blocker(m_ntp);
            m_ntp->setChecked(false);
        }
    }

    m_estado->setText(r.code == 0
        ? QStringLiteral("Hora del sistema consultada con timedatectl.")
        : QStringLiteral("timedatectl no respondió; revisa la sesión de systemd."));
    }, 4000);
}

void DateTimePage::aplicarZona(const QString &zona)
{
    if (zona.isEmpty())
        return;
    m_estado->setText(QStringLiteral("Cambiando la zona horaria a %1…").arg(zona));
    const CmdOut r = ejecutarConPrivilegios(QStringLiteral("timedatectl"),
                                            { QStringLiteral("set-timezone"), zona });
    if (r.code == 0)
        m_estado->setText(QStringLiteral("Zona horaria establecida en %1.").arg(zona));
    else
        informarError(QStringLiteral("cambiar la zona horaria"), r);
}

void DateTimePage::alternarNtp(bool activo)
{
    m_estado->setText(QStringLiteral("%1 la sincronización NTP…")
                          .arg(activo ? QStringLiteral("Activando")
                                      : QStringLiteral("Desactivando")));
    const CmdOut r = ejecutarConPrivilegios(
        QStringLiteral("timedatectl"),
        { QStringLiteral("set-ntp"), activo ? QStringLiteral("true")
                                            : QStringLiteral("false") });
    if (r.code == 0)
        m_estado->setText(activo
            ? QStringLiteral("Sincronización NTP activada.")
            : QStringLiteral("Sincronización NTP desactivada."));
    else
        informarError(QStringLiteral("cambiar la sincronización NTP"), r);
}

void DateTimePage::aplicarFechaHora()
{
    const QString cuando = m_fechaHora->dateTime().toString(
        QStringLiteral("yyyy-MM-dd HH:mm:ss"));
    m_estado->setText(QStringLiteral("Estableciendo la fecha y hora…"));
    const CmdOut r = ejecutarConPrivilegios(QStringLiteral("timedatectl"),
                                            { QStringLiteral("set-time"), cuando });
    if (r.code == 0)
        m_estado->setText(QStringLiteral("Fecha y hora establecidas en %1.").arg(cuando));
    else
        informarError(QStringLiteral("establecer la fecha y la hora"), r);
    refrescar();
}

void DateTimePage::informarError(const QString &accion, const CmdOut &r)
{
    const QString detalle = stellarPrimeraLinea(r.err.isEmpty() ? r.out : r.err);
    m_estado->setText(QStringLiteral("No se pudo %1%2")
                          .arg(accion,
                               detalle.isEmpty() ? QString()
                                                 : QStringLiteral(": %1").arg(detalle)));
}

// --- página "Aplicaciones" -------------------------------------------------
// Aplicaciones predeterminadas por tipo de contenido (navegador, editor,
// visor de imágenes, reproductores, PDF y gestor de archivos) usando
// xdg-mime. Los candidatos se leen de los ficheros .desktop instalados.
struct AppEscritorio {
    QString id;       // archivo .desktop, p. ej. "firefox.desktop"
    QString nombre;   // Nombre= (o Nombre[es]=) mostrado en el desplegable
};

struct AppsLoadResult {
    QHash<QString, QVector<AppEscritorio>> porMime;
    QHash<QString, QString> nombres;
    QHash<QString, QString> predeterminadas;
};

static void leerAplicacionesEscritorio(QHash<QString, QVector<AppEscritorio>> *porMime,
                                       QHash<QString, QString> *nombrePorId)
{
    QStringList dirs = QStandardPaths::standardLocations(
        QStandardPaths::ApplicationsLocation);
    if (!dirs.contains(QStringLiteral("/usr/share/applications")))
        dirs << QStringLiteral("/usr/share/applications");

    const auto registrar = [&](const QString &ruta) {
        QDir dir(ruta);
        const QFileInfoList ficheros = dir.entryInfoList(
            { QStringLiteral("*.desktop") }, QDir::Files, QDir::Name);
        for (const QFileInfo &fi : ficheros) {
            QFile f(fi.absoluteFilePath());
            if (!f.open(QIODevice::ReadOnly | QIODevice::Text))
                continue;
            QString nombre, nombreEs;
            QStringList mimes;
            bool oculta = false, esApp = false;
            QTextStream in(&f);
            while (!in.atEnd()) {
                const QString linea = in.readLine();
                if (linea.startsWith(QLatin1String("Name[es]="))) {
                    nombreEs = linea.mid(9).trimmed();
                } else if (linea.startsWith(QLatin1String("Name="))) {
                    if (nombre.isEmpty())
                        nombre = linea.mid(5).trimmed();
                } else if (linea.startsWith(QLatin1String("MimeType="))) {
                    const QStringList partes = linea.mid(9).split(QLatin1Char(';'));
                    for (const QString &p : partes)
                        if (!p.trimmed().isEmpty())
                            mimes << p.trimmed();
                } else if (linea.startsWith(QLatin1String("Hidden=true"))) {
                    oculta = true;
                } else if (linea.startsWith(QLatin1String("NoDisplay=true"))) {
                    oculta = true;
                } else if (linea.startsWith(QLatin1String("Type=Application"))) {
                    esApp = true;
                }
            }
            if (oculta || !esApp || mimes.isEmpty())
                continue;
            const QString id = fi.fileName();
            const QString mostrar = nombreEs.isEmpty() ? nombre : nombreEs;
            if (mostrar.isEmpty())
                continue;
            (*nombrePorId)[id] = mostrar;
            AppEscritorio app{ id, mostrar };
            for (const QString &mime : mimes) {
                QVector<AppEscritorio> &lista = (*porMime)[mime];
                bool existe = false;
                for (const AppEscritorio &a : lista)
                    if (a.id == id) { existe = true; break; }
                if (!existe)
                    lista.append(app);
            }
        }
    };

    for (const QString &d : dirs)
        registrar(d);
}

class AppsPage : public QWidget
{
    Q_OBJECT

public:
    explicit AppsPage(QWidget *parent = nullptr);

private slots:
    void elegirPredeterminada(int fila);

private:
    void construirUi();
    void cargarAplicaciones();
    void rellenarFila(int fila, const QString &mime, const QString &idActual);
    void informar(const QString &texto);

    struct Fila {
        QString etiqueta;
        QString mime;
        QComboBox *combo = nullptr;
    };
    QVector<Fila> m_filas;
    QHash<QString, QVector<AppEscritorio>> m_porMime;
    QHash<QString, QString> m_nombrePorId;
    QLabel *m_estado = nullptr;
    bool m_cargando = false;
};

AppsPage::AppsPage(QWidget *parent) : QWidget(parent)
{
    construirUi();
    cargarAplicaciones();
}

void AppsPage::construirUi()
{
    auto *caja = new QGroupBox(
        QStringLiteral("Aplicaciones predeterminadas por tipo de contenido"), this);
    auto *form = new QFormLayout(caja);

    const struct { const char *etiqueta; const char *mime; } filas[] = {
        { "Navegador web",        "text/html" },
        { "Editor de texto",      "text/plain" },
        { "Visor de imágenes",    "image/png" },
        { "Reproductor de audio", "audio/mpeg" },
        { "Reproductor de vídeo", "video/mp4" },
        { "Visor de PDF",         "application/pdf" },
        { "Gestor de archivos",   "inode/directory" },
    };
    for (const auto &f : filas) {
        Fila fila;
        fila.etiqueta = QString::fromUtf8(f.etiqueta);
        fila.mime = QString::fromUtf8(f.mime);
        fila.combo = new QComboBox(caja);
        fila.combo->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
        fila.combo->setMinimumContentsLength(24);
        form->addRow(fila.etiqueta + QStringLiteral(":"), fila.combo);
        const int indice = m_filas.size();
        m_filas.append(fila);
        connect(fila.combo, &QComboBox::currentIndexChanged, this,
                [this, indice](int idx) {
            if (idx >= 0)
                elegirPredeterminada(indice);
        });
    }

    m_estado = new QLabel(this);
    m_estado->setWordWrap(true);
    m_estado->setTextInteractionFlags(Qt::TextSelectableByMouse);

    auto *lay = new QVBoxLayout(this);
    lay->addWidget(caja);
    lay->addWidget(m_estado);
    lay->addStretch();
}

void AppsPage::cargarAplicaciones()
{
    m_cargando = true;
    QStringList mimes;
    for (const auto &fila : m_filas) {
        mimes.append(fila.mime);
        fila.combo->setEnabled(false);
    }
    informar(QStringLiteral("Buscando aplicaciones instaladas…"));
    auto *watcher = new QFutureWatcher<AppsLoadResult>(this);
    connect(watcher, &QFutureWatcher<AppsLoadResult>::finished, this, [this, watcher] {
        const AppsLoadResult data = watcher->result();
        watcher->deleteLater();
        m_porMime = data.porMime;
        m_nombrePorId = data.nombres;
        for (int i = 0; i < m_filas.size(); ++i) {
            rellenarFila(i, m_filas[i].mime, data.predeterminadas.value(m_filas[i].mime));
            m_filas[i].combo->setEnabled(true);
        }
        m_cargando = false;
        informar(QStringLiteral("Aplicaciones instaladas leídas de los ficheros .desktop del sistema."));
    });
    watcher->setFuture(QtConcurrent::run([mimes] {
        AppsLoadResult data;
        leerAplicacionesEscritorio(&data.porMime, &data.nombres);
        for (const QString &mime : mimes) {
            const CmdOut result = ejecutarComandoSync(QStringLiteral("xdg-mime"),
                {QStringLiteral("query"), QStringLiteral("default"), mime}, 2500);
            data.predeterminadas.insert(mime, result.out.trimmed());
        }
        return data;
    }));
}

void AppsPage::rellenarFila(int fila, const QString &mime, const QString &idActual)
{
    QComboBox *combo = m_filas[fila].combo;
    const QSignalBlocker blocker(combo);
    combo->clear();

    QVector<AppEscritorio> candidatas = m_porMime.value(mime);
    std::sort(candidatas.begin(), candidatas.end(),
              [](const AppEscritorio &a, const AppEscritorio &b) {
        return a.nombre.localeAwareCompare(b.nombre) < 0;
    });

    bool idEncontrado = idActual.isEmpty();
    for (const AppEscritorio &a : candidatas) {
        combo->addItem(QIcon::fromTheme(QStringLiteral("application-x-executable")),
                       a.nombre, a.id);
        if (a.id == idActual) {
            combo->setCurrentIndex(combo->count() - 1);
            idEncontrado = true;
        }
    }
    if (!idEncontrado) {
        // está instalada en una ruta no inspeccionada: se muestra igualmente
        const QString nombre = m_nombrePorId.value(idActual, idActual);
        combo->insertItem(0, nombre, idActual);
        combo->setCurrentIndex(0);
    }
}

void AppsPage::elegirPredeterminada(int fila)
{
    if (m_cargando)
        return;
    QComboBox *combo = m_filas[fila].combo;
    const QString id = combo->currentData().toString();
    const QString mime = m_filas[fila].mime;
    if (id.isEmpty())
        return;

    ejecutarComando(this, QStringLiteral("xdg-mime"),
                    { QStringLiteral("default"), id, mime },
                    [this, fila, id, mime](const CmdOut &r) {
        if (r.code != 0) {
            informar(QStringLiteral("No se pudo establecer la aplicación "
                                     "predeterminada para %1.").arg(mime));
            cargarAplicaciones();
            return;
        }
        // el navegador también se registra con xdg-settings
        if (mime == QLatin1String("text/html")
            && stellarHasExecutable(QStringLiteral("xdg-settings"))) {
            ejecutarComando(this, QStringLiteral("xdg-settings"),
                            { QStringLiteral("set"), QStringLiteral("default-web-browser"),
                              id }, nullptr);
        }
        informar(QStringLiteral("%1 es ahora la aplicación predeterminada "
                                "para %2.")
                     .arg(m_nombrePorId.value(id, id), mime));
    }, 5000);
}

void AppsPage::informar(const QString &texto)
{
    m_estado->setText(texto);
}

// --- página "Dispositivos" -------------------------------------------------
// Almacenamiento (lsblk + udisksctl para montar/desmontar), impresoras
// (lpstat de CUPS) y dispositivos USB (lsusb). Todo en vivo, sin guardar nada.
class DevicesPage : public QWidget
{
    Q_OBJECT

public:
    explicit DevicesPage(QWidget *parent = nullptr);

private slots:
    void refrescar();

private:
    void construirUi();
    void cargarAlmacenamiento(const CmdOut &result);
    void cargarImpresoras(const CmdOut &result);
    void cargarUsb(const CmdOut &result);
    void montarSeleccionada();
    void desmontarSeleccionada();
    void actualizarBotones();
    void informarError(const QString &accion, const CmdOut &r);

    QTreeWidget *m_arbol = nullptr;
    QListWidget *m_impresoras = nullptr;
    QListWidget *m_usb = nullptr;
    QPushButton *m_btnMontar = nullptr;
    QPushButton *m_btnDesmontar = nullptr;
    QLabel *m_estado = nullptr;
    bool m_consultando = false;
};

DevicesPage::DevicesPage(QWidget *parent) : QWidget(parent)
{
    construirUi();
    refrescar();
}

void DevicesPage::construirUi()
{
    // --- almacenamiento -----------------------------------------------------
    auto *almacenamiento = new QGroupBox(QStringLiteral("Almacenamiento"), this);
    auto *layAlm = new QVBoxLayout(almacenamiento);

    m_arbol = new QTreeWidget(almacenamiento);
    m_arbol->setHeaderLabels({ QStringLiteral("Dispositivo"),
                               QStringLiteral("Tamaño"),
                               QStringLiteral("Tipo"),
                               QStringLiteral("S. ficheros"),
                               QStringLiteral("Montado en") });
    m_arbol->setRootIsDecorated(true);
    m_arbol->setUniformRowHeights(true);
    connect(m_arbol, &QTreeWidget::itemSelectionChanged, this, [this] {
        actualizarBotones();
    });
    layAlm->addWidget(m_arbol, 1);

    m_btnMontar = new QPushButton(QStringLiteral("Montar"), almacenamiento);
    m_btnDesmontar = new QPushButton(QStringLiteral("Desmontar"), almacenamiento);
    auto *btnRefrescarAlm = new QPushButton(QStringLiteral("Actualizar"), almacenamiento);
    connect(m_btnMontar, &QPushButton::clicked, this, &DevicesPage::montarSeleccionada);
    connect(m_btnDesmontar, &QPushButton::clicked, this, &DevicesPage::desmontarSeleccionada);
    connect(btnRefrescarAlm, &QPushButton::clicked, this, &DevicesPage::refrescar);
    auto *filaBotones = new QHBoxLayout;
    filaBotones->addWidget(m_btnMontar);
    filaBotones->addWidget(m_btnDesmontar);
    filaBotones->addWidget(btnRefrescarAlm);
    filaBotones->addStretch();
    layAlm->addLayout(filaBotones);

    // --- impresoras y USB ---------------------------------------------------
    auto *impresorasBox = new QGroupBox(QStringLiteral("Impresoras (CUPS)"), this);
    auto *layImp = new QVBoxLayout(impresorasBox);
    m_impresoras = new QListWidget(impresorasBox);
    m_impresoras->setMinimumHeight(70);
    layImp->addWidget(m_impresoras);

    auto *usbBox = new QGroupBox(QStringLiteral("Dispositivos USB"), this);
    auto *layUsb = new QVBoxLayout(usbBox);
    m_usb = new QListWidget(usbBox);
    m_usb->setMinimumHeight(70);
    layUsb->addWidget(m_usb);

    auto *filaLateral = new QHBoxLayout;
    filaLateral->addWidget(impresorasBox, 1);
    filaLateral->addWidget(usbBox, 1);

    m_estado = new QLabel(this);
    m_estado->setWordWrap(true);
    m_estado->setTextInteractionFlags(Qt::TextSelectableByMouse);

    auto *lay = new QVBoxLayout(this);
    lay->addWidget(almacenamiento, 2);
    lay->addLayout(filaLateral, 1);
    lay->addWidget(m_estado);

    actualizarBotones();
}

void DevicesPage::refrescar()
{
    if (m_consultando)
        return;
    m_consultando = true;
    m_estado->setText(QStringLiteral("Consultando dispositivos…"));
    auto *watcher = new QFutureWatcher<QVector<CmdOut>>(this);
    connect(watcher, &QFutureWatcher<QVector<CmdOut>>::finished, this, [this, watcher] {
        const auto results = watcher->result();
        watcher->deleteLater();
        m_consultando = false;
        cargarAlmacenamiento(results.at(0));
        cargarImpresoras(results.at(1));
        cargarUsb(results.at(2));
    });
    watcher->setFuture(QtConcurrent::run([] {
        QVector<CmdOut> results;
        results.append(ejecutarComandoSync(QStringLiteral("lsblk"),
            {QStringLiteral("-J"), QStringLiteral("-b"), QStringLiteral("-o"),
             QStringLiteral("NAME,SIZE,TYPE,FSTYPE,MOUNTPOINT,MODEL,TRAN")}, 5000));
        results.append(ejecutarComandoSync(QStringLiteral("lpstat"), {QStringLiteral("-p")}, 4000));
        results.append(ejecutarComandoSync(QStringLiteral("lsusb"), {}, 4000));
        return results;
    }));
}

void DevicesPage::cargarAlmacenamiento(const CmdOut &r)
{
    m_arbol->clear();

    if (!stellarHasExecutable(QStringLiteral("lsblk"))) {
        m_estado->setText(QStringLiteral(
            "No se encontró «lsblk»: no se puede listar el almacenamiento."));
        return;
    }

    if (r.code != 0) {
        m_estado->setText(QStringLiteral("lsblk no respondió: %1")
                              .arg(stellarPrimeraLinea(r.err.isEmpty() ? r.out : r.err)));
        return;
    }

    const QJsonDocument doc = QJsonDocument::fromJson(r.out.toUtf8());
    if (!doc.isObject()) {
        m_estado->setText(QStringLiteral("lsblk devolvió una salida no reconocida."));
        return;
    }

    int discos = 0, particiones = 0;
    // std::function (no auto): la lambda se llama a sí misma con los hijos
    std::function<void(QTreeWidgetItem *, const QJsonObject &)> agregarItem =
        [&](QTreeWidgetItem *padre, const QJsonObject &nodo) {
        const QString tipo = nodo.value(QStringLiteral("type")).toString();
        if (tipo == QLatin1String("loop") || tipo == QLatin1String("ram"))
            return;   // dispositivos ficticios: solo ensucian la lista
        const QString nombre = nodo.value(QStringLiteral("name")).toString();
        if (nombre.isEmpty())
            return;

        auto *it = padre
            ? new QTreeWidgetItem(padre, QStringList{ QStringLiteral("/dev/%1").arg(nombre) })
            : new QTreeWidgetItem(m_arbol, QStringList{ QStringLiteral("/dev/%1").arg(nombre) });
        it->setText(1, stellarFormatoBytes(
                        quint64(nodo.value(QStringLiteral("size")).toDouble())));
        it->setText(2, tipo);
        it->setText(3, nodo.value(QStringLiteral("fstype")).toString());
        it->setText(4, nodo.value(QStringLiteral("mountpoint")).toString());

        const QString modelo = nodo.value(QStringLiteral("model")).toString();
        const QString transporte = nodo.value(QStringLiteral("tran")).toString();
        QString ayuda = modelo;
        if (!transporte.isEmpty())
            ayuda += ayuda.isEmpty() ? transporte
                                     : QStringLiteral(" (%1)").arg(transporte);
        if (!ayuda.isEmpty())
            it->setToolTip(0, ayuda.trimmed());

        it->setData(0, Qt::UserRole, QStringLiteral("/dev/%1").arg(nombre));
        it->setData(0, Qt::UserRole + 1, tipo);

        if (tipo == QLatin1String("disk"))
            ++discos;
        else
            ++particiones;

        const QJsonArray hijos = nodo.value(QStringLiteral("children")).toArray();
        for (const QJsonValue &v : hijos)
            if (v.isObject())
                agregarItem(it, v.toObject());
    };

    const QJsonArray raices = doc.object().value(
        QStringLiteral("blockdevices")).toArray();
    for (const QJsonValue &v : raices)
        if (v.isObject())
            agregarItem(nullptr, v.toObject());

    m_arbol->expandToDepth(0);
    for (int i = 0; i < m_arbol->topLevelItemCount(); ++i)
        m_arbol->topLevelItem(i)->setExpanded(true);

    const bool hayUdisks = stellarHasExecutable(QStringLiteral("udisksctl"));
    if (!hayUdisks)
        m_estado->setText(QStringLiteral(
            "Sin «udisksctl» (udisks2): solo se puede consultar, no montar."));
    actualizarBotones();
    Q_UNUSED(discos);
    Q_UNUSED(particiones);
}

void DevicesPage::cargarImpresoras(const CmdOut &r)
{
    m_impresoras->clear();

    if (!stellarHasExecutable(QStringLiteral("lpstat"))) {
        auto *it = new QListWidgetItem(
            QStringLiteral("CUPS no está instalado (no se encontró lpstat)."),
            m_impresoras);
        it->setFlags(Qt::NoItemFlags);
        return;
    }

    static const QRegularExpression reImp(
        QStringLiteral("^printer\\s+(\\S+)\\s+is\\s+(.+)$"),
        QRegularExpression::MultilineOption);
    QRegularExpressionMatchIterator it = reImp.globalMatch(r.out);
    int total = 0;
    while (it.hasNext()) {
        const QRegularExpressionMatch m = it.next();
        QString estado = m.captured(2).trimmed();
        if (estado.startsWith(QLatin1String("idle")))
            estado = QStringLiteral("en espera");
        else if (estado.startsWith(QLatin1String("printing")))
            estado = QStringLiteral("imprimiendo");
        else if (estado.startsWith(QLatin1String("disabled")))
            estado = QStringLiteral("desactivada");
        auto *item = new QListWidgetItem(
            QStringLiteral("%1 — %2").arg(m.captured(1), estado), m_impresoras);
        item->setFlags(Qt::NoItemFlags);
        ++total;
    }
    if (total == 0) {
        auto *item = new QListWidgetItem(
            r.code == 0 ? QStringLiteral("No hay impresoras configuradas.")
                        : QStringLiteral("lpstat no respondió; ¿CUPS detenido?"),
            m_impresoras);
        item->setFlags(Qt::NoItemFlags);
    }
}

void DevicesPage::cargarUsb(const CmdOut &r)
{
    m_usb->clear();

    if (!stellarHasExecutable(QStringLiteral("lsusb"))) {
        auto *it = new QListWidgetItem(
            QStringLiteral("No se encontró «lsusb» (paquete usbutils)."), m_usb);
        it->setFlags(Qt::NoItemFlags);
        return;
    }

    static const QRegularExpression reUsb(
        QStringLiteral("^Bus\\s+\\d+\\s+Device\\s+\\d+:\\s+ID\\s+\\S+\\s+(.+)$"),
        QRegularExpression::MultilineOption);
    QRegularExpressionMatchIterator it = reUsb.globalMatch(r.out);
    int total = 0;
    while (it.hasNext()) {
        const QRegularExpressionMatch m = it.next();
        auto *item = new QListWidgetItem(m.captured(1).trimmed(), m_usb);
        item->setFlags(Qt::NoItemFlags);
        ++total;
    }
    if (total == 0) {
        auto *item = new QListWidgetItem(
            r.code == 0 ? QStringLiteral("No hay dispositivos USB conectados.")
                        : QStringLiteral("lsusb no respondió."), m_usb);
        item->setFlags(Qt::NoItemFlags);
    }
}

void DevicesPage::actualizarBotones()
{
    QTreeWidgetItem *it = m_arbol->currentItem();
    if (!it) {
        m_btnMontar->setEnabled(false);
        m_btnDesmontar->setEnabled(false);
        return;
    }
    const bool montado = !it->text(4).isEmpty();
    const bool hayUdisks = stellarHasExecutable(QStringLiteral("udisksctl"));
    // solo se montan particiones con sistema de ficheros (no discos completos)
    const bool apta = !it->text(3).isEmpty() && !montado;
    m_btnMontar->setEnabled(hayUdisks && apta);
    m_btnDesmontar->setEnabled(hayUdisks && montado);
}

void DevicesPage::montarSeleccionada()
{
    QTreeWidgetItem *it = m_arbol->currentItem();
    if (!it)
        return;
    const QString dispositivo = it->data(0, Qt::UserRole).toString();
    if (dispositivo.isEmpty())
        return;
    m_estado->setText(QStringLiteral("Montando %1…").arg(dispositivo));
    ejecutarComando(this, QStringLiteral("udisksctl"),
                    { QStringLiteral("mount"), QStringLiteral("-b"), dispositivo },
                    [this, dispositivo](const CmdOut &r) {
        if (r.code == 0)
            m_estado->setText(QStringLiteral("%1 montado correctamente.")
                                  .arg(dispositivo));
        else
            informarError(QStringLiteral("montar ") + dispositivo, r);
        refrescar();
    }, 15000);
}

void DevicesPage::desmontarSeleccionada()
{
    QTreeWidgetItem *it = m_arbol->currentItem();
    if (!it)
        return;
    const QString dispositivo = it->data(0, Qt::UserRole).toString();
    if (dispositivo.isEmpty())
        return;
    m_estado->setText(QStringLiteral("Desmontando %1…").arg(dispositivo));
    ejecutarComando(this, QStringLiteral("udisksctl"),
                    { QStringLiteral("unmount"), QStringLiteral("-b"), dispositivo },
                    [this, dispositivo](const CmdOut &r) {
        if (r.code == 0)
            m_estado->setText(QStringLiteral("%1 desmontado correctamente.")
                                  .arg(dispositivo));
        else
            informarError(QStringLiteral("desmontar ") + dispositivo, r);
        refrescar();
    }, 15000);
}

void DevicesPage::informarError(const QString &accion, const CmdOut &r)
{
    const QString detalle = stellarPrimeraLinea(r.err.isEmpty() ? r.out : r.err);
    m_estado->setText(QStringLiteral("No se pudo %1%2")
                          .arg(accion,
                               detalle.isEmpty() ? QString()
                                                 : QStringLiteral(": %1").arg(detalle)));
}

// --- página "Información del sistema" --------------------------------------
// Datos básicos de hardware y sistema desde /etc/os-release, /proc, el espacio
// en disco (QStorageInfo) y, si están instalados, lspci e ip. Es la única
// página de solo lectura.
class SystemInfoPage : public QWidget
{
    Q_OBJECT

public:
    explicit SystemInfoPage(QWidget *parent = nullptr);

private:
    void construirUi();
    void refrescar();
    QLabel *agregarFila(QFormLayout *form, const QString &etiqueta);

    QLabel *m_so = nullptr;
    QLabel *m_host = nullptr;
    QLabel *m_kernel = nullptr;
    QLabel *m_arquitectura = nullptr;
    QLabel *m_qt = nullptr;
    QLabel *m_cpu = nullptr;
    QLabel *m_nucleos = nullptr;
    QLabel *m_memoria = nullptr;
    QLabel *m_discos = nullptr;
    QLabel *m_red = nullptr;
    QLabel *m_pci = nullptr;
};

SystemInfoPage::SystemInfoPage(QWidget *parent) : QWidget(parent)
{
    construirUi();
    refrescar();
}

QLabel *SystemInfoPage::agregarFila(QFormLayout *form, const QString &etiqueta)
{
    auto *valor = new QLabel(form->parentWidget());
    valor->setTextInteractionFlags(Qt::TextSelectableByMouse);
    valor->setWordWrap(true);
    form->addRow(etiqueta + QStringLiteral(":"), valor);
    return valor;
}

void SystemInfoPage::construirUi()
{
    auto *scroll = new QScrollArea(this);
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);
    auto *contenido = new QWidget(scroll);
    auto *layContenido = new QVBoxLayout(contenido);

    auto *sistema = new QGroupBox(QStringLiteral("Sistema"), contenido);
    auto *formSistema = new QFormLayout(sistema);
    m_so = agregarFila(formSistema, QStringLiteral("Sistema operativo"));
    m_host = agregarFila(formSistema, QStringLiteral("Equipo"));
    m_kernel = agregarFila(formSistema, QStringLiteral("Núcleo"));
    m_arquitectura = agregarFila(formSistema, QStringLiteral("Arquitectura"));
    m_qt = agregarFila(formSistema, QStringLiteral("Versión de Qt"));
    layContenido->addWidget(sistema);

    auto *hardware = new QGroupBox(QStringLiteral("Hardware"), contenido);
    auto *formHardware = new QFormLayout(hardware);
    m_cpu = agregarFila(formHardware, QStringLiteral("Procesador"));
    m_nucleos = agregarFila(formHardware, QStringLiteral("Núcleos"));
    m_memoria = agregarFila(formHardware, QStringLiteral("Memoria"));
    m_pci = agregarFila(formHardware, QStringLiteral("Gráfica (PCI)"));
    layContenido->addWidget(hardware);

    auto *recursos = new QGroupBox(QStringLiteral("Recursos"), contenido);
    auto *formRecursos = new QFormLayout(recursos);
    m_discos = agregarFila(formRecursos, QStringLiteral("Discos montados"));
    m_red = agregarFila(formRecursos, QStringLiteral("Red (IPv4)"));
    layContenido->addWidget(recursos);

    auto *btnRefrescar = new QPushButton(QStringLiteral("Actualizar"), contenido);
    connect(btnRefrescar, &QPushButton::clicked, this, &SystemInfoPage::refrescar);
    auto *filaBtn = new QHBoxLayout;
    filaBtn->addStretch();
    filaBtn->addWidget(btnRefrescar);
    layContenido->addLayout(filaBtn);
    layContenido->addStretch();

    scroll->setWidget(contenido);
    auto *lay = new QVBoxLayout(this);
    lay->addWidget(scroll);
}

void SystemInfoPage::refrescar()
{
    // --- sistema ------------------------------------------------------------
    QString nombreSo = QSysInfo::prettyProductName();
    QFile osRelease(QStringLiteral("/etc/os-release"));
    if (osRelease.open(QIODevice::ReadOnly | QIODevice::Text)) {
        QTextStream in(&osRelease);
        while (!in.atEnd()) {
            const QString linea = in.readLine().trimmed();
            if (linea.startsWith(QLatin1String("PRETTY_NAME="))) {
                nombreSo = linea.mid(12).trimmed();
                nombreSo.remove(0, 1);
                if (nombreSo.endsWith(QLatin1Char('"')))
                    nombreSo.chop(1);
                break;
            }
        }
    }
    m_so->setText(nombreSo);
    m_host->setText(QSysInfo::machineHostName());
    m_kernel->setText(QSysInfo::kernelVersion());
    m_arquitectura->setText(QSysInfo::currentCpuArchitecture());
    m_qt->setText(QString::fromLatin1(qVersion()));

    // --- hardware -----------------------------------------------------------
    QString modelo;
    int nucleos = 0;
    QFile cpuinfo(QStringLiteral("/proc/cpuinfo"));
    if (cpuinfo.open(QIODevice::ReadOnly | QIODevice::Text)) {
        QTextStream in(&cpuinfo);
        while (!in.atEnd()) {
            const QString linea = in.readLine();
            if (modelo.isEmpty()
                && (linea.startsWith(QLatin1String("model name"))
                    || linea.startsWith(QLatin1String("Model"))
                    || linea.startsWith(QLatin1String("Processor")))) {
                const int dosPuntos = linea.indexOf(QLatin1Char(':'));
                if (dosPuntos > 0)
                    modelo = linea.mid(dosPuntos + 1).trimmed();
            }
            if (linea.startsWith(QLatin1String("processor")))
                ++nucleos;
        }
    }
    if (modelo.isEmpty())
        modelo = QStringLiteral("desconocido");
    m_cpu->setText(modelo);
    m_nucleos->setText(nucleos > 0
        ? QStringLiteral("%1").arg(nucleos)
        : QStringLiteral("%1 (Qt)")
              .arg(QThread::idealThreadCount()));

    qint64 totalK = 0, disponibleK = 0;
    QFile meminfo(QStringLiteral("/proc/meminfo"));
    if (meminfo.open(QIODevice::ReadOnly | QIODevice::Text)) {
        QTextStream in(&meminfo);
        while (!in.atEnd()) {
            const QString linea = in.readLine();
            if (linea.startsWith(QLatin1String("MemTotal:"))) {
                totalK = linea.section(QLatin1Char(' '), 1, 1).trimmed().toLongLong();
            } else if (linea.startsWith(QLatin1String("MemAvailable:"))) {
                disponibleK = linea.section(QLatin1Char(' '), 1, 1).trimmed().toLongLong();
            }
        }
    }
    if (totalK > 0) {
        m_memoria->setText(QStringLiteral("%1 en total (%2 disponibles)")
                               .arg(stellarFormatoBytes(quint64(totalK) * 1024),
                                    stellarFormatoBytes(quint64(disponibleK) * 1024)));
    } else {
        m_memoria->setText(QStringLiteral("No se pudo leer /proc/meminfo."));
    }

    // --- gráfica (lspci es opcional) ----------------------------------------
    if (stellarHasExecutable(QStringLiteral("lspci"))) {
        m_pci->setText(QStringLiteral("Consultando…"));
        ejecutarComando(this, QStringLiteral("lspci"), {}, [this](const CmdOut &r) {
        QStringList graficas;
        static const QRegularExpression reGpu(
            QStringLiteral("VGA|3D controller|Display controller"));
        const QStringList lineas = r.out.split(QLatin1Char('\n'));
        for (const QString &linea : lineas)
            if (reGpu.match(linea).hasMatch())
                graficas << linea.trimmed();
        m_pci->setText(graficas.isEmpty()
            ? QStringLiteral("No se detectó ninguna controladora gráfica.")
            : graficas.join(QStringLiteral("; ")));
        }, 4000);
    } else {
        m_pci->setText(QStringLiteral("«lspci» no está instalado (paquete "
                                      "pciutils); no se puede consultar."));
    }

    // --- discos -------------------------------------------------------------
    m_discos->setText(QStringLiteral("Consultando…"));
    auto *diskWatcher = new QFutureWatcher<QStringList>(this);
    connect(diskWatcher, &QFutureWatcher<QStringList>::finished, this, [this, diskWatcher] {
        const QStringList discos = diskWatcher->result();
        diskWatcher->deleteLater();
        m_discos->setText(discos.isEmpty()
            ? QStringLiteral("No se detectaron discos montados.")
            : discos.join(QStringLiteral("\n")));
        m_discos->setWordWrap(true);
    });
    diskWatcher->setFuture(QtConcurrent::run([] {
    QStringList discos;
    const QList<QStorageInfo> volumenes = QStorageInfo::mountedVolumes();
    for (const QStorageInfo &v : volumenes) {
        if (!v.isValid() || !v.isReady() || v.bytesTotal() <= 0 || v.isReadOnly())
            continue;
        const QString ruta = v.rootPath();
        if (ruta.startsWith(QLatin1String("/run"))
            || ruta.startsWith(QLatin1String("/sys"))
            || ruta.startsWith(QLatin1String("/dev"))
            || ruta.startsWith(QLatin1String("/snap")))
            continue;
        discos << QStringLiteral("%1: %2 usados de %3")
                      .arg(ruta,
                           stellarFormatoBytes(quint64(v.bytesTotal() - v.bytesFree())),
                           stellarFormatoBytes(quint64(v.bytesTotal())));
    }
    return discos;
    }));

    // --- red (IPv4 global) --------------------------------------------------
    if (stellarHasExecutable(QStringLiteral("ip"))) {
        m_red->setText(QStringLiteral("Consultando…"));
        ejecutarComando(this, QStringLiteral("ip"),
                        {QStringLiteral("-o"), QStringLiteral("-4"), QStringLiteral("addr"),
                         QStringLiteral("show"), QStringLiteral("scope"), QStringLiteral("global")},
                        [this](const CmdOut &r) {
        static const QRegularExpression reIp(
            QStringLiteral("^\\d+:\\s+(\\S+)\\s+inet\\s+(\\d+\\.\\d+\\.\\d+/\\d+)"),
            QRegularExpression::MultilineOption);
        QStringList direcciones;
        QRegularExpressionMatchIterator it = reIp.globalMatch(r.out);
        while (it.hasNext()) {
            const QRegularExpressionMatch m = it.next();
            direcciones << QStringLiteral("%1: %2").arg(m.captured(1),
                                                        m.captured(2));
        }
        m_red->setText(direcciones.isEmpty()
            ? QStringLiteral("Sin dirección IPv4 global (¿sin conexión?).")
            : direcciones.join(QStringLiteral("; ")));
        }, 4000);
    } else {
        m_red->setText(QStringLiteral("El comando «ip» no está instalado "
                                      "(paquete iproute2)."));
    }
}

// ============================================================================
//  SettingsDialog : QDialog — configuración del escritorio con barra lateral
//  (Apariencia · Iconos y cursor · Desktop · Widget · Teclado · Ratón · Energía · Redes)
//  ============================================================================
class SettingsDialog : public QDialog
{
    Q_OBJECT

public:
    explicit SettingsDialog(const QString &wallpaperFilePath,
                            StellarSettingsMode modo, QWidget *parent = nullptr);

private:
    QWidget *makeAppearancePage();
    QWidget *makeStellarWimPage();
    QWidget *makePanelPage();
    QWidget *makeIconsCursorPage();
    QWidget *makeKeyboardPage();
    QWidget *makeMousePage();
    QWidget *makeDesktopPage();
    QWidget *makeWidgetPage();
    QWidget *makeEnergyPage();
    QWidget *makeNetworkPage();
    QWidget *makeSoundPage();
    QWidget *makeBluetoothPage();
    QWidget *makeDateTimePage();
    QWidget *makeAppsPage();
    QWidget *makeDevicesPage();
    QWidget *makeSystemInfoPage();

    void browseDir(QLineEdit *edit);
    void chooseWallpaper();
    void restoreWallpaper();
    void updateWallpaperLabel();
    void loadScreenInfo();
    void applyScreenInfo(const XrandrInfo &info);
    void reloadRates();
    void applyDisplayChanges();
    void restoreAllDefaults();
    void accept() override;

    // Tarjetas y contenido de widgets (Gravity Classic)
    void refreshWidgetCards();
    void refreshWidgetOrder();
    void chooseWidgetPhoto();
    void choosePerformanceMount();
    void addDesktopAppToList(QListWidget *list, const QString &title);
    void removeCurrentFromList(QListWidget *list);

    // Arranque automático XDG
    void refreshAutostartList();
    void addAutostartApp();
    void removeAutostartApp();

    AppSettings m_settings;
    QString m_wallpaperFilePath;

    // página de Fecha y Hora (lee el formato 24 h al aceptar)
    DateTimePage *m_dateTimePage = nullptr;

    QListWidget *m_sidebar = nullptr;
    QStackedWidget *m_pages = nullptr;
    QVector<std::function<QWidget *()>> m_pageFactories;
    QSpinBox *m_panelHeight = nullptr;
    QSpinBox *m_panelOpacity = nullptr;     // opacidad 30–100 %
    QComboBox *m_panelPosition = nullptr;   // arriba / abajo
    QCheckBox *m_panelAutoHide = nullptr;   // ocultar automáticamente
    QComboBox *m_panelEnds = nullptr;       // margen / borde a borde / estilo Windows XP
    QListWidget *m_pinnedAppsList = nullptr;   // panel/pinnedApps

    // Apariencia
    ElidedLabel *m_wallpaperLabel = nullptr;
    QComboBox *m_colorSchemeCombo = nullptr;
    QSpinBox  *m_iconSizeSpin   = nullptr;
    QCheckBox *m_iconComputer = nullptr;
    QCheckBox *m_iconUser     = nullptr;
    QCheckBox *m_iconNetwork  = nullptr;
    QCheckBox *m_iconTrash    = nullptr;
    QCheckBox *m_kwinDark      = nullptr;
    QCheckBox *m_appearanceOpaque = nullptr;   // appearance/opaque (perfil del fork)
    QCheckBox *m_noAnimations     = nullptr;   // appearance/animations (inverso)

    // Iconos y cursor
    QComboBox *m_iconThemeCombo   = nullptr;
    QComboBox *m_cursorThemeCombo = nullptr;
    QSpinBox  *m_cursorSizeSpin   = nullptr;

    // Teclado
    QComboBox *m_kbLayoutCombo  = nullptr;
    QLineEdit *m_kbVariantEdit  = nullptr;
    QComboBox *m_kbModelCombo   = nullptr;
    QSpinBox  *m_kbDelaySpin    = nullptr;
    QSpinBox  *m_kbIntervalSpin = nullptr;

    // Ratón / touchpad
    QSlider   *m_mouseAccelSlider = nullptr;
    QLabel    *m_mouseAccelValue  = nullptr;
    QCheckBox *m_mouseLeftHanded  = nullptr;
    QCheckBox *m_tpNaturalScroll  = nullptr;
    QCheckBox *m_tpTapToClick     = nullptr;
    QCheckBox *m_tpDisableWhileTyping = nullptr;

    // Desktop
    QLineEdit *m_desktopDirEdit = nullptr;
    QComboBox *m_resolutionCombo = nullptr;
    QComboBox *m_rateCombo = nullptr;
    QComboBox *m_rotationCombo = nullptr;
    XrandrInfo m_xrandr;
    QSize  m_initialMode;
    double m_initialRate = 0.0;
    int    m_initialRotation = 0;
    int    m_screenQueryGeneration = 0;

    // Widget. Las seis tarjetas se enlazan a SettingsController; m_widgetClock,
    // m_widgetDisk y m_widgetSystem apuntan a las casillas correspondientes para
    // mantener sincronizados los campos heredados de AppSettings.
    SettingsController *m_widgetSettings = nullptr;
    QCheckBox *m_cardChecks[kWidgetCardCount] = {};
    QCheckBox *m_widgetClock   = nullptr;   // clock
    QCheckBox *m_widgetPerformance = nullptr;
    QCheckBox *m_widgetQuick = nullptr;
    QCheckBox *m_widgetPhoto = nullptr;
    QCheckBox *m_widgetSystem  = nullptr;   // status
    QCheckBox *m_widgetNetwork = nullptr;   // heredado (Stellarbox)
    QCheckBox *m_widgetDisk    = nullptr;   // storage
    QCheckBox *m_widgetBattery = nullptr;   // heredado (Stellarbox)
    QListWidget *m_widgetOrderList = nullptr;
    QPushButton *m_widgetOrderUp = nullptr;
    QPushButton *m_widgetOrderDown = nullptr;
    QLineEdit *m_photoPathEdit = nullptr;      // widgets/photoPath
    QLineEdit *m_performanceMountEdit = nullptr; // widgets/performanceMount
    QListWidget *m_quickAppsList = nullptr;    // widgets/quickApps

    // Sesión
    QCheckBox *m_sessionAutostart = nullptr;
    QCheckBox *m_sessionWm = nullptr;
    QComboBox *m_sessionWmCombo = nullptr;

    // Arranque automático XDG (solo se escribe en el directorio del usuario)
    XdgAutostartModel *m_autostartModel = nullptr;
    QListWidget *m_autostartList = nullptr;
    QPushButton *m_autostartRemove = nullptr;

    // Energía (daemon)
    QCheckBox *m_idleEnabled = nullptr;
    QSpinBox  *m_idleMinutes = nullptr;
    QComboBox *m_idleAction = nullptr;
    QComboBox *m_lidAction = nullptr;
    QCheckBox *m_lowNotify = nullptr;
    QSpinBox  *m_lowPercent = nullptr;
    QComboBox *m_criticalAction = nullptr;
    QSpinBox  *m_criticalPercent = nullptr;
    QComboBox *m_powerProfile = nullptr;
};

// Hoja de estilo de la barra lateral del diálogo de Configuración.
// Sin un QSS global conserva el aspecto oscuro original; con un tema activo
// usa los colores de la paleta para acoplarse a él automáticamente.
static QString configSidebarStyleSheet()
{
    if (qApp->styleSheet().isEmpty())
        return QStringLiteral(R"(
            QListWidget#configSidebar {
                background: #22272e;
                border: none;
                outline: none;
                padding: 6px;
            }
            QListWidget#configSidebar::item {
                color: #eceff4;
                padding: 8px;
                border-radius: 6px;
            }
            QListWidget#configSidebar::item:selected {
                background: #3d4750;
            }
            QListWidget#configSidebar::item:hover {
                background: #2f3840;
            }
        )");

    return QStringLiteral(R"(
        QListWidget#configSidebar {
            border: none;
            outline: none;
            padding: 6px;
        }
        QListWidget#configSidebar::item {
            padding: 8px;
            border-radius: 6px;
        }
        QListWidget#configSidebar::item:selected {
            background: palette(highlight);
            color: palette(highlighted-text);
        }
        QListWidget#configSidebar::item:hover {
            background: palette(alternate-base);
        }
        QListWidget#configSidebar[stellarTheme="true"]::item:selected {
            background: #096e70;
            color: #ffffff;
        }
        QListWidget#configSidebar[stellarTheme="true"]::item:hover:!selected {
            background: #294750;
        }
    )");
}

SettingsDialog::SettingsDialog(const QString &wallpaperFilePath,
                               StellarSettingsMode modo, QWidget *parent)
    : QDialog(parent)
    , m_wallpaperFilePath(wallpaperFilePath)
{
    setObjectName(QStringLiteral("gravitySettingsDialog"));
    setProperty("gravityBlue", globalSettings().colorScheme != 1);
    setWindowTitle(modo == StellarSettingsMode::System
                       ? QStringLiteral("Configuración del sistema")
                       : QStringLiteral("Configuración del escritorio"));
    setModal(true);
    resize(740, 520);

    m_settings = globalSettings();

    // Controladores propios del fork: comparten el perfil aislado de
    // GravityClassic y son los responsables de las tarjetas y del arranque XDG.
    m_widgetSettings = new SettingsController(this);
    m_autostartModel = new XdgAutostartModel(this);
    connect(m_autostartModel, &XdgAutostartModel::changed,
            this, &SettingsDialog::refreshAutostartList);
    connect(m_autostartModel, &XdgAutostartModel::errorOccurred,
            this, [this](const QString &message) {
                QMessageBox::warning(this, QStringLiteral("Arranque automático"), message);
            });
    m_autostartModel->refresh();

    // --- páginas y barra lateral -----------------------------------------
    // El configurador del escritorio muestra solo las páginas del gestor de
    // escritorio (Apariencia, Desktop y Widget); el del sistema, todas.
    m_pages = new QStackedWidget(this);

    m_sidebar = new QListWidget(this);
    m_sidebar->setObjectName(QStringLiteral("configSidebar"));
    m_sidebar->setProperty("stellarTheme", m_settings.colorScheme == 1);
    m_sidebar->setFixedWidth(176);
    m_sidebar->setIconSize(QSize(32, 32));
    m_sidebar->setStyleSheet(configSidebarStyleSheet());

    const auto anyadir = [this](std::function<QWidget *()> factory, const QStringList &iconos,
                                const QString &titulo) {
        auto *placeholder = new QWidget;
        auto *placeholderLayout = new QVBoxLayout(placeholder);
        auto *loading = new QLabel(QStringLiteral("Cargando…"), placeholder);
        loading->setAlignment(Qt::AlignCenter);
        placeholderLayout->addWidget(loading);
        m_pages->addWidget(placeholder);
        m_pageFactories.append(std::move(factory));
        auto *item = new QListWidgetItem(configIcon(iconos), titulo);
        item->setSizeHint(QSize(0, 46));
        m_sidebar->addItem(item);
    };

    if (modo == StellarSettingsMode::System) {
        anyadir([this]{ return makeAppearancePage(); },  {"preferences-desktop-theme", "preferences-desktop"}, QStringLiteral("Apariencia"));
        anyadir([this]{ return makeStellarWimPage(); }, {"window-manager", "preferences-system-windows", "preferences-desktop"}, QStringLiteral("Ventanas y compositor"));
        anyadir([this]{ return makePanelPage(); }, {"preferences-desktop-panel", "gnome-panel"}, QStringLiteral("Panel"));
        anyadir([this]{ return makeIconsCursorPage(); }, {"preferences-desktop-icons", "preferences-desktop-theme"}, QStringLiteral("Iconos y cursor"));
        anyadir([this]{ return makeDesktopPage(); }, {"preferences-desktop-wallpaper", "user-desktop"}, QStringLiteral("Desktop"));
        anyadir([this]{ return makeWidgetPage(); }, {"preferences-desktop-widgets", "preferences-desktop"}, QStringLiteral("Widget"));
        anyadir([this]{ return makeKeyboardPage(); }, {"input-keyboard", "preferences-desktop-keyboard"}, QStringLiteral("Teclado"));
        anyadir([this]{ return makeMousePage(); }, {"input-mouse", "preferences-desktop-peripherals"}, QStringLiteral("Ratón"));
        anyadir([this]{ return makeEnergyPage(); }, {"preferences-system-power-management", "battery"}, QStringLiteral("Energía"));
        anyadir([this]{ return makeNetworkPage(); }, {"preferences-system-network", "network-workgroup"}, QStringLiteral("Redes"));
        anyadir([this]{ return makeSoundPage(); }, {"preferences-desktop-sound", "audio-volume-high"}, QStringLiteral("Sonido"));
        anyadir([this]{ return makeBluetoothPage(); }, {"bluetooth", "preferences-system-bluetooth"}, QStringLiteral("Bluetooth"));
        anyadir([this]{ return makeDateTimePage(); }, {"preferences-system-time", "office-calendar"}, QStringLiteral("Fecha y Hora"));
        anyadir([this]{ return makeAppsPage(); }, {"preferences-desktop-default-applications", "applications-system"}, QStringLiteral("Aplicaciones"));
        anyadir([this]{ return makeDevicesPage(); }, {"preferences-desktop-peripherals", "computer"}, QStringLiteral("Dispositivos"));
        anyadir([this]{ return makeSystemInfoPage(); }, {"help-about", "computer"}, QStringLiteral("Información"));
    } else {
        anyadir([this]{ return makeAppearancePage(); }, {"preferences-desktop-theme", "preferences-desktop"}, QStringLiteral("Apariencia"));
        anyadir([this]{ return makeStellarWimPage(); }, {"window-manager", "preferences-system-windows", "preferences-desktop"}, QStringLiteral("Ventanas y compositor"));
        anyadir([this]{ return makeDesktopPage(); }, {"preferences-desktop-wallpaper", "user-desktop"}, QStringLiteral("Desktop"));
        anyadir([this]{ return makeWidgetPage(); }, {"preferences-desktop-widgets", "preferences-desktop"}, QStringLiteral("Widget"));
    }
    connect(m_sidebar, &QListWidget::currentRowChanged, this, [this](int index) {
        if (index < 0 || index >= m_pageFactories.size())
            return;
        m_pages->setCurrentIndex(index);
        if (!m_pageFactories[index])
            return;
        QTimer::singleShot(0, this, [this, index] {
            if (!m_pageFactories[index])
                return;
            auto factory = std::move(m_pageFactories[index]);
            QWidget *placeholder = m_pages->widget(index);
            QWidget *page = factory();
            m_pages->removeWidget(placeholder);
            m_pages->insertWidget(index, page);
            placeholder->deleteLater();
            if (m_sidebar->currentRow() == index)
                m_pages->setCurrentIndex(index);
        });
    });

    auto *center = new QHBoxLayout;
    center->addWidget(m_sidebar);
    center->addWidget(m_pages, 1);

    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
    buttons->button(QDialogButtonBox::Ok)->setText(QStringLiteral("Aplicar"));
    buttons->button(QDialogButtonBox::Cancel)->setText(QStringLiteral("Cancelar"));
    connect(buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);

    auto *layout = new QVBoxLayout(this);
    layout->addLayout(center, 1);
    layout->addWidget(buttons);

    const auto desktop = m_sidebar->findItems(QStringLiteral("Desktop"), Qt::MatchExactly);
    if (QCoreApplication::arguments().contains("--display-settings") && !desktop.isEmpty())
        m_sidebar->setCurrentItem(desktop.first());
    else if (QCoreApplication::arguments().contains("--panel-settings") && modo == StellarSettingsMode::System)
        m_sidebar->setCurrentItem(m_sidebar->findItems(QStringLiteral("Panel"), Qt::MatchExactly).first());
    else
        m_sidebar->setCurrentRow(0);
}

QWidget *SettingsDialog::makeStellarWimPage()
{
    auto *page = new QWidget(this);
    auto *layout = new QVBoxLayout(page);
    auto *intro = new QLabel(
        QStringLiteral("Ajustes de Stellar WiM. Los cambios se validan, se "
                       "guardan en rc.xml y se aplican de inmediato cuando es "
                       "posible; Stellar Panel y Stellar Settings reciben una "
                       "notificación para cada cambio."), page);
    intro->setWordWrap(true);
    intro->setStyleSheet(QStringLiteral("color: palette(mid-color); padding-bottom: 8px;"));
    layout->addWidget(intro);
    layout->addWidget(new StellarWimConfigWidget(page), 1);
    return page;
}

QWidget *SettingsDialog::makePanelPage()
{
    auto *page = new QWidget(this);
    auto *layout = new QVBoxLayout(page);

    auto *sizeGroup = new QGroupBox(QStringLiteral("Tamaño y opacidad"), page);
    auto *sizeForm = new QFormLayout(sizeGroup);
    auto *slider = new QSlider(Qt::Horizontal, sizeGroup);
    slider->setRange(32, 96);
    slider->setValue(m_settings.panelHeight);
    m_panelHeight = new QSpinBox(sizeGroup);
    m_panelHeight->setRange(32, 96);
    m_panelHeight->setSuffix(QStringLiteral(" px"));
    m_panelHeight->setValue(m_settings.panelHeight);
    connect(slider, &QSlider::valueChanged, m_panelHeight, &QSpinBox::setValue);
    connect(m_panelHeight, qOverload<int>(&QSpinBox::valueChanged), slider, &QSlider::setValue);
    auto *heightRow = new QHBoxLayout;
    heightRow->addWidget(slider, 1);
    heightRow->addWidget(m_panelHeight);
    sizeForm->addRow(QStringLiteral("Altura:"), heightRow);

    auto *opacitySlider = new QSlider(Qt::Horizontal, sizeGroup);
    opacitySlider->setRange(30, 100);
    opacitySlider->setValue(m_settings.panelOpacity);
    m_panelOpacity = new QSpinBox(sizeGroup);
    m_panelOpacity->setRange(30, 100);
    m_panelOpacity->setSuffix(QStringLiteral(" %"));
    m_panelOpacity->setValue(m_settings.panelOpacity);
    connect(opacitySlider, &QSlider::valueChanged, m_panelOpacity, &QSpinBox::setValue);
    connect(m_panelOpacity, qOverload<int>(&QSpinBox::valueChanged), opacitySlider,
            &QSlider::setValue);
    auto *opacityRow = new QHBoxLayout;
    opacityRow->addWidget(opacitySlider, 1);
    opacityRow->addWidget(m_panelOpacity);
    sizeForm->addRow(QStringLiteral("Opacidad:"), opacityRow);

    auto *behaviourGroup = new QGroupBox(QStringLiteral("Aspecto y comportamiento"), page);
    auto *form = new QFormLayout(behaviourGroup);

    // Posición: el desplegable muestra Arriba y Abajo.
    m_panelPosition = new QComboBox(behaviourGroup);
    m_panelPosition->addItem(QStringLiteral("Abajo"), QStringLiteral("bottom"));
    m_panelPosition->addItem(QStringLiteral("Arriba"), QStringLiteral("top"));
    m_panelPosition->setCurrentIndex(
        m_settings.panelPosition == QLatin1String("top") ? 1 : 0);
    form->addRow(QStringLiteral("Posición:"), m_panelPosition);

    m_panelAutoHide = new QCheckBox(QStringLiteral("Ocultar automáticamente"), behaviourGroup);
    m_panelAutoHide->setChecked(m_settings.panelAutoHide);
    m_panelAutoHide->setToolTip(QStringLiteral(
        "El panel se oculta cuando no se usa y vuelve a aparecer al tocar el borde "
        "de la pantalla donde está anclado."));
    form->addRow(QString(), m_panelAutoHide);

    // Estilo de los extremos. Se conservan las tres variantes del centro
    // anterior: con margen lateral, de borde a borde con puntas redondeadas
    // (el aspecto de siempre) y recto de punta a punta, como Windows XP.
    m_panelEnds = new QComboBox(behaviourGroup);
    m_panelEnds->addItem(QStringLiteral("Con margen lateral, puntas redondeadas"), 0);
    m_panelEnds->addItem(
        QStringLiteral("De borde a borde, puntas redondeadas (así como está)"), 1);
    m_panelEnds->addItem(
        QStringLiteral("De punta a punta, sin bordes (estilo Windows XP)"), 2);
    m_panelEnds->setCurrentIndex(m_settings.panelSquareEnds
                                     ? 2
                                     : (m_settings.panelFullWidth ? 1 : 0));
    form->addRow(QStringLiteral("Extremos:"), m_panelEnds);

    auto *pinnedGroup = new QGroupBox(QStringLiteral("Aplicaciones fijadas en el panel"), page);
    auto *pinnedLayout = new QVBoxLayout(pinnedGroup);
    m_pinnedAppsList = new QListWidget(pinnedGroup);
    m_pinnedAppsList->setMaximumHeight(120);
    fillDesktopFileList(m_pinnedAppsList, classicStringList(QStringLiteral("panel/pinnedApps")));
    auto *pinnedButtons = new QHBoxLayout;
    auto *pinnedAdd = new QPushButton(QStringLiteral("Añadir…"), pinnedGroup);
    auto *pinnedRemove = new QPushButton(QStringLiteral("Quitar"), pinnedGroup);
    pinnedButtons->addWidget(pinnedAdd);
    pinnedButtons->addWidget(pinnedRemove);
    pinnedButtons->addStretch();
    pinnedLayout->addWidget(m_pinnedAppsList);
    pinnedLayout->addLayout(pinnedButtons);
    connect(pinnedAdd, &QPushButton::clicked, this, [this] {
        addDesktopAppToList(m_pinnedAppsList, QStringLiteral("Fijar aplicación en el panel"));
    });
    connect(pinnedRemove, &QPushButton::clicked, this, [this] {
        removeCurrentFromList(m_pinnedAppsList);
    });

    auto *hint = new QLabel(QStringLiteral(
        "Los botones, los iconos y el reloj se ajustan al tamaño del panel. "
        "Pulsa Aplicar para guardar los cambios."), page);
    hint->setWordWrap(true);
    layout->addWidget(sizeGroup);
    layout->addWidget(behaviourGroup);
    layout->addWidget(pinnedGroup);
    layout->addWidget(hint);
    layout->addStretch();
    return page;
}

// --- página "Apariencia" ------------------------------------------------
QWidget *SettingsDialog::makeAppearancePage()
{
    auto *page = new QWidget(this);

    m_wallpaperLabel = new ElidedLabel(page);
    auto *wallpaperChange = new QPushButton(QStringLiteral("Cambiar…"), page);
    auto *wallpaperRestore = new QPushButton(QStringLiteral("Restaurar"), page);
    auto *wallpaperRow = new QHBoxLayout;
    wallpaperRow->addWidget(m_wallpaperLabel, 1);
    wallpaperRow->addWidget(wallpaperChange);
    wallpaperRow->addWidget(wallpaperRestore);

    m_iconSizeSpin = new QSpinBox(page);
    m_iconSizeSpin->setRange(16, 256);
    m_iconSizeSpin->setValue(m_settings.iconSize);
    m_iconSizeSpin->setSuffix(QStringLiteral(" px"));

    // Tema compartido por el panel y el Centro de Configuración.
    m_colorSchemeCombo = new QComboBox(page);
    m_colorSchemeCombo->addItem(QStringLiteral("Gravity (azul)"), 0);
    m_colorSchemeCombo->addItem(QStringLiteral("Stellar (oscuro y verde azulado)"), 1);
    m_colorSchemeCombo->setToolTip(QStringLiteral(
        "Tema de color de la interfaz del escritorio."));
    m_colorSchemeCombo->setCurrentIndex(m_settings.colorScheme == 1 ? 1 : 0);
    connect(m_colorSchemeCombo, &QComboBox::currentIndexChanged, this, [this](int index) {
        const bool stellar = m_colorSchemeCombo->itemData(index).toInt() == 1;
        applyColorScheme(stellar ? 1 : 0);
        setProperty("gravityBlue", !stellar);
        m_sidebar->setProperty("stellarTheme", stellar);
        m_sidebar->style()->unpolish(m_sidebar);
        m_sidebar->style()->polish(m_sidebar);
        m_sidebar->viewport()->update();
        style()->unpolish(this);
        style()->polish(this);
        update();
    });

    m_kwinDark = new QCheckBox(QStringLiteral("Sincronizar tema oscuro con KWin (si se usa)"), page);
    m_kwinDark->setChecked(m_settings.kwinDark);
    m_iconComputer = new QCheckBox(QStringLiteral("Equipo"), page);
    m_iconUser     = new QCheckBox(QStringLiteral("Usuario"), page);
    m_iconNetwork  = new QCheckBox(QStringLiteral("Red"), page);
    m_iconTrash    = new QCheckBox(QStringLiteral("Papelera"), page);
    m_iconComputer->setChecked(m_settings.showComputer);
    m_iconUser->setChecked(m_settings.showUser);
    m_iconNetwork->setChecked(m_settings.showNetwork);
    m_iconTrash->setChecked(m_settings.showTrash);
    m_iconComputer->setIcon(QIcon::fromTheme(QStringLiteral("computer")));
    m_iconUser->setIcon(QIcon::fromTheme(QStringLiteral("user-home")));
    m_iconNetwork->setIcon(QIcon::fromTheme(QStringLiteral("network-workgroup")));
    m_iconTrash->setIcon(QIcon::fromTheme(QStringLiteral("user-trash")));

    auto *iconsGroup = new QGroupBox(QStringLiteral("Iconos del escritorio"), page);
    auto *iconsLayout = new QVBoxLayout(iconsGroup);
    iconsLayout->addWidget(m_iconComputer);
    iconsLayout->addWidget(m_iconUser);
    iconsLayout->addWidget(m_iconNetwork);
    iconsLayout->addWidget(m_iconTrash);

    auto *form = new QFormLayout;
    form->addRow(QStringLiteral("Tema de la interfaz:"), m_colorSchemeCombo);
    form->addRow(QStringLiteral("Fondo de pantalla:"), wallpaperRow);
    form->addRow(QStringLiteral("KWin:"), m_kwinDark);
    form->addRow(QStringLiteral("Tamaño del icono:"), m_iconSizeSpin);

    // Preferencias visuales del fork. Se guardan en GravityClassic-v1 y no
    // escriben la configuración global del compositor ni el perfil original.
    auto *classicGroup = new QGroupBox(
        QStringLiteral("Comportamiento visual (Gravity Classic)"), page);
    auto *classicLayout = new QVBoxLayout(classicGroup);
    m_appearanceOpaque = new QCheckBox(
        QStringLiteral("Aspecto opaco (sin transparencias)"), classicGroup);
    m_appearanceOpaque->setToolTip(QStringLiteral(
        "Preferencia propia de Gravity Classic; no modifica la configuración "
        "del compositor ni del tema original."));
    m_noAnimations = new QCheckBox(QStringLiteral("Sin animaciones"), classicGroup);
    m_noAnimations->setToolTip(QStringLiteral(
        "Desactiva las animaciones de la interfaz del fork. No cambia "
        "effects.animations de Stellar WiM."));
    const QSettings classic = GravityClassic::settings();
    m_appearanceOpaque->setChecked(
        classic.value(QStringLiteral("appearance/opaque"), false).toBool());
    m_noAnimations->setChecked(
        !classic.value(QStringLiteral("appearance/animations"), true).toBool());
    classicLayout->addWidget(m_appearanceOpaque);
    classicLayout->addWidget(m_noAnimations);

    auto *layout = new QVBoxLayout(page);
    layout->addLayout(form);
    layout->addSpacing(8);
    layout->addWidget(iconsGroup);
    layout->addSpacing(8);
    layout->addWidget(classicGroup);
    layout->addStretch();

    connect(wallpaperChange, &QPushButton::clicked, this, &SettingsDialog::chooseWallpaper);
    connect(wallpaperRestore, &QPushButton::clicked, this, &SettingsDialog::restoreWallpaper);
    updateWallpaperLabel();

    return page;
}

// --- página "Iconos y cursor" -------------------------------------------
QWidget *SettingsDialog::makeIconsCursorPage()
{
    auto *page = new QWidget(this);

    // Tema de iconos (combo con los temas instalados)
    m_iconThemeCombo = new QComboBox(page);
    m_iconThemeCombo->addItem(QStringLiteral("Predeterminado del sistema"), QString());
    for (const auto &theme : installedIconThemes())
        m_iconThemeCombo->addItem(theme.second, theme.first);
    {
        const int index = m_iconThemeCombo->findData(m_settings.iconTheme);
        m_iconThemeCombo->setCurrentIndex(index >= 0 ? index : 0);
    }
    m_iconThemeCombo->setToolTip(QStringLiteral(
        "Tema de iconos usado por el escritorio y las aplicaciones Qt y GTK."));

    // Tema de cursor
    m_cursorThemeCombo = new QComboBox(page);
    m_cursorThemeCombo->addItem(QStringLiteral("Predeterminado del sistema"), QString());
    for (const auto &theme : installedCursorThemes())
        m_cursorThemeCombo->addItem(theme.second, theme.first);
    {
        const int index = m_cursorThemeCombo->findData(m_settings.cursorTheme);
        m_cursorThemeCombo->setCurrentIndex(index >= 0 ? index : 0);
    }

    // Tamaño del cursor
    m_cursorSizeSpin = new QSpinBox(page);
    m_cursorSizeSpin->setRange(16, 128);
    m_cursorSizeSpin->setValue(m_settings.cursorSize);
    m_cursorSizeSpin->setSuffix(QStringLiteral(" px"));

    auto *form = new QFormLayout;
    form->addRow(QStringLiteral("Tema de iconos:"), m_iconThemeCombo);
    form->addRow(QStringLiteral("Tema de cursor:"), m_cursorThemeCombo);
    form->addRow(QStringLiteral("Tamaño del cursor:"), m_cursorSizeSpin);

    auto *note = new QLabel(QStringLiteral(
        "Los cambios de tema se aplican al instante en el escritorio y, en las "
        "aplicaciones ya abiertas, al reiniciarlas."), page);
    note->setWordWrap(true);

    auto *layout = new QVBoxLayout(page);
    layout->addLayout(form);
    layout->addSpacing(8);
    layout->addWidget(note);
    layout->addStretch();

    return page;
}

// --- página "Teclado" ---------------------------------------------------
QWidget *SettingsDialog::makeKeyboardPage()
{
    auto *page = new QWidget(this);

    // Distribuciones habituales; el resto se puede escribir en la variante.
    struct LayoutEntry { const char *id; const char *label; };
    static const LayoutEntry layouts[] = {
        { "es", "Español" },        { "us", "Inglés (EE. UU.)" },
        { "gb", "Inglés (Reino Unido)" }, { "latam", "Español (Latinoamérica)" },
        { "de", "Alemán" },         { "fr", "Francés" },
        { "it", "Italiano" },       { "pt", "Portugués" },
        { "br", "Portugués (Brasil)" }, { "ru", "Ruso" },
        { "ca", "Catalán" },        { "gl", "Gallego" },
        { "eu", "Euskera" },        { "nl", "Neerlandés" },
        { "pl", "Polaco" },         { "se", "Sueco" },
    };

    m_kbLayoutCombo = new QComboBox(page);
    m_kbLayoutCombo->addItem(QStringLiteral("(sin cambios)"), QString());
    for (const LayoutEntry &l : layouts)
        m_kbLayoutCombo->addItem(QString::fromLatin1(l.label), QString::fromLatin1(l.id));

    m_kbVariantEdit = new QLineEdit(page);
    m_kbVariantEdit->setPlaceholderText(QStringLiteral("p. ej. winkeys, dvorak (opcional)"));

    m_kbModelCombo = new QComboBox(page);
    for (const char *m : { "pc105", "pc104", "pc101", "apple", "microsoft" })
        m_kbModelCombo->addItem(QString::fromLatin1(m), QString::fromLatin1(m));

    m_kbDelaySpin = new QSpinBox(page);
    m_kbDelaySpin->setRange(100, 2000);
    m_kbDelaySpin->setSingleStep(50);
    m_kbDelaySpin->setSuffix(QStringLiteral(" ms"));

    m_kbIntervalSpin = new QSpinBox(page);
    m_kbIntervalSpin->setRange(10, 200);
    m_kbIntervalSpin->setSingleStep(5);
    m_kbIntervalSpin->setSuffix(QStringLiteral(" ms"));

    // Valores actuales: se detectan del servidor X y, si falla, se usan los
    // guardados en la configuración.
    QString curLayout = m_settings.kbLayout;
    QString curVariant = m_settings.kbVariant;
    QString curModel = m_settings.kbModel;
    detectKeyboard(curLayout, curVariant, curModel);
    int delay = m_settings.kbRepeatDelay;
    int interval = m_settings.kbRepeatInterval;
    detectRepeat(delay, interval);

    {
        const int index = m_kbLayoutCombo->findData(curLayout);
        if (index >= 0)
            m_kbLayoutCombo->setCurrentIndex(index);
        else if (!curLayout.isEmpty()) {
            m_kbLayoutCombo->addItem(curLayout, curLayout);
            m_kbLayoutCombo->setCurrentIndex(m_kbLayoutCombo->count() - 1);
        }
        m_kbVariantEdit->setText(curVariant);
        const int midx = m_kbModelCombo->findData(curModel);
        if (midx >= 0)
            m_kbModelCombo->setCurrentIndex(midx);
        m_kbDelaySpin->setValue(delay > 0 ? delay : 500);
        m_kbIntervalSpin->setValue(interval > 0 ? interval : 30);
    }

    auto *layoutForm = new QFormLayout;
    layoutForm->addRow(QStringLiteral("Distribución:"), m_kbLayoutCombo);
    layoutForm->addRow(QStringLiteral("Variante:"), m_kbVariantEdit);
    layoutForm->addRow(QStringLiteral("Modelo:"), m_kbModelCombo);

    auto *repeatGroup = new QGroupBox(QStringLiteral("Repetición de teclas"), page);
    auto *repeatForm = new QFormLayout(repeatGroup);
    repeatForm->addRow(QStringLiteral("Retardo:"), m_kbDelaySpin);
    repeatForm->addRow(QStringLiteral("Velocidad:"), m_kbIntervalSpin);

    auto *pageLayout = new QVBoxLayout(page);
    pageLayout->addLayout(layoutForm);
    pageLayout->addSpacing(8);
    pageLayout->addWidget(repeatGroup);
    pageLayout->addStretch();

    return page;
}

// --- página "Ratón" -----------------------------------------------------
QWidget *SettingsDialog::makeMousePage()
{
    auto *page = new QWidget(this);

    m_mouseAccelSlider = new QSlider(Qt::Horizontal, page);
    m_mouseAccelSlider->setRange(-100, 100);   // -1.00 .. 1.00
    m_mouseAccelSlider->setValue(qRound(m_settings.mouseAccel * 100.0));
    m_mouseAccelValue = new QLabel(page);
    const auto updateAccel = [this]() {
        m_mouseAccelValue->setText(
            QString::number(m_mouseAccelSlider->value() / 100.0, 'f', 2));
    };
    updateAccel();
    connect(m_mouseAccelSlider, &QSlider::valueChanged, this,
            [updateAccel]() { updateAccel(); });
    auto *accelRow = new QHBoxLayout;
    accelRow->addWidget(m_mouseAccelSlider, 1);
    accelRow->addWidget(m_mouseAccelValue);

    m_mouseLeftHanded = new QCheckBox(QStringLiteral("Botón principal: derecho (para zurdos)"), page);
    m_mouseLeftHanded->setChecked(m_settings.mouseLeftHanded);

    m_tpNaturalScroll = new QCheckBox(QStringLiteral("Scroll natural (touchpad)"), page);
    m_tpNaturalScroll->setChecked(m_settings.touchpadNaturalScroll);

    m_tpTapToClick = new QCheckBox(QStringLiteral("Tocar para hacer clic (touchpad)"), page);
    m_tpTapToClick->setChecked(m_settings.touchpadTapToClick);

    m_tpDisableWhileTyping = new QCheckBox(
        QStringLiteral("Desactivar el touchpad al escribir"), page);
    m_tpDisableWhileTyping->setChecked(m_settings.touchpadDisableWhileTyping);

    auto *mouseForm = new QFormLayout;
    mouseForm->addRow(QStringLiteral("Velocidad del puntero:"), accelRow);
    mouseForm->addRow(QString(), m_mouseLeftHanded);

    auto *tpGroup = new QGroupBox(QStringLiteral("Touchpad"), page);
    auto *tpLayout = new QVBoxLayout(tpGroup);
    tpLayout->addWidget(m_tpNaturalScroll);
    tpLayout->addWidget(m_tpTapToClick);
    tpLayout->addWidget(m_tpDisableWhileTyping);

    auto *note = new QLabel(
        QGuiApplication::platformName().startsWith(QLatin1String("wayland"))
            ? QStringLiteral("Estos ajustes se aplican mediante libinput en labwc y Stellar WiM. "
                             "Las opciones que el dispositivo no admite se ignoran.")
            : QStringLiteral("Estos ajustes usan libinput mediante xinput. "
                             "Las opciones que el dispositivo no admite se ignoran."),
        page);
    note->setWordWrap(true);

    auto *layout = new QVBoxLayout(page);
    layout->addLayout(mouseForm);
    layout->addSpacing(8);
    layout->addWidget(tpGroup);
    layout->addSpacing(8);
    layout->addWidget(note);
    layout->addStretch();

    return page;
}

// --- página "Desktop" ---------------------------------------------------
QWidget *SettingsDialog::makeDesktopPage()
{
    auto *page = new QWidget(this);

    // Directorio mostrado como escritorio
    m_desktopDirEdit = new QLineEdit(m_settings.desktopDir, page);
    auto *dirBrowse = new QPushButton(QStringLiteral("Examinar…"), page);
    auto *dirRow = new QHBoxLayout;
    dirRow->addWidget(m_desktopDirEdit, 1);
    dirRow->addWidget(dirBrowse);

    // Pantalla
    m_resolutionCombo = new QComboBox(page);
    m_rateCombo = new QComboBox(page);
    m_rotationCombo = new QComboBox(page);
    m_rotationCombo->addItem(QStringLiteral("Normal"), 0);
    m_rotationCombo->addItem(QStringLiteral("Izquierda (90°)"), 1);
    m_rotationCombo->addItem(QStringLiteral("Invertida (180°)"), 2);
    m_rotationCombo->addItem(QStringLiteral("Derecha (270°)"), 3);

    auto *screenGroup = new QGroupBox(QStringLiteral("Pantalla"), page);
    auto *screenForm = new QFormLayout(screenGroup);
    screenForm->addRow(QStringLiteral("Resolución:"), m_resolutionCombo);
    screenForm->addRow(QStringLiteral("Tasa de actualización:"), m_rateCombo);
    screenForm->addRow(QStringLiteral("Rotación:"), m_rotationCombo);

    auto *restoreBtn = new QPushButton(
        QStringLiteral("Restaurar todo a los valores por defecto"), page);

    auto *layout = new QVBoxLayout(page);
    auto *form = new QFormLayout;
    form->addRow(QStringLiteral("Directorio del escritorio:"), dirRow);
    layout->addLayout(form);
    layout->addSpacing(8);
    layout->addWidget(screenGroup);
    layout->addSpacing(8);
    layout->addWidget(restoreBtn);
    layout->addStretch();

    connect(dirBrowse, &QPushButton::clicked, this, [this] { browseDir(m_desktopDirEdit); });
    connect(restoreBtn, &QPushButton::clicked, this, &SettingsDialog::restoreAllDefaults);
    connect(m_resolutionCombo, QOverload<int>::of(&QComboBox::currentIndexChanged),
            this, [this](int) { reloadRates(); });

    loadScreenInfo();

    return page;
}

// --- página "Widget" ----------------------------------------------------
QWidget *SettingsDialog::makeWidgetPage()
{
    auto *page = new QWidget(this);

    m_widgetOrderList = new QListWidget(page);
    m_widgetOrderList->setDragDropMode(QAbstractItemView::InternalMove);
    for (const QString &name : m_widgetSettings->widgetOrder()) {
        auto *item = new QListWidgetItem(m_widgetSettings->widgetLabel(name), m_widgetOrderList);
        item->setData(Qt::UserRole, name);
        item->setCheckState(widgetCardEnabled(m_widgetSettings, name) ? Qt::Checked : Qt::Unchecked);
        item->setFlags(item->flags() & ~Qt::ItemIsDropEnabled);
    }

    m_sessionAutostart = new QCheckBox(
        QStringLiteral("Ejecutar las aplicaciones de arranque (~/.config/autostart)"),
        page);

    m_sessionWm = new QCheckBox(
        QStringLiteral("Iniciar un gestor de ventanas si no hay ninguno activo"),
        page);
    m_sessionWm->setToolTip(QStringLiteral(
        "Este escritorio no incluye gestor de ventanas: sin uno, las ventanas "
        "no se pueden mover, redimensionar ni maximizar. Si la sesión no arranca "
        "ninguno, se inicia el primero disponible de la lista."));

    m_sessionWmCombo = new QComboBox(page);
    m_sessionWmCombo->addItem(QStringLiteral("Automático"), QString());
    for (const QString &cand : wmCandidates()) {
        if (!QStandardPaths::findExecutable(cand).isEmpty())
            m_sessionWmCombo->addItem(cand, cand);
    }
    if (!m_settings.sessionWmBin.isEmpty()) {
        int idx = m_sessionWmCombo->findData(m_settings.sessionWmBin);
        if (idx < 0) {
            m_sessionWmCombo->addItem(m_settings.sessionWmBin, m_settings.sessionWmBin);
            idx = m_sessionWmCombo->count() - 1;
        }
        m_sessionWmCombo->setCurrentIndex(idx);
    }

    m_sessionAutostart->setChecked(m_settings.sessionAutostart);
    m_sessionWm->setChecked(m_settings.sessionWm);
    m_sessionWmCombo->setEnabled(m_settings.sessionWm);

    auto *hint = new QLabel(QStringLiteral(
        "Los widgets activos se muestran en la esquina superior derecha del "
        "escritorio."), page);
    hint->setWordWrap(true);

    auto *sessionGroup = new QGroupBox(QStringLiteral("Sesión"), page);
    auto *sessionLayout = new QVBoxLayout(sessionGroup);
    sessionLayout->addWidget(m_sessionAutostart);
    sessionLayout->addWidget(m_sessionWm);
    auto *wmRow = new QHBoxLayout;
    wmRow->addWidget(new QLabel(QStringLiteral("Gestor de ventanas:"), sessionGroup));
    wmRow->addWidget(m_sessionWmCombo, 1);
    sessionLayout->addLayout(wmRow);
    connect(m_sessionWm, &QCheckBox::toggled,
            m_sessionWmCombo, &QWidget::setEnabled);

    auto *layout = new QVBoxLayout(page);
    layout->addWidget(new QLabel(tr("Tarjetas: marcar para mostrar y arrastrar para ordenar"), page));
    layout->addWidget(m_widgetOrderList);
    m_photoPathEdit = new QLineEdit(classicString("widgets/photoPath"), page);
    auto *photo = new QPushButton(tr("Elegir fotografía…"), page);
    connect(photo, &QPushButton::clicked, this, [this] {
        const QString path = QFileDialog::getOpenFileName(this, tr("Fotografía"), {},
            tr("Imágenes (*.png *.jpg *.jpeg *.webp *.svg)"), nullptr, QFileDialog::DontUseNativeDialog);
        if (!path.isEmpty())
            m_photoPathEdit->setText(path);
    });
    auto *form = new QFormLayout;
    form->addRow(photo, m_photoPathEdit);
    m_performanceMountEdit = new QLineEdit(classicString("widgets/performanceMount", "/"), page);
    form->addRow(tr("Ruta para medir disco:"), m_performanceMountEdit);
    layout->addLayout(form);
    m_quickAppsList = new QListWidget(page);
    fillDesktopFileList(m_quickAppsList, classicStringList("widgets/quickApps"));
    layout->addWidget(m_quickAppsList);
    auto *addQuick = new QPushButton(tr("Añadir acceso rápido…"), page);
    auto *removeQuick = new QPushButton(tr("Quitar acceso rápido"), page);
    layout->addWidget(addQuick);
    layout->addWidget(removeQuick);
    connect(addQuick, &QPushButton::clicked, this, [this] {
        addDesktopAppToList(m_quickAppsList, tr("Seleccionar aplicación"));
    });
    connect(removeQuick, &QPushButton::clicked, this, [this] { removeCurrentFromList(m_quickAppsList); });
    m_autostartList = new QListWidget(page);
    sessionLayout->addWidget(m_autostartList);
    auto *add = new QPushButton(tr("Añadir al autoinicio…"), page);
    m_autostartRemove = new QPushButton(tr("Quitar entrada del usuario"), page);
    sessionLayout->addWidget(add);
    sessionLayout->addWidget(m_autostartRemove);
    connect(add, &QPushButton::clicked, this, [this] {
        const QString file = chooseApplicationDesktopFile(this, tr("Autoinicio"));
        if (!file.isEmpty())
            m_autostartModel->addApplication(file);
    });
    connect(m_autostartRemove, &QPushButton::clicked, this, [this] {
        if (auto *item = m_autostartList->currentItem())
            m_autostartModel->removeUserEntry(item->data(Qt::UserRole).toString());
    });
    connect(m_autostartList, &QListWidget::currentItemChanged, this, [this](QListWidgetItem *item) {
        m_autostartRemove->setEnabled(item && item->data(Qt::UserRole + 1).toBool());
    });
    connect(m_autostartList, &QListWidget::itemChanged, this, [this](QListWidgetItem *item) {
        const QString id = item->data(Qt::UserRole).toString();
        if (!m_autostartModel->setEnabled(id, item->checkState() == Qt::Checked))
            refreshAutostartList();
    });
    refreshAutostartList();
    layout->addSpacing(10);
    layout->addWidget(hint);
    layout->addSpacing(10);
    layout->addWidget(sessionGroup);
    layout->addStretch();

    auto *scroll = new QScrollArea(this);
    scroll->setWidgetResizable(true);
    scroll->setWidget(page);
    return scroll;
}

void SettingsDialog::refreshAutostartList()
{
    if (!m_autostartList)
        return;
    QSignalBlocker blocker(m_autostartList);
    m_autostartList->clear();
    m_autostartRemove->setEnabled(false);
    for (const auto &entry : m_autostartModel->entries()) {
        auto *item = new QListWidgetItem(entry.name, m_autostartList);
        item->setData(Qt::UserRole, entry.id);
        item->setData(Qt::UserRole + 1, entry.userOwned);
        item->setCheckState(entry.enabled ? Qt::Checked : Qt::Unchecked);
    }
}

void SettingsDialog::addDesktopAppToList(QListWidget *list, const QString &title)
{
    const QString path = chooseApplicationDesktopFile(this, title);
    QStringList paths = stringListFromWidget(list);
    if (path.isEmpty() || paths.contains(path) || !isValidApplication(parseDesktopFile(path)))
        return;
    paths.append(path);
    fillDesktopFileList(list, paths);
}

void SettingsDialog::removeCurrentFromList(QListWidget *list)
{
    delete list->takeItem(list->currentRow());
}

// --- página "Energía" ---------------------------------------------------
//  Comportamiento de fondo del daemon de energía: inactividad, tapa, avisos
//  de batería y perfil de energía (power-profiles-daemon).
QWidget *SettingsDialog::makeEnergyPage()
{
    auto *page = new QWidget(this);

    // --- Inactividad -----------------------------------------------------
    m_idleEnabled = new QCheckBox(
        QStringLiteral("Suspender tras un tiempo de inactividad"), page);
    m_idleEnabled->setChecked(m_settings.idleEnabled);

    m_idleMinutes = new QSpinBox(page);
    m_idleMinutes->setRange(1, 240);
    m_idleMinutes->setSuffix(QStringLiteral(" min"));
    m_idleMinutes->setValue(m_settings.idleMinutes);

    m_idleAction = new QComboBox(page);
    m_idleAction->addItem(QStringLiteral("Suspender"), 1);
    m_idleAction->addItem(QStringLiteral("Hibernar"), 2);
    m_idleAction->addItem(QStringLiteral("Bloquear"), 3);
    m_idleAction->setCurrentIndex(
        qMax(0, m_idleAction->findData(m_settings.idleAction)));

    auto *idleRow = new QHBoxLayout;
    idleRow->addWidget(new QLabel(QStringLiteral("Tras"), page));
    idleRow->addWidget(m_idleMinutes);
    idleRow->addWidget(new QLabel(QStringLiteral("· Acción:"), page));
    idleRow->addWidget(m_idleAction, 1);
    idleRow->addStretch();

    auto *idleGroup = new QGroupBox(QStringLiteral("Inactividad"), page);
    auto *idleLayout = new QVBoxLayout(idleGroup);
    idleLayout->addWidget(m_idleEnabled);
    idleLayout->addLayout(idleRow);

    // --- Tapa del portátil -----------------------------------------------
    m_lidAction = new QComboBox(page);
    m_lidAction->addItem(QStringLiteral("No hacer nada"), 0);
    m_lidAction->addItem(QStringLiteral("Suspender"), 1);
    m_lidAction->addItem(QStringLiteral("Hibernar"), 2);
    m_lidAction->addItem(QStringLiteral("Bloquear"), 3);
    m_lidAction->setCurrentIndex(
        qMax(0, m_lidAction->findData(m_settings.lidAction)));

    auto *lidGroup = new QGroupBox(QStringLiteral("Tapa del portátil"), page);
    auto *lidForm = new QFormLayout(lidGroup);
    lidForm->addRow(QStringLiteral("Al cerrar la tapa:"), m_lidAction);

    // --- Batería ---------------------------------------------------------
    m_lowNotify = new QCheckBox(
        QStringLiteral("Avisar cuando la batería esté baja (<"), page);
    m_lowNotify->setChecked(m_settings.lowBatteryNotify);

    m_lowPercent = new QSpinBox(page);
    m_lowPercent->setRange(1, 50);
    m_lowPercent->setSuffix(QStringLiteral(" %)"));
    m_lowPercent->setValue(m_settings.lowBatteryPercent);

    auto *lowRow = new QHBoxLayout;
    lowRow->addWidget(m_lowNotify, 1);
    lowRow->addWidget(m_lowPercent);

    m_criticalAction = new QComboBox(page);
    m_criticalAction->addItem(QStringLiteral("No hacer nada"), 0);
    m_criticalAction->addItem(QStringLiteral("Suspender"), 1);
    m_criticalAction->addItem(QStringLiteral("Hibernar"), 2);
    m_criticalAction->setCurrentIndex(
        qMax(0, m_criticalAction->findData(m_settings.criticalAction)));

    m_criticalPercent = new QSpinBox(page);
    m_criticalPercent->setRange(1, 40);
    m_criticalPercent->setSuffix(QStringLiteral(" %"));
    m_criticalPercent->setValue(m_settings.criticalPercent);

    auto *critRow = new QHBoxLayout;
    critRow->addWidget(m_criticalAction, 1);
    critRow->addWidget(new QLabel(QStringLiteral("al"), page));
    critRow->addWidget(m_criticalPercent);

    auto *batteryGroup = new QGroupBox(QStringLiteral("Batería"), page);
    auto *batteryForm = new QFormLayout(batteryGroup);
    batteryForm->addRow(QStringLiteral("Aviso de batería baja:"), lowRow);
    batteryForm->addRow(QStringLiteral("Nivel crítico:"), critRow);

    // --- Perfil de energía (power-profiles-daemon) -----------------------
    auto *profileGroup = new QGroupBox(QStringLiteral("Perfil de energía"), page);
    auto *profileForm = new QFormLayout(profileGroup);
    m_powerProfile = new QComboBox(page);
    m_powerProfile->setEnabled(false);
    profileForm->addRow(QStringLiteral("Perfil activo:"), m_powerProfile);
    auto *profileStatus = new QLabel(QStringLiteral("Consultando perfiles…"), page);
    profileStatus->setWordWrap(true);
    profileForm->addRow(profileStatus);
    using Profiles = QPair<QString, QStringList>;
    auto *watcher = new QFutureWatcher<Profiles>(page);
    connect(watcher, &QFutureWatcher<Profiles>::finished, page, [this, watcher, profileStatus] {
        const Profiles result = watcher->result();
        watcher->deleteLater();
        if (result.second.isEmpty()) {
            profileStatus->setText(QStringLiteral("power-profiles-daemon no está disponible en este sistema."));
            return;
        }
        for (const QString &p : result.second)
            m_powerProfile->addItem(powerProfilesLabel(p), p);
        const int idx = m_powerProfile->findData(result.first);
        if (idx >= 0)
            m_powerProfile->setCurrentIndex(idx);
        m_powerProfile->setEnabled(true);
        profileStatus->hide();
    });
    watcher->setFuture(QtConcurrent::run([]() -> Profiles {
        if (!powerProfilesAvailable())
            return {};
        return {powerProfilesActive(), powerProfilesList()};
    }));

    // Habilita los subcontroles solo cuando su casilla está marcada
    auto syncEnabled = [this] {
        const bool idle = m_idleEnabled->isChecked();
        m_idleMinutes->setEnabled(idle);
        m_idleAction->setEnabled(idle);
        m_lowPercent->setEnabled(m_lowNotify->isChecked());
    };
    connect(m_idleEnabled, &QCheckBox::toggled, this,
            [syncEnabled](bool) { syncEnabled(); });
    connect(m_lowNotify, &QCheckBox::toggled, this,
            [syncEnabled](bool) { syncEnabled(); });
    syncEnabled();

    auto *layout = new QVBoxLayout(page);
    layout->addWidget(idleGroup);
    layout->addWidget(lidGroup);
    layout->addWidget(batteryGroup);
    layout->addWidget(profileGroup);
    layout->addStretch();

    return page;
}

// --- página "Redes" -----------------------------------------------------
QWidget *SettingsDialog::makeNetworkPage()
{
    // La gestión de la red es puramente en vivo (NetworkManager); no se guarda
    // nada en settings.ini, así que la página es autónoma.
    return new NetworkPage(this);
}

// --- páginas nuevas: Sonido, Bluetooth, Fecha y Hora, Aplicaciones, Dispositivos, Información ---
QWidget *SettingsDialog::makeSoundPage()
{
    return new SoundPage(this);
}

QWidget *SettingsDialog::makeBluetoothPage()
{
    return new BluetoothPage(this);
}

QWidget *SettingsDialog::makeDateTimePage()
{
    // se guarda el puntero: al aceptar se lee el formato de 24 h elegido
    m_dateTimePage = new DateTimePage(this);
    m_dateTimePage->setUses24h(m_settings.timeFormat24h);
    return m_dateTimePage;
}

QWidget *SettingsDialog::makeAppsPage()
{
    return new AppsPage(this);
}

QWidget *SettingsDialog::makeDevicesPage()
{
    return new DevicesPage(this);
}

QWidget *SettingsDialog::makeSystemInfoPage()
{
    return new SystemInfoPage(this);
}

void SettingsDialog::browseDir(QLineEdit *edit)
{
    const QString dir = QFileDialog::getExistingDirectory(
        this, QStringLiteral("Elegir directorio"), edit->text());
    if (!dir.isEmpty())
        edit->setText(dir);
}

void SettingsDialog::chooseWallpaper()
{
    const QString file = QFileDialog::getOpenFileName(
        this, QStringLiteral("Elegir fondo de pantalla"),
        m_settings.bgDir,
        QStringLiteral("Imagenes (*.png *.jpg *.jpeg *.webp *.bmp)"));
    if (file.isEmpty())
        return;

    QDir().mkpath(QFileInfo(m_wallpaperFilePath).absolutePath());
    QSaveFile out(m_wallpaperFilePath);
    if (out.open(QIODevice::WriteOnly)) {
        out.write(file.toUtf8());
        out.commit();
    }
    QSettings gravity = GravityClassic::settings();
    gravity.setValue(QStringLiteral("wallpaper"), file);
    gravity.sync();
    updateWallpaperLabel();
}

void SettingsDialog::restoreWallpaper()
{
    QFile::remove(m_wallpaperFilePath);
    QSettings gravity = GravityClassic::settings();
    gravity.setValue(QStringLiteral("wallpaper"), QString());
    gravity.sync();
    updateWallpaperLabel();
}

void SettingsDialog::updateWallpaperLabel()
{
    QString name = QStringLiteral("(por defecto)");   // solo el nombre de la imagen
    QString fullPath;                                 // ruta completa (tooltip)
    QFile f(m_wallpaperFilePath);
    if (f.exists() && f.open(QIODevice::ReadOnly)) {
        const QString path = QString::fromUtf8(f.readAll()).trimmed();
        if (!path.isEmpty()) {
            fullPath = path;
            const QString fileName = QFileInfo(path).fileName();
            name = fileName.isEmpty() ? path : fileName;
        }
    }
    m_wallpaperLabel->setFullText(QStringLiteral("Actual: %1").arg(name));
    m_wallpaperLabel->setToolTip(fullPath.isEmpty()
                                     ? QStringLiteral("Fondo por defecto")
                                     : fullPath);
}

// Resolución, tasa y rotación: valores guardados o los actuales del monitor
void SettingsDialog::loadScreenInfo()
{
    const XrandrInfo initial = initialScreenInfo();
    const bool wayland = QGuiApplication::platformName().startsWith(QLatin1String("wayland"));
    const int generation = ++m_screenQueryGeneration;
    m_resolutionCombo->setEnabled(false);
    m_rateCombo->setEnabled(false);
    m_rotationCombo->setEnabled(false);
    auto *watcher = new QFutureWatcher<XrandrInfo>(this);
    connect(watcher, &QFutureWatcher<XrandrInfo>::finished, this, [this, watcher, generation] {
        const XrandrInfo info = watcher->result();
        watcher->deleteLater();
        if (generation != m_screenQueryGeneration)
            return;
        applyScreenInfo(info);
        m_resolutionCombo->setEnabled(!info.output.isEmpty());
        m_rateCombo->setEnabled(!info.output.isEmpty());
        m_rotationCombo->setEnabled(!info.output.isEmpty());
    });
    watcher->setFuture(QtConcurrent::run([initial, wayland] {
        return queryOutputModes(initial, wayland);
    }));
}

void SettingsDialog::applyScreenInfo(const XrandrInfo &info)
{
    m_xrandr = info;
    QSize current;
    if (!m_xrandr.modes.isEmpty())
        current = m_xrandr.modes.first();
    if (!m_settings.resolution.isEmpty()) {
        const QSize saved = parseModeSize(m_settings.resolution);
        if (saved.isValid())
            current = saved;
    }

    m_resolutionCombo->clear();
    for (const QSize &mode : m_xrandr.modes)
        m_resolutionCombo->addItem(
            QStringLiteral("%1×%2").arg(mode.width()).arg(mode.height()),
            QVariant::fromValue(mode));

    if (m_resolutionCombo->count() == 0) {
        m_initialMode = QSize();
        return;
    }
    const int idx = m_resolutionCombo->findData(QVariant::fromValue(current));
    m_resolutionCombo->setCurrentIndex(idx >= 0 ? idx : 0);
    m_initialMode = m_resolutionCombo->currentData().toSize();

    reloadRates();
    m_initialRate = m_rateCombo->currentData().toDouble();

    // Rotación: preferencia guardada > orientación actual del monitor
    int rotation = 0;
    {
        QSettings qs(configFilePath(), QSettings::IniFormat);
        if (qs.contains(QStringLiteral("Desktop/Rotation"))) {
            rotation = qs.value(QStringLiteral("Desktop/Rotation"), 0).toInt();
        } else if (m_settings.rotation > 0) {
            rotation = m_settings.rotation;
        } else {
            const QScreen *screen = QGuiApplication::primaryScreen();
            if (screen) {
                switch (screen->primaryOrientation()) {
                case Qt::PortraitOrientation:           rotation = 1; break;
                case Qt::InvertedLandscapeOrientation:  rotation = 2; break;
                case Qt::InvertedPortraitOrientation:   rotation = 3; break;
                default:                                rotation = 0;
                }
            }
        }
    }
    m_rotationCombo->setCurrentIndex(qBound(0, rotation, m_rotationCombo->count() - 1));
    m_initialRotation = rotation;
}

// Rellena la tasa de refresco según la resolución elegida
void SettingsDialog::reloadRates()
{
    const QSize mode = m_resolutionCombo->currentData().toSize();
    QList<double> rates = m_xrandr.rates.value(mode);
    if (rates.isEmpty()) {
        const QScreen *screen = QGuiApplication::primaryScreen();
        if (screen && screen->refreshRate() > 0.0)
            rates << screen->refreshRate();
        else
            rates << 60.0;
    }

    double wanted = m_settings.refreshRate;
    if (wanted <= 0.0) {
        const QScreen *screen = QGuiApplication::primaryScreen();
        wanted = screen && screen->refreshRate() > 0.0 ? screen->refreshRate() : 60.0;
    }

    m_rateCombo->clear();
    int bestIndex = 0;
    double bestDiff = 1e9;
    for (int i = 0; i < rates.size(); ++i) {
        m_rateCombo->addItem(QStringLiteral("%1 Hz").arg(rates[i], 0, 'f', 2), rates[i]);
        const double diff = qAbs(rates[i] - wanted);
        if (diff < bestDiff) {
            bestDiff = diff;
            bestIndex = i;
        }
    }
    if (m_rateCombo->count() == 0)
        m_rateCombo->addItem(QStringLiteral("—"), 0.0);
    else
        m_rateCombo->setCurrentIndex(bestIndex);
}

// Aplica con xrandr la configuración de pantalla si ha cambiado
void SettingsDialog::applyDisplayChanges()
{
    if (!m_resolutionCombo || !m_rateCombo || !m_rotationCombo)
        return;
    const QSize mode = m_resolutionCombo->currentData().toSize();
    const double rate = m_rateCombo->currentData().toDouble();
    const int rotation = m_rotationCombo->currentData().toInt();

    if (!mode.isValid()
        || (mode == m_initialMode && rate == m_initialRate
            && rotation == m_initialRotation))
        return;

    const XrandrInfo info = queryXrandr();   // salida real actualizada
    if (!applyXrandr(info, mode, rate, rotation)) {
        QMessageBox::warning(
            this, QStringLiteral("Configuración"),
            QGuiApplication::platformName().startsWith(QLatin1String("wayland"))
                ? QStringLiteral("No se pudo aplicar la configuración de pantalla. Comprueba que wlr-randr está instalado y que el compositor admite gestión de salidas.")
                : QStringLiteral("No se pudo aplicar la configuración de pantalla con xrandr."));
    }
}

// Botón de fábrica: restaura la pantalla y toda la configuración de la app
void SettingsDialog::restoreAllDefaults()
{
    const auto answer = QMessageBox::question(
        this, QStringLiteral("Restaurar configuración"),
        QStringLiteral("¿Restaurar todos los ajustes a sus valores por defecto?"),
        QMessageBox::Yes | QMessageBox::No, QMessageBox::No);
    if (answer != QMessageBox::Yes)
        return;

    // Pantalla: vuelve al modo preferido del monitor
    if (QGuiApplication::platformName().startsWith(QLatin1String("wayland"))) {
        const XrandrInfo info = queryXrandr();
        QProcess proc;
        proc.start(QStringLiteral("wlr-randr"),
                   {QStringLiteral("--output"), info.output, QStringLiteral("--preferred")});
        if (info.output.isEmpty() || !proc.waitForStarted(1500) || !proc.waitForFinished(3000)
            || proc.exitStatus() != QProcess::NormalExit || proc.exitCode() != 0)
            QMessageBox::warning(this, QStringLiteral("Configuración"),
                                 QStringLiteral("No se pudo restaurar el modo preferido de pantalla con wlr-randr."));
    } else {
        QProcess proc;
        proc.start(QStringLiteral("xrandr"), { QStringLiteral("--auto") });
        proc.waitForStarted(1500);
        proc.waitForFinished(3000);
    }

    // Configuración de la aplicación y fondo de pantalla
    // El archivo también contiene opciones del panel y del resto de Gravity.
    // No se debe borrar al restaurar únicamente los valores de este diálogo.
    QFile::remove(m_wallpaperFilePath);

    m_settings.reset();
    m_settings.save();
    globalSettings() = m_settings;

    // Aplica los valores de fábrica al entorno: tema, iconos, cursor, teclado,
    // ratón, hoja de estilo, escritorio en marcha y daemon de energía. Lo decide
    // el anfitrión con la función instalada en StellarSettings.
    StellarSettings::applyToEnvironment(m_settings);

    // Refleja los valores de fábrica en el diálogo. Igual que en accept(), se
    // comprueba cada control: en el configurador del escritorio solo existen
    // los de Apariencia, Desktop y Widget.
    if (m_desktopDirEdit)
        m_desktopDirEdit->setText(m_settings.desktopDir);
    if (m_panelHeight)
        m_panelHeight->setValue(m_settings.panelHeight);
    if (m_panelOpacity)
        m_panelOpacity->setValue(m_settings.panelOpacity);
    if (m_panelPosition)
        m_panelPosition->setCurrentIndex(
            qMax(0, m_panelPosition->findData(m_settings.panelPosition)));
    if (m_panelAutoHide)
        m_panelAutoHide->setChecked(m_settings.panelAutoHide);
    if (m_panelEnds)
        m_panelEnds->setCurrentIndex(m_settings.panelSquareEnds
                                         ? 2
                                         : (m_settings.panelFullWidth ? 1 : 0));
    if (m_colorSchemeCombo)
        m_colorSchemeCombo->setCurrentIndex(m_settings.colorScheme == 1 ? 1 : 0);
    if (m_iconSizeSpin)
        m_iconSizeSpin->setValue(m_settings.iconSize);
    if (m_iconThemeCombo)
        m_iconThemeCombo->setCurrentIndex(
            qMax(0, m_iconThemeCombo->findData(m_settings.iconTheme)));
    if (m_cursorThemeCombo)
        m_cursorThemeCombo->setCurrentIndex(
            qMax(0, m_cursorThemeCombo->findData(m_settings.cursorTheme)));
    if (m_cursorSizeSpin)
        m_cursorSizeSpin->setValue(m_settings.cursorSize);
    if (m_kbLayoutCombo)
        m_kbLayoutCombo->setCurrentIndex(
            qMax(0, m_kbLayoutCombo->findData(m_settings.kbLayout)));
    if (m_kbVariantEdit)
        m_kbVariantEdit->setText(m_settings.kbVariant);
    if (m_kbModelCombo)
        m_kbModelCombo->setCurrentIndex(
            qMax(0, m_kbModelCombo->findData(m_settings.kbModel)));
    if (m_kbDelaySpin)
        m_kbDelaySpin->setValue(m_settings.kbRepeatDelay);
    if (m_kbIntervalSpin)
        m_kbIntervalSpin->setValue(m_settings.kbRepeatInterval);
    if (m_mouseAccelSlider)
        m_mouseAccelSlider->setValue(qRound(m_settings.mouseAccel * 100.0));
    if (m_mouseLeftHanded)
        m_mouseLeftHanded->setChecked(m_settings.mouseLeftHanded);
    if (m_tpNaturalScroll)
        m_tpNaturalScroll->setChecked(m_settings.touchpadNaturalScroll);
    if (m_tpTapToClick)
        m_tpTapToClick->setChecked(m_settings.touchpadTapToClick);
    if (m_tpDisableWhileTyping)
        m_tpDisableWhileTyping->setChecked(m_settings.touchpadDisableWhileTyping);
    if (m_iconComputer)
        m_iconComputer->setChecked(m_settings.showComputer);
    if (m_iconUser)
        m_iconUser->setChecked(m_settings.showUser);
    if (m_iconNetwork)
        m_iconNetwork->setChecked(m_settings.showNetwork);
    if (m_iconTrash)
        m_iconTrash->setChecked(m_settings.showTrash);
    if (m_widgetClock)
        m_widgetClock->setChecked(m_settings.widgetClock);
    if (m_widgetSystem)
        m_widgetSystem->setChecked(m_settings.widgetSystem);
    if (m_widgetNetwork)
        m_widgetNetwork->setChecked(m_settings.widgetNetwork);
    if (m_widgetDisk)
        m_widgetDisk->setChecked(m_settings.widgetDisk);
    if (m_widgetBattery)
        m_widgetBattery->setChecked(m_settings.widgetBattery);
    if (m_sessionAutostart)
        m_sessionAutostart->setChecked(m_settings.sessionAutostart);
    if (m_sessionWm)
        m_sessionWm->setChecked(m_settings.sessionWm);
    if (m_sessionWmCombo) {
        m_sessionWmCombo->setCurrentIndex(
            qMax(0, m_sessionWmCombo->findData(m_settings.sessionWmBin)));
        m_sessionWmCombo->setEnabled(m_settings.sessionWm);
    }
    if (m_idleEnabled)
        m_idleEnabled->setChecked(m_settings.idleEnabled);
    if (m_idleMinutes)
        m_idleMinutes->setValue(m_settings.idleMinutes);
    if (m_idleAction)
        m_idleAction->setCurrentIndex(
            qMax(0, m_idleAction->findData(m_settings.idleAction)));
    if (m_lidAction)
        m_lidAction->setCurrentIndex(
            qMax(0, m_lidAction->findData(m_settings.lidAction)));
    if (m_lowNotify)
        m_lowNotify->setChecked(m_settings.lowBatteryNotify);
    if (m_lowPercent)
        m_lowPercent->setValue(m_settings.lowBatteryPercent);
    if (m_criticalAction)
        m_criticalAction->setCurrentIndex(
            qMax(0, m_criticalAction->findData(m_settings.criticalAction)));
    if (m_criticalPercent)
        m_criticalPercent->setValue(m_settings.criticalPercent);
    if (m_dateTimePage)
        m_dateTimePage->setUses24h(m_settings.timeFormat24h);
    updateWallpaperLabel();
    if (m_resolutionCombo)
        loadScreenInfo();
}

void SettingsDialog::accept()
{
    if (m_widgetOrderList) {
        m_widgetSettings->setWidgetOrder(stringListFromWidget(m_widgetOrderList));
        for (int i = 0; i < m_widgetOrderList->count(); ++i) {
            const auto *item = m_widgetOrderList->item(i);
            setWidgetCardEnabled(m_widgetSettings, item->data(Qt::UserRole).toString(),
                                 item->checkState() == Qt::Checked);
        }
        saveClassicString("widgets/photoPath", m_photoPathEdit->text());
        saveClassicString("widgets/performanceMount", m_performanceMountEdit->text());
        saveClassicStringList("widgets/quickApps", stringListFromWidget(m_quickAppsList));
        m_settings.widgetClock = m_widgetSettings->widgetClock();
        m_settings.widgetSystem = m_widgetSettings->widgetStatus();
        m_settings.widgetDisk = m_widgetSettings->widgetStorage();
    }
    if (m_pinnedAppsList && (m_pinnedAppsList->count() || GravityClassic::settings().contains("panel/pinnedApps")))
        saveClassicStringList("panel/pinnedApps", stringListFromWidget(m_pinnedAppsList));
    if (m_appearanceOpaque) {
        auto settings = GravityClassic::settings();
        settings.setValue("appearance/opaque", m_appearanceOpaque->isChecked());
        settings.setValue("appearance/animations", !m_noAnimations->isChecked());
    }
    // IMPORTANTE: el configurador del escritorio (modo DesktopManager) solo
    // construye las páginas Apariencia, Desktop y Widget, de modo que los
    // controles de las demás (Iconos y cursor, Teclado, Ratón, Energía,
    // Fecha y Hora) son nulos. Cada lectura comprueba el puntero para no
    // desreferenciar null y tumbar el escritorio (= cerrar la sesión).

    if (m_panelHeight)
        m_settings.panelHeight = m_panelHeight->value();
    if (m_panelOpacity)
        m_settings.panelOpacity = m_panelOpacity->value();
    if (m_panelPosition)
        m_settings.panelPosition = m_panelPosition->currentData().toString();
    if (m_panelAutoHide)
        m_settings.panelAutoHide = m_panelAutoHide->isChecked();
    if (m_panelEnds) {
        const int ends = m_panelEnds->currentData().toInt();
        m_settings.panelSquareEnds = ends == 2;
        m_settings.panelFullWidth = ends >= 1;
    }

    // Apariencia
    if (m_colorSchemeCombo)
        m_settings.colorScheme = m_colorSchemeCombo->currentData().toInt();
    if (m_kwinDark)
        m_settings.kwinDark = m_kwinDark->isChecked();
    if (m_iconSizeSpin)
        m_settings.iconSize = m_iconSizeSpin->value();
    if (m_iconComputer)
        m_settings.showComputer = m_iconComputer->isChecked();
    if (m_iconUser)
        m_settings.showUser = m_iconUser->isChecked();
    if (m_iconNetwork)
        m_settings.showNetwork = m_iconNetwork->isChecked();
    if (m_iconTrash)
        m_settings.showTrash = m_iconTrash->isChecked();

    // Iconos y cursor (página presente solo en el configurador del sistema)
    if (m_iconThemeCombo) {
        m_settings.iconTheme = m_iconThemeCombo->currentData().toString();
        m_settings.iconThemeConfigured = !m_settings.iconTheme.isEmpty();
    }
    if (m_cursorThemeCombo)
        m_settings.cursorTheme = m_cursorThemeCombo->currentData().toString();
    if (m_cursorSizeSpin)
        m_settings.cursorSize = m_cursorSizeSpin->value();

    // Teclado (solo configurador del sistema)
    if (m_kbLayoutCombo) {
        m_settings.kbLayout         = m_kbLayoutCombo->currentData().toString();
        m_settings.kbVariant        = m_kbVariantEdit->text().trimmed();
        m_settings.kbModel          = m_kbModelCombo->currentData().toString();
        m_settings.kbRepeatDelay    = m_kbDelaySpin->value();
        m_settings.kbRepeatInterval = m_kbIntervalSpin->value();
    }

    // Ratón / touchpad (solo configurador del sistema)
    if (m_mouseAccelSlider) {
        m_settings.mouseAccel                 = m_mouseAccelSlider->value() / 100.0;
        m_settings.mouseLeftHanded            = m_mouseLeftHanded->isChecked();
        m_settings.touchpadNaturalScroll      = m_tpNaturalScroll->isChecked();
        m_settings.touchpadTapToClick         = m_tpTapToClick->isChecked();
        m_settings.touchpadDisableWhileTyping = m_tpDisableWhileTyping->isChecked();
    }

    // Desktop
    if (m_desktopDirEdit)
        m_settings.desktopDir = m_desktopDirEdit->text().trimmed();
    if (m_resolutionCombo && m_resolutionCombo->currentData().isValid()) {
        const QSize mode = m_resolutionCombo->currentData().toSize();
        m_settings.resolution = QStringLiteral("%1x%2")
            .arg(mode.width()).arg(mode.height());
    }
    if (m_rateCombo)
        m_settings.refreshRate = m_rateCombo->currentData().toDouble();
    if (m_rotationCombo)
        m_settings.rotation = m_rotationCombo->currentData().toInt();

    // Widget
    if (m_widgetClock)
        m_settings.widgetClock = m_widgetClock->isChecked();
    if (m_widgetSystem)
        m_settings.widgetSystem = m_widgetSystem->isChecked();
    if (m_widgetNetwork)
        m_settings.widgetNetwork = m_widgetNetwork->isChecked();
    if (m_widgetDisk)
        m_settings.widgetDisk = m_widgetDisk->isChecked();
    if (m_widgetBattery)
        m_settings.widgetBattery = m_widgetBattery->isChecked();

    // Sesión
    if (m_sessionAutostart)
        m_settings.sessionAutostart = m_sessionAutostart->isChecked();
    if (m_sessionWm)
        m_settings.sessionWm = m_sessionWm->isChecked();
    if (m_sessionWmCombo)
        m_settings.sessionWmBin = m_sessionWmCombo->currentData().toString();

    // Energía (solo configurador del sistema)
    if (m_idleEnabled)
        m_settings.idleEnabled = m_idleEnabled->isChecked();
    if (m_idleMinutes)
        m_settings.idleMinutes = m_idleMinutes->value();
    if (m_idleAction)
        m_settings.idleAction = m_idleAction->currentData().toInt();
    if (m_lidAction)
        m_settings.lidAction = m_lidAction->currentData().toInt();
    if (m_lowNotify)
        m_settings.lowBatteryNotify = m_lowNotify->isChecked();
    if (m_lowPercent)
        m_settings.lowBatteryPercent = m_lowPercent->value();
    if (m_criticalAction)
        m_settings.criticalAction = m_criticalAction->currentData().toInt();
    if (m_criticalPercent)
        m_settings.criticalPercent = m_criticalPercent->value();

    // Fecha y Hora: el formato del reloj es un ajuste de la aplicación
    if (m_dateTimePage)
        m_settings.timeFormat24h = m_dateTimePage->uses24h();

    QDir().mkpath(m_settings.desktopDir);
    m_settings.save();

    globalSettings() = m_settings;

    // Aplica los cambios en vivo (tema, iconos, cursor, teclado, ratón, KWin,
    // hoja de estilo, vistas del escritorio y daemon de energía). Lo decide el
    // anfitrión mediante la función instalada en StellarSettings.
    StellarSettings::applyToEnvironment(m_settings);

    // Perfil de energía: se aplica en vivo si el servicio está disponible
    if (m_powerProfile && m_powerProfile->count() > 0
        && m_powerProfile->currentData().isValid())
        powerProfilesSetActive(m_powerProfile->currentData().toString());

    applyDisplayChanges();

    QDialog::accept();
}

// ============================================================================
//  Fachada pública
// ============================================================================

namespace {
// Cómo aplicar la configuración al entorno: la instala quien embebe el diálogo
// (el escritorio, para aplicar en vivo; el configurador independiente, para
// avisar al escritorio en marcha por D-Bus).
std::function<void(const AppSettings &)> g_applyFunction;
}

namespace StellarSettings {

void setApplyFunction(ApplyFunction fn)
{
    g_applyFunction = std::move(fn);
}

void applyToEnvironment(const AppSettings &s)
{
    if (g_applyFunction)
        g_applyFunction(s);
}

}   // namespace StellarSettings

QDialog *stellarCreateSettingsDialog(const QString &wallpaperFilePath,
                                     StellarSettingsMode mode, QWidget *parent)
{
    return new SettingsDialog(wallpaperFilePath, mode, parent);
}

#include "stellar-settings.moc"
