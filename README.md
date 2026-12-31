# Gravity Classic

Gravity Classic es un shell de escritorio para Wayland escrito en **C++20 con Qt 6
Widgets**. Es un fork aislado de Stellar Gravity: conserva la arquitectura multiproceso y
el backend compartido, pero separa binarios, sockets, servicios D-Bus y preferencias bajo
el prefijo `gravity-classic` / `GravityClassic`. La estética es clásica (glassmorphism y
referencia Windows XP remasterizada); **no se promete coincidencia píxel a píxel** porque
los recursos originales separados no están disponibles.

<img width="1280" height="720" alt="escritorios-menu-vista" src="https://github.com/user-attachments/assets/4017afba-e487-40b0-aa2d-f59d1d5e8660" />

## Procesos y responsabilidades

| Ejecutable instalado | Función |
| --- | --- |
| `gravity-classic-background` | Fondo layer-shell en la capa Background. |
| `gravity-classic-panel` | Barra inferior, lanzadores, tareas, escritorios, bandeja SNI y reloj. |
| `gravity-classic-menu` | Menú Inicio independiente con socket local propio. |
| `gravity-classic-widgets` | Tarjetas laterales: reloj, rendimiento, accesos y foto. |
| `gravity-classic-notifications` | Servidor D-Bus de notificaciones del fork. |
| `gravity-classic-settings` | Centro de configuración. |
| `gravity-classic-wim-settings` | Configuración específica de Stellar WiM. |
| `gravity-classic-lock` | Lanza un bloqueador externo compatible con `ext-session-lock`. |
| `gravity-classic-run` | Lanza fondo, menú, notificaciones, widgets y panel como conjunto. |
| `gravity-classic-ui` | Punto de entrada usado por el autostart del compositor. |
| `gravity-classic-session-labwc` | Entrada de sesión Wayland para labwc o Stellar WiM. |
| `gravity-classic-autostart` | Prepara la configuración privada del compositor y arranca la UI. |

El panel y el menú se comunican por `gravity-classic-menu-<uid>`; el panel arranca el menú
si no está vivo. Los scripts fuente conservan nombres heredados (`scripts/run-stellar.sh`,
`scripts/stellar-ui`, `scripts/stellar-session-*`), pero CMake los instala renombrados a
`gravity-classic-*`. No se instalan alias sin prefijo.

## Requisitos

### Compilación

- CMake ≥ 3.21, compilador C++20 y `pkg-config`.
- Qt ≥ 6.5: Core, Gui, Widgets, Network, DBus, Svg, Concurrent, Xml y Test.
- **LayerShellQt** (`LayerShellQt::Interface`) para las superficies reales.
- `wayland-client` y `wayland-scanner` para `wlr-foreign-toplevel-management`.
- `wayland-protocols` staging para `ext-workspace-v1`.
- `libxcb` para el centro de configuración.

Paquetes orientativos en Debian/Ubuntu (los nombres exactos varían según la release):

```bash
sudo apt install build-essential cmake pkg-config qt6-base-dev libqt6svg6-dev \
                 liblayershellqtinterface-dev libwayland-dev wayland-protocols \
                 libxcb1-dev
```

### Ejecución

- `labwc` **o** Stellar WiM.
- Qt 6 en tiempo de ejecución: Core, Gui, Widgets, Network, DBus, Svg, Concurrent y Xml.
- LayerShellQt y `libwayland-client`; `libxcb1`.
- `procps` (`pgrep`) y `xdg-utils` (`xdg-open`).
- Opcionales: NetworkManager, PipeWire/WirePlumber o PulseAudio, BlueZ/`bluetoothctl`,
  `nm-applet`, agente polkit.
- Para bloqueo: un compositor que anuncie `ext-session-lock` y `swaylock >= 1.8` o
  `gtklock >= 4`. El bloqueo propio anterior con PAM se retiró: sin esos requisitos la
  acción queda deshabilitada en lugar de fingir una pantalla segura.

Los nombres de paquetes Debian con sufijo `t64` (por ejemplo `libqt6core6t64`) cubren
releases recientes; el generador `.deb` declara alternativas para ambos esquemas.

## Compilar y probar

### Vista previa en una ventana

Desde una sesión gráfica Wayland o X11:

```bash
./scripts/vista-previa.sh 1648x928
# Para elegir otra compilación:
./scripts/vista-previa.sh 1648x928 --compositor /ruta/a/stellar-wim
```

Compila en `build/`, prepara una instalación en `build/vista-previa/` y abre
Stellar WiM en una ventana. Busca `stellar-wim` en `PATH` y después en
`../../Stellar WiM/stellar-wim/build-stellar/stellar-wim`. Requiere
`dbus-run-session` y, para solicitar una resolución concreta, `wlr-randr`.
El tamaño efectivo depende del compositor anfitrión. Usa perfil y bus de
sesión temporales y desactiva el bus de sistema; por ello las funciones de
hardware y energía no están disponibles. Cierra la ventana para terminar.

La compilación se hace dentro de la carpeta del proyecto, en `build/` (excluida por
`.gitignore`). Ahí quedan también los binarios, el árbol instalado y el `.deb`:

```bash
B="${GRAVITY_CLASSIC_BUILD_DIR:-$PWD/build}"
cmake -S . -B "$B" -DCMAKE_BUILD_TYPE=Release
cmake --build "$B" -j"$(nproc)"
QT_QPA_PLATFORM=offscreen ctest --test-dir "$B" --output-on-failure
DESTDIR="$B/stage" cmake --install "$B" --prefix /usr   # instalación temporal opcional
```

Rutas resultantes:

| Contenido | Ruta |
| --- | --- |
| Compilación y binarios | `build/gravity-classic-*` |
| Instalación para el paquete | `build/deb/gravity-classic/usr/` |
| Paquete Debian | `build/deb/gravity-classic_0.1.0_amd64.deb` |

Si `TMPDIR` apunta a una ruta muy larga (más de ~100 bytes), el menú usa una ruta corta
en `/tmp` para su socket Unix y lo indica sin fallar; el resto de archivos sigue en la
ruta configurada.

Las once pruebas CTest del estado actual:

| Prueba | Cobertura |
| --- | --- |
| `test_performancemonitor` | Cálculo CPU/RAM con entradas sintéticas. |
| `test_xdgautostartmodel` | Precedencia y override de XDG autostart. |
| `test_settingsisolation` | Perfil aislado y ausencia de escrituras al perfil original. |
| `test_desktopfileactions` | Portapapeles múltiple y validación de rutas. |
| `test_ipcprefixes` | Nombres de socket/servicios con prefijo del fork. |
| `test_clockformat` | Formatos de reloj y fecha. |
| `test_pinnedapps` | Anclar, desanclar, evitar duplicados y persistir el orden. |
| `test_menu_ipc` | Arranque del menú real en offscreen y protocolo `show`/`hide`/`toggle`/`visible`/`quit`. |
| `test_session_labwc` | Autostart labwc privado, XML, colores y preservación de temas. |
| `test_session_wim` | Perfil WiM privado, sin copiar ni alterar labwc. |
| `test_dbus_integration` | SNI externo/propio, protocolo 1, desaparición de items y conflicto de notificaciones. |

`test_dbus_integration` se ejecuta bajo `dbus-run-session`; si faltan los módulos Python
`dbus`/`gi`, CTest la marca como omitida (`SKIP_RETURN_CODE 77`). Al configurar se informa
del estado de LayerShellQt y de los protocolos detectados.

El autostart real del compositor se puede comprobar aparte, sin login gráfico:

```bash
scripts/test-autostart-session.sh --bin <usr/bin instalado> \
    --compositor <ruta a labwc o stellar-wim> --name labwc
```

La prueba usa un `HOME`, `XDG_RUNTIME_DIR` y `TMPDIR` privados y verifica que el
`autostart` generado arranca fondo, menú, notificaciones, widgets y panel.

## Ejecutar la sesión

Con el paquete `.deb` instalado, el gestor de inicio ofrece dos entradas:

- **Gravity Classic (labwc)**
- **Gravity Classic (Stellar WiM)**

También se puede lanzar manualmente desde una sesión Wayland ya iniciada:

```bash
gravity-classic-run
GRAVITY_CLASSIC_COMPOSITOR=stellar-wim gravity-classic-session-labwc
```

`gravity-classic-run` exige una sesión Wayland, usa un `flock` por compositor para rechazar
una segunda sesión y resuelve los binarios junto al script o en `PATH`. El menú admite
`--toggle`, `--show`, `--hide`, `--quit` y `--daemon`.

Variables relevantes:

| Variable | Efecto |
| --- | --- |
| `GRAVITY_CLASSIC_COMPOSITOR` | `labwc` o `stellar-wim`; selecciona el perfil privado del compositor. |
| `GRAVITY_CLASSIC_IMPORT_ORIGINAL` | `1` importa el perfil `Stellar/Gravity` solo si el perfil nuevo está vacío. |
| `GRAVITY_CLASSIC_START_AUDIO` | `0` evita arrancar PipeWire/WirePlumber desde el autostart. |
| `GRAVITY_CLASSIC_START_NM_APPLET` | `1` lanza `nm-applet`. |
| `STELLAR_WALLPAPER` | Ruta o `file://` del fondo; nombre heredado aún leído por `WallpaperSource`. |
| `STELLAR_WEATHER_CITY` / `STELLAR_WEATHER_LAT` / `STELLAR_WEATHER_LON` | Clima; nombres heredados pendientes de migrar. |
| `QT_QPA_PLATFORM=offscreen` | Pruebas sin sesión gráfica real. |

No configurar `QT_WAYLAND_SHELL_INTEGRATION=layer-shell`: las aplicaciones lanzadas desde
el menú se abrirían como superficies layer-shell.

### Configuración privada del compositor

Cada compositor usa su propio directorio y no se copian configuraciones ajenas:

- `$XDG_CONFIG_HOME/gravity-classic/labwc/`
- `$XDG_CONFIG_HOME/gravity-classic/stellar-wim/`

`gravity-classic-session-labwc` ejecuta el compositor con `-C` sobre ese directorio. El
autostart solo escribe `rc.xml`, `themerc-override`, `environment` y `autostart` dentro del
perfil del fork; no modifica `~/.config/labwc`, GTK, KDE ni borra temas del usuario.

### Paquetes Debian

```bash
./scripts/build-deb.sh [--no-build]
```

El paquete se genera en `build/deb/`; `GRAVITY_CLASSIC_BUILD_DIR` permite cambiar el
árbol. El script usa `cmake --build` y `DESTDIR cmake --install`; solo añade metadatos
Debian y las entradas de sesión Wayland. **No declara `Conflicts`/`Replaces`**: puede
convivir con
Stellar Gravity y no sustituye sus binarios. `--skip-sddm` y `--wm` se aceptan por
compatibilidad, pero este fork no empaqueta tema SDDM.

## Prefijos y servicios propios

| Recurso | Nombre |
| --- | --- |
| Ejecutables | `/usr/bin/gravity-classic-*` |
| Socket del menú | `gravity-classic-menu-<uid>` (`QLocalServer`) |
| Socket de WiM | `$XDG_RUNTIME_DIR/gravity-classic-wim-<display>.sock` |
| Notificaciones propias | `org.gravityclassic.Notifications`, `/org/gravityclassic/Notifications` |
| Notificaciones estándar | `org.freedesktop.Notifications` solo si el nombre está libre |
| Host SNI | `org.gravityclassic.StatusNotifierHost` |
| Watcher SNI | `org.kde.StatusNotifierWatcher` solo si no existe otro |
| Perfil QSettings | `GravityClassic/GravityClassic-v1` |
| Capacidades del panel | `$XDG_RUNTIME_DIR/gravity-classic-panel-capabilities` |
| Tema de iconos | `Gravity-Classic` |
| Recursos QRC | `:/gravity-classic/feather.png`, `:/gravity-classic/wallpaper-classic.png`, `:/gravity-classic/classic-lake.png` |
| Datos compartidos | `/usr/share/gravity-classic/` |
| Estado de sesión | `$XDG_STATE_HOME/gravity-classic/` |

### Configuración e importación

El perfil del fork es `GravityClassic/GravityClassic-v1`. El perfil original
(`Stellar/Gravity`) **no se sobrescribe**: `GravityClassic::importOriginalPreferencesOnce()`
solo copia claves al perfil nuevo cuando este está vacío y se pide explícitamente:

```bash
GRAVITY_CLASSIC_IMPORT_ORIGINAL=1 gravity-classic-panel
```

Sin esa variable no hay importación. El panel relee el archivo cada 500 ms y los widgets
cada segundo; el menú recarga favoritos e historial al abrirse, de modo que el Centro de
configuración puede cambiar panel, widgets y menú sin reiniciar procesos.

## Limitaciones honestas

- Las imágenes del fork son **recreaciones aproximadas**. La pluma, el fondo y el marco
  fotográfico no se pudieron extraer como recursos independientes de la captura; ver
  `docs/procedencia-recursos.md`.
- Las capturas con labwc y Stellar WiM se generaron en compositores headless (backend
  pixman) y están pendientes de **aceptación visual humana**. Las imágenes canónicas están
  en [`docs/capturas/`](docs/capturas/) y no se afirma igualdad píxel a píxel ni
  sustituyen una prueba en hardware gráfico real.
- El autostart del compositor se verificó en labwc y Stellar WiM headless, incluido el
  arranque de los cinco procesos; no se probó un login gráfico real.
- La bandeja SNI y DBusMenu están implementadas y la integración D-Bus cubre watcher
  externo/propio, protocolo 1 y desaparición de items. La apertura de un DBusMenu concreto
  desde un clic real no se ha validado con hardware/escritorio real.
- El bloqueo delega en `swaylock`/`gtklock` solo si el compositor anuncia
  `ext-session-lock`. La autenticación real y el bloqueo físico no se han probado; no se
  anuncia como bloqueo seguro verificado.
- Bluetooth se consulta mediante `bluetoothctl`; no hay integración BlueZ D-Bus directa ni
  pruebas con hardware.
- El cambio de resolución usa `xrandr` (X11); no hay implementación verificada de
  `output-management` para Wayland. El fondo crea una superficie por monitor, pero no se
  verificó hotplug ni multimonitor en caliente.
- Los escritorios usan `ext-workspace-v1` y las tareas
  `wlr-foreign-toplevel-management`; requieren un compositor que anuncie esos protocolos.
  No se inventan comandos de Stellar WiM ni filtrado de tareas por escritorio.
- El paquete no se ha instalado en una distribución limpia; la verificación se hizo sobre
  el árbol `DESTDIR` y el `.deb` generado.
- Sin LayerShellQt el sistema cae a ventanas flotantes; no es un modo equivalente.

## Estado y trazabilidad

- Matriz requisito / archivo / implementación / prueba / estado:
  [`docs/matriz-requisitos.md`](docs/matriz-requisitos.md).
- Procedencia y licencias de recursos:
  [`docs/procedencia-recursos.md`](docs/procedencia-recursos.md).
- Evidencia de compilación, CTest, capturas y mediciones:
  [`docs/evidencia.md`](docs/evidencia.md).

La aceptación visual y funcional final sigue abierta; este documento distingue lo probado
automáticamente de lo que solo está implementado o pendiente de sesión real.
