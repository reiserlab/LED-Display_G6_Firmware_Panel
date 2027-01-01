#!/usr/bin/env python3
"""Assemble the GitHub Pages site of the panel firmware repository.

The site carries two firmware catalogs, each a manifest.json with its images:

  /                the LEGACY catalog: release panel-fw-v1.4.0, the last one of
                   the panel-fw-v1.x series. It is what the released web
                   flasher and the released Arena Studio read, and the line
                   for 10-10 v1 rigs (their controller sends a duty cycle,
                   which the G6 series firmware does not take). It is copied
                   from that GitHub Release unchanged, every time.
  /g6-panel/       the catalog of the release being published: the "G6 panel
                   firmware" series, tags g6-panel-v<x.y.z>. One image for
                   every panel type; the controller sends a brightness range.

A Pages deploy replaces the whole site, so both are assembled on every
release. Every file is checked against the sha256 its manifest gives before
it is copied; a mismatch, a missing file or a wrong series stops the release.

    usage: assemble_pages.py <legacy_dir> <incoming_dir> <site_dir>

<legacy_dir>    the assets of release LEGACY_TAG (gh release download)
<incoming_dir>  dist/ of this release (pixi run release)
"""
from __future__ import annotations

import hashlib
import json
import shutil
import sys
from pathlib import Path

LEGACY_TAG = "panel-fw-v1.4.0"
SERIES_PREFIX = "g6-panel-v"
SERIES_DIR = "g6-panel"


def sha256(path: Path) -> str:
    h = hashlib.sha256()
    with open(path, "rb") as f:
        for chunk in iter(lambda: f.read(1 << 16), b""):
            h.update(chunk)
    return h.hexdigest()


def copy_catalog(src: Path, dest: Path, what: str) -> dict:
    """Copy manifest.json and every image it names from src to dest, checked."""
    manifest_path = src / "manifest.json"
    if not manifest_path.is_file():
        sys.exit(f"assemble-pages: {what}: no manifest.json in {src}")
    manifest = json.loads(manifest_path.read_text())
    artifacts = manifest.get("artifacts") or []
    if not artifacts:
        sys.exit(f"assemble-pages: {what}: the manifest lists no images")
    dest.mkdir(parents=True, exist_ok=True)
    for art in artifacts:
        for kind in ("uf2", "bin"):
            entry = art.get(kind)
            if not entry:
                continue
            name = entry["file"]
            if Path(name).name != name:
                sys.exit(f"assemble-pages: {what}: image name with a path: {name!r}")
            f = src / name
            if not f.is_file():
                sys.exit(f"assemble-pages: {what}: {name} is named in the manifest but missing")
            got = sha256(f)
            if got != entry.get("sha256"):
                sys.exit(f"assemble-pages: {what}: sha256 of {name} is {got}, "
                         f"the manifest says {entry.get('sha256')}")
            shutil.copyfile(f, dest / name)
    shutil.copyfile(manifest_path, dest / "manifest.json")
    return manifest


def main() -> int:
    if len(sys.argv) != 4:
        sys.exit(__doc__)
    legacy_dir, incoming_dir, site = (Path(a) for a in sys.argv[1:4])
    if site.exists() and any(site.iterdir()):
        sys.exit(f"assemble-pages: {site} is not empty")

    legacy = copy_catalog(legacy_dir, site, f"legacy catalog ({LEGACY_TAG})")
    if legacy.get("version") != LEGACY_TAG:
        sys.exit(f"assemble-pages: the legacy manifest says version {legacy.get('version')!r}, "
                 f"expected {LEGACY_TAG!r}")

    new = copy_catalog(incoming_dir, site / SERIES_DIR, "new catalog")
    version = str(new.get("version", ""))
    if not version.startswith(SERIES_PREFIX):
        sys.exit(f"assemble-pages: the new manifest says version {version!r}; "
                 f"only a {SERIES_PREFIX}* release is published to /{SERIES_DIR}/")

    (site / "index.html").write_text(f"""<!doctype html><meta charset="utf-8"><title>G6 Panel firmware</title>
<h1>G6 panel firmware artifacts</h1>
<p><b>G6 panel firmware, {version}</b> (one image for every panel type; for controllers that send a
brightness range): <a href="{SERIES_DIR}/manifest.json">{SERIES_DIR}/manifest.json</a>.</p>
<p><b>Legacy, {LEGACY_TAG}</b> (for 10-10 v1 rigs, whose controller sends a duty cycle; what the
released web flasher and Arena Studio read): <a href="manifest.json">manifest.json</a>.</p>
<p>Served same-origin for the
<a href="https://reiserlab.github.io/webDisplayTools/flasher/">WebUSB panel flasher</a>;
the <code>g6-flash</code> CLI pulls from the GitHub Releases instead.</p>
""")
    print(f"assemble-pages: / = {LEGACY_TAG}, /{SERIES_DIR}/ = {version}")
    for p in sorted(site.rglob("*")):
        if p.is_file():
            print(f"  {p.relative_to(site)}  {p.stat().st_size} bytes")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
