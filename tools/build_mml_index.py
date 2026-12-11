#!/usr/bin/env python3
"""Build a searchable citation index from the pinned Mizar source articles."""

import argparse
from bisect import bisect_right
import json
from pathlib import Path
import re
import sqlite3

ROOT = Path(__file__).resolve().parents[1] / "third_party" / "mizar"
THEOREM = re.compile(r"(?m)^[ \t]*theorem\b")
REFERENCE = re.compile(r"\b([A-Z][A-Z0-9_]*):\s*(def\s*)?([0-9]+)\b")
LABEL = re.compile(r"^\s*([A-Za-z][A-Za-z0-9_]*)\s*:\s*")
END_STATEMENT = re.compile(r"\bproof\b|;", re.I)


def extract_article(text):
    """Return title, theorem records, and article-level library references.

    This is a source index, not a Mizar parser or independent proof checker.
    The source line is authoritative when the display statement is ambiguous.
    """
    title = next((line[2:].strip() for line in text.splitlines()
                  if line.startswith(":: ") and line[3:].strip()), "Untitled article")
    clean = re.sub(r"::[^\n]*", lambda match: " " * len(match.group()), text)
    newline_positions = [index for index, char in enumerate(clean) if char == "\n"]
    records = []
    for ordinal, match in enumerate(THEOREM.finditer(clean), 1):
        tail = clean[match.end():]
        end = END_STATEMENT.search(tail)
        if not end:
            raise ValueError(f"Theorem {ordinal} has no statement terminator")
        raw = tail[:end.start()]
        label_match = LABEL.match(raw)
        label = label_match.group(1) if label_match else None
        if label_match:
            raw = raw[label_match.end():]
        statement = " ".join(raw.split())
        statement = re.sub(r"\s+by\s+.+$", "", statement)
        if not statement:
            raise ValueError(f"Theorem {ordinal} has an empty statement")
        line = bisect_right(newline_positions, match.start()) + 1
        records.append((ordinal, label, statement, line))
    refs = []
    for match in REFERENCE.finditer(clean):
        article, definition, number = match.groups()
        target = f"{article}:def {number}" if definition else f"{article}:{number}"
        refs.append((target, bisect_right(newline_positions, match.start()) + 1))
    return title, records, refs


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--root", type=Path, default=ROOT)
    parser.add_argument("--output", type=Path)
    args = parser.parse_args()
    root = args.root.resolve()
    manifest = json.loads((root / "manifest.json").read_text())
    order = set((root / "mml.lar").read_text().split())
    output = args.output.resolve() if args.output else root / "mml.sqlite"
    temporary = output.with_name(output.name + ".part")
    temporary.unlink(missing_ok=True)
    db = sqlite3.connect(temporary)
    db.executescript("""
      PRAGMA journal_mode=DELETE;
      CREATE TABLE meta (key TEXT PRIMARY KEY, value TEXT NOT NULL);
      CREATE TABLE articles (
        name TEXT PRIMARY KEY, title TEXT NOT NULL, path TEXT NOT NULL,
        sha256 TEXT NOT NULL, bytes INTEGER NOT NULL, in_order INTEGER NOT NULL);
      CREATE TABLE theorems (
        id TEXT PRIMARY KEY, article TEXT NOT NULL, ordinal INTEGER NOT NULL,
        label TEXT, statement TEXT NOT NULL, line INTEGER NOT NULL,
        FOREIGN KEY(article) REFERENCES articles(name));
      CREATE TABLE citations (
        source_article TEXT NOT NULL, target TEXT NOT NULL, line INTEGER NOT NULL);
      CREATE INDEX theorems_article ON theorems(article, ordinal);
      CREATE INDEX citations_target ON citations(target);
      CREATE INDEX citations_source ON citations(source_article);
    """)
    for key in ("release", "source", "article_count"):
        db.execute("INSERT INTO meta VALUES (?,?)", (key, str(manifest[key])))
    theorem_count = citation_count = 0
    for filename, record in manifest["files"].items():
        name = filename[:-4].upper()
        text = (root / "mml" / filename).read_text(encoding="utf-8", errors="replace")
        title, theorems, citations = extract_article(text)
        db.execute("INSERT INTO articles VALUES (?,?,?,?,?,?)",
                   (name, title, f"mml/{filename}", record["sha256"], record["bytes"], int(filename[:-4] in order)))
        db.executemany("INSERT INTO theorems VALUES (?,?,?,?,?,?)",
                       ((f"{name}:{number}", name, number, label, statement, line)
                        for number, label, statement, line in theorems))
        db.executemany("INSERT INTO citations VALUES (?,?,?)",
                       ((name, target, line) for target, line in citations))
        theorem_count += len(theorems)
        citation_count += len(citations)
    db.execute("INSERT INTO meta VALUES (?,?)", ("theorem_count", str(theorem_count)))
    db.execute("INSERT INTO meta VALUES (?,?)", ("citation_count", str(citation_count)))
    db.commit()
    db.execute("PRAGMA optimize")
    db.close()
    temporary.replace(output)
    print(f"Indexed {manifest['article_count']} articles, {theorem_count} theorems, "
          f"{citation_count} source citations into {output}")


if __name__ == "__main__":
    main()
