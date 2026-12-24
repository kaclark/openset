"""One bounded worker per request on the OpenSet facil.io listener."""
import base64
import hashlib
import json
import os
from pathlib import Path
import re
import secrets
import sqlite3
import subprocess
import sys
import tempfile

ROOT = Path(__file__).resolve().parents[1]
sys.path[:0] = [str(ROOT / "src"), str(ROOT / "tools")]
from deduction import Kernel, Invalid, require
from model_bridge import complete


def field(request, key, limit=32768):
    value = request.get(key)
    require(isinstance(value, str) and value.strip() and "\0" not in value
            and len(value.encode()) <= limit, f"Invalid or missing {key} (maximum {limit} bytes)")
    return value


def database():
    folder = Path(os.getenv("OPENSET_STATE_DIR") or ROOT / "state")
    folder.mkdir(mode=0o700, exist_ok=True)
    db = sqlite3.connect(folder / "openset.sqlite", timeout=2)
    db.execute("PRAGMA max_page_count = 16384")
    db.execute("CREATE TABLE IF NOT EXISTS proofs(id TEXT PRIMARY KEY, source TEXT, names TEXT)")
    db.execute("CREATE TABLE IF NOT EXISTS sessions(id TEXT PRIMARY KEY, history TEXT, updated INTEGER)")
    return db


def checked(source):
    results = Kernel().run(source)
    imports = sorted({i for r in results if r["kind"] == "theorem" for i in r["imports"]})
    return dict(id=hashlib.sha256(source.encode()).hexdigest(), imports=imports,
                verdict="INHERITED" if imports else "PROVED",
                theorems=[r["name"] for r in results if r["kind"] == "theorem"], results=results)


def proofs(request, action):
    if action in ("upload", "check"):
        source = field(request, "source")
        report = checked(source)
        if action == "upload":
            with database() as db:
                db.execute("INSERT OR IGNORE INTO proofs VALUES (?,?,?)",
                           (report["id"], source, json.dumps(report["theorems"])))
        return report
    with database() as db:
        if action == "list":
            rows = db.execute("SELECT id,names FROM proofs ORDER BY rowid DESC LIMIT 50")
            return dict(proofs=[dict(id=i, theorems=json.loads(n)) for i, n in rows])
        key = field(request, "id", 64)
        require(re.fullmatch("[a-f0-9]{64}", key), "Expected full proof ID")
        row = db.execute("SELECT source FROM proofs WHERE id=?", (key,)).fetchone()
        require(row, "Unknown proof ID")
        report = checked(row[0])
        require(key == report["id"], "Stored source does not match its ID")
        return dict(**report, source=row[0])


def typeset(markdown, columns):
    """Accept Markdown with dollar math only. Never pass raw Typst to the compiler."""
    require(type(columns) is int and 1 <= columns <= 500, "Invalid column count")
    width = max(330, min(740, columns * 7))
    theme = f'''#set page(width: {width}pt, height: auto, margin: (x: 15pt, y: 13pt), fill: none)
#set text(font: "Libertinus Serif", size: 13pt, fill: rgb("e2e9ed"))
#set par(leading: 0.67em, spacing: 1.05em)
#show heading: set text(fill: rgb("f4c887"), weight: "bold")
#show strong: set text(fill: rgb("f4c887"))
#show math.equation: set text(fill: rgb("88e4cd"))
#show math.equation.where(block: true): set text(size: 15pt)
'''
    with tempfile.TemporaryDirectory() as directory:
        def run(command, data):
            process = subprocess.run(command, input=data.encode(), cwd=directory, timeout=4,
                                     env={"HOME": directory, "PATH": os.environ["PATH"], "LANG": "C.UTF-8"},
                                     stdout=subprocess.PIPE, stderr=subprocess.PIPE)
            require(process.returncode == 0, f"{command[0]} could not typeset this input")
            return process.stdout

        markup = run(["pandoc", "--sandbox", "--fail-if-warnings", "--wrap=none",
                      "-f", "markdown-raw_html-raw_tex-raw_attribute-yaml_metadata_block-auto_identifiers",
                      "-t", "typst"], markdown).decode()
        # Limit the functions Pandoc can emit. No image IO, external packages,
        # imports, raw directives or links. Typst gets an empty filesystem root.
        require(not re.search(r"(?<!\\)#(?!(?:strong|emph|scale|strike|underline|super|sub|text|linebreak)\b)", markup),
                "Unsupported markup in typeset document")
        png = run(["typst", "compile", "--root", directory, "-j", "1", "--ignore-system-fonts",
                   "--format", "png", "--ppi", "144", "-", "-"], theme + markup)
        require(png.startswith(b"\x89PNG") and len(png) < 5 * 1024**2, "Image too large")
        return base64.b64encode(png).decode()


def agent(request):
    task = field(request, "prompt", 2000)
    sid = request.get("session")
    history = []
    if sid:
        require(type(sid) is str and re.fullmatch("[a-f0-9]{48}", sid), "Invalid session")
        with database() as db:
            entry = db.execute("SELECT history FROM sessions WHERE id=?", (sid,)).fetchone()
            require(entry, "Unknown session")
            history = json.loads(entry[0])
    else:
        sid = secrets.token_hex(24)
    instructions = """Explain mathematics with precise prose and inline LaTeX dollar math.
Use double dollar math for display equations. Do not use Unicode math or raw Typst.
For requested mechanical proofs include one complete OpenSet proof fenced as openset.
The server checks it. Only claim success after receiving a verdict. Syntax example:
""" + (ROOT / "proofs/sets.typ").read_text()
    history.append({"role": "user", "content": task})
    model, reply = complete([{"role": "system", "content": instructions}] + history, request.get("token"))
    history.append({"role": "assistant", "content": reply})
    result = dict(session=sid, model=model, markdown=reply)
    block = re.search(r"^\x60{3}(?:openset|typ)\s*\n(#proof\s*\n.*?)^\x60{3}\s*$", reply, re.M | re.S)
    if block:
        try:
            result["check"] = checked(block[1])
        except Invalid as error:
            result["check"] = dict(verdict="FAILED", error=str(error))
        history.append({"role": "user", "content": "OpenSet verifier: " + json.dumps(result["check"])[:1500]})
    with database() as db:
        db.execute("DELETE FROM sessions WHERE updated < unixepoch() - 86400")
        db.execute("INSERT OR REPLACE INTO sessions VALUES (?,?,unixepoch())", (sid, json.dumps(history[-8:])))
    return result


def handle(request):
    require(isinstance(request, dict), "Expected a JSON object")
    action = field(request, "action", 20)
    if action in ("check", "upload", "get", "list"):
        return proofs(request, action)
    if action in ("demo", "ford"):
        demo = ROOT / "proofs" / ("ford-fulkerson" if action == "ford" else "max-flow-min-cut")
        result = dict(markdown=demo.with_suffix(".md").read_text(), check=checked(demo.with_suffix(".typ").read_text()))
    elif action == "render":
        result = dict(markdown=field(request, "markdown", 16000))
    elif action == "ask":
        result = agent(request)
    else:
        raise Invalid("Unknown harness action")
    if request.get("graphics", True):
        try:
            result["png"] = typeset(result["markdown"], request.get("columns", 80))
        except (ValueError, OSError, subprocess.TimeoutExpired) as error:
            result["warning"] = str(error)
    return result


if __name__ == "__main__":
    try:
        result = handle(json.loads(Path(sys.argv[1]).read_text()))
        print(json.dumps(dict(ok=True, **result), separators=(",", ":")))
    except (ValueError, OSError, sqlite3.Error, RecursionError) as error:
        print(json.dumps(dict(ok=False, error=str(error))))
