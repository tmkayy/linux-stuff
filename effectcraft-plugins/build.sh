#!/bin/bash
# Compile src/*.c to plugins/*.wasm (needs clang and lld). Give names to build only those.
set -euo pipefail
cd "$(dirname "$(readlink -f "$0")")"
names=("$@")
(( ${#names[@]} )) || { names=(src/*.c); names=("${names[@]##*/}"); }
for n in "${names[@]}"; do
	n=${n%.c}
	clang --target=wasm32 -O2 -nostdlib -Wall -Wl,--no-entry -Wl,--export-dynamic -o "plugins/$n.wasm" "src/$n.c"
	echo "built plugins/$n.wasm"
done
