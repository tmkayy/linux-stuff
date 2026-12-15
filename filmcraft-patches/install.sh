#!/bin/bash
# Put filmcraft-update on the PATH and its patches where it looks for them.
set -euo pipefail
cd "$(dirname "$(readlink -f "$0")")"
install -Dm755 filmcraft-update ~/.local/bin/filmcraft-update
install -Dm644 -t ~/.local/share/filmcraft-patches patches/*.patch
echo "Installed ~/.local/bin/filmcraft-update and the patches."
case ":$PATH:" in
	*":$HOME/.local/bin:"*) echo "Run: filmcraft-update" ;;
	*) echo "Run: ~/.local/bin/filmcraft-update  (~/.local/bin is not on your PATH)" ;;
esac
