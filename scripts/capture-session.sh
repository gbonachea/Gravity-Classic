#!/usr/bin/env bash
# Ejecutar dentro de dbus-run-session con un HOME de prueba y XDG_RUNTIME_DIR
# privado. BIN apunta al usr/bin instalado; el compositor se pasa por ruta.
set -euo pipefail
: "${BIN:?}" "${XDG_RUNTIME_DIR:?}" "${TMPDIR:?}" "${CAPTURE_DIR:?}"
compositor="${1:?ruta de labwc o stellar-wim}"
[[ ! -e "$XDG_RUNTIME_DIR/wayland-0" ]] || { echo "El runtime no está vacío" >&2; exit 1; }
mkdir -p "$CAPTURE_DIR" "$HOME/compositor"
export WLR_BACKENDS=headless WLR_RENDERER=pixman WLR_LIBINPUT_NO_DEVICES=1
export QT_QPA_PLATFORM=wayland XDG_CURRENT_DESKTOP=Gravity-Classic
export XDG_DATA_DIRS="${BIN%/bin}/share:${XDG_DATA_DIRS:-/usr/local/share:/usr/share}"
unset DISPLAY WAYLAND_DISPLAY KDE_FULL_SESSION QT_WAYLAND_RECONNECT
# Usa los mismos escritorios que una sesión nueva, sin duplicar su autostart.
name=labwc
[[ "${compositor##*/}" == stellar-wim ]] && name=stellar-wim
GRAVITY_CLASSIC_COMPOSITOR="$name" "$BIN/gravity-classic-autostart" --configure-only
cp "${XDG_CONFIG_HOME:-$HOME/.config}/gravity-classic/$name/rc.xml" "$HOME/compositor/rc.xml"
"$compositor" -C "$HOME/compositor" >"$CAPTURE_DIR/compositor.log" 2>&1 &
wm=$!
shell_pid=
cleanup() {
    if [[ -n "$shell_pid" ]]; then kill "$shell_pid" 2>/dev/null || true; fi
    kill "$wm" 2>/dev/null || true
    wait || true
}
trap cleanup EXIT
for ((i=0;i<100;i++)); do
    for socket in "$XDG_RUNTIME_DIR"/wayland-*; do
        if [[ -S "$socket" ]]; then export WAYLAND_DISPLAY="${socket##*/}"; break 2; fi
    done
    kill -0 "$wm"
    sleep .05
done
: "${WAYLAND_DISPLAY:?no se publicó el socket}"
export PATH="$BIN:$PATH"
gravity-classic-run >"$CAPTURE_DIR/shell.log" 2>&1 &
shell_pid=$!
for ((i=0;i<100;i++)); do
    [[ -S "$TMPDIR/gravity-classic-menu-$(id -u)" ]] && break
    sleep .1
done
gdbus wait --session --timeout 60 org.gravityclassic.StatusNotifierHost
if gravity-classic-run >"$CAPTURE_DIR/duplicate.log" 2>&1; then
    echo "Se admitió una segunda sesión" >&2
    exit 1
fi
output=$(wlr-randr | awk 'NR==1 {print $1}')
for mode in 1671x941:1 1366x768:1 1920x1080:1 1920x1080:1.5 1920x1080:2; do
    size="${mode%:*}"
    scale="${mode#*:}"
    wlr-randr --output "$output" --custom-mode "$size" --scale "$scale"
    for state in hide show; do
        gravity-classic-panel --ipc "$state"
        sleep 1
        kill -0 "$shell_pid"
        grim -o "$output" -s "$scale" "$CAPTURE_DIR/${size}-${scale}-${state}.png"
    done
done
gravity-classic-panel --ipc hide
gdbus call --session --dest org.kde.StatusNotifierWatcher --object-path /StatusNotifierWatcher \
    --method org.freedesktop.DBus.Properties.Get org.kde.StatusNotifierWatcher IsStatusNotifierHostRegistered \
    >"$CAPTURE_DIR/host.txt"
grep -q true "$CAPTURE_DIR/host.txt"
pids=$(pgrep -P "$shell_pid" | paste -sd,)
ps -p "$pids" -o pid,comm,rss,args >"$CAPTURE_DIR/processes.txt"
for pid in ${pids//,/ }; do
    awk -v exe="$(basename "$(readlink "/proc/$pid/exe")")" \
        '/^(Pss|Rss):/ {print exe, $0}' "/proc/$pid/smaps_rollup"
done >"$CAPTURE_DIR/memory.txt"
LC_ALL=C pidstat -u -p "$pids" 1 5 >"$CAPTURE_DIR/cpu.txt"
