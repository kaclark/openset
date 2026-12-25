"""Integration checks for the viewer against the same HTTP listener as MCP."""
import base64
import json
import os
from pathlib import Path
import re
import select
import shutil
import subprocess
import sys
import tempfile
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
assert "png" in api("render", markdown="Call `Array#sort` to order $n$ items.")
assert not api("graph", dot="graph {" + "a" * 8192 + "}")["ok"]
assert not api("graph", dot="graph { a -- }")["ok"]
if Path(".build/typst-packages").is_dir():
    dot = 'graph "Two components" { 1 -- 2 -- 3; 4 }'
    png = api("graph", dot=dot)["png"]
    assert base64.b64decode(png)[24:26] == b"\x08\x06"
    diagram = "```dot\n" + dot + "\n```"
    assert api("render", markdown=diagram, columns=100)["png"] == png
    assert "png" in api("graph", dot='digraph { a -> b [label="#literal $5"] }')
    article = "A path and an isolated vertex.\n\n" + diagram + "\n\n```c\nint n = 4;\n```"
    entry = api("wiki_publish", title="Graph figures", question="Which vertices connect?", markdown=article)
    stream = viewer("--graphics", "kitty", "--wiki", entry["id"])
    assert stream.count(b"a=T,U=1") == 2 and b"int n = 4;" in stream and b"1 -- 2" not in stream
    assert api("wiki_get", id=entry["id"])["markdown"] == article
    assert "png" in api("render", markdown=diagram.replace("```dot", "```graphviz"))
    assert "Graphviz" in api("codex_prompt", wiki_id=entry["id"], prompt="More?")["prompt"]
    assert "Graphviz" in api("render", markdown="```dot\ngraph { a -- }\n```")["warning"]
message = (r"Let $x\in V\qquad x=x$." + "\n\n```openset\n#proof\n"
           "#theorem claim(x:V) = $ x == x $\nauto\nqed\n```\n\nThis proves $x=x$.")
chat = api("codex_reply", prompt="Prove reflexivity", markdown=message)
assert chat["check"]["verdict"] == "PROVED" and chat["markdown"] == message
assert ["png" in part for part in chat["parts"]] == [True, False, True]
assert chat["parts"][1]["source"].startswith("#proof\n#theorem claim")
assert chat["parts"][1]["language"] == "openset"

# Both wiki entries and follow-ups retain their raw code. Only the browser
# version gets Pandoc markup, and terminal colors come from the local viewer.
source = ('#include <stdio.h>\n/* two\n   lines */\n'
          'double square(double x) {\n    return x * x;\n}\n')
fence = "\x60" * 3
body = "Test $x^2$.\n\n" + fence + "c\n" + source + fence
example = api("wiki_publish", title="Code samples", question="Show code", markdown=body)
more = fence + 'python\nprint("<script>alert(1)</script>")\n' + fence
assert api("wiki_append", id=example["id"], question="Python?", markdown=more)["ok"]
web = api("wiki_get", id=example["id"], format="web")
assert web["markdown"] == body and web["followups"][0]["markdown"] == more
assert '<math' in web["html"] and 'class="sourceCode c"' in web["html"]
assert '<span class="dt">double</span>' in web["html"] and '<span class="cf">return</span>' in web["html"]
python_html = web["followups"][0]["html"]
assert 'class="sourceCode python"' in python_html and '<script>' not in python_html
assert "language tag" in api("codex_prompt", wiki_id=example["id"], prompt="More code?")["prompt"]
part = api("render", markdown=body)["parts"][-1]
assert part == {"language": "c", "source": source}
assert source.encode() in viewer("--graphics", "text", "--wiki", example["id"])
for mode in ("text", "kitty"):
    master, slave = os.openpty()
    env = dict(os.environ, TERM="xterm-kitty", COLUMNS="76")
    env.pop("TMUX", None)
    env.pop("NO_COLOR", None)
    try:
        proc = subprocess.Popen(["./openset", "--url", url, "--graphics", mode, "--wiki", example["id"]],
                                env=env, stdout=slave, stderr=subprocess.PIPE)
        data = bytearray()
        deadline = time.monotonic() + 15
        while proc.poll() is None and time.monotonic() < deadline:
            if select.select([master], [], [], .1)[0]:
                data.extend(os.read(master, 65536))
        assert proc.wait(timeout=1) == 0 and not proc.stderr.read()
        while select.select([master], [], [], 0)[0]:
            data.extend(os.read(master, 65536))
        data = data.replace(b"\r\n", b"\n")
        for token in (b"#include", b"double", b"square", b"return", b"/* two\n   lines */"):
            assert re.search(rb"\x1b\[38;2;[\d;]+m" + re.escape(token) + rb"\x1b\[0m", data), token
        assert source.encode() in re.sub(rb"\x1b\[[\d;]*m", b"", data)
        assert (b"a=T,U=1" in data) == (mode == "kitty")
    finally:
        os.close(slave)
        os.close(master)
# A real binary search answer combined quotes, boxed math, and pseudocode.
lesson = ("> The target lies in $C$.\n\n```text\nwhile left <= right:\n    return mid\n```\n\n"
          + "The candidate set shrinks.\n\n" * 70 + r"$$\boxed{O(\log n)}$$")
pages = api("render", markdown=lesson, columns=106)
assert "warning" not in pages and len(pages["parts"]) > 3
assert pages["parts"][1]["language"] == "text"
assert all("png" in part for index, part in enumerate(pages["parts"]) if index != 1)
# Longer answers can span several bounded image responses. Keep every code
# block in order, and resume on exactly the first unrendered part.
long_doc = "\n\n".join(f"Example {i} with $x$.\n\n{fence}text\nline {i} " + "x" * 1500 + "\n" + fence
                       for i in range(12))
batch = api("render", markdown=long_doc)
assert 0 < batch["next_part"] < 24
rest = api("render", markdown=long_doc, part=batch["next_part"])
assert "next_part" not in rest
combined = batch["parts"] + rest["parts"]
assert len(combined) == 24 and all("png" in p for p in combined[::2])
assert all(p["source"].startswith(f"line {i} ") for i, p in enumerate(combined[1::2]))
for cursor in (-1, 24, "1"):
    assert not api("render", markdown=long_doc, part=cursor)["ok"]
with tempfile.NamedTemporaryFile("w") as doc_file:
    doc_file.write(long_doc)
    doc_file.flush()
    stream = viewer("--graphics", "kitty", "--render", doc_file.name)
    assert stream.count(b"a=T,U=1") == 12 and stream.count(b"line 11 ") == 1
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
assert mixed["parts"][-1]["fallback"]
unrenderable = "![unrenderable](/etc/passwd)\n\n```markdown\n# Example\n```\n\nVisible $x$."
page = api("wiki_publish", title="Render fallback", question="What happens?", markdown=unrenderable)
stream = viewer("--graphics", "kitty", "--wiki", page["id"])
assert b"unrenderable" not in stream and b"# Example" in stream and b"a=T,U=1" in stream
assert api("wiki_get", id=page["id"])["markdown"] == unrenderable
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
