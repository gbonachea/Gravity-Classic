#!/usr/bin/env bash
# Genera el paquete unificado gravity-classic (labwc + Stellar WiM).
# Se conserva el nombre del script por compatibilidad con invocaciones antiguas.
set -euo pipefail
DIR="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)"
exec "$DIR/build-deb.sh" --wm stellar-wim --skip-sddm "$@"
