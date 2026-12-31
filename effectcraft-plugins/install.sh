#!/bin/bash
# Copy the plugins, the Look Builder presets and the Hair Sway panel to where EffectCraft looks for them.
set -euo pipefail
cd "$(dirname "$(readlink -f "$0")")"
install -Dm644 -t ~/.config/effectcraft/Plug-ins plugins/*.wasm
install -Dm644 -t "${EC_PRESETS_DIR:-$HOME/Documents/EffectCraft/Presets}" presets/*.ecpreset
install -Dm644 -t ~/.config/effectcraft/Scripts/"ScriptUI Panels" panels/*.jsx
echo "Installed the plugins, presets and panel. Restart EffectCraft to load them."
