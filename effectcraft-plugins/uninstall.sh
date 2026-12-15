#!/bin/bash
# Remove the plugins and looks that install.sh copied. Other plugins and presets are not touched.
set -euo pipefail
cd "$(dirname "$(readlink -f "$0")")"
presets=${EC_PRESETS_DIR:-$HOME/Documents/EffectCraft/Presets}
for p in plugins/*.wasm; do rm -f ~/.config/effectcraft/Plug-ins/"${p##*/}"; done
for p in presets/*.ecpreset; do
	f=$presets/${p##*/}
	[[ -e $f ]] || continue
	if cmp -s "$p" "$f"; then rm -f "$f"; else echo "kept (you changed it): $f"; fi
done
echo "Removed the plugins and presets. Restart EffectCraft."
