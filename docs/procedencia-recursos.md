# Procedencia de recursos — Gravity Classic

Este archivo documenta el origen declarado de los recursos visuales incluidos en el
repositorio. **No es una licencia ni una autorización de redistribución**: no se encontró
un archivo `LICENSE`/`COPYING` en la raíz del repo, por lo que las condiciones legales
deben confirmarse con el propietario del fork antes de publicar paquetes.

## Entrada de referencia (no se redistribuye como recurso de aplicación)

| Archivo | Uso | Procedencia |
| --- | --- | --- |
| `Ícono de pluma azul brillante en escritorio LXDE.png` | Imagen de referencia visual indicada en `Prompt_Gravity_Desktop_Classic.txt`. | Captura de entrada. No se extrajeron capas, pluma ni fondo independientes de ella. |
| `Prompt_Gravity_Desktop_Classic.txt` | Especificación de la fase de diseño. | Documento de requisitos del fork, no un recurso gráfico. |

La referencia es una imagen compuesta: de ella **no** se pudo obtener el archivo original
de la pluma, el patrón del fondo ni el paisaje del marco fotográfico como recursos
separados. Por tanto no se afirma reproducción exacta ni coincidencia píxel a píxel.

## Recursos originales/approxados del fork

| Archivo | Alias QRC / instalación | Origen declarado | Estado |
| --- | --- | --- | --- |
| `Gravity-Classic.png` | `:/gravity-classic/feather.png` | Pluma creada para el fork. | **Original aproximado**: inspirada en la referencia, no extraída de la captura. Se usa como pluma real del fondo y del botón Inicio, no como ventana central. |
| `Apariencia/classicpapel/Classic.png` | `:/gravity-classic/wallpaper-classic.png` | Fondo creado para el fork, servido como recurso embebido. | **Aproximado**: ondas azules derivadas de la descripción de referencia; no es el fondo original de la imagen. |
| `src/resources/classic-lake.png` | `:/gravity-classic/classic-lake.png` | Interior del paisaje de la referencia suministrada (249 × 140 px), sin marco ni controles. | Imagen predeterminada sustituible por el usuario; no es la foto original a máxima resolución. |
| `src/resources/photo-frame.svg` | `:/gravity-classic/photo-frame.svg` | Paisaje vectorial creado para el fork. | **Aproximado**: lago/montañas de referencia, no una extracción de la captura. |
| `Apariencia/Gravity-Classic/**` | `/usr/share/icons/Gravity-Classic` | Tema de iconos FreeDesktop del fork. Ver `Apariencia/Gravity-Classic/README.txt`. | **Recreaciones originales** inspiradas en la referencia. Algunos nombres (`firefox`, `vlc`, `qterminal`, `stellar-gravity`, `gravity-launcher`, etc.) son alias genéricos, no logotipos oficiales ni ejecutables. |
| `src/gravitymenu/resources/icons/*.svg` | Recursos QRC del menú | Iconos propios del menú Gravity Classic. | Originales/recreaciones del fork; no se ha verificado correspondencia exacta con la captura. |
| `src/Stellar-Settings/icons/**` | `/usr/share/gravity-classic/icons` | Iconos del centro de configuración heredados del proyecto base. | Conservados; su licencia de origen requiere verificación. |

## Elementos que no se pudieron extraer de la captura

- La pluma exacta mostrada en el escritorio de referencia.
- El patrón de fondo (ondas azules/cian/violeta) como imagen independiente.
- El paisaje del marco fotográfico como archivo original.
- Fuente tipográfica, ponderaciones y rasterizado exactos de la imagen de referencia.

Los archivos aproximados anteriores sustituyen esos elementos de forma declarada. El
usuario puede reemplazarlos sin cambiar código usando los alias QRC y las rutas del tema
indicadas, o las variables de entorno heredadas documentadas en `README.md`.

## Empaquetado

`CMakeLists.txt` instala el tema de iconos y los recursos bajo `/usr/share/gravity-classic`.
El generador `.deb` no copia recursos manualmente: usa `cmake --install` con `DESTDIR`
y solo añade metadatos Debian y entradas de sesión. No se incluye el tema SDDM ni la
captura de referencia en el paquete.
