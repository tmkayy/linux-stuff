#!/bin/bash
# Copy the plugins, the Look Builder presets and the Hair Sway panel to where EffectCraft looks for them.
#   ./install.sh            the plugins as sandboxed WebAssembly (slower, nothing to build)
#   ./install.sh --native   the plugins as a native helper program (much faster, needs gcc)
# Run it again with or without --native to switch.
set -euo pipefail
cd "$(dirname "$(readlink -f "$0")")"
source ./paths.sh

case ${1-} in
	'') native=0 ;;
	--native) native=1 ;;
	*) echo "usage: ./install.sh [--native]" >&2; exit 2 ;;
esac

if (( native )); then
	if [[ -e $launcher ]] && ! grep -qF "$marker" "$launcher"; then
		echo "You already have your own $launcher." >&2
		echo "Change its Exec line to start with: env EFFECTCRAFT_HELPERS=1 effectcraft" >&2
		echo "and add this line to it, then run this again: $marker" >&2
		exit 1
	fi
	[[ -e $system_launcher ]] || { echo "EffectCraft isn't installed ($system_launcher is missing)." >&2; exit 1; }
	./build-native.sh
	install -Dm755 -t "$helpers" "helpers/$helper"
	# The menu entry starts EffectCraft with helpers turned on. Yours stays if you edited it.
	if [[ ! -e $launcher ]]; then
		mkdir -p "${launcher%/*}"
		{ sed 's/^Exec=effectcraft/Exec=env EFFECTCRAFT_HELPERS=1 effectcraft/' "$system_launcher"; echo "$marker"; } > "$launcher"
	fi
	# EffectCraft keeps the first plugin it finds under a name, so the WebAssembly ones must go.
	remove_wasm
else
	remove_native
	install -Dm644 -t "$plugins" plugins/*.wasm
fi
install -Dm644 -t "$presets" presets/*.ecpreset
install -Dm644 -t "$panels" panels/*.jsx
echo "Installed the plugins, presets and panel. Restart EffectCraft to load them."
if (( native )); then echo "Start it from the app menu, or in a terminal with: EFFECTCRAFT_HELPERS=1 effectcraft"; fi
