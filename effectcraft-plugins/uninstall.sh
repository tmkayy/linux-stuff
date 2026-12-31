#!/bin/bash
# Remove the plugins, looks and panel that install.sh copied. Other files are not touched.
set -euo pipefail
cd "$(dirname "$(readlink -f "$0")")"
presets=${EC_PRESETS_DIR:-$HOME/Documents/EffectCraft/Presets}
for p in plugins/*.wasm; do rm -f ~/.config/effectcraft/Plug-ins/"${p##*/}"; done
remove_unchanged() { # repo copy, installed copy
	[[ -e $2 ]] || return 0
	if cmp -s "$1" "$2"; then rm -f "$2"; else echo "kept (you changed it): $2"; fi
}
for p in presets/*.ecpreset; do remove_unchanged "$p" "$presets/${p##*/}"; done
for p in panels/*.jsx; do remove_unchanged "$p" ~/.config/effectcraft/Scripts/"ScriptUI Panels/${p##*/}"; done
echo "Removed the plugins, presets and panel. Restart EffectCraft."
