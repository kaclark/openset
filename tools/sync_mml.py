#!/usr/bin/env python3
"""Fetch a pinned, complete Mizar Mathematical Library source release."""

import argparse
import concurrent.futures
import hashlib
from html.parser import HTMLParser
import json
from pathlib import Path
import re
import sys
import time
from urllib.request import Request, urlopen

RELEASE = "8.1.15_5.106.1517"
HOST = "https://mizar.uwb.edu.pl/version"
ROOT = Path(__file__).resolve().parents[1] / "third_party" / "mizar"
LICENSES = ("COPYING.CC-BY-SA", "COPYING.GPL", "COPYING.interpretation")


class Links(HTMLParser):
    def __init__(self):
        super().__init__()
        self.hrefs = []

    def handle_starttag(self, tag, attrs):
        if tag == "a":
            self.hrefs.extend(value for key, value in attrs if key == "href")


def fetch(url):
    for attempt in range(3):
        try:
            with urlopen(Request(url, headers={"User-Agent": "openset-mml-sync/1"}), timeout=40) as response:
                return response.read()
        except Exception:
            if attempt == 2:
                raise
            time.sleep(attempt + 1)


def digest(data):
    return hashlib.sha256(data).hexdigest()


def save(path, data):
    path.parent.mkdir(parents=True, exist_ok=True)
    temporary = path.with_name(path.name + ".part")
    temporary.write_bytes(data)
    temporary.replace(path)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--release", default=RELEASE)
    parser.add_argument("--out", type=Path, default=ROOT)
    args = parser.parse_args()
    if not re.fullmatch(r"[0-9.]+_[0-9.]+", args.release):
        parser.error("release must be a versioned Mizar directory")
    base = f"{HOST}/{args.release}/"
    links = Links()
    links.feed(fetch(base + "mml/").decode("latin-1"))
    names = sorted({link for link in links.hrefs if re.fullmatch(r"[a-z0-9_]+\.miz", link)})
    if len(names) < 1000:
        raise SystemExit(f"Only {len(names)} articles found; refusing an incomplete library")

    output = args.out.resolve()
    order = fetch(base + "mml.lar")
    save(output / "mml.lar", order)
    ordered_names = order.decode("ascii").split()
    missing = set(ordered_names) - {name[:-4] for name in names}
    if missing:
        raise SystemExit(f"Release order contains missing articles: {sorted(missing)[:5]}")
    for name in LICENSES:
        save(output / "licenses" / name, fetch(base + "doc/" + name))

    hashes = {}
    sizes = {}

    def acquire(name):
        path = output / "mml" / name
        if path.exists():
            data = path.read_bytes()
        else:
            data = fetch(base + "mml/" + name)
            save(path, data)
        if b"environ" not in data or b"begin" not in data:
            raise ValueError(f"{name} is not a complete Mizar article")
        return name, digest(data), len(data)

    with concurrent.futures.ThreadPoolExecutor(max_workers=8) as pool:
        for index, (name, sha, size) in enumerate(pool.map(acquire, names), 1):
            hashes[name] = sha
            sizes[name] = size
            if index % 100 == 0 or index == len(names):
                print(f"{index}/{len(names)} articles", file=sys.stderr, flush=True)

    manifest = {
        "release": args.release,
        "source": base,
        "article_count": len(names),
        "ordered_article_count": len(ordered_names),
        "extra_articles": sorted({name[:-4] for name in names} - set(ordered_names)),
        "source_bytes": sum(sizes.values()),
        "mml_lar_sha256": digest(order),
        "files": {name: {"sha256": hashes[name], "bytes": sizes[name]} for name in names},
    }
    save(output / "manifest.json", (json.dumps(manifest, indent=2, sort_keys=True) + "\n").encode())
    print(f"MML {args.release}: {len(names)} articles, {sum(sizes.values()):,} bytes", file=sys.stderr)


if __name__ == "__main__":
    main()
