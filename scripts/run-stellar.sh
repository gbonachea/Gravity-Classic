#!/usr/bin/env bash
# Launch the complete Gravity Classic session (background + menu + widgets + panel).
set -euo pipefail

SCRIPT_DIR="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)"
PANEL_BIN="gravity-classic-panel"

# Resolve the binaries: next to the script (installed) or inside the build tree.
if [[ -x "${SCRIPT_DIR}/${PANEL_BIN}" ]]; then
    BIN_DIR="${SCRIPT_DIR}"
elif [[ -x "${SCRIPT_DIR}/../build/${PANEL_BIN}" ]]; then
    BIN_DIR="$(cd -- "${SCRIPT_DIR}/../build" && pwd)"
elif command -v "${PANEL_BIN}" >/dev/null 2>&1; then
    BIN_DIR="$(dirname -- "$(command -v "${PANEL_BIN}")")"
else
    echo "gravity-classic-run: no encuentro ${PANEL_BIN}. Compila el proyecto primero." >&2
    exit 1
fi

if [[ -z "${WAYLAND_DISPLAY:-}" || ! -d "${XDG_RUNTIME_DIR:-}" ]]; then
    echo "gravity-classic-run: se necesita una sesión Wayland." >&2
    exit 1
fi
lock_dir="${GRAVITY_CLASSIC_LOCK_DIR:-$XDG_RUNTIME_DIR}"
if [[ ! -d "$lock_dir" ]]; then
    echo "gravity-classic-run: directorio de bloqueo no disponible: $lock_dir" >&2
    exit 1
fi
exec 9>"${lock_dir}/gravity-classic-${WAYLAND_DISPLAY##*/}.lock"
flock -n 9 || { echo "Gravity Classic ya está activo en este compositor." >&2; exit 1; }

pids=()

cleanup() {
    trap - EXIT INT TERM
    for pid in "${pids[@]}"; do
        kill "${pid}" 2>/dev/null || true
    done
    wait 2>/dev/null || true
}
trap cleanup EXIT
trap 'exit 0' INT TERM

# El menú arranca oculto y escucha en su socket local. El panel lo muestra al
# pulsar "Inicio" (y puede lanzarlo si no está vivo).
"${BIN_DIR}/gravity-classic-background" 9>&- &
pids+=("$!")

"${BIN_DIR}/gravity-classic-menu" --daemon 9>&- &
pids+=("$!")

# El demonio de notificaciones publica org.freedesktop.Notifications solo si
# está libre y org.gravityclassic.Notifications para panel y widgets. El guard
# evita duplicados cuando este script se llama desde la sesión labwc.
if [[ -x "${BIN_DIR}/gravity-classic-notifications" ]]; then
    "${BIN_DIR}/gravity-classic-notifications" 9>&- &
    pids+=("$!")
fi

"${BIN_DIR}/gravity-classic-widgets" 9>&- &
pids+=("$!")

"${BIN_DIR}/${PANEL_BIN}" 9>&- &
PANEL_PID=$!
pids+=("$PANEL_PID")

# Keep running while the panel lives; closing the panel ends the session.
wait "$PANEL_PID"
