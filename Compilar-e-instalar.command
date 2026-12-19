#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")"
echo "Pulso Drum — compilación e instalación AU local"
echo "Se instalará en ~/Library/Audio/Plug-Ins/Components (sin sudo)."
echo "Si ya existe una versión, se moverá a una copia de seguridad."
read -r -p "Pulsa Return para continuar, o Ctrl+C para cancelar. "
bash scripts/build_mac.sh --install --au-only
echo
echo "Listo. Cierra y vuelve a abrir Logic Pro."
read -r -p "Pulsa Return para cerrar. "
