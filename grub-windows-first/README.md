# grub-windows-first

Puts **Windows directly under your Linux entry** in the GRUB menu, above
"Advanced options".

> [!WARNING]
> **Disclaimer.** This changes how your bootloader menu is generated. A broken
> `grub.cfg` can leave the system unbootable, so keep a backup
> (`sudo cp /boot/grub/grub.cfg /boot/grub/grub.cfg.bak`) and a live USB
> handy.
>
> **The themes in [`themes/`](themes/) are not mine.** They are copies of other
> people's projects, kept here with my own changes for my setup. All credit
> for the artwork and the original code goes to their authors; see
> [Credits](#credits). For the official versions, use the links below.

## The problem

GRUB builds its menu one `/etc/grub.d` script at a time. `10_linux` writes the
main Linux entry *and* the "Advanced options" submenu together, and Windows is
only added later by `30_os-prober`. So the menu always looks like this, and no
GRUB setting changes it:

```
CachyOS Linux
Advanced options for CachyOS Linux
Windows Boot Manager
```

`10_linux_windows_first` replaces those two scripts: it runs both itself and
inserts the Windows entry before the submenu.

```
CachyOS Linux
Windows Boot Manager
Advanced options for CachyOS Linux
```

## Install

```bash
sudo install -m 755 10_linux_windows_first /etc/grub.d/
sudo chmod -x /etc/grub.d/10_linux /etc/grub.d/30_os-prober
sudo grub-mkconfig -o /boot/grub/grub.cfg
```

The `chmod -x` matters: `grub-mkconfig` only runs scripts that are executable,
so this stops the originals from adding every entry a second time.

Make sure `GRUB_DISABLE_OS_PROBER=false` is set in `/etc/default/grub`, or
os-prober won't find Windows.

## After a grub update

A `grub` package update reinstalls `10_linux` and `30_os-prober` as executable.
When that happens the script steps aside: it outputs nothing and
`grub-mkconfig` prints

```
10_linux_windows_first: 10_linux or 30_os-prober is executable again;
```

The menu then falls back to the normal order (Windows below Advanced options)
instead of listing everything twice. To put Windows back under Linux:

```bash
sudo chmod -x /etc/grub.d/10_linux /etc/grub.d/30_os-prober && sudo grub-mkconfig -o /boot/grub/grub.cfg
```

### Shortcut: `miku-grub`

Save that as a one-word command.

fish (this is the one in use, saved to `~/.config/fish/functions/miku-grub.fish`):

```bash
alias --save miku-grub 'sudo chmod -x /etc/grub.d/10_linux /etc/grub.d/30_os-prober && sudo grub-mkconfig -o /boot/grub/grub.cfg'
```

bash:

```bash
echo "alias miku-grub='sudo chmod -x /etc/grub.d/10_linux /etc/grub.d/30_os-prober && sudo grub-mkconfig -o /boot/grub/grub.cfg'" >> ~/.bashrc
```

Then after a grub update just run:

```bash
miku-grub
```

## GRUB themes

The menu order works with any theme. These are the two I use, with copies in
[`themes/`](themes/). Only one can be active at a time. Run the commands below
from this folder.

### Miku Dating Sim

Upstream: <https://github.com/Thang1191/Miku-Dating-Sim-GRUB-Theme>
· Local copy: [`themes/Miku-Dating-Sim-GRUB-Theme`](themes/Miku-Dating-Sim-GRUB-Theme)

Full-screen art: one drawing for Linux, one for Windows. The Linux drawing
points down and the Windows one points up, so it is meant for exactly this
order (Linux right above Windows).

```bash
sudo themes/Miku-Dating-Sim-GRUB-Theme/install.sh
```

The local copy has changes that are **not in the upstream repo**:

- Other entries (Advanced options, snapshots, UEFI Firmware Settings, ...)
  show a blank version of the art with the entry's name in the dialog box,
  instead of a black screen (`generic.png`, `dialog.pf2`, `theme.txt`).
- Fixed a `requested to scale to a size w/ a zero dimension` error when
  booting Windows.
- The installer no longer gives the Linux art to `uefi*` (EFI BootNext)
  entries.
- `extras/10_linux_windows_first` is the same script as in this folder.

### Evangelion

Upstream: <https://github.com/Aleph1-9012/Evangelion>
· Local copy: [`themes/Evangelion`](themes/Evangelion)

EVA-01, Wunder, EVA-02 and Ramiel themes in 720p, 1080p or 1440p. Needs `jq`.

```bash
cd themes/Evangelion && sudo ./install.sh
```

While it's installed, `sudo eva` switches between its themes. Uninstall with
`sudo eva uninstall` (this also removes the `eva` command).

The local copy has one change from upstream: the **Wunder 1080p** menu font
is size 28 instead of 35 (`themes/wunder/1080p/theme.txt`).

### Switching between them

Evangelion adds its own `/etc/grub.d/99_evangelion`. That runs last and
**overrides whatever `GRUB_THEME` says**, so installing Miku on top of it
looks successful but GRUB still shows Evangelion.

**Evangelion → Miku:** uninstall Evangelion first, then install Miku.

```bash
sudo eva uninstall
sudo themes/Miku-Dating-Sim-GRUB-Theme/install.sh
```

If `eva uninstall` fails with `Managed defaults were edited`, the Miku
installer was run while Evangelion was still installed. It deletes every
`GRUB_THEME=` line, including the `GRUB_THEME=""` inside Evangelion's block
in `/etc/default/grub`. Put that line back, then uninstall:

```bash
sudo sed -i '/^# The late loader selects the theme only after the exact mode succeeds\.$/a GRUB_THEME=""' /etc/default/grub
sudo eva uninstall
```

**Miku → Evangelion:** just run the Evangelion installer. Its hook overrides
Miku, and `sudo eva uninstall` later restores the Miku settings.

```bash
cd themes/Evangelion && sudo ./install.sh
```

## Notes

- **Default entry:** `GRUB_DEFAULT=0` still boots Linux. If you use a numbered
  default such as `GRUB_DEFAULT="1>2"`, the numbers after the first entry shift
  by one, because Windows is now entry 1.
- **Only the order changes.** The entries are exactly what `10_linux` and
  `30_os-prober` generate; nothing in them is edited.
- Anything else os-prober finds (other Linux installs, for example) is moved up
  with Windows.

## Uninstall

```bash
sudo rm /etc/grub.d/10_linux_windows_first
sudo chmod +x /etc/grub.d/10_linux /etc/grub.d/30_os-prober
sudo grub-mkconfig -o /boot/grub/grub.cfg
```

## Credits

- **Miku Dating Sim GRUB Theme** by [Thang1191](https://github.com/Thang1191),
  remixed from the [Matrix Morpheus GRUB Theme](https://github.com/Priyank-Adhav/Matrix-Morpheus-GRUB-Theme).
  The artwork is theirs. The upstream repo has no license file; its author
  asks that you credit them if you make something from it.
- **Evangelion** by [Aleph1-9012](https://github.com/Aleph1-9012), licensed
  under Apache-2.0 ([LICENSE](themes/Evangelion/LICENSE)). Artwork and font
  notices are in [NOTICE.md](themes/Evangelion/NOTICE.md).
- **Fantasque Sans Mono** (used for `dialog.pf2` in the Miku copy) by
  Jany Belluz, SIL Open Font License 1.1.
