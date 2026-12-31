#!/usr/bin/env bash
# ==============================================================================
# Gravity Classic — prueba de humo del autostart de labwc
#
# Comprueba que la sesión usa su propio perfil (gravity-classic/labwc), que no
# modifica la configuración global de labwc ni borra temas ajenos, y que el
# rc.xml/themerc-override generados conservan la geometría por defecto.
#
# Uso:
#   scripts/test-labwc.sh [--keep]
# ==============================================================================
set -euo pipefail

KEEP=0
for arg in "$@"; do
    case "$arg" in
        --keep) KEEP=1 ;;
        -h|--help)
            sed -n '2,10p' "$0"
            exit 0
            ;;
        *)
            echo "Opción desconocida: $arg" >&2
            exit 2
            ;;
    esac
done

SCRIPT_DIR="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)"
ROOT_DIR="$(cd -- "${SCRIPT_DIR}/.." && pwd)"
AUTOSTART="${ROOT_DIR}/autostart-labwc.sh"

TEST_ROOT="${XDG_CACHE_HOME:-$HOME/.cache}/gravity-classic/tests"
mkdir -p "$TEST_ROOT"
TMP_HOME="$(mktemp -d "${TEST_ROOT}/labwc-XXXXXX")"
export HOME="$TMP_HOME"
export XDG_CONFIG_HOME="$TMP_HOME/.config"
export GRAVITY_CLASSIC_COMPOSITOR=labwc

cleanup()
{
    if [[ "$KEEP" -eq 0 ]]; then
        rm -rf "$TMP_HOME"
    else
        echo "HOME temporal conservado en: $TMP_HOME"
    fi
}
trap cleanup EXIT

echo "==> Generando configuración (configure-only)…"
"$AUTOSTART" --configure-only

PROFILE="$XDG_CONFIG_HOME/gravity-classic/labwc"
RC="$PROFILE/rc.xml"
THEME_OVERRIDE="$PROFILE/themerc-override"
AUTOSTART_FILE="$PROFILE/autostart"
ENVIRONMENT_FILE="$PROFILE/environment"

[[ -f "$RC" ]] || { echo "FAIL: falta rc.xml"; exit 1; }
[[ -f "$THEME_OVERRIDE" ]] || { echo "FAIL: falta themerc-override"; exit 1; }
[[ -f "$AUTOSTART_FILE" ]] || { echo "FAIL: falta autostart"; exit 1; }
[[ -f "$ENVIRONMENT_FILE" ]] || { echo "FAIL: falta environment"; exit 1; }

# El perfil global de labwc no debe crearse ni modificarse.
[[ ! -e "$XDG_CONFIG_HOME/labwc" ]] || { echo "FAIL: se escribió ~/.config/labwc"; exit 1; }

echo "==> Validando XML de rc.xml…"
python3 - "$RC" <<'PY'
import sys, xml.etree.ElementTree as ET
path = sys.argv[1]
try:
    tree = ET.parse(path)
except Exception as e:
    print("FAIL: rc.xml no es XML válido:", e)
    sys.exit(1)
root = tree.getroot()
assert root.tag == "labwc_config", "raíz inesperada: " + root.tag
theme = root.find("theme")
assert theme is not None, "falta <theme>"
assert theme.find("name") is None, "no debe fijarse <theme><name>"
assert theme.find("titlebar") is None, "no debe forzarse <titlebar>"
assert theme.find("maximizedDecoration") is None, "no debe forzarse maximizedDecoration"
cr = theme.find("cornerRadius")
assert cr is not None and int(cr.text) == 0, "cornerRadius debe ser 0"
print("rc.xml válido (tema por defecto + cornerRadius 0)")
PY

echo "==> Verificando themerc-override y autostart…"
grep -q "window.active.title.bg.color: #174b8f" "$THEME_OVERRIDE" || { echo "FAIL: falta el color de título activo"; exit 1; }
grep -q "window.active.label.text.color: #ffffff" "$THEME_OVERRIDE" || { echo "FAIL: falta el color del texto"; exit 1; }
grep -q "window.active.button.unpressed.image.color" "$THEME_OVERRIDE" || { echo "FAIL: faltan los colores de botones"; exit 1; }
grep -q "window.active.border.color" "$THEME_OVERRIDE" || { echo "FAIL: falta el color del borde"; exit 1; }

if grep -Eq "padding|button\.(width|height|spacing)|shadow|corner-radius" "$THEME_OVERRIDE"; then
    echo "FAIL: themerc-override no debe modificar geometría/sombras" >&2
    exit 1
fi

grep -q "gravity-classic-ui" "$AUTOSTART_FILE" || { echo "FAIL: autostart sin gravity-classic-ui"; exit 1; }
[[ "$(grep -c 'gravity-classic-ui' "$AUTOSTART_FILE")" -eq 1 ]] || { echo "FAIL: autostart duplicado"; exit 1; }

echo "==> Comprobando que se conservan preferencias y temas ajenos…"
printf '\n<!-- preferencia propia -->\n' >> "$RC"
STALE_THEME="$TMP_HOME/.themes/Stellar/openbox-3/themerc"
mkdir -p "$(dirname -- "$STALE_THEME")"
printf '# tema ajeno\n' > "$STALE_THEME"
"$AUTOSTART" --configure-only
grep -q 'preferencia propia' "$RC" || { echo "FAIL: se sobrescribió rc.xml propio"; exit 1; }
[[ -f "$STALE_THEME" ]] || { echo "FAIL: se borró un tema ajeno"; exit 1; }
[[ "$(grep -c 'gravity-classic-ui' "$AUTOSTART_FILE")" -eq 1 ]] || { echo "FAIL: autostart duplicado tras segunda ejecución"; exit 1; }

echo "PASS: configuración de labwc aislada y válida."
exit 0
