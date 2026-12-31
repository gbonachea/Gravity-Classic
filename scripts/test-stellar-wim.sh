#!/usr/bin/env bash
# ==============================================================================
# Gravity Classic — prueba de humo del perfil aislado de Stellar WiM
#
# Verifica que la sesión WiM escribe solo en gravity-classic/stellar-wim, no
# copia ni modifica la configuración de labwc, conserva un rc.xml propio y no
# fuerza radios ni efectos al usuario.
# ==============================================================================
set -euo pipefail

ROOT="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.." && pwd)"
TEST_ROOT="${XDG_CACHE_HOME:-$HOME/.cache}/gravity-classic/tests"
mkdir -p "$TEST_ROOT"
TEST_HOME="$(mktemp -d "${TEST_ROOT}/wim-XXXXXX")"
trap 'rm -rf -- "$TEST_HOME"' EXIT
export HOME="$TEST_HOME"
export XDG_CONFIG_HOME="$TEST_HOME/config"
export GRAVITY_CLASSIC_COMPOSITOR=stellar-wim

WiM="$XDG_CONFIG_HOME/gravity-classic/stellar-wim"
LABWC="$XDG_CONFIG_HOME/labwc"

# Configuración global de labwc que debe quedar intacta.
mkdir -p "$LABWC"
cat > "$LABWC/rc.xml" <<'EOF'
<labwc_config><keyboard><repeatRate>33</repeatRate></keyboard></labwc_config>
EOF
printf '#!/bin/sh\n# personal\n' > "$LABWC/autostart"
printf 'CUSTOM_ENV=1\n' > "$LABWC/environment"
cp "$LABWC/rc.xml" "$TEST_HOME/rc-original.xml"
cp "$LABWC/autostart" "$TEST_HOME/autostart-original"
cp "$LABWC/environment" "$TEST_HOME/environment-original"

"$ROOT/autostart-labwc.sh" --configure-only

# Nada de la sesión WiM puede escribirse en la configuración global.
cmp "$LABWC/rc.xml" "$TEST_HOME/rc-original.xml"
cmp "$LABWC/autostart" "$TEST_HOME/autostart-original"
cmp "$LABWC/environment" "$TEST_HOME/environment-original"

[[ -f "$WiM/rc.xml" ]] || { echo "FAIL: falta rc.xml de WiM"; exit 1; }
[[ -f "$WiM/autostart" ]] || { echo "FAIL: falta autostart de WiM"; exit 1; }
[[ -f "$WiM/environment" ]] || { echo "FAIL: falta environment de WiM"; exit 1; }
grep -q 'gravity-classic-ui' "$WiM/autostart" || { echo "FAIL: autostart WiM sin UI"; exit 1; }
grep -q 'XCURSOR_THEME=breeze_cursors' "$WiM/environment" || { echo "FAIL: entorno WiM incompleto"; exit 1; }
[[ ! -e "$WiM/environment.d" ]] || { echo "FAIL: la sesión no debe copiar environment.d ajeno"; exit 1; }

# Una segunda ejecución no duplica el autostart ni sobrescribe el rc.xml.
printf '\n<!-- preferencia propia -->\n' >> "$WiM/rc.xml"
"$ROOT/autostart-labwc.sh" --configure-only
grep -q 'preferencia propia' "$WiM/rc.xml" || { echo "FAIL: se sobrescribió rc.xml de WiM"; exit 1; }
[[ "$(grep -c 'gravity-classic-ui' "$WiM/autostart")" -eq 1 ]] || { echo "FAIL: autostart WiM duplicado"; exit 1; }

# Un perfil nuevo no hereda cornerRadius ni efectos de labwc.
export XDG_CONFIG_HOME="$TEST_HOME/fresh-config"
"$ROOT/autostart-labwc.sh" --configure-only
FRESH="$XDG_CONFIG_HOME/gravity-classic/stellar-wim"
! grep -q 'cornerRadius' "$FRESH/rc.xml" || { echo "FAIL: WiM heredó cornerRadius"; exit 1; }
! grep -Eq '<(effects|profile)' "$FRESH/rc.xml" || { echo "FAIL: WiM heredó efectos/perfil"; exit 1; }

# Una configuración existente del usuario es siempre respetada.
export XDG_CONFIG_HOME="$TEST_HOME/existing-config"
EXISTING="$XDG_CONFIG_HOME/gravity-classic/stellar-wim"
mkdir -p "$EXISTING"
printf '%s\n' '<labwc_config><theme><cornerRadius>0</cornerRadius></theme><stellar-wim><profile>minimal</profile></stellar-wim></labwc_config>' > "$EXISTING/rc.xml"
cp "$EXISTING/rc.xml" "$TEST_HOME/existing-original.xml"
"$ROOT/autostart-labwc.sh" --configure-only
cmp "$EXISTING/rc.xml" "$TEST_HOME/existing-original.xml"

echo "PASS: Stellar WiM conserva su configuración y no modifica la de labwc."
