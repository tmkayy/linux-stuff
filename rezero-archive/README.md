# rezero-archive

Keeps a personal offline copy of one series on
[Eminent Translations](https://eminenttranslations.com) and updates it
automatically when chapters are added or edited.

- Reads the site's `sitemap.xml` and downloads only pages whose last-modified
  date changed. A run with nothing new takes about a second.
- Removes the JavaScript and rewrites links, styles and images so the copy
  works offline. Cover images are downloaded from the CDN as their original
  files.
- Commits every update to a local git repo, so earlier versions of a chapter
  are kept, and keeps chapters that disappear from the site.
- Waits 1.5 s between requests and sends an honest user agent.

The downloaded pages are for your own offline reading: don't re-host them.
`site/` and `state.json` are git-ignored here for that reason.

## Requirements

Python 3 (standard library only) and git.

## Install

```bash
mkdir -p ~/software/rezero-archive
cp update.py ~/software/rezero-archive/
git -C ~/software/rezero-archive init
python3 ~/software/rezero-archive/update.py   # first clone, ~5 min
```

Update automatically every 6 hours (edit the paths in the `.service` file if
you used a different folder):

```bash
cp systemd/rezero-archive.{service,timer} ~/.config/systemd/user/
systemctl --user daemon-reload
systemctl --user enable --now rezero-archive.timer
loginctl enable-linger   # optional: also run while logged out
```

## Usage

Open `~/software/rezero-archive/site/index.html` in a browser.

```bash
systemctl --user start rezero-archive.service           # update now
journalctl --user -u rezero-archive.service -n 20       # recent logs
python3 update.py --full        # re-download every page
python3 update.py --reprocess   # re-apply image rewriting to saved pages
```

To mirror a different series, change `SERIES` at the top of `update.py` to
the slug from its URL (`/series/<slug>`).
