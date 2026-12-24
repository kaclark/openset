"""Integration checks for the viewer against the same HTTP listener as MCP."""
import base64
import json
import os
from pathlib import Path
import re
import shutil
import subprocess
import sys
import time
import zlib
from urllib.request import Request, urlopen

url = "http://127.0.0.1:" + sys.argv[1]


def api(action, **options):
    data = json.dumps(dict(action=action, **options)).encode()
    with urlopen(Request(url + "/api/harness", data, {"Content-Type": "application/json"})) as response:
        return json.load(response)


def viewer(*args):
    env = os.environ.copy()
    env.pop("TMUX", None)
    return subprocess.check_output(["./openset", "--url", url, *args], env=env)


proof = Path("proofs/max-flow-min-cut.typ").read_text()
record = api("check", source=proof)
assert record["ok"] and record["verdict"] == "PROVED"
assert api("get", id=record["id"])["source"] == proof
assert not api("upload", source=proof.replace("auto good hf", "auto hf"))["ok"]
assert not api("check", source="#cite MIZAR:GLIB_005:19")["ok"]
assert not api("unknown")["ok"]
assert dict(ok=True, **api("demo", graphics=False)["check"]) == record
assert api("ford", graphics=False)["check"]["imports"] == ["GLIB_005:12", "GLIB_005:17", "GLIB_005:19"]
assert b"PROVED" in viewer("--check", "proofs/sets.typ")
assert b"INHERITED" in viewer("--ford")
plain = viewer("--graphics", "text", "--demo")
assert b"\x1b" not in plain and b"\\subseteq" in plain
if not (shutil.which("pandoc") and shutil.which("typst")):
    print("harness tests passed (graphics tests require Pandoc and Typst)")
    sys.exit(0)

doc = api("render", markdown=r"Let $A\subseteq V$ and $x\in A$.", columns=72)
assert "png" in doc and base64.b64decode(doc["png"]).startswith(b"\x89PNG"), doc.get("warning")
assert "png" not in api("render", markdown="![secret](/etc/passwd)")
assert b"\x1b]1337;File=inline=1;" in viewer("--graphics", "iterm", "--ford")
graphics = viewer("--graphics", "kitty", "--demo")
packets = re.findall(rb"\x1b_G([^;]+);(.*?)\x1b\x5c", graphics)
assert len(packets) > 1 and b"U=1" in packets[0][0] and b"m=0" in packets[-1][0]
png = base64.b64decode(b"".join(b for _, b in packets), validate=True)
assert png.startswith(b"\x89PNG") and png[24:26] == b"\x08\x06"  # 8-bit RGBA
# The top-left pixel is in the page margin. Every PNG filter leaves the
# first pixel of the first row unchanged, following the one-byte filter tag.
first = zlib.decompressobj().decompress(png[png.index(b"IDAT") + 4:], 5)
assert first[4] == 0, "Kitty should show the terminal background through the margin"
assert "\U0010eeee".encode() in graphics and b"\x1b[?1049" not in graphics
if shutil.which("tmux"):
    # Use a private tmux server. Confirm that image cells land in actual
    # scrollback, including their marks, instead of a cursor-position overlay.
    prefix = ["tmux", "-L", "openset-test-" + str(os.getpid()), "-f", "/dev/null"]
    command = f"tmux set -p allow-passthrough on; ./openset --url {url} --graphics kitty --ford; echo DONE; sleep 15"
    try:
        subprocess.run(prefix + ["new-session", "-d", "-x", "83", "-y", "9", command], check=True)
        for _ in range(70):
            history = subprocess.check_output(prefix + ["capture-pane", "-p", "-S", "-"]).decode()
            if "DONE" in history:
                break
            time.sleep(.1)
        assert "INHERITED" in history and len(history.splitlines()) > 9
        assert "\U0010eeee\u0305\u0305" in history.splitlines()[0]
    finally:
        subprocess.run(prefix + ["kill-server"], stderr=subprocess.DEVNULL)
print("harness and terminal graphics tests passed")
