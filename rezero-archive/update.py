#!/usr/bin/env python3
"""Incremental local mirror of one Eminent Translations series.

Reads the site's sitemap, downloads only pages whose <lastmod> changed since
the last run, rewrites links so the copy browses offline, and commits every
change to git so earlier versions of a chapter are kept.

Usage: python3 update.py [--full]
"""
import hashlib
import json
import os
import re
import subprocess
import sys
import time
import urllib.error
import urllib.parse
import urllib.request
from pathlib import Path

SITE = "https://eminenttranslations.com"
SERIES = "rezero-starting-life-in-another-world-wn"
DELAY = 1.5  # seconds between requests: be gentle with a small fan site
UA = "personal-archive/1.0 (single-series offline mirror)"

ROOT = Path(__file__).resolve().parent
OUT = ROOT / "site"
STATE = ROOT / "state.json"


def log(*a):
    print(time.strftime("%H:%M:%S"), *a, flush=True)


def fetch(url, retries=3):
    for i in range(retries):
        try:
            req = urllib.request.Request(url, headers={"User-Agent": UA})
            with urllib.request.urlopen(req, timeout=60) as r:
                return r.read()
        except urllib.error.HTTPError as e:
            if e.code == 404:
                return None
            err = e
        except Exception as e:  # network hiccup
            err = e
        time.sleep(5 * (i + 1))
    raise RuntimeError(f"failed to fetch {url}: {err}")


def local_path(path):
    """Site path (/reader/...) -> file under OUT."""
    path = path.split("#")[0].split("?")[0].strip("/")
    return OUT / path / "index.html" if path else OUT / "index.html"


def rel(from_file, to_file):
    return os.path.relpath(to_file, from_file.parent).replace(os.sep, "/")


ASSET_RE = re.compile(r'(href|src)="(/_next/static/[^"]+\.(?:css|webp|png|jpg|jpeg|gif|svg|woff2?))"')
LINK_RE = re.compile(r'(href|src)="(/[^"]*)"')
SCRIPT_RE = re.compile(r"<script\b[^>]*>.*?</script>|<script\b[^>]*/>|<link[^>]+rel=\"(?:preload|modulepreload)\"[^>]*as=\"script\"[^>]*>", re.S | re.I)


def save_asset(path):
    dest = OUT / path.lstrip("/")
    if not dest.exists():  # hashed filenames never change content
        data = fetch(SITE + path)
        time.sleep(DELAY)
        if data is not None:
            dest.parent.mkdir(parents=True, exist_ok=True)
            dest.write_bytes(data)
            if path.endswith(".css"):  # fonts/images referenced from CSS
                for ref in set(re.findall(r'url\((/_next/static/[^)"\']+)\)', data.decode("utf-8", "ignore"))):
                    save_asset(ref)
    return dest


OFFLINE_JS = "offline.js"  # small replacement for the stripped controls (filters, jumps, search)


def install_offline_js():
    src = ROOT / OFFLINE_JS
    if src.exists():
        (OUT / OFFLINE_JS).write_bytes(src.read_bytes())


def add_offline_js(html, page_file):
    if f'/{OFFLINE_JS}"' in html or f'"{OFFLINE_JS}"' in html:
        return html
    tag = f'<script src="{rel(page_file, OUT / OFFLINE_JS)}" defer></script>'
    i = html.rfind("</body>")
    return html[:i] + tag + html[i:] if i >= 0 else html + tag


def process(html, page_file):
    # Strip JS: the server-rendered text is complete, and hydration breaks offline.
    # offline.js then restores the interactive controls.
    html = add_offline_js(SCRIPT_RE.sub("", html), page_file)

    def asset(m):
        dest = save_asset(m.group(2))
        return f'{m.group(1)}="{rel(page_file, dest)}"'

    html = ASSET_RE.sub(asset, html)

    def link(m):
        attr, path = m.group(1), m.group(2)
        if path.startswith("//") or path.startswith("/_next/static/") and not path.endswith(".js"):
            return m.group(0)
        bare = path.split("#")[0]
        frag = path[len(bare):]
        if bare.startswith(f"/reader/{SERIES}/") or bare.rstrip("/") == f"/series/{SERIES}":
            return f'{attr}="{rel(page_file, local_path(bare))}{frag}"'
        return f'{attr}="{SITE}{path}"'  # everything else points at the live site

    return localize_images(LINK_RE.sub(link, html), page_file)


IMG_RE = re.compile(r"<img\b[^>]*>", re.I)
SRCSET_RE = re.compile(r'\s(?:srcSet|srcset)="[^"]*"')
SRC_RE = re.compile(r'\ssrc="([^"]*)"')
_failed = set()


def original_image_url(src):
    """Undo Next's resizer (/_next/image?url=X&w=..) to get the original file X."""
    src = src.replace("&amp;", "&")
    if "/_next/image?" in src:
        q = urllib.parse.parse_qs(urllib.parse.urlsplit(src).query)
        if "url" in q:
            src = q["url"][0]
    if src.startswith("/"):
        src = SITE + src
    return src if src.startswith("http") else None


def save_image(url):
    """Download an image once into site/img/<host>/<path>; return its file or None."""
    parts = urllib.parse.urlsplit(url)
    if not parts.netloc.endswith("eminenttranslations.com"):
        return None  # leave third-party images live
    name = parts.path.lstrip("/") or "index"
    if parts.query:
        name += "_" + hashlib.sha1(parts.query.encode()).hexdigest()[:8]
    dest = OUT / "img" / parts.netloc / name
    if dest.exists():
        return dest
    if url in _failed:
        return None
    data = fetch(url)
    time.sleep(DELAY)
    if data is None:
        _failed.add(url)
        return None
    dest.parent.mkdir(parents=True, exist_ok=True)
    dest.write_bytes(data)
    return dest


def localize_images(html, page_file):
    def img(m):
        tag = m.group(0)
        s = SRC_RE.search(tag)
        if not s or s.group(1).startswith(("../", "img/", "data:")):
            return tag  # already local
        url = original_image_url(s.group(1))
        dest = save_image(url) if url else None
        if dest is None:
            return tag
        tag = SRCSET_RE.sub("", tag)
        return SRC_RE.sub(lambda _: f' src="{rel(page_file, dest)}"', tag, count=1)

    html = IMG_RE.sub(img, html)
    # <picture><source srcSet="/_next/image?..."> would override the local <img> on small screens
    return re.sub(r'<source\b[^>]*srcSet="[^"]*/_next/image\?[^"]*"[^>]*/?>', "", html, flags=re.I)


def reprocess_local():
    """Apply image localization and offline.js to already-saved pages without refetching them."""
    pages = list(OUT.rglob("index.html"))
    for i, page in enumerate(pages, 1):
        if "img" in page.relative_to(OUT).parts[:1]:
            continue
        old = page.read_text("utf-8")
        new = add_offline_js(localize_images(old, page), page)
        if new != old:
            page.write_text(new, "utf-8")
        if i % 20 == 0:
            log(f"reprocessed {i}/{len(pages)}")


def fix_css_urls():
    for css in (OUT / "_next").rglob("*.css"):
        t = css.read_text("utf-8", "ignore")
        n = re.sub(r"url\((/_next/static/[^)\"']+)\)", lambda m: f"url({rel(css, OUT / m.group(1).lstrip('/'))})", t)
        if n != t:
            css.write_text(n, "utf-8")


def main():
    full = "--full" in sys.argv
    if "--reprocess" in sys.argv:
        install_offline_js()
        reprocess_local()
        subprocess.run(["git", "-C", str(ROOT), "add", "-A"], check=True)
        subprocess.run(["git", "-C", str(ROOT), "commit", "-q", "-m", "Localize images"], check=False)
        log("done reprocessing")
        return
    state = json.loads(STATE.read_text()) if STATE.exists() else {}

    sm = fetch(f"{SITE}/sitemap.xml").decode()
    entries = dict(re.findall(r"<loc>([^<]+)</loc>\s*<lastmod>([^<]+)</lastmod>", sm))
    wanted = {u: lm for u, lm in entries.items()
              if f"/reader/{SERIES}/" in u or u.rstrip("/") == f"{SITE}/series/{SERIES}"}
    if not wanted:
        sys.exit("no pages for this series in sitemap; site layout may have changed")

    todo = [u for u, lm in wanted.items() if full or state.get(u, {}).get("lastmod") != lm
            or not local_path(u[len(SITE):]).exists()]
    # The series index lists chapters; refresh it whenever anything changed.
    idx = f"{SITE}/series/{SERIES}"
    if todo and idx not in todo:
        todo.insert(0, idx)
    log(f"{len(wanted)} pages in sitemap, {len(todo)} new/changed")

    changed = []
    for i, url in enumerate(todo, 1):
        raw = fetch(url)
        time.sleep(DELAY)
        if raw is None:
            log("404 (kept old copy):", url)
            continue
        page = local_path(url[len(SITE):])
        page.parent.mkdir(parents=True, exist_ok=True)
        html = process(raw.decode("utf-8", "replace"), page)
        digest = hashlib.sha256(html.encode()).hexdigest()
        if state.get(url, {}).get("sha") != digest:
            page.write_text(html, "utf-8")
            changed.append(url)
        state[url] = {"lastmod": wanted.get(url, ""), "sha": digest}
        log(f"[{i}/{len(todo)}]", url[len(SITE):])
    fix_css_urls()
    install_offline_js()

    # Removed upstream? keep the local copy, just note it.
    gone = [u for u in state if u not in wanted and u != idx]
    for u in gone:
        log("no longer in sitemap (local copy kept):", u)

    # Top-level redirect into the series page
    (OUT / "index.html").write_text(
        f'<meta http-equiv="refresh" content="0; url=series/{SERIES}/index.html">', "utf-8")
    STATE.write_text(json.dumps(state, indent=1, sort_keys=True))

    if changed:
        subprocess.run(["git", "-C", str(ROOT), "add", "-A"], check=True)
        msg = f"Update {len(changed)} page(s)\n\n" + "\n".join(u[len(SITE):] for u in changed)
        subprocess.run(["git", "-C", str(ROOT), "commit", "-q", "-m", msg], check=False)
    log(f"done: {len(changed)} page(s) changed")


if __name__ == "__main__":
    main()
