# Evidencia de build, pruebas y sesiones — Gravity Classic

Fecha de la ejecución: **2026-12-01**. Esta evidencia corresponde al árbol de trabajo
actual, con compilación limpia fuera del repositorio. No es una certificación de
aceptación visual ni de funcionamiento en hardware gráfico real.

## Entorno

| Elemento | Valor |
| --- | --- |
| Sistema | Ubuntu (kernel `7.0.0-44-generic`, x86_64) |
| Compilador | GCC 15.2.0 |
| CMake | 4.2.3 |
| Qt | 6.10.2 |
| LayerShellQt | 6.6.4 |
| Generador | Ninja, `CMAKE_BUILD_TYPE=Release` |
| Build | `build` (dentro del proyecto) |
| Compositor de capturas | labwc local y Stellar WiM local, backend headless + pixman |

## Compilación limpia

Comandos reproducibles:

```bash
B="build"
cmake -S . -B "$B" -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build "$B" -j"$(nproc)"
```

Resultado: compilación completa sin errores y **0 líneas `warning:`** en el log de
compilación. El resumen de CMake detectó:

```text
-- Gravity: foreign-toplevel-management enabled
-- Gravity Classic: ext-workspace-v1 enabled
-- Gravity: LayerShellQt 6.6.4 enabled
--   Qt version ............ 6.10.2
--   LayerShellQt .......... 1
--   foreign-toplevel ...... 1
--   Build type ............ Release
```

## CTest

```bash
QT_QPA_PLATFORM=offscreen ctest --test-dir "$B" --output-on-failure
```

Resultado: **10/10 pruebas aprobadas, 0 fallos**, tiempo total 3,77 s.

| Prueba | Resultado | Qué comprueba |
| --- | --- | --- |
| `test_performancemonitor` | Passed | Cálculo de CPU/RAM y distinción entre valor no disponible y 0 %. |
| `test_xdgautostartmodel` | Passed | Precedencia, `Hidden`, `TryExec` y override de autostart XDG. |
| `test_settingsisolation` | Passed | Perfil del fork aislado, importación voluntaria única, orden/visibilidad de las cuatro tarjetas. |
| `test_desktopfileactions` | Passed | Portapapeles múltiple URI/GNOME y rechazo de rutas inválidas sin perder la selección. |
| `test_ipcprefixes` | Passed | Socket WiM con prefijo `gravity-classic` y override explícito. |
| `test_clockformat` | Passed | Formatos de reloj/fecha. |
| `test_menu_ipc` | Passed | Arranque del menú real en offscreen y protocolo local `show`, `hide`, `toggle`, `visible` y `quit`. |
| `test_session_labwc` | Passed | Autostart privado de labwc, XML válido, colores y conservación de temas/preferencias. |
| `test_session_wim` | Passed | Perfil WiM privado, sin copiar ni alterar labwc; rc.xml propio respetado. |
| `test_dbus_integration` | Passed | Bus privado con watcher SNI externo, host registrado, watcher propio con protocolo 1, retirada de item y conflicto de `org.freedesktop.Notifications`. |

`test_dbus_integration` se ejecuta bajo `dbus-run-session` y se omite con código 77 si
faltan los módulos Python `dbus`/`gi`; en esta ejecución no se omitió.

## Capturas de sesión

Se instaló el build en un `DESTDIR` privado y se lanzó cada compositor dentro de
`dbus-run-session`, con `HOME`, `XDG_CONFIG_HOME`, `XDG_RUNTIME_DIR` y `TMPDIR` privados.
Cada sesión produjo diez capturas (`grim`) en las resoluciones y escalas solicitadas:

- `1671x941`, escala 1
- `1366x768`, escala 1
- `1920x1080`, escalas 1, 1.5 y 2
- estado de menú abierto y menú cerrado

Evidencia incluida en el repositorio (recorte canónico 1671×941):

| Sesión | Menú abierto | Menú cerrado |
| --- | --- | --- |
| labwc | [`docs/capturas/labwc-1671x941-menu.png`](capturas/labwc-1671x941-menu.png) | [`docs/capturas/labwc-1671x941-cerrado.png`](capturas/labwc-1671x941-cerrado.png) |
| Stellar WiM | [`docs/capturas/wim-1671x941-menu.png`](capturas/wim-1671x941-menu.png) | [`docs/capturas/wim-1671x941-cerrado.png`](capturas/wim-1671x941-cerrado.png) |

Hash de esas cuatro imágenes: [`docs/capturas/SHA256SUMS`](capturas/SHA256SUMS). La serie
completa de diez imágenes por compositor, logs, mediciones y `host.txt` quedó en
`docs/capturas/sesiones/labwc/` y
`docs/capturas/sesiones/wim/`.

Comprobaciones automáticas de cada serie:

- `IsStatusNotifierHostRegistered` devolvió `(<true>,)` en labwc y Stellar WiM.
- Un segundo `gravity-classic-run` fue rechazado con
  `Gravity Classic ya está activo en este compositor.`
- Los cinco procesos esperados seguían vivos al medir: fondo, menú, notificaciones,
  widgets y panel.
- Las capturas se generaron con el compositor real en modo headless; no son una sesión de
  hardware gráfico.

### Autostart efectivo

Además del arranque manual usado para las capturas, se probó el autostart que escribe
`gravity-classic-autostart --configure-only` y que el compositor ejecuta al iniciar:

```bash
STAGE="$PWD/build/deb/gravity-classic/usr/bin"
scripts/test-autostart-session.sh --bin "$STAGE" \
    --compositor "/home/gus/Downloads/Proyect/Stellar WiM/build-labwc/labwc" --name labwc
scripts/test-autostart-session.sh --bin "$STAGE" \
    --compositor "/home/gus/Downloads/Se/Stellar WiM/build-stellar/stellar-wim" --name stellar-wim
```

Resultado en ambos casos:

- El perfil privado contiene un `autostart` ejecutable con la ruta real de
  `gravity-classic-ui`.
- El compositor headless ejecutó ese archivo y arrancó los cinco procesos: fondo, menú,
  notificaciones, widgets y panel.
- `org.gravityclassic.StatusNotifierHost` quedó registrado antes de comprobar los
  procesos.

La prueba es reproducible y no toca `~/.config`; sigue siendo una sesión headless, no un
login gráfico con hardware real.

### Memoria observada

Valores de `smaps_rollup` al final de cada sesión (RSS / PSS, en kB):

| Proceso | labwc RSS | labwc PSS | Stellar WiM RSS | Stellar WiM PSS |
| --- | ---: | ---: | ---: | ---: |
| `gravity-classic-background` | 78884 | 33255 | 78236 | 33209 |
| `gravity-classic-menu` | 110296 | 51753 | 110148 | 51674 |
| `gravity-classic-notifications` | 27688 | 4678 | 27324 | 4669 |
| `gravity-classic-widgets` | 74880 | 22661 | 73960 | 22436 |
| `gravity-classic-panel` | 67788 | 21710 | 67208 | 21653 |

### CPU observada

Media de `pidstat -u -p <pids> 1 5` durante cinco muestras, con la sesión inactiva:

| Proceso | labwc %CPU medio | Stellar WiM %CPU medio |
| --- | ---: | ---: |
| `gravity-classic-background` | 0,00 | 0,00 |
| `gravity-classic-menu` | 0,00 | 0,00 |
| `gravity-classic-notifications` | 0,00 | 0,00 |
| `gravity-classic-widgets` | 0,60 | 0,80 |
| `gravity-classic-panel` | 0,40 | 0,40 |

La cifra es una medición puntual en un equipo de 8 CPU; no es una promesa de consumo
constante ni sustituye una prueba de estrés.

## Paquete Debian

```bash
bash scripts/build-deb.sh --no-build
```

Artefacto:

```text
build/deb/gravity-classic_0.1.0_amd64.deb
sha256 c748497b6738b7fae2b4a0c426a2d4caa26dd495defaef6f129ca4d9ef918914
tamaño 6.788.172 bytes
Installed-Size 45740 KiB
```

Contenido comprobado:

- 13 ejecutables, todos `usr/bin/gravity-classic-*`; no hay `stellar-*`, `gravity`,
  `gravitymenu` ni `run-stellar.sh` en `usr/bin`.
- Dos entradas de sesión: `gravity-classic-labwc.desktop` y
  `gravity-classic-wim.desktop`, con `TryExec=labwc` y `TryExec=stellar-wim`.
- No incluye tema SDDM, árbol `build/` ni captura de referencia.
- `Depends` declara Qt 6, LayerShellQt, Wayland client, libxcb1, `procps` y
  `labwc | stellar-wim`; ya **no declara PAM** tras retirar el bloqueador propio.
- `Recommends` incluye `swaylock (>= 1.8) | gtklock (>= 4)` para el bloqueo opcional.
- El paquete no declara `Conflicts` ni `Replaces`, por lo que puede convivir con Stellar
  Gravity.

## Límites

- No se probó autenticación de bloqueo, apagado, reinicio ni suspensión reales.
- No se probó Bluetooth, hotplug, multimonitor en caliente ni interacción con hardware.
- La apertura real de un DBusMenu desde un clic y la aceptación visual humana siguen
  pendientes; las capturas solo demuestran el estado renderizado en un compositor headless.
- El `.deb` se validó por contenido y dependencias, no mediante instalación en una
  distribución limpia.
