#!/usr/bin/env bash
# ==============================================================================
# Gravity — inicio automático y configuración de labwc
#
# Genera ~/.config/labwc/rc.xml y ~/.config/labwc/themerc-override con:
#   - ventanas flotantes (labwc es stacking por defecto),
#   - la decoración por defecto de labwc (sin radios ni paddings forzados),
#   - solo los colores de la barra de títulos adaptados al tema de Stellar.
# labwc NO tiene blur ni animaciones; las tarjetas usan colores opacos.
#
# Uso: gravity-classic-autostart [--configure-only|--no-ui] [-h]
# ==============================================================================
set -euo pipefail

SCRIPT_PATH="$(readlink -f -- "${BASH_SOURCE[0]}")"
CONFIG_HOME="${XDG_CONFIG_HOME:-$HOME/.config}"
case "${GRAVITY_CLASSIC_COMPOSITOR:-labwc}" in
    labwc|stellar-wim) COMPOSITOR="${GRAVITY_CLASSIC_COMPOSITOR:-labwc}" ;;
    *) echo "Compositor no admitido: ${GRAVITY_CLASSIC_COMPOSITOR}" >&2; exit 2 ;;
esac
LABWC_DIR="${CONFIG_HOME}/gravity-classic/${COMPOSITOR}"
RC_XML="${LABWC_DIR}/rc.xml"
THEMERC_OVERRIDE="${LABWC_DIR}/themerc-override"
AUTOSTART="${LABWC_DIR}/autostart"
MARKER="<!-- GRAVITY_LABWC -->"
THEME_MARKER="# GRAVITY_LABWC_COLORS"

CONFIGURE_ONLY=0

usage()
{
    cat <<'EOF'
Uso: gravity-classic-autostart [opciones]

Opciones:
  --configure-only, --no-ui   Solo escribe la configuración; no lanza la UI.
  -h, --help                  Muestra esta ayuda.

Variables de entorno:
  GRAVITY_CLASSIC_START_AUDIO=0       No intenta arrancar PipeWire/WirePlumber.
  GRAVITY_CLASSIC_START_NM_APPLET=1   Lanza nm-applet.
EOF
}

while (($# > 0)); do
    case "$1" in
        --configure-only|--no-ui) CONFIGURE_ONLY=1 ;;
        -h|--help) usage; exit 0 ;;
        *)
            echo "gravity-classic-autostart: opción desconocida: $1" >&2
            usage >&2
            exit 2
            ;;
    esac
    shift
done

run_detached()
{
    if command -v setsid >/dev/null 2>&1; then
        setsid "$@" >/dev/null 2>&1 &
    else
        nohup "$@" >/dev/null 2>&1 &
    fi
}

start_if_missing()
{
    local process="$1"
    shift
    command -v "$1" >/dev/null 2>&1 || return 0
    pgrep -x "$process" >/dev/null 2>&1 && return 0
    run_detached "$@"
}

# ---------------------------------------------------------------------------
# 1. Configuración de labwc
# ---------------------------------------------------------------------------

mkdir -p "$LABWC_DIR"

# Esta plantilla reproduce exactamente el archivo que Gravity generaba para
# labwc. Permite distinguir el valor cero predeterminado de un rc.xml editado.
write_default_rc()
{
    local target_compositor="$1"
    cat <<EOF
<?xml version="1.0"?>
$MARKER
<labwc_config>

  <!-- Sin <name>: se usa el tema interno por defecto de labwc. La decoración
       (layout de botones, título, maximizado) también queda por defecto; solo
EOF
    if [[ "$target_compositor" == "labwc" ]]; then
        echo '       se desactivan las esquinas redondeadas y se ajusta la tipografía. -->'
    else
        echo '       se ajusta la tipografía y se respetan los efectos de Stellar WiM. -->'
    fi
    cat <<'EOF'
  <theme>
EOF
    if [[ "$target_compositor" == "labwc" ]]; then
        echo '    <cornerRadius>0</cornerRadius>'
    fi
    cat <<'EOF'
    <font name="Segoe UI" size="10" />
  </theme>

  <desktops number="4"/>
  <keyboard>
    <default />
    <keybind key="A-F4">
      <action name="Close" />
    </keybind>
  </keyboard>

  <mouse>
    <default />
  </mouse>

</labwc_config>
EOF
}

# Un rc.xml propio siempre se conserva. Si solo existe el de labwc, se copia
# salvo que coincida exactamente con la plantilla original de Gravity: en ese
# caso WiM recibe una plantilla propia que no fuerza esquinas cuadradas ni
# desactiva efectos. Un archivo modificado se copia intacto por precaución.
if [[ ! -f "$RC_XML" ]] || cmp -s "$RC_XML" <(write_default_rc "$COMPOSITOR" | sed '/  <desktops number="4"\/>/d'); then
    write_default_rc "$COMPOSITOR" > "$RC_XML"
fi

# themerc-override se aplica DESPUÉS del tema seleccionado (el interno por
# defecto), así que aquí solo hay colores: nada de paddings, tamaños de botón,
# sombras ni radios. La geometría la decide labwc.
if [[ ! -f "$THEMERC_OVERRIDE" ]]; then
cat > "$THEMERC_OVERRIDE" <<'EOF'
# GRAVITY_LABWC_COLORS
# Solo colores; no cambiar aquí geometría, tamaños ni sombras.
window.active.title.bg: Solid
window.inactive.title.bg: Solid
window.active.title.bg.color: #174b8f
window.inactive.title.bg.color: #0d2a5e

window.active.label.text.color: #ffffff
window.inactive.label.text.color: #c6dcf7

window.active.button.unpressed.image.color: #ffffff
window.inactive.button.unpressed.image.color: #c6dcf7

window.active.border.color: #174b8f
window.inactive.border.color: #0d2a5e
EOF
fi

# Entorno de labwc: cursor Breeze por defecto.
if [[ ! -f "${LABWC_DIR}/environment" ]]; then
cat > "${LABWC_DIR}/environment" <<'EOF'
XCURSOR_THEME=breeze_cursors
XCURSOR_SIZE=24
EOF
fi

# Autostart persistente de labwc: lanza gravity-classic-ui en cada inicio.
GC_UI_PATH=""
if [[ -x "${SCRIPT_PATH%/*}/gravity-classic-ui" ]]; then
    GC_UI_PATH="${SCRIPT_PATH%/*}/gravity-classic-ui"
elif command -v gravity-classic-ui >/dev/null 2>&1; then
    GC_UI_PATH="$(command -v gravity-classic-ui)"
fi

if [[ ! -f "$AUTOSTART" ]]; then
    printf '#!/bin/sh\n' > "$AUTOSTART"
fi
if ! grep -Fq "gravity-classic-ui" "$AUTOSTART"; then
    {
        echo
        echo "# Gravity autostart (gestionado)"
        if [[ -n "$GC_UI_PATH" ]]; then
            printf '%q &\n' "$GC_UI_PATH"
        else
            echo 'gravity-classic-ui &'
        fi
    } >> "$AUTOSTART"
fi
chmod +x "$AUTOSTART"

# ---------------------------------------------------------------------------
# 2. Servicios
# ---------------------------------------------------------------------------

if [[ "$CONFIGURE_ONLY" -eq 0 ]]; then
    if [[ "${GRAVITY_CLASSIC_START_AUDIO:-1}" == "1" ]]; then
        start_if_missing pipewire pipewire
        start_if_missing wireplumber wireplumber
    fi
    if [[ "${GRAVITY_CLASSIC_START_NM_APPLET:-0}" == "1" ]]; then
        start_if_missing nm-applet nm-applet --indicator
    fi
fi

# ---------------------------------------------------------------------------
# 3. Lanzar la UI
# ---------------------------------------------------------------------------

launch_ui()
{
    if pgrep -x gravity-classic-panel >/dev/null 2>&1; then
        return 0
    fi

    local dir
    dir="$(dirname -- "$SCRIPT_PATH")"

    if [[ -x "${dir}/gravity-classic-ui" ]]; then
        run_detached "${dir}/gravity-classic-ui"
    elif command -v gravity-classic-ui >/dev/null 2>&1; then
        run_detached gravity-classic-ui
    elif [[ -x "${dir}/gravity-classic-run" ]]; then
        run_detached "${dir}/gravity-classic-run"
    elif command -v gravity-classic-run >/dev/null 2>&1; then
        run_detached gravity-classic-run
    elif command -v gravity-classic-panel >/dev/null 2>&1; then
        local bindir
        bindir="$(dirname -- "$(command -v gravity-classic-panel)")"
        run_detached "${bindir}/gravity-classic-background"
        if ! pgrep -x gravity-classic-notifications >/dev/null 2>&1; then
            run_detached "${bindir}/gravity-classic-notifications"
        fi
        run_detached "${bindir}/gravity-classic-menu" --daemon
        run_detached "${bindir}/gravity-classic-widgets"
        run_detached "${bindir}/gravity-classic-panel"
    else
        echo "gravity-classic-autostart: no encuentro gravity-classic-ui ni los binarios de Stellar." >&2
        return 1
    fi
}

if [[ "$CONFIGURE_ONLY" -eq 0 ]]; then
    launch_ui
fi

exit 0
