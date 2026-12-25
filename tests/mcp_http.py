"""Test the native MCP endpoint on the same listener as the web API."""

import base64
import http.client
import json
import shutil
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
                      "openset_upload_proof", "openset_get_proof", "openset_list_proofs", "openset_search_mizar",
                      "openset_publish_wiki_page", "openset_get_wiki_page", "openset_list_wiki_pages",
                      "openset_link_wiki_term", "openset_find_wiki_links", "openset_find_wiki_outlinks",
                      "openset_append_wiki_page"}
for name, tool in tools.items():
    schema = tool["inputSchema"]
    assert schema["type"] == "object" and not schema["additionalProperties"]
    if name == "openset_publish_wiki_page":
        assert schema["required"] == ["question", "markdown"]
        assert set(schema["properties"]) == {"question", "markdown", "title"}
    elif name == "openset_get_wiki_page":
        assert schema["minProperties"] == schema["maxProperties"] == 1
        assert set(schema["properties"]) == {"id", "title"}
    elif name == "openset_append_wiki_page":
        assert schema["required"] == ["id", "question", "markdown"]
    elif name == "openset_find_wiki_outlinks":
        assert schema["required"] == ["id"] and set(schema["properties"]) == {"id", "after"}
    elif name in ("openset_link_wiki_term", "openset_find_wiki_links"):
        assert schema["required"] == ["id", "term"]
        assert {"target", "title"} <= set(schema["properties"])
    elif name not in ("openset_examples", "openset_list_proofs", "openset_list_wiki_pages"):
        key = {"openset_get_proof": "id", "openset_search_mizar": "query"}.get(name, "source")
        assert schema["required"] == [key] and schema["properties"][key]["type"] == "string"
    assert tool["annotations"]["readOnlyHint"] == (name not in ("openset_upload_proof", "openset_publish_wiki_page",
                                                                "openset_append_wiki_page", "openset_link_wiki_term"))

exchange = {"question": "What is an inverse?", "markdown": "# Inverses\n\n$$f(g(x))=x.$$"}
for bad in ({}, {"question":"No answer"}, {**exchange, "session":"private"},
            {**exchange, "action":"list"}, {**exchange, "title":" "}, {**exchange, "markdown":"x"*131073}):
    call("openset_publish_wiki_page", bad, error=True)
assert not call("openset_list_wiki_pages")["structuredContent"]["pages"]
page = call("openset_publish_wiki_page", exchange, version=modern)["structuredContent"]
assert page["title"] == "Inverses" and page["path"] == "/wiki.html?page=" + page["id"]
assert call("openset_publish_wiki_page", dict(exchange, title="Changed"))["structuredContent"] == page
assert len(call("openset_list_wiki_pages", {"query":"inverse"})["structuredContent"]["pages"]) == 1
assert not call("openset_list_wiki_pages", {"query":"no match"})["structuredContent"]["pages"]
assert call("openset_get_wiki_page", {"id":page["id"]})["structuredContent"] == {**page, **exchange}
call("openset_get_wiki_page", {"id":"../private"}, error=True)
call("openset_get_wiki_page", {"id":"a"*32}, error=True)
call("openset_get_wiki_page", {"id": page["id"], "title": "other"}, error=True)
args = dict(id=page["id"], question="Show an engineering example",
            markdown="A holomorphic **inverse**. Holomorphic here, antiholomorphic there. $holomorphic$ and `holomorphic`.")
added = call("openset_append_wiki_page", args, version=modern)["structuredContent"]
assert added == call("openset_append_wiki_page", args)["structuredContent"]
call("openset_append_wiki_page", dict(args, session="secret"), error=True)
call("openset_append_wiki_page", dict(args, id="a"*32), error=True)
updated = call("openset_get_wiki_page", {"title":"inVERses"})["structuredContent"]
assert updated["question"] == exchange["question"] and updated["markdown"] == exchange["markdown"]
assert len(updated["followups"]) == 1 and updated["followups"][0]["question"] == args["question"]
assert call("openset_list_wiki_pages", {"query":"engineering"})["structuredContent"]["pages"][0]["id"] == page["id"]
if shutil.which("pandoc"):
    args = {"id":page["id"], "term":"holomorphic"}
    pending = call("openset_link_wiki_term", args)["structuredContent"]
    assert pending["needs_markdown"] and "Inverses" in pending["question"] and not pending["related"]
    call("openset_link_wiki_term", dict(args, term="missing", markdown="Unwanted"), error=True)
    call("openset_link_wiki_term", dict(args, target=page["id"]), error=True)
    assert len(call("openset_list_wiki_pages")["structuredContent"]["pages"]) == 1
    new = call("openset_link_wiki_term", dict(args, markdown="A complex derivative exists on an open set."))["structuredContent"]
    assert new["title"] == "Holomorphic" and new == call("openset_link_wiki_term", args)["structuredContent"]
    assert call("openset_get_wiki_page", {"id":new["id"]})["structuredContent"]["backlinks"][0]["id"] == page["id"]
    assert call("openset_get_wiki_page", {"id":page["id"]})["structuredContent"]["links"][0]["id"] == new["id"]

    def wiki_call(action, **args):
        return call("openset_" + action, args, version=modern)["structuredContent"]

    def article(title, body):
        return wiki_call("publish_wiki_page", question="Explain " + title, markdown=body, title=title)["id"]

    # An incoming link, an outgoing link, a cycle, and a disconnected page.
    w = article("Lambert", "Analytic functions. Analytic continuation. See holomorphic.")
    h = article("Complex derivatives", "Every holomorphic function is **analytic**. See series.")
    s = article("Series", "Lambert and analytic continuation. $analytic$ and `analytic functions`.")
    article("Disconnected", "An analytic function.")
    wiki_call("link_wiki_term", id=w, term="holomorphic", target=h)
    wiki_call("link_wiki_term", id=h, term="series", target=s)
    wiki_call("append_wiki_page", id=h, question="And here?", markdown="It is analytic on the disk.")
    # Lambert has no backlinks. The only path to Series follows two forward links.
    assert not wiki_call("get_wiki_page", id=w).get("backlinks")
    forward = wiki_call("find_wiki_links", id=w, term="Lambert")
    assert {p["id"] for p in forward["pages"]} == {w, h, s}
    assert [m["id"] for m in forward["matches"]] == [s]
    outgoing = wiki_call("find_wiki_outlinks", id=s)
    assert [(m["id"], m["target"], m["target_title"]) for m in outgoing["matches"]] == [(s, w, "Lambert")]
    assert not wiki_call("get_wiki_page", id=s).get("links")
    call("openset_find_wiki_outlinks", {"id": w, "after": "invalid"}, error=True)
    call("openset_find_wiki_outlinks", {"id": w, "term": "Lambert"}, error=True)
    preview = wiki_call("find_wiki_links", id=s, term="analytic function")
    assert preview["scanned"] == 3 and "target" not in preview
    assert {(row["id"], row["term"], row["occurrences"]) for row in preview["matches"]} == {
        (w, "Analytic functions", 1), (h, "analytic", 2)}
    assert all(row["term"] in row["excerpt"] for row in preview["matches"])
    wiki_call("link_wiki_term", id=s, term="Lambert", target=w)
    assert not wiki_call("find_wiki_outlinks", id=s)["matches"]
    assert wiki_call("find_wiki_links", id=h, term="analytic function") == preview
    alias = dict(id=w, term="analytic functions", title="Analytic function")
    pending = wiki_call("link_wiki_term", **alias)
    assert pending["needs_markdown"] and "Analytic function" in pending["question"]
    assert {ref["id"] for ref in pending["related"]} == {h, s}
    assert any("Every holomorphic" in ref["excerpt"] for ref in pending["related"])
    first = wiki_call("link_wiki_term", **alias, markdown="Locally equal to its power series.")
    remaining = wiki_call("find_wiki_links", id=w, term="analytic functions", target=first["id"])
    assert [m["id"] for m in remaining["matches"]] == [h]
    second = wiki_call("link_wiki_term", id=h, term="analytic", title="analytic function")
    assert second["id"] == first["id"]
    assert not wiki_call("find_wiki_links", id=h, term="analytic function")["matches"]
    assert {item["id"] for item in wiki_call("get_wiki_page", id=first["id"])["backlinks"]} == {w, h}
    call("openset_link_wiki_term", dict(alias, title="Wrong page"), error=True)
    call("openset_link_wiki_term", dict(alias, target=h), error=True)
    call("openset_find_wiki_links", dict(alias, after="invalid"), error=True)
    call("openset_find_wiki_links", dict(alias, markdown="bad"), error=True)
    # A component larger than one worker batch, all reachable over backlinks.
    for i in range(14):
        other = article("Neighbor " + str(i), "Lambert and a test phrase.")
        wiki_call("link_wiki_term", id=other, term="Lambert", target=w)
    batch = wiki_call("find_wiki_links", id=h, term="test phrase")
    end = wiki_call("find_wiki_links", id=h, term="test phrase", after=batch["after"])
    assert batch["scanned"] + end["scanned"] == 18 and "after" not in end
    assert len({m["id"] for m in batch["matches"] + end["matches"]}) == 14
    wiki_call("append_wiki_page", id=s, question="Neighbors?",
              markdown="Neighbor 7 meets Neighbor 11. $Lambert$ and `Neighbor 9`. [Neighbor 2](#x).")
    batch = wiki_call("find_wiki_outlinks", id=s)
    end = wiki_call("find_wiki_outlinks", id=s, after=batch["after"])
    assert len({p["id"] for p in batch["pages"] + end["pages"]}) == 18 and "after" not in end
    assert {m["target_title"] for m in batch["matches"] + end["matches"]} == {"Neighbor 7", "Neighbor 11"}
    # Ranking considers a matching passage beyond the first 16 pages, even
    # when the hit is in a follow-up and a long paragraph needs UTF-8 slicing.
    far = next(p["id"] for p in end["pages"] if p["id"] != s)
    wiki_call("append_wiki_page", id=s, question="New subject?", markdown="See the Riemann surface.")
    wiki_call("append_wiki_page", id=far, question="Details?",
              markdown="# Unrelated\n\nIntroduction.\n\n# Details\n\nRiemann surface " + "水" * 2200)
    draft = wiki_call("link_wiki_term", id=s, term="Riemann surface")
    assert draft["needs_markdown"] and len(draft["related"]) == 8
    assert len({p["id"] for p in draft["related"]}) == 8
    assert all(len(p["excerpt"].encode()) <= 2200 for p in draft["related"])
    assert draft["related"][0]["id"] == far and "水" in draft["related"][0]["excerpt"]

# 128 KiB of UTF-8 can exceed the old HTTP body limit after JSON escaping.
large = "é" * 65536
for tool in ("openset_publish_wiki_page", "openset_append_wiki_page", "openset_link_wiki_term"):
    assert tools[tool]["inputSchema"]["properties"]["markdown"]["maxLength"] == 131072
long_id = call("openset_publish_wiki_page", {"question":"Long article", "markdown":large})["structuredContent"]["id"]
args = {"id":long_id, "question":"Long reply", "markdown":large}
call("openset_append_wiki_page", args)
call("openset_append_wiki_page", dict(args, markdown=large+"!"), error=True)
saved = call("openset_get_wiki_page", {"id":long_id})["structuredContent"]
assert saved["markdown"] == saved["followups"][0]["markdown"] == large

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

lambert = call("openset_examples", {"slug":"lambert"})["structuredContent"]["source"]
for z, low in [(0, 0), (500000000, 351733), (1000000000, 567143), (2000000000, 852605)]:
    trial = lambert.replace("Z = $ 1000000000", "Z = $ " + str(z))
    assert call("openset_eval", {"source":trial})["structuredContent"]["output"].strip() == str([low, low+1, 1000000])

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
