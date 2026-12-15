# effectcraft-plugins

Four effect plugins for [EffectCraft](https://getartcraft.com/apps/effectcraft),
written in C and compiled to WebAssembly, plus 14 color looks.

| Plugin | Category | What it does |
|---|---|---|
| Radiant Glow | Stylize | A wide, soft glow with a natural light falloff |
| Chromatic Aberration | Stylize | Lens color fringing, with blur, random, color and vignetting controls |
| Prism Flare | Generate | Lens flare: glow, rays, streak, halo, ghosts and flicker |
| Look Builder | Color Correction | Color grading in stages: subject, matte, lens, camera, post |

## Install

```bash
./install.sh
```

This copies the compiled plugins to `~/.config/effectcraft/Plug-ins` and the looks
to `~/Documents/EffectCraft/Presets`. No compiler is needed. Restart EffectCraft
afterwards.

EffectCraft updates don't remove them.

## Usage

Find the plugins in the **Effects & Presets** panel by name, or in the category
above. The looks are there too, under **User Presets**, named
`Look Builder - <name>`.

In Look Builder every tool starts out neutral, so the image doesn't change until
you move a slider. Each tool's checkbox turns it off and on.

## Building from source

Only needed if you change the code in `src/`. Requires `clang` and `lld`:

```bash
sudo pacman -S --needed clang lld
./build.sh                # all plugins
./build.sh look_builder   # just one
./install.sh
```

To check that a plugin loads without opening EffectCraft:

```bash
effectcraft-cli --empty run effect.plugins.load "{\"path\":\"$PWD/plugins/look_builder.wasm\"}"
```

The looks are generated from the `LOOKS` table in `make_presets.py`. After
changing it (needs Python 3 and `effectcraft-cli`):

```bash
./make_presets.py plugins/look_builder.wasm presets
```

## Uninstall

```bash
./uninstall.sh
```

This removes only the files `install.sh` copied, and keeps any look you changed.
Projects that use these effects need the plugins to render them.

## Notes

- They are slow at high resolutions, because EffectCraft interprets plugins instead
  of compiling them. Expect a few seconds per 1080p frame.
- Last tested with EffectCraft 0.26.0. If a later version changes its plugin
  format, the plugins have to be rebuilt.
