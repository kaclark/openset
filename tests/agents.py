#!/usr/bin/env python3
"""Check that each multi-agent demo is a real executable transcript."""

import json
from pathlib import Path
import subprocess

root = Path(__file__).resolve().parents[1]
demos = json.loads((root / "web/agent-demos.json").read_text())
assert {demo["id"] for demo in demos} == {"squares", "relations", "citations"}
for demo in demos:
    source = "\n".join((root / "web" / turn["file"].lstrip("/")).read_text()
                       for turn in demo["turns"])
    assert all("#let say =" in (root / "web" / turn["file"].lstrip("/")).read_text()
               and "#let reason =" in (root / "web" / turn["file"].lstrip("/")).read_text()
               for turn in demo["turns"])
    evaluated = subprocess.run([str(root / "settyp"), "-"], input=source, text=True, capture_output=True)
    checked = subprocess.run([str(root / "settyp"), "--prove", "-"], input=source, text=True, capture_output=True)
    assert evaluated.returncode == checked.returncode == 0, (demo["id"], evaluated.stderr, checked.stderr)
    if demo["id"] == "squares":
        assert "{4, 16}" in evaluated.stdout and checked.stdout.count("VERDICT VERIFIED") == 3
    elif demo["id"] == "relations":
        assert '{["Spock"]}' in evaluated.stdout and "VERDICT VERIFIED" in checked.stdout
    else:
        assert "VERDICT EXTERNAL" in checked.stdout and "VERDICT PROVED" in checked.stdout
print("agent demo tests passed")
