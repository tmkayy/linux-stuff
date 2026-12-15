# filmcraft-patches

Patches for [FilmCraft](https://github.com/storytold/filmcraft) on Arch Linux, and
`filmcraft-update`, a command that builds the newest AUR version with them applied.

| Patch | What it does |
|---|---|
| `amd-hardware-encoding` | H.264 and H.265 export on AMD (and Intel) GPUs through ffmpeg's VA-API encoders. Stock FilmCraft only supports NVIDIA on Linux. |
| `obs-60fps-stutter-fix` | OBS recordings no longer repeat and skip frames. OBS stamps some frames 1 µs late, and FilmCraft then showed the frame before twice. |
| `premiere-color-picker` | A color picker laid out like Premiere's: vertical hue strip, HSB / RGB / HSL / YUV fields and hex. |
| `double-click-selects-all-text` | Double-clicking inside text you are editing selects all of it. |

## Requirements

- An Arch-based distro with `base-devel` and `git`
- `ffmpeg` with a working VA-API driver, for AMD / Intel encoding only

## Install

```bash
./install.sh
~/.local/bin/filmcraft-update
```

The first line copies the command to `~/.local/bin` and the patches to
`~/.local/share/filmcraft-patches`. The second builds and installs the patched
FilmCraft, which takes about 5–10 minutes. Restart FilmCraft afterwards.

To run it as just `filmcraft-update`, `~/.local/bin` has to be on your `PATH`:

```bash
echo 'export PATH="$PATH:$HOME/.local/bin"' >> ~/.bashrc
```

## After a FilmCraft update

A normal system update replaces the patched FilmCraft with the stock one. Run
`filmcraft-update` again to get the patches back.

| Command | What it does |
|---|---|
| `filmcraft-update` | Build and install the newest version, if needed |
| `filmcraft-update --check` | Only test whether the patches fit the newest version |
| `filmcraft-update --build` | Build without installing |
| `filmcraft-update --force` | Rebuild even if it is up to date |

Your installed FilmCraft is only replaced after the build has succeeded. If the
AUR build recipe changed beyond its version and checksum, the command shows the
change and asks before going on.

**If a patch no longer fits**, the command names it and asks whether to build
without it. The patch then needs adjusting to FilmCraft's new code. To leave a
patch out yourself, move it out of `~/.local/share/filmcraft-patches`.

## Using AMD encoding

In the Export screen, set **Format** to **H.264** and tick **Video → Hardware
Encoding**. **H.265** always uses the GPU. The export report then names the
encoder as VA-API.

- Two-pass VBR runs as a single hardware pass.
- All-intra, High 10, interlaced, non-square-pixel and MXF exports still use the
  software H.264 encoder. HDR is exported as SDR.
- The GPU used is `/dev/dri/renderD128`. Set `FILMCRAFT_VAAPI_DEVICE` to use another.

## Uninstall

```bash
./uninstall.sh
```

This removes the command, its patches and its build cache. FilmCraft stays installed
with the patches built in. To go back to the stock version, reinstall it from the
AUR, for example with `paru -S filmcraft`.

## Notes

- Run it in a normal terminal. `sudo` fails with *"no new privileges"* in
  terminals built into some sandboxed apps.
- Last tested with FilmCraft 0.21.1.
- FilmCraft is licensed MIT / Apache-2.0.
