# Matriz de requisitos — Gravity Classic

Estado de la entrega actual. La columna **prueba** solo cita evidencia ejecutada o
inspeccionable en este árbol; «implementado» no significa aceptación visual ni prueba con
hardware real. La compilación limpia, CTest, capturas y paquete se detallan en
[`evidencia.md`](evidencia.md).

| requisito | archivo | implementación | prueba | estado |
| --- | --- | --- | --- | --- |
| Fork aislado de Stellar Gravity | `CMakeLists.txt`, `src/common/classicconfig.h` | Perfil `GravityClassic/GravityClassic-v1`, binarios y recursos con prefijo propio; no se instalan alias del original | `test_settingsisolation` | verificado |
| Importación voluntaria del perfil original | `src/common/classicconfig.h` | Copia única a `GravityClassic` solo con `GRAVITY_CLASSIC_IMPORT_ORIGINAL=1` y destino vacío; nunca abre `Stellar/Gravity` para escritura | `test_settingsisolation` | verificado |
| Sin escrituras globales al guardar apariencia | `src/common/settingscontroller.cpp`, `src/Stellar-Settings/stellar-settings-main.cpp` | La ruta de guardado (`StellarSettings::setApplyFunction`) solo escribe el perfil, iconos del proceso y QSS; no llama a `gsettings`, `ReloadSettings` ni reinicia por nombre. `applyAll()`/`setFont()` son API heredada sin uso en esa ruta | `test_settingsisolation`; inspección de código | verificado el aislamiento de la ruta de guardado; quedan métodos heredados sin uso |
| Arquitectura multiproceso | `scripts/run-stellar.sh`, `CMakeLists.txt` | `gravity-classic-run` arranca fondo, menú, notificaciones, widgets y panel; cierre del panel termina el conjunto | Capturas de sesión: cinco procesos vivos y `gravity-classic-run` duplicado rechazado | verificado en sesión headless |
| Bloqueo de instancia por compositor | `scripts/run-stellar.sh`, `scripts/stellar-session-labwc` | `flock` sobre `gravity-classic-<display>.lock`; descriptor cerrado en los hijos | `duplicate.log` de ambas capturas de sesión | verificado en sesión headless |
| Configuración privada de labwc | `autostart-labwc.sh`, `scripts/stellar-session-labwc` | `$XDG_CONFIG_HOME/gravity-classic/labwc/` y compositor lanzado con `-C`; no copia ni modifica `~/.config/labwc` | `test_session_labwc` | verificado |
| Configuración privada de Stellar WiM | `autostart-labwc.sh`, `scripts/stellar-session-wim` | `$XDG_CONFIG_HOME/gravity-classic/stellar-wim/`; no copia configuración de labwc ni borra temas | `test_session_wim` | verificado |
| Autostart del compositor | `autostart-labwc.sh`, `scripts/test-autostart-session.sh` | Escribe un `autostart` privado con `gravity-classic-ui`; el compositor lo ejecuta y arranca los cinco procesos | `test_session_labwc`/`test_session_wim` (configuración); `test-autostart-session.sh` en labwc y WiM headless | verificado en compositores headless; login y hardware pendientes |
| Socket del menú | `src/common/menuipc.cpp`, `src/gravitymenu/src/main.cpp` | `gravity-classic-menu-<uid>` con `QLocalServer`/`QLocalSocket`; comandos `toggle`, `show`, `hide`, `reload`, `visible`, `quit` | `test_menu_ipc` arranca el menú real en offscreen y prueba `show`/`hide`/`toggle`/`visible`/`quit` | verificado en offscreen; clic real desde el panel no cubierto |
| Socket IPC de Stellar WiM | `src/common/stellaripcclient.cpp`, `scripts/stellar-session-labwc` | `$XDG_RUNTIME_DIR/gravity-classic-wim-<display>.sock`; acepta `STELLAR_WIM_IPC_SOCKET` sin inventar comandos | `test_ipcprefixes` | verificado para resolución y override; activación real pendiente |
| Notificaciones propias | `src/common/notificationserver.cpp`, `src/common/notificationclient.cpp` | `org.gravityclassic.Notifications`; `org.freedesktop.Notifications` solo con `DontQueueService` si está libre | `test_dbus_integration` | verificado con nombre estándar ocupado |
| SNI y watcher externo | `src/panel/panelwindow.cpp` | Host `org.gravityclassic.StatusNotifierHost`; usa watcher ajeno si existe, crea el estándar si no, anuncia protocolo 1 y retira items desaparecidos | `test_dbus_integration` | verificado en bus privado |
| DBusMenu de la bandeja | `src/panel/panelwindow.cpp` | `showDbusMenu()` consulta `GetLayout` y envía `Event` con `clicked`; sin menú real delega en `ContextMenu` del item | Sin prueba de clic real; integración D-Bus no cubre el menú | implementado; pendiente de validación con escritorio real |
| Escritorio con siete accesos y Papelera | `src/background/desktopwindow.cpp`, `src/common/desktopiconmodel.cpp` | Accesos XDG superiores y Papelera al pie; rutas reales, sin iconos de demostración | Capturas `docs/capturas/*`; inspección visual pendiente de aceptación | implementado; aceptación visual pendiente |
| Selección múltiple y atajos | `src/background/desktopwindow.cpp` | Ctrl/Shift, rectángulo, Ctrl+A, Return, F2, F5, Alt+Return, Copiar/Cortar/Pegar y Suprimir | Inspección de código; prueba de interacción de ratón pendiente | implementado; sin prueba automatizada de entrada |
| Cuadrícula persistente y orden | `src/background/desktopwindow.cpp` | Posiciones en `desktop/gridPositions`, arrastre a celdas vacías, orden por nombre/tipo/tamaño/fecha | Inspección de código | implementado; sin prueba de arrastre real |
| Operaciones de archivos seguras | `src/common/desktopfileactions.cpp` | Copiar/cortar/pegar múltiple, portapapeles URI y GNOME, renombrar, papelera XDG y borrado permanente con confirmación; trabajo asíncrono | `test_desktopfileactions` | verificado para portapapeles y rutas inválidas; papelera real pendiente |
| Menú Inicio con categorías y favoritos | `src/gravitymenu/src/appmodel.cpp`, `src/gravitymenu/src/menuwindow.cpp` | Categorías FreeDesktop, favoritos persistidos, búsqueda por nombre/comentario/keywords; recarga de favoritos al abrir | Inspección de código; capturas | implementado; prueba de clic real pendiente |
| Ejecutar sin shell implícito | `src/gravitymenu/src/systemintegration.cpp` | Tokeniza y valida el comando, resuelve ejecutable y evita `sh -c` implícito | `test_desktopfileactions` no cubre este flujo; inspección de código | implementado; falta prueba dedicada |
| Acciones de energía por capacidad | `src/gravitymenu/src/powermanager.cpp`, `src/common/systemactions.cpp` | Consulta `CanPowerOff/CanReboot/CanSuspend` de logind; no deduce capacidades de la mera existencia de `systemctl` | Inspección de código | implementado; hardware y suspensión real no probados |
| Bloqueo de sesión | `src/common/sessionlocker.cpp`, `src/lock/main.cpp` | Solo si el compositor anuncia `ext-session-lock` y existe `swaylock >= 1.8` o `gtklock >= 4`; se retiró PAM/overlay propio | Inspección de código y `test_session_*` | implementado; autenticación real no verificada; no se anuncia bloqueo seguro |
| Cuatro escritorios reales | `src/common/workspacemodel.cpp` | `ext-workspace-v1`: nombres, estado, capacidades y activación solo si el protocolo lo permite; sin inventar IPC de WiM | Inspección de código; capturas headless | verificados cuatro escritorios y activación 1→2→3→4→1 en ambos compositores headless |
| Tareas de ventanas | `src/common/toplevelmodel.cpp`, `protocols/` | `wlr-foreign-toplevel-management`: activar, minimizar, maximizar y cerrar; el panel muestra títulos reales | Inspección de código; capturas | implementado; sin prueba de ventanas reales |
| Widgets de reloj, rendimiento, accesos y foto | `src/widgets/widgetswindow.cpp`, `src/common/performancemonitor.cpp` | Cuatro tarjetas; CPU/RAM/disco reales, marco de paisaje, controles Wi-Fi/Bluetooth/Pantalla/No molestar y accesos `.desktop` personalizados | `test_performancemonitor`; capturas | verificado para métricas; aceptación visual pendiente |
| Foto y montaje configurables | `src/widgets/widgetswindow.cpp`, `src/widgets/main.cpp` | `widgets/photoPath` y `widgets/performanceMount`; detección de cambios sin reiniciar | Inspección de código | implementado; selección interactiva pendiente |
| Ajustes de tarjetas | `src/Stellar-Settings/`, `src/common/settingscontroller.cpp` | Lista con casillas, orden, foto, montaje y accesos; los defaults incluyen las cuatro tarjetas | `test_settingsisolation` (orden y visibilidad) | verificado para modelo; UI real pendiente |
| Autostart XDG efectivo | `src/common/xdgautostartmodel.cpp` | Precedencia usuario/sistema, `Hidden`, `TryExec` y override; cambios solo en configuración del usuario | `test_xdgautostartmodel` | verificado en modelo; sesión real pendiente |
| Tema glass y tokens | `src/ui/stellarui.cpp`, `src/gravitymenu/src/menuwindow.cpp` | Tokens `ClassicGlass`, QPainter/QSS/QPalette, subpaneles oscuros y relectura de `appearance/opaque` | Capturas headless; inspección de código | implementado; aceptación visual humana pendiente |
| Fondo, pluma y marco aproximados | `Apariencia/classicpapel/Classic.png`, `Gravity-Classic.png`, `src/resources/photo-frame.svg` | Recursos QRC propios; no se presentan como extracciones de la captura | `docs/capturas/*`, `docs/procedencia-recursos.md` | recursos declarados; igualdad píxel a píxel bloqueada |
| Recarga en caliente de panel, menú y widgets | `src/panel/panelmode.cpp`, `src/widgets/main.cpp`, `src/gravitymenu/src/menuwindow.cpp` | Panel relee anclados/opacidad; widgets detectan configuración; menú recarga favoritos al abrir | Inspección de código; `test_settingsisolation` | implementado; prueba visual de cada recarga pendiente |
| Bloqueo de notificaciones y conflictos | `src/common/notificationserver.cpp`, `src/common/notificationclient.cpp` | Nombre estándar solo si está libre; el segundo demonio propio termina sin apropiarse del primero | `test_dbus_integration` | verificado |
| Empaquetado Debian aislado | `scripts/build-deb.sh`, `CMakeLists.txt` | `DESTDIR cmake --install`, metadatos Debian, dos sesiones Wayland y sin `Conflicts`/`Replaces` | `.deb` generado y `dpkg-deb` inspeccionado; ver `docs/evidencia.md` | verificado el contenido; instalación en distribución limpia pendiente |

## Límites de esta matriz

- Las pruebas de sesión y autostart son **headless** (`WLR_BACKENDS=headless`,
  `WLR_RENDERER=pixman`) y usan un compositor local. No sustituyen un login gráfico real,
  hotplug, multimonitor ni autenticación de bloqueo.
- Las capturas demuestran que las ventanas se crean, el menú se abre/cierra y el panel
  responde a IPC; la aceptación estética y de legibilidad sigue abierta.
- No se probaron apagado, reinicio ni suspensión reales, ni Bluetooth físico. Esas filas
  quedan como implementadas o pendientes, no como verificadas.
- El paquete no se instaló en una distribución limpia; se validó su contenido y sus
  dependencias declaradas.
