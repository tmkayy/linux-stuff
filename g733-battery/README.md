# g733-battery

Accurate battery level for the **Logitech G733** wireless headset on Linux.


## Requirements

- [HeadsetControl](https://github.com/Sapd/HeadsetControl) (`headsetcontrol` on your `PATH`)
- Python 3

## Install

```bash
install -Dm755 g733-battery ~/.local/bin/g733-battery
```

## Usage

```console
$ g733-battery
G733 96% · ~36h left
$ g733-battery --short
96%
$ g733-battery --json
{"state": "on", "percent": 96, "hours_left": 36.2, "voltage_mv": 3850}
```

States: `on`, `charging`, `off` (dongle connected, headset off), `no_device`.
With `--short`, those print as the percentage, `⚡57%` (or just `⚡` when no
estimate is possible), `off` and `—`.

For a panel widget (for example KDE's Command Output widget):

```bash
echo "🔋$(~/.local/bin/g733-battery --short)"
```

## Notes

- **While charging** the voltage is meaningless (it jumps to ~3965 mV within
  minutes), so the level is **estimated** from the last reading before you plugged
  in plus the time spent charging (`⚡57%`, `G733 charging ~57%`). This needs a
  reading from the 30 minutes before plugging in, so run it regularly (a panel
  widget does that). Without one it shows just `⚡`. The last reading is kept in
  `~/.cache/g733-battery.json`.
- **Right after unplugging** the voltage takes ~15 minutes to settle and reads
  high; during that time it shows at most the charging estimate.
- The curve was measured on **one headset**. Batteries age and vary, so yours may
  differ by a few percent. The low end is the least certain: the exact voltage
  where the headset shuts off (~3.45 V) is estimated.

## Calibrating for your own headset

The `logger/` folder has a script and a systemd user timer that record the
voltage every 2 minutes to `~/.local/share/g733-battery/log.csv` (needs `jq`).

```bash
install -Dm755 logger/g733-battery-log ~/.local/bin/g733-battery-log
install -Dm644 logger/g733-battery-log.{service,timer} -t ~/.config/systemd/user/
systemctl --user daemon-reload
systemctl --user enable --now g733-battery-log.timer
```

Charge the headset to full, unplug it, and use it until it shuts off. The
settled voltage after unplugging is your 100%, the last reading before shutoff is
your 0%, and the time between readings gives the curve in between. Update
`CURVE` and `FULL_HOURS` in `g733-battery` with your numbers.

Stop logging with:

```bash
systemctl --user disable --now g733-battery-log.timer
```
