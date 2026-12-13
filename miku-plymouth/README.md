# MikuPlymouth

Animated Hatsune Miku boot splash for Plymouth (the screen between GRUB and
the login screen).

- Upstream: <https://github.com/Thang1191/MikuPlymouth> by Thang1191
- Local copy: [`MikuPlymouth/`](MikuPlymouth/) (unchanged from upstream)
- Animations by [@x_cast_x](https://twitter.com/x_cast_x) on Twitter

> [!NOTE]
> **Disclaimer.** This is not my project. [`MikuPlymouth/`](MikuPlymouth/) is
> an unmodified copy of Thang1191's repo, kept here as a backup with my notes.
> All credit goes to Thang1191, and the animations belong to their artist,
> [@x_cast_x](https://twitter.com/x_cast_x). The upstream repo has no license
> file, so the artwork's rights stay with its owners. For the official
> version, use the upstream link.
>
> The installer rebuilds your initramfs; keep a live USB handy in case a boot
> breaks. Use at your own risk.

## How it works

The repo has a pool of 37 animation clips. The installer picks 10 at random,
installs them as the `MikuPlymouth` Plymouth theme and rebuilds the initramfs.
Each boot shuffles which of those 10 plays. Only 10 are installed at a time
because every frame is loaded into RAM and the initramfs at boot.

## Requirements

- `plymouth` (with its script plugin; on Arch/CachyOS it's part of the
  `plymouth` package)
- Plymouth enabled in your boot: the `plymouth` hook in `/etc/mkinitcpio.conf`
  and `splash` in `GRUB_CMDLINE_LINUX_DEFAULT`. CachyOS has both by default.

## Install

From this folder:

```bash
cd MikuPlymouth
sudo ./install.sh
```

Or from upstream:

```bash
git clone https://github.com/Thang1191/MikuPlymouth ~/software/MikuPlymouth
cd ~/software/MikuPlymouth
sudo ./install.sh
```

Run it from inside the folder: it looks for `miku_plymouth_clip_pool` in the
current directory. Reboot to see it.

## Daily clip rotation (what I use)

A systemd timer reruns the installer 1 minute after every boot and every 24
hours, so over time you see all 37 clips. It needs a permanent copy in `/opt`:

```bash
sudo cp -r MikuPlymouth /opt/    # run from this folder, or use your clone
sudo cp /opt/MikuPlymouth/miku-rotate.service /opt/MikuPlymouth/miku-rotate.timer /etc/systemd/system/
sudo systemctl daemon-reload
sudo systemctl enable --now miku-rotate.timer
```

Check it:

```bash
systemctl list-timers miku-rotate.timer
journalctl -u miku-rotate.service
```

While it runs it blocks shutdown for a short time (`systemd-inhibit`) so the
initramfs isn't left half-written.

## Customising

- **Only some clips:** delete the clips you don't want from
  `/opt/MikuPlymouth/miku_plymouth_clip_pool/` (or the clone, if you don't use
  the timer).
- **Fixed clips:** in `install.sh`, replace the `selected_clips=$(... shuf ...)`
  line with e.g. `selected_clips="clip002 clip015 clip021"`.
- **Low-end PC / black screen:** lower `pick_count=10` in `install.sh`.

## Uninstall

```bash
sudo systemctl disable --now miku-rotate.timer
sudo rm /etc/systemd/system/miku-rotate.service /etc/systemd/system/miku-rotate.timer
sudo plymouth-set-default-theme -R cachyos-bootanimation
sudo rm -rf /usr/share/plymouth/themes/MikuPlymouth /opt/MikuPlymouth
```

`cachyos-bootanimation` is the CachyOS default; `plymouth-set-default-theme -l`
lists the themes you have. `-R` rebuilds the initramfs.
