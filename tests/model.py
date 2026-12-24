#!/usr/bin/env python3
"""Exercise the configured model proposal API with a local fake provider."""

from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
import json
import os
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
        assert not request(f"{base}/api/harness", {"action":"list"})["proofs"]
        print("model connector tests passed")
    finally:
        server.terminate()
        server.wait(timeout=5)
        provider.shutdown()
        state.cleanup()


if __name__ == "__main__":
    main()
