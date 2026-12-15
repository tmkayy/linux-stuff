#!/bin/bash
# Remove filmcraft-update, its patches and its build cache. FilmCraft itself stays installed.
set -euo pipefail
cd "$(dirname "$(readlink -f "$0")")"
dest=~/.local/share/filmcraft-patches
rm -f ~/.local/bin/filmcraft-update
for p in patches/*.patch; do rm -f "$dest/${p##*/}"; done
rmdir "$dest" 2>/dev/null || true   # kept if it holds patches of your own
rm -rf "${XDG_CACHE_HOME:-$HOME/.cache}/filmcraft-update"
echo "Removed filmcraft-update and its patches."
echo "FilmCraft is still the patched build. To go back to the stock one: paru -S filmcraft"
