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
    env.pop("OPENSET_FONT", None)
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
assert api("binary", graphics=False)["check"]["theorems"] == ["prune", "exhausted"]
assert b"PROVED  prune, exhausted" in viewer("--binary")
assert b"PROVED" in viewer("--check", "proofs/sets.typ")
assert b"INHERITED" in viewer("--ford")
plain = viewer("--graphics", "text", "--demo")
assert b"\x1b" not in plain and b"\\subseteq" in plain
catalog = api("fonts")
assert catalog["font"] == catalog["default"] == "libertinus-serif"
assert catalog["fonts"]["jetbrains-mono"] == "JetBrains Mono"
assert b"JetBrains Mono  (current)" in viewer("--font", "JetBrains Mono", "--list-fonts")
for invalid in (None, [], "/etc/passwd", 'bad")\n#read("x")'):
    assert not api("render", markdown="hello", font=invalid)["ok"]
assert not api("codex_prompt", prompt="hello", font="unknown")["ok"]
if not (shutil.which("pandoc") and shutil.which("typst")):
    print("harness tests passed (graphics tests require Pandoc and Typst)")
    sys.exit(0)

doc = api("render", markdown=r"Let $A\subseteq V$ and $x\in A$.", columns=72)
assert "png" in doc and base64.b64decode(doc["png"]).startswith(b"\x89PNG"), doc.get("warning")
sample = r"Let $A\subseteq V$ and $x\in A$."
images = {key: api("render", markdown=sample, columns=72, font=key)["png"] for key in catalog["fonts"]}
assert len(set(images.values())) == len(images) and doc["png"] == images[catalog["default"]]
assert api("render", markdown=sample, columns=72, font="JetBrains Mono")["png"] == images["jetbrains-mono"]

# Change fonts mid-conversation. The previous answer should be redrawn
# exactly once, with no model call or second proof check.
master, slave = os.openpty()
try:
    env = dict(os.environ, OPENSET_FONT="new-computer-modern", COLUMNS="73")
    env.pop("TMUX", None)
    os.write(master, b"/fonts\n/ford\n/font JetBrains Mono\n/fonts\n/quit\n")
    output = subprocess.check_output(["./openset", "--url", url, "--graphics", "kitty"],
                                     env=env, stdin=slave, timeout=15)
    assert b"New Computer Modern  (current)" in output and b"JetBrains Mono  (current)" in output
    assert output.count(b"INHERITED") == 1
    packets = re.findall(rb"\x1b_G([^;]+);(.*?)\x1b\x5c", output)
    pages = []
    for header, data in packets:
        if b"U=1" in header:
            pages.append(b"")
        pages[-1] += data
    assert pages == [api("ford", font=font, columns=72)["png"].encode()
                     for font in ("new-computer-modern", "jetbrains-mono")]
finally:
    os.close(slave)
    os.close(master)
assert "png" not in api("render", markdown="![secret](/etc/passwd)")
message = (r"Let $x\in V\qquad x=x$." + "\n\n```openset\n#proof\n"
           "#theorem claim(x:V) = $ x == x $\nauto\nqed\n```\n\nThis proves $x=x$.")
chat = api("codex_reply", prompt="Prove reflexivity", markdown=message)
assert chat["check"]["verdict"] == "PROVED" and chat["markdown"] == message
assert ["png" in part for part in chat["parts"]] == [True, False, True]
assert chat["parts"][1]["source"].startswith("#proof\n#theorem claim")
assert chat["parts"][1]["language"] == "openset"
# A real binary search answer combined quotes, boxed math, and pseudocode.
lesson = ("> The target lies in $C$.\n\n```text\nwhile left <= right:\n    return mid\n```\n\n"
          + "The candidate set shrinks.\n\n" * 70 + r"$$\boxed{O(\log n)}$$")
pages = api("render", markdown=lesson, columns=106)
assert "warning" not in pages and len(pages["parts"]) > 3
assert pages["parts"][1]["language"] == "text"
assert all("png" in part for index, part in enumerate(pages["parts"]) if index != 1)
# Horizontal rules between proofs must not turn surrounding math into text.
induction = ("# Strong induction\n\nAssume $P(k)$ for $k<n$.\n\n"
             + "\n\n".join(f"---\n\n# Proof {n}\n\n" + "Use $P(n-1)$.\n\n" * 10
                            for n in range(1, 4))
             + "---\n\n# Conclusion\n\n$$P(n)$$")
rendered = api("render", markdown=induction, font="jetbrains-mono", columns=106)
assert "warning" not in rendered and all("png" in p for p in rendered["parts"])
assert "".join(p["markdown"] for p in rendered["parts"]) == induction
mixed = api("render", markdown=lesson + "\n\n```python\npass\n```\n\n![secret](/etc/passwd)")
assert "warning" in mixed and "png" in mixed["parts"][0] and "png" not in mixed["parts"][-1]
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
    command = f'./openset --url {url} --graphics kitty --ford; echo DONE; sleep 15'
    try:
        subprocess.run(prefix + ["new-session", "-d", "-x", "83", "-y", "9", "sleep 15"], check=True)
        # Only the viewer pane has passthrough. Its launcher may still have focus.
        pane = subprocess.check_output(prefix + ["new-window", "-dP", "-F", "#{pane_id}", command],
                                       text=True).strip()
        for _ in range(70):
            history = subprocess.check_output(prefix + ["capture-pane", "-t", pane, "-p", "-S", "-"]).decode()
            if "DONE" in history:
                break
            time.sleep(.1)
        assert "INHERITED" in history and len(history.splitlines()) > 9
        assert "\U0010eeee\u0305\u0305" in history.splitlines()[0]
        assert not subprocess.check_output(prefix + ["show-options", "-pv", "-t", pane, "allow-passthrough"]).strip()
        assert subprocess.check_output(prefix + ["show-options", "-Apv", "allow-passthrough"]).strip() == b"off"
    finally:
        subprocess.run(prefix + ["kill-server"], stderr=subprocess.DEVNULL)
print("harness and terminal graphics tests passed")
