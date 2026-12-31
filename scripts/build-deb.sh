#!/usr/bin/env bash
# ==============================================================================
# Gravity Classic — generador de paquete .deb
#
# Uso:
#   scripts/build-deb.sh [--no-build] [--skip-sddm] [--wm labwc|stellar-wim]
#
# --no-build     Reutiliza el árbol build/ existente (sin configurar ni compilar).
# --skip-sddm    Se acepta por compatibilidad; este fork no empaqueta tema SDDM.
# --wm           Se acepta por compatibilidad; el paquete incluye ambas sesiones
#                y requiere labwc o Stellar WiM en tiempo de ejecución.
#
# Genera (sobrescribiendo la versión actual):
#   build/deb/gravity-classic_<version>_<arch>.deb
#
# Los archivos de la aplicación se instalan únicamente mediante
# `cmake --install ... DESTDIR`. Solo se generan aquí los metadatos de Debian
# (control, postinst) y las entradas de sesión Wayland, que no pertenecen a CMake.
# ==============================================================================
set -euo pipefail

ROOT="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.." && pwd)"
BUILD="${GRAVITY_CLASSIC_BUILD_DIR:-${ROOT}/build}"
OUT="${BUILD}/deb"
VERSION="0.1.0"
ARCH="$(dpkg --print-architecture)"
PKGNAME="gravity-classic"
NO_BUILD=0
SKIP_SDDM=0
WM="labwc"

while (($# > 0)); do
    case "$1" in
        --no-build) NO_BUILD=1 ;;
        --skip-sddm) SKIP_SDDM=1 ;;
        --wm)
            shift
            WM="${1:-}"
            ;;
        -h|--help) sed -n '2,21p' "$0"; exit 0 ;;
        *) echo "Opción desconocida: $1" >&2; exit 2 ;;
    esac
    shift
done

case "$WM" in
    labwc|stellar-wim)
        # Ambas opciones generan el mismo paquete; TryExec oculta la sesión
        # cuyo compositor no esté instalado.
        WMDEP="labwc | stellar-wim"
        WMLABEL="labwc o Stellar WiM"
        ;;
    *)
        echo "Compositor no admitido: $WM (usa labwc o stellar-wim)." >&2
        exit 2
        ;;
esac

if [[ "$SKIP_SDDM" -eq 1 ]]; then
    echo "==> --skip-sddm: Gravity Classic no genera tema SDDM (opción ignorada)."
fi

# El paquete coexiste con Stellar Gravity; no declara Conflicts/Replaces.
STAGE="${BUILD}/deb/${PKGNAME}"

for tool in cmake dpkg-deb; do
    command -v "$tool" >/dev/null 2>&1 || { echo "Falta $tool" >&2; exit 1; }
done

if [[ "$NO_BUILD" -eq 0 ]]; then
    echo "==> Configurando y compilando…"
    cmake -S "$ROOT" -B "$BUILD" -DCMAKE_BUILD_TYPE=Release
    cmake --build "$BUILD" -j"$(nproc)"
fi

echo "==> Instalando en el árbol de empaquetado (${WMLABEL})…"
rm -rf "$STAGE"
mkdir -p "$STAGE/DEBIAN"
DESTDIR="$STAGE" cmake --install "$BUILD" --prefix /usr

# Entradas de sesión: son metadatos del paquete, no archivos del proyecto.
mkdir -p "$STAGE/usr/share/wayland-sessions"
cat > "$STAGE/usr/share/wayland-sessions/gravity-classic-labwc.desktop" <<'EOF'
[Desktop Entry]
Type=Application
Name=Gravity Classic (labwc)
Name[es]=Gravity Classic (labwc)
Comment=Sesión Gravity Classic con labwc
TryExec=labwc
Exec=/usr/bin/gravity-classic-session-labwc
DesktopNames=Gravity-Classic
X-GDM-Session-Type=wayland
EOF
cat > "$STAGE/usr/share/wayland-sessions/gravity-classic-wim.desktop" <<'EOF'
[Desktop Entry]
Type=Application
Name=Gravity Classic (Stellar WiM)
Name[es]=Gravity Classic (Stellar WiM)
Comment=Sesión Gravity Classic con Stellar WiM
TryExec=stellar-wim
Exec=/usr/bin/gravity-classic-session-wim
DesktopNames=Gravity-Classic
X-GDM-Session-Type=wayland
EOF

cat > "$STAGE/DEBIAN/postinst" <<'EOF'
#!/bin/sh
set -e
if command -v update-desktop-database >/dev/null 2>&1; then
    update-desktop-database /usr/share/applications >/dev/null 2>&1 || true
fi
if command -v gtk-update-icon-cache >/dev/null 2>&1; then
    gtk-update-icon-cache -q -f -t /usr/share/icons/hicolor >/dev/null 2>&1 || true
fi
exit 0
EOF
chmod 0755 "$STAGE/DEBIAN/postinst"

# Reducción y permisos de los binarios instalados por CMake.
shopt -s nullglob
bins=("$STAGE"/usr/bin/gravity-classic-*)
if ((${#bins[@]} == 0)); then
    echo "ERROR: cmake --install no instaló ejecutables gravity-classic-*." >&2
    exit 1
fi
if command -v strip >/dev/null 2>&1; then
    for bin in "${bins[@]}"; do
        [[ -f "$bin" && ! -L "$bin" ]] || continue
        strip --strip-unneeded "$bin" 2>/dev/null || true
    done
fi
chmod 0755 "${bins[@]}"

expected_bins=(
    gravity-classic-background
    gravity-classic-panel
    gravity-classic-menu
    gravity-classic-settings
    gravity-classic-wim-settings
    gravity-classic-widgets
    gravity-classic-lock
    gravity-classic-notifications
    gravity-classic-run
    gravity-classic-ui
    gravity-classic-session-labwc
    gravity-classic-session-wim
    gravity-classic-autostart
)
for name in "${expected_bins[@]}"; do
    if [[ ! -e "$STAGE/usr/bin/$name" ]]; then
        echo "ERROR: falta el ejecutable instalado $name" >&2
        exit 1
    fi
done

# Ningún binario instalado debe conservar el prefijo del escritorio original.
for bin in "$STAGE"/usr/bin/*; do
    case "$(basename -- "$bin")" in
        gravity-classic-*) ;;
        *)
            echo "ERROR: binario inesperado en el paquete: ${bin#"$STAGE"}" >&2
            exit 1
            ;;
    esac
done
shopt -u nullglob

find "$STAGE" -type d -exec chmod 0755 {} +
chmod 0644 "$STAGE"/usr/share/applications/*.desktop \
    "$STAGE"/usr/share/wayland-sessions/*.desktop 2>/dev/null || true

# Dependencias de ejecución reales declaradas en CMakeLists.txt. Los nombres
# con sufijo t64 cubren Debian trixie; verificar en la distribución de destino.
# `stellar-wim` es un paquete/compositor externo (alternativa a labwc).
SIZE="$(du -sk "$STAGE" | cut -f1)"
cat > "$STAGE/DEBIAN/control" <<EOF
Package: $PKGNAME
Version: $VERSION
Section: x11
Priority: optional
Architecture: $ARCH
Maintainer: Gravity Classic <gravity-classic@localhost>
Depends: libqt6core6 | libqt6core6t64,
 libqt6gui6 | libqt6gui6t64,
 libqt6widgets6 | libqt6widgets6t64,
 libqt6network6 | libqt6network6t64,
 libqt6dbus6 | libqt6dbus6t64,
 libqt6svg6 | libqt6svg6t64,
 libqt6concurrent6 | libqt6concurrent6t64,
 libqt6xml6 | libqt6xml6t64,
 liblayershellqtinterface6 | liblayershellqtinterface6t64,
 libwayland-client0,
 libxcb1 | libxcb1t64,
 procps,
 breeze-cursor-theme,
 ${WMDEP}
Recommends: xdg-utils, network-manager, pipewire-audio-client-libraries | pulseaudio-utils, bluez, swaylock (>= 1.8) | gtklock (>= 4)
Suggests: wireplumber, nm-applet, labwc, stellar-wim
Installed-Size: ${SIZE}
Description: Wayland desktop shell based on Qt 6 Widgets
 Gravity Classic es un shell de escritorio Wayland multiproceso con estetica
 clasica y glassmorphism. Incluye fondo, panel, menu, widgets, notificaciones,
 bloqueo, centro de configuracion y sesiones para labwc y Stellar WiM.
 Los recursos visuales son recreaciones aproximadas, no extracciones de una
 captura; no se promete coincidencia pixel a pixel.
EOF

echo "==> Generando .deb…"
mkdir -p "$OUT"
DEB="${OUT}/${PKGNAME}_${VERSION}_${ARCH}.deb"
rm -f "$DEB"
dpkg-deb --build --root-owner-group "$STAGE" "$DEB" >/dev/null

# Comprobaciones del contenido publicado.
if dpkg-deb --contents "$DEB" | awk '{print $6}' \
    | grep -Eq '^usr/bin/(stellar-|gravity$|gravitymenu$|run-stellar\.sh$)'; then
    echo "ERROR: el paquete contiene ejecutables con nombres anteriores al fork." >&2
    exit 1
fi
if dpkg-deb --contents "$DEB" | grep -q 'usr/share/sddm/themes'; then
    echo "ERROR: el paquete no debe incluir un tema SDDM." >&2
    exit 1
fi

echo
echo "Paquete generado: $DEB"
dpkg-deb --info "$DEB" | sed -n '1,40p'
echo
echo "Sesiones incluidas:"
dpkg-deb --contents "$DEB" | grep 'usr/share/wayland-sessions' || true
