#!/usr/bin/env bash
# Vista previa Wayland anidada, sin instalar ni utilizar el perfil del usuario.
set -euo pipefail

root="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.." && pwd)"
build="$root/build"
size=1280x720
compositor="${GRAVITY_CLASSIC_PREVIEW_COMPOSITOR:-stellar-wim}"

usage() {
    echo "Uso: $0 [ANCHOxALTO] [--compositor RUTA]"
    echo "Ejemplo: $0 1648x928 --compositor /ruta/a/stellar-wim"
}
while (($#)); do
    case "$1" in
        -h|--help) usage; exit 0 ;;
        --compositor)
            (($# >= 2)) || { usage >&2; exit 2; }
            compositor=$2; shift 2 ;;
        *x*)
            [[ $1 =~ ^[1-9][0-9]*x[1-9][0-9]*$ ]] || { usage >&2; exit 2; }
            size=$1; shift ;;
        *) usage >&2; exit 2 ;;
    esac
done

for tool in cmake dbus-run-session setsid flock; do
    command -v "$tool" >/dev/null || { echo "Falta: $tool" >&2; exit 1; }
done
if [[ -z ${XDG_RUNTIME_DIR:-} || ! -d $XDG_RUNTIME_DIR ]]; then
    echo "Se necesita XDG_RUNTIME_DIR de una sesión gráfica." >&2
    exit 1
fi
if [[ -z ${WAYLAND_DISPLAY:-} && -z ${DISPLAY:-} ]]; then
    echo "Abre la vista previa desde una sesión gráfica Wayland o X11." >&2
    exit 1
fi
if ! command -v "$compositor" >/dev/null 2>&1; then
    local_labwc="$root/../../Stellar WiM/build-labwc/labwc"
    local_wim="$root/../../Stellar WiM/stellar-wim/build-stellar/stellar-wim"
    if [[ $compositor == stellar-wim && -x $local_wim ]]; then
        compositor=$local_wim
    elif [[ $compositor == labwc && -x $local_labwc ]]; then
        compositor=$local_labwc
    else
        echo "No se encuentra el compositor: $compositor. Usa --compositor RUTA." >&2
        exit 1
    fi
fi

if [[ ! -f "$build/CMakeCache.txt" ]]; then
    cmake -S "$root" -B "$build" -DCMAKE_BUILD_TYPE=Release
fi
cmake --build "$build" --parallel "${CMAKE_BUILD_PARALLEL_LEVEL:-2}"
stage="$build/vista-previa"
mkdir -p "$stage"
DESTDIR="$stage" cmake --install "$build" --prefix /usr >/dev/null

# El runtime anfitrión es necesario para conectar el compositor anidado al
# servidor Wayland. HOME, bus de sesión y socket del menú sí son privados.
tmp="$(mktemp -d "$build/gc.XXXXXXXX")"
session_pid=
cleanup() {
    trap - EXIT INT TERM HUP
    if [[ -n $session_pid ]]; then
        kill -TERM -- "-$session_pid" 2>/dev/null || true
        wait "$session_pid" 2>/dev/null || true
    fi
    rm -rf -- "$tmp"
}
trap cleanup EXIT
trap 'exit 130' INT TERM HUP
mkdir -p "$tmp"/{home,config,data,cache,state,tmp,compositor,locks}
cat > "$tmp/compositor/rc.xml" <<'EOF'
<?xml version="1.0"?>
<labwc_config><desktops number="4"/></labwc_config>
EOF
# Un autostart vacío evita ejecutar el de la sesión anfitriona.
printf '#!/bin/sh\n' > "$tmp/compositor/autostart"
chmod +x "$tmp/compositor/autostart"
cat > "$tmp/start.sh" <<'EOF'
#!/usr/bin/env bash
set -euo pipefail
# Si el compositor admite wlr-output-management, ajusta el tamaño solicitado.
if command -v wlr-randr >/dev/null 2>&1; then
    output=$(wlr-randr 2>/dev/null | awk 'NR==1 {print $1}' || true)
    if [[ -n $output ]]; then
        wlr-randr --output "$output" --custom-mode "$GC_PREVIEW_SIZE" >/dev/null 2>&1 ||
            echo "No se pudo ajustar la resolución; usa el tamaño de la ventana." >&2
    fi
fi
exec "$GC_PREVIEW_BIN/gravity-classic-run"
EOF
chmod +x "$tmp/start.sh"

export HOME="$tmp/home" XDG_CONFIG_HOME="$tmp/config" XDG_DATA_HOME="$tmp/data"
export XDG_CACHE_HOME="$tmp/cache" XDG_STATE_HOME="$tmp/state" TMPDIR="$tmp/tmp"
export GC_PREVIEW_BIN="$stage/usr/bin" GC_PREVIEW_SIZE="$size"
# Una vista previa usa su propio bloqueo incluso si el compositor vuelve a
# utilizar el nombre Wayland de una vista previa anterior.
export GRAVITY_CLASSIC_LOCK_DIR="$tmp/locks"
export XDG_DATA_DIRS="$stage/usr/share:${XDG_DATA_DIRS:-/usr/local/share:/usr/share}"
export XDG_CURRENT_DESKTOP=Gravity-Classic XDG_SESSION_TYPE=wayland
export XCURSOR_THEME=breeze_cursors XCURSOR_SIZE=24
# La vista previa no debe ejecutar acciones sobre logind, NetworkManager o BlueZ.
export DBUS_SYSTEM_BUS_ADDRESS="unix:path=$tmp/no-system-bus"
unset DBUS_SESSION_BUS_ADDRESS SESSION_MANAGER STELLAR_WIM_IPC_SOCKET
if [[ ${compositor##*/} == stellar-wim ]]; then
    export STELLAR_WIM_IPC_SOCKET="$tmp/wim.sock"
fi
unset WLR_BACKENDS WLR_LIBINPUT_NO_DEVICES QT_QPA_PLATFORM QT_WAYLAND_RECONNECT
if [[ -n ${WAYLAND_DISPLAY:-} ]]; then
    export WLR_BACKENDS=wayland
else
    export WLR_BACKENDS=x11
    export WLR_X11_WIDTH="${size%x*}" WLR_X11_HEIGHT="${size#*x}"
fi

echo "Vista previa Gravity Classic con ${compositor##*/} ($size). Cierra su ventana para terminar."
echo "El tamaño exacto requiere wlr-randr y soporte del compositor anidado."
setsid dbus-run-session -- "$compositor" -C "$tmp/compositor" \
    -t "Gravity Classic — Vista previa" -S "\"$tmp/start.sh\"" &
session_pid=$!
wait "$session_pid"
session_pid=
