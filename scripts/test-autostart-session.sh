#!/usr/bin/env bash
# Comprueba que el autostart propio arranca la UI en un compositor Wayland
# headless. No sustituye una sesión con hardware ni un login real.
#
# Uso:
#   scripts/test-autostart-session.sh --bin <usr/bin instalado> \
#       --compositor <ruta a labwc o stellar-wim> [--name labwc|stellar-wim]
set -euo pipefail

usage()
{
    cat <<'EOF'
Uso: test-autostart-session.sh --bin DIR --compositor RUTA [--name NOMBRE]

  --bin DIR          Directorio con gravity-classic-ui, -autostart y binarios.
  --compositor RUTA  Ejecutable del compositor Wayland (labwc o stellar-wim).
  --name NOMBRE      labwc (predeterminado) o stellar-wim.
EOF
}

BIN=""
COMPOSITOR=""
NAME="labwc"
while [[ $# -gt 0 ]]; do
    case "$1" in
        --bin) BIN="$2"; shift 2 ;;
        --compositor) COMPOSITOR="$2"; shift 2 ;;
        --name) NAME="$2"; shift 2 ;;
        -h|--help) usage; exit 0 ;;
        *) echo "Opción desconocida: $1" >&2; usage >&2; exit 2 ;;
    esac
done

case "$NAME" in
    labwc|stellar-wim) ;;
    *) echo "--name debe ser labwc o stellar-wim" >&2; exit 2 ;;
esac
[[ -n "$BIN" && -x "$BIN/gravity-classic-ui" ]] \
    || { echo "Falta $BIN/gravity-classic-ui" >&2; exit 2; }
[[ -x "$BIN/gravity-classic-autostart" ]] \
    || { echo "Falta $BIN/gravity-classic-autostart" >&2; exit 2; }
[[ -n "$COMPOSITOR" && -x "$COMPOSITOR" ]] \
    || { echo "El compositor no es ejecutable: $COMPOSITOR" >&2; exit 2; }
command -v dbus-run-session >/dev/null 2>&1 \
    || { echo "Falta dbus-run-session" >&2; exit 2; }

BASE="${XDG_CACHE_HOME:-$HOME/.cache}/gravity-classic/autostart-$(date +%s)-$$"
mkdir -p "$BASE"/{home,config,runtime,state,cache,tmp}
chmod 700 "$BASE/runtime"

kill_test_processes()
{
    local marker="$1" stage="$2" pid
    for pid in $(pgrep -f "$stage/gravity-classic-" 2>/dev/null || true); do
        if tr '\0' '\n' < "/proc/$pid/environ" 2>/dev/null \
            | grep -Fqx "GRAVITY_CLASSIC_TEST_ID=$marker"; then
            kill "$pid" 2>/dev/null || true
        fi
    done
}

cleanup()
{
    # Solo se matan procesos de esta ejecución, identificados por el marcador
    # heredado del entorno; no se toca otra sesión que use el mismo stage.
    kill_test_processes "$BASE" "$BIN"
    rm -rf "$BASE"
}
trap cleanup EXIT

cat > "$BASE/run.sh" <<'EOS'
#!/usr/bin/env bash
set -euo pipefail
base="$1"
stage="$2"
compositor="$3"
name="$4"
export HOME="$base/home"
export XDG_CONFIG_HOME="$base/config"
export XDG_RUNTIME_DIR="$base/runtime"
export XDG_STATE_HOME="$base/state"
export XDG_CACHE_HOME="$base/cache"
export TMPDIR="$base/tmp"
export PATH="$stage:$PATH"
export XDG_DATA_DIRS="$stage/../share:/usr/local/share:/usr/share"
export WLR_BACKENDS=headless WLR_RENDERER=pixman WLR_LIBINPUT_NO_DEVICES=1
export GRAVITY_CLASSIC_COMPOSITOR="$name"
export GRAVITY_CLASSIC_TEST_ID="$base"
unset DISPLAY WAYLAND_DISPLAY KDE_FULL_SESSION QT_WAYLAND_RECONNECT
cd "$base"

gravity-classic-autostart --configure-only
autostart="$XDG_CONFIG_HOME/gravity-classic/$name/autostart"
[[ -x "$autostart" ]] || { echo "El autostart no es ejecutable: $autostart" >&2; exit 1; }
grep -Fq 'gravity-classic-ui' "$autostart" \
    || { echo "El autostart no contiene gravity-classic-ui" >&2; exit 1; }
echo "autostart: $autostart"
cat "$autostart"

"$compositor" -C "$XDG_CONFIG_HOME/gravity-classic/$name" >"$base/compositor.log" 2>&1 &
wm=$!
cleanup_wm()
{
    kill "$wm" 2>/dev/null || true
    wait "$wm" 2>/dev/null || true
    # Sin compositor, los clientes Wayland deben terminar solos.
    for _ in $(seq 1 40); do
        pgrep -f "$stage/gravity-classic-" >/dev/null 2>&1 || break
        sleep 0.05
    done
    local pid
    for pid in $(pgrep -f "$stage/gravity-classic-" 2>/dev/null || true); do
        if tr '\0' '\n' < "/proc/$pid/environ" 2>/dev/null \
            | grep -Fqx "GRAVITY_CLASSIC_TEST_ID=$base"; then
            kill "$pid" 2>/dev/null || true
        fi
    done
}
trap cleanup_wm EXIT

for _ in $(seq 1 200); do
    for sock in "$XDG_RUNTIME_DIR"/wayland-*; do
        if [[ -S "$sock" ]]; then export WAYLAND_DISPLAY="${sock##*/}"; break 2; fi
    done
    kill -0 "$wm" 2>/dev/null || { echo "El compositor terminó antes de publicar Wayland" >&2; exit 1; }
    sleep 0.05
done
: "${WAYLAND_DISPLAY:?no se publicó un socket Wayland}"

gdbus wait --session --timeout 45 org.gravityclassic.StatusNotifierHost
for component in background menu notifications widgets panel; do
    pgrep -f "$stage/gravity-classic-$component" >/dev/null \
        || { echo "Falta el proceso gravity-classic-$component" >&2; exit 1; }
done
echo "PASS: autostart $name arrancó fondo, menú, notificaciones, widgets y panel."
EOS
chmod +x "$BASE/run.sh"

set +e
timeout 90s dbus-run-session -- "$BASE/run.sh" "$BASE" "$BIN" "$COMPOSITOR" "$NAME"
rc=$?
set -e
exit "$rc"
