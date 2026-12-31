#!/bin/bash
# Compile the plugins in src/ to plugins/*.wasm (needs clang and lld). Give names to build only those.
set -euo pipefail
cd "$(dirname "$(readlink -f "$0")")"
names=("$@")
(( ${#names[@]} )) || { names=(look_builder radiant_glow prism_flare chromatic_aberration); }
for n in "${names[@]}"; do
	n=${n%.c}
	clang --target=wasm32 -O2 -nostdlib -Wall -Wno-unknown-pragmas -Wl,--no-entry -Wl,--export-dynamic -o "plugins/$n.wasm" "src/$n.c"
	echo "built plugins/$n.wasm"
done
