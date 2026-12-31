#!/usr/bin/env bash
# ==============================================================================
# Compatibilidad: genera el paquete unificado gravity-classic.
#
# Genera build/deb/gravity-classic_<version>_<arch>.deb con ambas sesiones.
# Acepta las mismas opciones que scripts/build-deb.sh (por ejemplo --no-build).
# ==============================================================================
set -euo pipefail
DIR="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)"
exec "$DIR/build-deb.sh" --wm labwc --skip-sddm "$@"
