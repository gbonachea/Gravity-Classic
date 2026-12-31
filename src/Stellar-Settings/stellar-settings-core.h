// ============================================================================
//  stellar-settings-core — modelo de configuración y apariencia (compartido)
//  ---------------------------------------------------------------------------
//  Código común al escritorio (stellarbox-windesktop) y al configurador
//  independiente (stellar-settings): la configuración persistente (AppSettings),
//  el tema de pintado propio (Theme) y las rutinas que aplican el tema de iconos,
//  el cursor, el teclado, el ratón, la paleta y la hoja de estilo al entorno.
// ============================================================================
#pragma once

#include <QApplication>
#include <QColor>
#include <QJsonDocument>
#include <QJsonObject>
#include <QPalette>
#include <QString>
#include <QStringList>

// ----------------------------------------------------------------------------
//  Configuración persistente del escritorio
//  ---------------------------------------------------------------------------
//  Se guarda en la configuración compartida de Gravity (QSettings).
// ----------------------------------------------------------------------------
struct AppSettings
{
    QString desktopDir;          // directorio mostrado como escritorio
    QString bgDir;               // directorio con los fondos instalados
    QString iconTheme;           // tema de iconos (vacío = el del sistema)
    int     iconSize = 48;       // tamaño del icono en la rejilla (px)
    QString qssFile;             // hoja de estilo personalizada (opcional)
    int     colorScheme = 0;     // 0 = oscuro (por defecto) · 1 = claro
    bool    iconThemeConfigured = false;   // el usuario la ha fijado antes
    int     panelHeight = 62;    // altura del panel de Gravity en píxeles
    int     panelOpacity = 100;  // opacidad del panel (30–100 %)
    QString panelPosition = QStringLiteral("bottom");  // "bottom" (abajo) · "top" (arriba)
    bool    panelAutoHide = false;      // ocultar el panel cuando no se usa
    // Extremos del panel: redondeados como hasta ahora o rectos y de punta a
    // punta de la pantalla (estilo Windows XP).
    bool    panelSquareEnds = false;
    bool    panelFullWidth = true;      // sin margen lateral (de borde a borde)

    // Iconos del sistema mostrados en el escritorio (página "Apariencia")
    bool showComputer = true;    // "Equipo"
    bool showUser     = true;    // "Usuario"
    bool showNetwork  = true;    // "Red"
    bool showTrash    = true;    // "Papelera"

    // Widgets del escritorio (página "Widget")
    bool widgetClock   = true;   // reloj y clima de Gravity
    bool widgetSystem  = true;   // estado del sistema de Gravity
    bool widgetNetwork = false;  // legado de Stellarbox
    bool widgetDisk    = true;   // almacenamiento de Gravity
    bool widgetBattery = false;  // legado de Stellarbox

    // Sesión
    bool sessionAutostart = true;   // ejecutar ~/.config/autostart al iniciar
    bool sessionWm        = true;   // arrancar un WM si no hay ninguno activo
    QString sessionWmBin;           // WM concreto (vacío = el primero disponible)

    // Energía (página "Energía"): comportamiento de fondo del daemon
    bool idleEnabled       = false; // suspender/… tras un tiempo de inactividad
    int  idleMinutes       = 10;    // minutos de inactividad
    int  idleAction        = 1;     // 1 suspender · 2 hibernar · 3 bloquear
    int  lidAction         = 1;     // tapa: 0 nada · 1 suspender · 2 hibernar · 3 bloquear
    bool lowBatteryNotify  = true;  // avisar al bajar del umbral
    int  lowBatteryPercent = 15;    // umbral de aviso (%)
    int  criticalAction    = 2;     // crítico: 0 nada · 1 suspender · 2 hibernar
    int  criticalPercent   = 5;     // umbral crítico (%)

    // Pantalla (página "Desktop"); se aplican con xrandr al guardar
    QString resolution;          // p. ej. "1920x1080" (vacío = sin tocar)
    double  refreshRate = 0.0;   // Hz (0 = sin tocar)
    int     rotation    = 0;     // 0 normal · 1 90° · 2 180° · 3 270°

    // Iconos y cursor (página "Iconos y cursor")
    QString cursorTheme = QStringLiteral("breeze_cursors"); // tema de cursor
    int     cursorSize = 24;     // tamaño del cursor (px)

    // Teclado (página "Teclado")
    QString kbLayout;            // distribución, p. ej. "es" (vacío = no tocar)
    QString kbVariant;           // variante (opcional)
    QString kbModel = QStringLiteral("pc105");  // modelo, p. ej. "pc105"
    int     kbRepeatDelay    = 500;  // retardo de repetición (ms)
    int     kbRepeatInterval = 30;   // intervalo de repetición (ms)

    // Ratón y touchpad (página "Ratón")
    double  mouseAccel                 = 0.0;   // libinput Accel Speed [-1, 1]
    bool    mouseLeftHanded            = false; // botón principal izquierdo/derecho
    bool    touchpadNaturalScroll      = false; // scroll natural
    bool    touchpadTapToClick         = true;  // tocar para hacer clic
    bool    touchpadDisableWhileTyping = true;  // desactivar al teclear

    // Apariencia: sincronizar el tema de KWin/KDE con el del escritorio. Por
    // defecto activo para que las aplicaciones de KDE sigan el tema oscuro.
    bool    kwinDark     = true;
    bool    timeFormat24h = true;

    void load();
    void save() const;
    void reset();                // valores de fábrica para un reinicio limpio
};

// Ruta del fichero de configuración (settings.ini).
QString configFilePath();

// Instancia global única, consultada por main, las vistas y el diálogo.
AppSettings &globalSettings();

// ----------------------------------------------------------------------------
//  Tema de pintado propio (iconos y widgets del escritorio)
//  ---------------------------------------------------------------------------
//  El QSS no puede tocar las zonas pintadas con QPainter, así que aquí se
//  centralizan los colores y radios que usan. Tras cambiar qApp->setStyleSheet()
//  hay que llamar a Theme::invalidate().
// ----------------------------------------------------------------------------
struct Theme
{
    QColor selection;        // icono seleccionado (fondo translúcido)
    QColor current;          // icono con el foco
    QColor hover;            // icono bajo el cursor
    QColor iconText;         // nombre del icono
    QColor rubberPen;        // selección por rectángulo (trazo)
    QColor rubberFill;       // selección por rectángulo (relleno)
    QColor panel;            // fondo de los widgets del escritorio
    QColor panelTitle;       // título del widget (y texto secundario)
    QColor panelText;        // texto principal de los widgets
    QColor barBg;            // fondo de las barras de progreso
    QColor cpuColor;         // barra de CPU
    QColor memColor;         // barra de memoria
    QColor netColor;         // texto de "Bajada"
    QColor diskColor;        // barra de discos
    int iconRadius  = 8;     // redondeo de la celda de un icono
    int panelRadius = 10;    // redondeo del panel de widgets
    int barRadius   = 3;     // redondeo de las barras de progreso
    int panelBlur   = 14;    // desenfoque del cristal (0 = panel sin cristal)
    bool panelFromTheme = false;   // panelColor lo fijó el bloque @stellarbox

    static const Theme &get()
    {
        if (!valid()) {
            instance().load();
            valid() = true;
        }
        return instance();
    }

    // Marca el tema como obsoleto: se recalculará en el próximo get()
    static void invalidate() { valid() = false; }

private:
    static Theme &instance() { static Theme t; return t; }
    static bool  &valid()    { static bool v = false; return v; }

    // Primer valor de color de una propiedad QSS (p. ej. "selection-background-color")
    static QColor firstColorValue(const QString &qss, const QString &property)
    {
        int i = qss.indexOf(property);
        if (i < 0)
            return QColor();
        i = qss.indexOf(QLatin1Char(':'), i + property.size());
        if (i < 0)
            return QColor();
        int end = qss.indexOf(QLatin1Char(';'), i);
        if (end < 0)
            end = qss.size();
        QString v = qss.mid(i + 1, end - i - 1).trimmed();
        if (!v.isEmpty()
            && (v.front() == QLatin1Char('"') || v.front() == QLatin1Char('\'')))
            v = v.mid(1, v.size() - 2);   // quita comillas
        const QColor c(v.trimmed());
        return c.isValid() ? c : QColor();
    }

    void load()
    {
        // Aspecto original (pensado sobre fondo oscuro) por defecto
        panelFromTheme = false;
        selection   = QColor(147, 186, 132, 115);
        current     = QColor(255, 255, 255, 40);
        hover       = QColor(255, 255, 255, 31);
        iconText    = QColor(255, 255, 255);
        rubberPen   = QColor(255, 255, 255, 210);
        rubberFill  = QColor(255, 255, 255, 24);
        panel       = QColor(20, 24, 28, 190);
        panelTitle  = QColor(190, 200, 210);
        panelText   = QColor(255, 255, 255);
        barBg       = QColor(255, 255, 255, 45);
        cpuColor    = QColor(0x93, 0xba, 0x84);
        memColor    = QColor(0x33, 0x9d, 0xd6);
        netColor    = QColor(0x66, 0xd9, 0xe8);
        diskColor   = QColor(0xe6, 0x7e, 0x22);

        // Con un QSS activo se toman del tema el acento (Highlight es uno de
        // los pocos roles que el QSS sí traslada a la paleta) y, si el tema
        // redefine también los colores base (reglas `*`), esos también.
        // Si no, se conservan los del aspecto original: están pensados para
        // verse sobre el fondo de escritorio y encajan con cualquier tema.
        if (!qApp->styleSheet().isEmpty()) {
            const QPalette pal = qApp->palette();
            const QPalette sys;   // paleta por defecto del sistema
            const QColor win  = pal.color(QPalette::Window);
            const QColor text = pal.color(QPalette::WindowText);

            const QColor acc = pal.color(QPalette::Highlight);
            // Si el tema declara su color de selección en el QSS, es más
            // fiel que el rol Highlight de la paleta (que sin reglas `*`
            // se queda en el del sistema)
            const QColor qssSel = firstColorValue(qApp->styleSheet(),
                                                  QStringLiteral("selection-background-color"));
            selection = qssSel.isValid() ? qssSel : acc;
            selection.setAlpha(115);

            if (win != sys.color(QPalette::Window)
                || text != sys.color(QPalette::WindowText)) {
                // El tema define sus propios colores base (p. ej. un tema
                // claro con reglas `*`): se respetan también aquí
                current    = text; current.setAlpha(40);
                hover      = text; hover.setAlpha(31);
                iconText   = text;
                rubberPen  = text; rubberPen.setAlpha(210);
                rubberFill = text; rubberFill.setAlpha(24);
                panel      = win;  panel.setAlpha(190);
                panelTitle = pal.color(QPalette::PlaceholderText);
                panelText  = text;
                barBg      = text; barBg.setAlpha(45);
            }
        }

        applyJsonOptions(qApp->styleSheet());
    }

    // Opciones del bloque /* @stellarbox { ... } */ del .qss, si existe
    void applyJsonOptions(const QString &qss)
    {
        const int at = qss.indexOf(QLatin1String("@stellarbox"));
        if (at < 0)
            return;
        const int open = qss.indexOf(QLatin1Char('{'), at);
        if (open < 0)
            return;

        // Localiza la llave de cierre emparejada (saltando cadenas JSON)
        int depth = 0;
        bool inString = false;
        int close = -1;
        for (int i = open; i < qss.size(); ++i) {
            const QChar c = qss.at(i);
            if (inString) {
                if (c == QLatin1Char('"') && qss.at(i - 1) != QLatin1Char('\\'))
                    inString = false;
            } else if (c == QLatin1Char('"')) {
                inString = true;
            } else if (c == QLatin1Char('{')) {
                ++depth;
            } else if (c == QLatin1Char('}') && --depth == 0) {
                close = i;
                break;
            }
        }
        if (close < 0)
            return;

        const QJsonObject o = QJsonDocument::fromJson(
            qss.mid(open, close - open + 1).toUtf8()).object();
        if (o.isEmpty())
            return;

        const auto takeColor = [&o](const char *key) {
            const QColor c(o.value(QLatin1String(key)).toString());
            return c.isValid() ? c : QColor();
        };
        const auto takeInt = [&o](const char *key, int fallback) {
            const QJsonValue v = o.value(QLatin1String(key));
            return v.isDouble() ? v.toInt() : fallback;
        };

        // "accent" cambia de un golpe los cuatro acentos y la selección
        const QColor accent = takeColor("accent");
        if (accent.isValid())
            cpuColor = memColor = netColor = diskColor = accent;

        // selectionColor se respeta; para la selección se usa translucidez
        // salvo que el color ya la traiga (#aarrggbb) o se fije selectionAlpha
        if (const QColor c = takeColor("selectionColor"); c.isValid()) selection  = c;
        else if (accent.isValid())                                     selection  = accent;
        if (const QColor c = takeColor("hoverColor");      c.isValid()) hover      = c;
        if (const QColor c = takeColor("textColor");       c.isValid()) iconText = panelText = c;
        if (const QColor c = takeColor("panelColor");      c.isValid()) { panel = c; panelFromTheme = true; }
        if (const QColor c = takeColor("panelTitleColor"); c.isValid()) panelTitle = c;
        if (const QColor c = takeColor("barBgColor");      c.isValid()) barBg      = c;
        if (const QColor c = takeColor("cpuColor");        c.isValid()) cpuColor   = c;
        if (const QColor c = takeColor("memColor");        c.isValid()) memColor   = c;
        if (const QColor c = takeColor("netColor");        c.isValid()) netColor   = c;
        if (const QColor c = takeColor("diskColor");       c.isValid()) diskColor  = c;

        if (const QJsonValue v = o.value(QLatin1String("selectionAlpha")); v.isDouble())
            selection.setAlpha(qBound(0, v.toInt(), 255));
        else if (selection.alpha() == 255)
            selection.setAlpha(115);   // overlay: no debe tapar el fondo

        iconRadius  = takeInt("iconRadius",  iconRadius);
        panelRadius = takeInt("panelRadius", panelRadius);
        barRadius   = takeInt("barRadius",   barRadius);
        panelBlur   = takeInt("panelBlur",   panelBlur);
    }
};

// --- tema de iconos predeterminado del sistema ---
QString systemIconThemeName();
// Tema de iconos efectivo: preferencia > stellar.conf > Kora > sistema > hicolor
QString effectiveIconTheme(const AppSettings &s);

// --- utilidades comunes ---
bool    stellarHasExecutable(const QString &name);
QString xdgConfigHome();
QString xdgDataHome();

// --- perfiles de energía (power-profiles-daemon) ---
bool        powerProfilesAvailable();
QString     powerProfilesActive();
QStringList powerProfilesList();
QString     powerProfilesLabel(const QString &profile);
void        powerProfilesSetActive(const QString &profile);

// --- bus del sistema (systemd-logind / UPower) ---
bool systemBusReady();

// --- gestores de ventanas por orden de preferencia ---
QStringList wmCandidates();

// --- aplicación de la apariencia al entorno ---
void applyIconTheme(const QString &theme);
void clearStellarIconTheme();
void clearStellarCursorTheme();
void writeGtkSetting(const QString &key, const QString &value);
void writeXsettingsdConfig(const QString &iconTheme, const QString &gtkTheme,
                           const QString &cursorTheme, int cursorSize);
// Tema GTK (oscuro/claro) que usará el resto del sistema, elegido entre los
// instalados a partir del que tenga ahora mismo el escritorio.
QString esquemaGtkSistema(bool dark);
// Aplica esquema de color, iconos y cursor al resto del sistema: apps GTK,
// XSETTINGS (xsettingsd) y ajustes del escritorio (gsettings/xfconf).
void aplicarTemaSistema(const AppSettings &s);
bool aplicarTemaLabwc(int scheme);
// Ruta del archivo con el que el panel anuncia que admite la recarga en vivo.
QString panelCapabilitiesPath();
// Indica si el panel en marcha es de una versión con recarga en vivo.
bool panelSupportsLiveReload();
// Reinicia el panel de Gravity en marcha (si lo hay) para que relea la
// configuración. Devuelve true si no había panel o si se relanzó correctamente.
bool restartPanelProcess();
void applyColorScheme(int scheme);
bool applyStyleSheet(const AppSettings &s);
void applyCursorTheme(const QString &theme, int size);
void applyKeyboardSettings(const AppSettings &s);
void applyPointerSettings(const AppSettings &s);
// Sincroniza el tema de KWin/KDE con el del escritorio (solo si KWin está activo)
void aplicarTemaKwin(bool activo, int colorScheme);
