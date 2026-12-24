#!/usr/bin/env python3
"""Exercise the configured model proposal API with a local fake provider."""

from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
import json
import os
from pathlib import Path
import select
import socket
import subprocess
import tempfile
import threading
import time
from urllib.request import Request, urlopen


def free_port():
    with socket.socket() as sock:
        sock.bind(("127.0.0.1", 0))
        return sock.getsockname()[1]


class Provider(BaseHTTPRequestHandler):
    calls = []

    def do_POST(self):
        body = json.loads(self.rfile.read(int(self.headers["Content-Length"])))
        self.calls.append((self.path, body, self.headers.get("Authorization")))
        source = '#let say = $ "A model proposed this." $\n#let reason = $ "The finite check can validate it." $\n#theorem one = $ 1 = 1 $\n#eval $ say $\n#eval $ reason $'
        if "inline LaTeX" in body["messages"][0]["content"]:
            formula = "False" if body["messages"][-1]["content"] == "wrong" else "x == x"
            source = f"Claim about $x$.\n\n\x60\x60\x60openset\n#proof\n#theorem claim(x:V) = $ {formula} $\nauto\nqed\n\x60\x60\x60"
        response = {"message": {"content": source}} if self.path == "/ollama" else {"choices": [{"message": {"content": source}}]}
        data = json.dumps(response).encode()
        self.send_response(200)
        self.send_header("Content-Type", "application/json")
        self.send_header("Content-Length", str(len(data)))
        self.end_headers()
        self.wfile.write(data)

    def log_message(self, *_args):
        pass


def request(url, payload=None):
    body = json.dumps(payload).encode() if payload is not None else None
    with urlopen(Request(url, data=body, headers={"Content-Type": "application/json"} if body else {}), timeout=5) as response:
        return json.load(response)


def live_chat(viewer, env, folder):
    """Hold the fake reply open until the viewer has drawn its partial text."""
    gate = Path(folder) / "gate"
    master, slave = os.openpty()
    env = dict(env, TERM="xterm-256color", GATE=str(gate))
    env.pop("NO_COLOR", None)
    proc = subprocess.Popen(viewer + ["--ask", "$(echo probe)"], env=env, stdout=slave, stderr=slave)
    data = b""
    try:
        while b"Streaming" not in data:
            assert select.select([master], [], [], 4)[0], data[-200:]
            data += os.read(master, 8192)
        assert b"Checking" in data and b"Codex is answering" in data
        assert b"\x1b[38;2;" in data and b"PROVED" not in data
        gate.touch()
        while b"PROVED" not in data:
            assert select.select([master], [], [], 4)[0], data[-200:]
            data += os.read(master, 8192)
        assert proc.wait(timeout=4) == 0
        assert b"\x1b]52" not in data and b"private log" not in data and b"\x1b[?1049" not in data
        assert b"\x1b[38;2;244;200;135m#theorem" in data and b"\x1b[38;2;136;228;205mPROVED" in data
    finally:
        gate.touch()
        if proc.poll() is None:
            proc.terminate()
            proc.wait(timeout=4)
        os.close(slave)
        os.close(master)


def viewer_chat(base, env, folder, server_session):
    """Exercise both routes without using the developer's login or network."""
    env = env.copy()
    env.pop("OPENSET_PROVIDER", None)
    env.pop("TMUX", None)
    env["PATH"] = folder + os.pathsep + env["PATH"]
    fake = Path(folder) / "codex"
    fake.write_text(r'''#!/usr/bin/env python3
import json
import os
from pathlib import Path
import sys
import time

def event(method, **fields):
    print(json.dumps(dict(method=method, params=fields)), flush=True)

def receive(method, **result):
    msg = json.loads(input())
    assert msg["method"] == method
    if "id" in msg:
        print(json.dumps(dict(id=msg["id"], result=result)), flush=True)
    return msg["params"]

argv = sys.argv[1:]
assert "app-server" in argv and "--stdio" in argv
assert "--approve-for-me" in argv and "--dangerously-bypass-approvals-and-sandbox" not in argv
assert not any(key.startswith("OPENSET_MODEL_") for key in os.environ)
assert {"shell_tool", "apps", "hooks", "multi_agent"} <= {argv[i+1] for i, arg in enumerate(argv) if arg == "--disable"}
assert "plugins={}" in argv and "mcp_servers={}" in argv
receive("initialize")
receive("initialized")
options = receive("thread/start", thread={"id":"one"}, approvalsReviewer="auto_review")
assert options["approvalsReviewer"] == "auto_review" and options["approvalPolicy"] == "on-request"
assert options["ephemeral"] and Path(options["cwd"]) == Path.cwd()
turn = receive("turn/start")
assert turn["threadId"] == "one"
prompt = turn["input"][0]["text"]
assert "inline LaTeX" in prompt and "test-access" not in prompt
print("private log", file=sys.stderr)
print("private log", flush=True)
event("turn/started")
if "$(echo probe)" not in prompt:
    event("turn/completed", turn=dict(status="failed"))
    sys.exit(1)
assert "probe" not in str(argv)
event("item/completed", item=dict(type="reasoning", text="private log"))
event("item/reasoning/textDelta", delta="private log")
event("item/completed", item=dict(type="agentMessage", id="1", phase="commentary",
                                  text="Checking \x1b]52;c;bad\x07 the formula."))
event("item/started", item=dict(type="agentMessage", id="2", phase="final_answer"))
event("item/agentMessage/delta", itemId="2", delta="Streaming **math** $x$")
if os.getenv("GATE"):
    for _ in range(160):
        if Path(os.environ["GATE"]).exists():
            break
        time.sleep(.05)
    else:
        sys.exit(2)
reply = "Local $x$.\n\n```openset\n#proof\n#theorem local(x:V) = $ x == x $\nauto\nqed\n```"
event("item/completed", item=dict(type="agentMessage", id="2", phase="final_answer", text=reply))
event("turn/completed", turn=dict(status="completed"))
''')
    fake.chmod(0o700)
    viewer = ["./openset", "--url", base, "--graphics", "text"]
    calls = len(Provider.calls)
    result = subprocess.run(viewer + ["--ask", "$(echo probe)"], env=env, capture_output=True, text=True)
    assert result.returncode == 0 and "OpenSet  PROVED  local" in result.stdout, result
    assert "Local $x$" in result.stdout and "private log" not in result.stdout + result.stderr
    assert "Checking" not in result.stdout and "\x1b" not in result.stdout
    live_chat(viewer, env, folder)
    failure = subprocess.run(viewer + ["--ask", "fail"], env=env, capture_output=True, text=True)
    assert failure.returncode and "Codex request failed" in failure.stderr and "AssertionError" not in failure.stderr

    url = base + "/api/harness"
    local = dict(action="codex_prompt", prompt="try again")
    assert not request(url, dict(local, session=server_session))["ok"]
    turn = dict(action="codex_reply", graphics=False, prompt="first question",
                markdown="```openset\n#proof\n#theorem bad() = $ False $\nauto\nqed\n```")
    first = request(url, turn)
    assert first["check"]["verdict"] == "FAILED" and first["model"] == "codex"
    session = first["session"]
    follow = request(url, dict(local, session=session))["prompt"]
    assert "first question" in follow and "FAILED" in follow and "try again" in follow
    assert "first question" not in request(url, local)["prompt"]
    assert not request(url, dict(local, action="ask", session=session, token="test-access"))["ok"]
    assert not request(url, dict(turn, markdown="a" * 16001))["ok"]
    assert len(Provider.calls) == calls
    result = subprocess.run(viewer + ["--provider", "server", "--ask", "retry"], env=env,
                            capture_output=True, text=True, check=True)
    assert "OpenSet  PROVED  claim" in result.stdout and len(Provider.calls) == calls + 1


def main():
    provider = ThreadingHTTPServer(("127.0.0.1", free_port()), Provider)
    thread = threading.Thread(target=provider.serve_forever, daemon=True)
    thread.start()
    web_port = free_port()
    env = os.environ.copy()
    env.update(OPENSET_MODEL_URL=f"http://127.0.0.1:{provider.server_port}/openai",
               OPENSET_MODEL_NAME="fake-model", OPENSET_MODEL_API_KEY="fake-key",
               OPENSET_MODEL_ACCESS_TOKEN="test-access")
    state = tempfile.TemporaryDirectory()
    env["OPENSET_STATE_DIR"] = state.name
    server = subprocess.Popen(["./settyp-web", f"127.0.0.1:{web_port}"], env=env,
                              stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    try:
        base = f"http://127.0.0.1:{web_port}"
        for _ in range(30):
            try:
                request(f"{base}/api/health")
                break
            except OSError:
                time.sleep(.1)
        status = request(f"{base}/api/agents/model/status")
        assert status == {"enabled": True, "model": "fake-model"}, status
        denied = request(f"{base}/api/agents/model", {"token": "wrong", "task": "prove one"})
        assert not denied["ok"] and "token" in denied["error"].lower()
        proposal = request(f"{base}/api/agents/model", {"token": "test-access", "task": "prove one", "context": "#let n = $ 1 $", "feedback": "VERDICT VERIFIED"})
        assert proposal["ok"] and "#theorem one" in proposal["source"], proposal
        assert len(Provider.calls) == 1
        path, body, authorization = Provider.calls[0]
        assert path == "/openai" and authorization == "Bearer fake-key"
        assert body["stream"] is False and body["model"] == "fake-model"
        assert "#let n = $ 1 $" in body["messages"][1]["content"]
        assert "VERDICT VERIFIED" in body["messages"][1]["content"]
        env["OPENSET_MODEL_URL"] = f"http://127.0.0.1:{provider.server_port}/ollama"
        with tempfile.NamedTemporaryFile(mode="w", encoding="utf-8") as file:
            json.dump({"token": "test-access", "task": "prove one"}, file)
            file.flush()
            bridge = subprocess.run(["python3", "tools/model_bridge.py", file.name], env=env,
                                    text=True, capture_output=True, check=True)
        assert json.loads(bridge.stdout)["ok"] and Provider.calls[-1][0] == "/ollama"
        opts = dict(action="ask", token="test-access", graphics=False)
        wrong = request(f"{base}/api/harness", dict(**opts, prompt="wrong"))
        assert wrong["check"]["verdict"] == "FAILED", wrong
        good = request(f"{base}/api/harness", dict(**opts, prompt="retry", session=wrong["session"]))
        assert good["check"]["verdict"] == "PROVED" and good["session"] == wrong["session"]
        assert any("FAILED" in msg["content"] for msg in Provider.calls[-1][1]["messages"])
        viewer_chat(base, env, state.name, good["session"])
        assert not request(f"{base}/api/harness", {"action":"list"})["proofs"]
        print("model connector tests passed")
    finally:
        server.terminate()
        server.wait(timeout=5)
        provider.shutdown()
        state.cleanup()


if __name__ == "__main__":
    main()
