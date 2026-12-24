"""Test the native MCP endpoint on the same listener as the web API."""

import base64
import http.client
import json
from pathlib import Path
import sys


port = int(sys.argv[1])
legacy = "2025-11-25"
modern = "2026-07-28"


def request(message, status=200, headers=None, method="POST"):
    body = message if isinstance(message, bytes) else json.dumps(message).encode()
    conn = http.client.HTTPConnection("127.0.0.1", port, timeout=10)
    try:
        conn.request(method, "/mcp", body, {
            "Content-Type": "application/json",
            "Accept": "application/json, text/event-stream",
            **(headers or {}),
        })
        response = conn.getresponse()
        data = response.read()
        assert response.status == status, (response.status, data[:200])
        if status == 405:
            assert response.getheader("Allow") == "POST"
            return
        if status == 202:
            assert not data
            return
        assert response.getheader("Content-Type").startswith("application/json")
        return json.loads(data)
    finally:
        conn.close()


def rpc(method, params=None, version=legacy, request_id=1, status=200, headers=None):
    message = {"jsonrpc": "2.0", "method": method, "id": request_id, "params": params or {}}
    extra = {}
    if version:
        extra["MCP-Protocol-Version"] = version
    if version == modern:
        message["params"]["_meta"] = {
            "io.modelcontextprotocol/protocolVersion": modern,
            "io.modelcontextprotocol/clientInfo": {"name": "test", "version": "1"},
            "io.modelcontextprotocol/clientCapabilities": {},
        }
        extra["Mcp-Method"] = method
        if method == "tools/call":
            extra["Mcp-Name"] = message["params"]["name"]
    response = request(message, status, {**extra, **(headers or {})})
    assert response["jsonrpc"] == "2.0" and response["id"] == request_id
    return response


def call(name, arguments=None, error=False, version=legacy):
    params = {"name": name}
    if arguments is not None:
        params["arguments"] = arguments
    result = rpc("tools/call", params, version=version)["result"]
    assert result["isError"] is error, result
    assert len(result["content"]) == 1
    return result


for version in (legacy, "2025-06-18", "2025-03-26"):
    info = rpc("initialize", {
        "protocolVersion": version, "capabilities": {}, "clientInfo": {"name": "test", "version": "1"},
    }, version=None, request_id=0)["result"]
    assert info["protocolVersion"] == version and "tools" in info["capabilities"]
    assert info["serverInfo"]["name"] == "openset"
request({"jsonrpc": "2.0", "method": "notifications/initialized"}, 202)
assert rpc("ping", request_id="string-id")["result"] == {}
discovery = rpc("server/discover", version=modern)["result"]
assert modern in discovery["supportedVersions"] and "tools" in discovery["capabilities"]
listing = rpc("tools/list", version=modern)["result"]
assert listing["resultType"] == "complete" and listing["ttlMs"] == 0
assert listing["tools"] == rpc("tools/list")["result"]["tools"]
event_first = {"Accept": "text/event-stream, application/json"}
assert listing["tools"] == rpc("tools/list", headers=event_first)["result"]["tools"]
tools = {tool["name"]: tool for tool in listing["tools"]}
assert set(tools) == {"openset_eval", "openset_prove", "openset_render", "openset_export_typst", "openset_examples",
                      "openset_upload_proof", "openset_get_proof", "openset_list_proofs", "openset_search_mizar"}
for name, tool in tools.items():
    schema = tool["inputSchema"]
    assert schema["type"] == "object" and not schema["additionalProperties"]
    if name not in ("openset_examples", "openset_list_proofs"):
        key = {"openset_get_proof": "id", "openset_search_mizar": "query"}.get(name, "source")
        assert schema["required"] == [key] and schema["properties"][key]["type"] == "string"
    assert tool["annotations"]["readOnlyHint"] == (name != "openset_upload_proof")

for query in ("Ford Fulkerson", "Ford-Fulkerson", "GLIB_005:19"):
    matches = call("openset_search_mizar", {"query": query})["structuredContent"]["matches"]
    assert any(m["id"] == "GLIB_005:19" for m in matches)
for example, verdict in (("maxflow", "PROVED"), ("ford", "INHERITED")):
    program = call("openset_examples", {"slug": example})["structuredContent"]["source"]
    assert f"VERDICT {verdict}" in call("openset_prove", {"source": program})["content"][0]["text"]
    stored = call("openset_upload_proof", {"source": program}, version=modern)["structuredContent"]
    assert stored["verdict"] == verdict
    assert call("openset_upload_proof", {"source": program})["structuredContent"] == stored
    got = call("openset_get_proof", {"id": stored["id"]})["structuredContent"]
    assert got.pop("source") == program and got == stored
saved = call("openset_list_proofs")["structuredContent"]["proofs"]
assert len(saved) == 2
call("openset_get_proof", {"id": "../bad"}, error=True)
call("openset_upload_proof", {"source": "#proof\n#theorem lie() = $ False $\nauto\nqed"}, error=True)
call("openset_upload_proof", {"source": "#cite MIZAR:GLIB_005:19"}, error=True)
call("openset_upload_proof", {"source": program, "action": "get"}, error=True)
call("openset_eval", {"source": '$ sqlite("state/openset.sqlite", "SELECT * FROM sessions") $'}, error=True)
assert call("openset_list_proofs")["structuredContent"]["proofs"] == saved

catalog = call("openset_examples")["structuredContent"]["examples"]
assert catalog == json.loads(Path("examples/catalog.json").read_text())
proof = call("openset_examples", {"slug": "deduction"})
source = proof["structuredContent"]["source"]
assert source == proof["content"][0]["text"] == Path("examples/deduction.typ").read_text()
assert "VERDICT PROVED" in call("openset_prove", {"source": source})["content"][0]["text"]
assert "= OpenSet deductive proof" in call("openset_export_typst", {"source": source})["content"][0]["text"]

search = call("openset_examples", {"slug": "binary"})["structuredContent"]["source"]
assert search == Path("examples/binary-search.typ").read_text()
for target, expected in ((18, "{5}"), (17, "{}")):
    trace = {"source": search.replace("#let x = $ 18 $", f"#let x = $ {target} $")}
    assert call("openset_eval", trace)["content"][0]["text"].splitlines()[-1] == expected
    assert "VERDICT VERIFIED" in call("openset_prove", trace)["content"][0]["text"]
invariant = call("openset_examples", {"slug": "prune"})["structuredContent"]["source"]
assert invariant == Path("proofs/binary-search.typ").read_text()
assert call("openset_prove", {"source": invariant})["content"][0]["text"].count("VERDICT PROVED") == 2
call("openset_prove", {"source": invariant.replace("leftOrder rightOrder", "leftOrder")}, error=True)

math = {"source": "$ {x * x | x in [1, 2, 3, 4], x > 2} $"}
evaluation = call("openset_eval", math, version=modern)
data = evaluation["structuredContent"]
assert data["ok"] and data["ms"] >= 0 and data["output"] == evaluation["content"][0]["text"] == "{9, 16}\n"
png = call("openset_render", math)["content"][0]
assert png["type"] == "image" and png["mimeType"] == "image/png"
assert base64.b64decode(png["data"], validate=True).startswith(b"\x89PNG\r\n\x1a\n")
claim = {"source": "#theorem small = $ forall(x, [1, 2, 3], x < 3) $"}
failed = call("openset_prove", claim, error=True)
assert not failed["structuredContent"]["ok"] and "counterexample: x = 3" in failed["content"][0]["text"]
for name in ("openset_eval", "openset_render", "openset_export_typst"):
    assert "undefined name" in call(name, {"source": "$ missing $"}, error=True)["content"][0]["text"]
unicode_error = call("openset_eval", {"source": "$ {x | x ∈ [1, 2]} $"}, error=True)
assert "unsupported character" in unicode_error["content"][0]["text"]
assert "café" in call("openset_eval", {"source": '$ "café" $'})["content"][0]["text"]

for bad in ({}, {"source": 3}, {"source": ""}, {"source": "a\0b"}, {"source": "é" * 16385}, {**math, "other": 1}):
    call("openset_eval", bad, error=True)
for slug in ("../README.md", "sets\0", "unknown", None):
    call("openset_examples", {"slug": slug}, error=True)
assert rpc("unknown")["error"]["code"] == -32601
assert rpc("tools/call", {"name": "unknown"})["error"]["code"] == -32602
assert rpc("tools/list", version="unknown", status=400)["error"]["code"] == -32022
assert rpc("tools/call", {"name": "openset_eval", "arguments": math}, version=modern,
           headers={"Mcp-Name": "openset_render"}, status=400)["error"]["code"] == -32020
assert request(b"{", 400)["error"]["code"] == -32700
assert request([], 400)["error"]["code"] == -32600
request({}, 403, {"Origin": "https://evil.example"})
request({}, 403, {**event_first, "Origin": "https://evil.example"})
request({}, 415, {"Content-Type": "text/plain"})
request(b"", 405, {"Accept": "text/event-stream"}, method="GET")
print("MCP tests passed")
