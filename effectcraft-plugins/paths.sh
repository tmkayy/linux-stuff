# Where things go; shared by install.sh and uninstall.sh.
config=$HOME/.config/effectcraft
plugins=$config/Plug-ins
helpers=$config/helpers
helper=effectcraft-helper-looks
panels="$config/Scripts/ScriptUI Panels"
presets=${EC_PRESETS_DIR:-$HOME/Documents/EffectCraft/Presets}
system_launcher=/usr/share/applications/ai.storyteller.effectcraft.desktop
launcher=$HOME/.local/share/applications/${system_launcher##*/}
marker='X-Installed-By=effectcraft-plugins'

remove_wasm() { local p; for p in plugins/*.wasm; do rm -f "$plugins/${p##*/}"; done; }
remove_native() {
	rm -f "$helpers/$helper"
	if [[ -e $launcher ]] && grep -qF "$marker" "$launcher"; then rm -f "$launcher"; fi
}
