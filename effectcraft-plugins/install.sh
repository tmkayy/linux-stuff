#!/bin/bash
# Copy the plugins and the Look Builder presets to where EffectCraft looks for them.
set -euo pipefail
cd "$(dirname "$(readlink -f "$0")")"
install -Dm644 -t ~/.config/effectcraft/Plug-ins plugins/*.wasm
install -Dm644 -t "${EC_PRESETS_DIR:-$HOME/Documents/EffectCraft/Presets}" presets/*.ecpreset
echo "Installed the plugins and presets. Restart EffectCraft to load them."
