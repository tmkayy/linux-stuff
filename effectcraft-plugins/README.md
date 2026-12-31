# effectcraft-plugins

Four effect plugins for [EffectCraft](https://getartcraft.com/apps/effectcraft),
written in C and compiled to WebAssembly, plus 14 color looks and a Hair Sway
panel.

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

This copies the compiled plugins to `~/.config/effectcraft/Plug-ins`, the looks to
`~/Documents/EffectCraft/Presets` and the panel to
`~/.config/effectcraft/Scripts/ScriptUI Panels`. No compiler is needed. Restart
EffectCraft afterwards.

EffectCraft updates don't remove them.

### Faster: native plugins

EffectCraft runs WebAssembly plugins in an interpreter, which is slow. The same plugins
can also run as a native, multi-threaded helper program (needs `gcc`):

```bash
./install.sh --native
```

Milliseconds per frame for a 1000x1000 comp using Look Builder, Radiant Glow and Prism
Flare (all effects in the comp included, EffectCraft 0.27.0, Ryzen with 16 threads):

| Part of the comp | WebAssembly | Native |
|---|---|---|
| One Look Builder and one Radiant Glow | 612 | 71 |
| Look Builder, Radiant Glow and Prism Flare | 1506 | 148 |

The picture, the settings and your projects stay the same. What differs:

- The helper is a normal program, not sandboxed like a WebAssembly plugin. EffectCraft
  only starts helpers when `EFFECTCRAFT_HELPERS=1` is set, and that setting covers every
  program in its `helpers` folder, not just this one.
- `--native` adds a copy of EffectCraft's app menu entry to `~/.local/share/applications`
  that sets it. When you start EffectCraft from a terminal, use
  `EFFECTCRAFT_HELPERS=1 effectcraft`; without it the effects are missing.
- It is compiled for the PC it is built on, so run `--native` again on another PC.

Run `./install.sh` without `--native` to go back.

## Usage

Find the plugins in the **Effects & Presets** panel by name, or in the category
above. The looks are there too, under **User Presets**, named
`Look Builder - <name>`.

In Look Builder every tool starts out neutral, so the image doesn't change until
you move a slider. Each tool's checkbox turns it off and on.

## Hair Sway panel

`panels/Hair Sway.jsx` sways Puppet pins, for hair, cloth and tails. Open it from
**Window > Hair Sway.jsx**.

1. Put the hair on its own layer and add pins with the **Puppet** tool: one at the
   root of each strand and one or more towards the tip.
2. Select the pins that should move (Shift-click for several) and leave the root
   pins unselected. With no pins selected, the first pin of the layer is the root
   and all the others move.
3. Click **Apply**.

| Setting | What it does |
|---|---|
| Amount (px) | How far the tip moves |
| Speed | Sways per second |
| Tip delay (s) | How far the tip lags behind the root |
| Random % | Makes the motion less regular; 0 is a steady swing |
| Direction | In degrees: 0 is side to side, 90 is up and down |

Click **Apply** again after changing a setting. **Remove** takes the sway off.
Pins that already have another expression are left alone.

Pins applied together share one rhythm. To make strands move independently, apply
them one at a time. To reuse the motion on another layer, copy the layer's
**Puppet** effect and paste it there.

The panel is a plain script, so there is nothing to build.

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

`build-native.sh` builds the native helper from the same files plus `src/helper.c`;
`./install.sh --native` runs it for you.

## Uninstall

```bash
./uninstall.sh
```

This removes only the files `install.sh` copied, and keeps any look or
panel you changed. Projects that use these effects need the plugins to render
them. The sway is stored in the project, so it keeps working without the panel.

## Notes

- The WebAssembly plugins are slow at high resolutions; see
  [native plugins](#faster-native-plugins).
- The plugins and the panel were last tested with EffectCraft 0.27.0.
  If a later version changes its plugin format, the plugins have to be rebuilt.
