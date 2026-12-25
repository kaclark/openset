#!/bin/sh
set -eu
port=$(python3 - <<'PY'
import socket
s = socket.socket()
s.bind(('127.0.0.1', 0))
print(s.getsockname()[1])
s.close()
PY
)
log=/tmp/settyp-web-test-$$.log
png=/tmp/settyp-web-test-$$.png
json=/tmp/settyp-web-test-$$.json
state=$(mktemp -d)
OPENSET_STATE_DIR="$state" env -u OPENSET_MODEL_URL -u OPENSET_MODEL_NAME -u OPENSET_MODEL_ACCESS_TOKEN ./settyp-web "127.0.0.1:$port" >"$log" 2>&1 &
server_pid=$!
trap 'kill "$server_pid" 2>/dev/null || true; wait "$server_pid" 2>/dev/null || true; rm -f "$log" "$png" "$json"; rm -rf "$state"' EXIT
ready=0
for attempt in 1 2 3 4 5 6 7 8 9 10 11 12 13 14 15 16 17 18 19 20; do
  if curl -fsS "http://127.0.0.1:$port/api/health" >"$json" 2>/dev/null; then ready=1; break; fi
  sleep 0.1
done
if [ "$ready" -ne 1 ]; then cat "$log" >&2; exit 1; fi
grep -q '"server":"facil.io"' "$json"
grep -q '"engine":"openset"' "$json"
python3 ./tests/mcp_http.py "$port"
python3 ./tests/harness_http.py "$port"
curl -fsS "http://127.0.0.1:$port/" | grep -q '<title>openset</title>'
if curl -fsS "http://127.0.0.1:$port/" | grep -Eq 'SETTYP|ARCADE|WRITE A SET|FINITE DOMAINS|EDITOR_|OUTPUT_'; then
  echo 'old branding remains on editor page' >&2
  exit 1
fi
curl -fsS "http://127.0.0.1:$port/examples.html" | grep -q 'example-gallery'
curl -fsS "http://127.0.0.1:$port/wiki.html" | grep -q 'Wiki · openset'
curl -fsS "http://127.0.0.1:$port/wiki.html" | grep -q 'aria-controls="sidebarContents"'
curl -fsS "http://127.0.0.1:$port/wiki.css" | grep -q '#reader.sidebar-collapsed'
curl -fsS "http://127.0.0.1:$port/wiki.js" | grep -q 'wiki_get'
curl -fsS "http://127.0.0.1:$port/examples.html" | grep -q 'Examples · openset'
curl -fsS "http://127.0.0.1:$port/theorems.html" | grep -q 'Theorems · openset'
curl -fsS "http://127.0.0.1:$port/theorems.html" | grep -q '>MIZAR</a>'
curl -fsS "http://127.0.0.1:$port/agents.html" | grep -q 'Agents · openset'
curl -fsS "http://127.0.0.1:$port/agents.js" | grep -q 'runAll'
curl -fsS "http://127.0.0.1:$port/agent-demos.json" >"$json"
SETTYP_AGENT_JSON="$json" python3 - <<'PY'
import json, os
with open(os.environ['SETTYP_AGENT_JSON']) as f: demos = json.load(f)
assert len(demos) == 3 and all(len(demo['turns']) == 3 for demo in demos)
PY
curl -fsS "http://127.0.0.1:$port/api/agents/model/status" >"$json"
grep -q '"enabled":false' "$json"
curl -fsS "http://127.0.0.1:$port/manifest.json" >"$json"
grep -q '"display": "standalone"' "$json"
curl -fsS "http://127.0.0.1:$port/sw.js" | grep -q 'openset-shell-v21'
curl -fsS "http://127.0.0.1:$port/mizar-highlight.js" | grep -q 'highlightMizar'
curl -fsS "http://127.0.0.1:$port/settyp-wasm.wasm" >"$png"
test "$(od -An -tx1 -N4 "$png" | tr -d ' \n')" = '0061736d'
curl -fsS "http://127.0.0.1:$port/icon-192.png" >"$png"
test "$(od -An -tx1 -N8 "$png" | tr -d ' \n')" = '89504e470d0a1a0a'
curl -fsS "http://127.0.0.1:$port/theorems.js" | grep -q '/api/prove'
curl -fsS "http://127.0.0.1:$port/highlight.js" | grep -q 'highlightTypst'
node - <<'JS'
const fs = require('node:fs');
const vm = require('node:vm');
const assert = require('node:assert/strict');
const context = {window: {}};
vm.runInNewContext(fs.readFileSync('web/mizar-highlight.js', 'utf8'), context);
const html = context.window.highlightMizar('theorem XBOOLE_1:1;\n:: proof\n"<img>"', 1);
assert.match(html, /mizar-keyword/);
assert.match(html, /mizar-reference/);
assert.match(html, /mizar-comment/);
assert.match(html, /mizar-line current/);
assert.doesNotMatch(html, /<img>/);
JS
curl -fsS "http://127.0.0.1:$port/api/examples" >"$json"
SETTYP_CATALOG="$json" python3 - <<'PY'
import json, os
with open(os.environ["SETTYP_CATALOG"]) as f:
    catalog = json.load(f)
assert len(catalog) == 15
assert {item["slug"] for item in catalog} == {"sets", "proofs", "symbolic", "binary", "lambert", "prune", "maxflow", "ford", "deduction", "mizar", "lists", "algebra", "logic", "joins", "relational"}
PY
curl -fsS "http://127.0.0.1:$port/api/examples/relational" | grep -q 'cartographers'
curl -fsS "http://127.0.0.1:$port/api/library/stats" >"$json"
grep -q '"article_count":"1525"' "$json"
curl -fsS -X POST "http://127.0.0.1:$port/api/library/browse" -H 'content-type: application/json' \
  --data '{"page":"0"}' >"$json"
SETTYP_MIZAR_JSON="$json" python3 - <<'PY'
import json, os
with open(os.environ['SETTYP_MIZAR_JSON']) as f: page = json.load(f)
assert page['total'] == 1525 and len(page['items']) == 40
assert page['items'][0]['name'] == 'ABCMIZ_0'
PY
curl -fsS -X POST "http://127.0.0.1:$port/api/library/browse" -H 'content-type: application/json' \
  --data '{"page":"38"}' >"$json"
SETTYP_MIZAR_JSON="$json" python3 - <<'PY'
import json, os
with open(os.environ['SETTYP_MIZAR_JSON']) as f: page = json.load(f)
assert page['total'] == 1525 and len(page['items']) == 5
PY
curl -fsS -X POST "http://127.0.0.1:$port/api/library/browse" -H 'content-type: application/json' \
  --data '{"page":"2","article":"XBOOLE_1"}' >"$json"
SETTYP_MIZAR_JSON="$json" python3 - <<'PY'
import json, os
with open(os.environ['SETTYP_MIZAR_JSON']) as f: page = json.load(f)
assert page['total'] == 116 and len(page['items']) == 36
assert page['items'][0]['id'] == 'XBOOLE_1:81'
PY
curl -fsS "http://127.0.0.1:$port/api/library/source/XBOOLE_1" >"$json"
sed -n '33p' "$json" | grep -q '^theorem'
curl -fsS "http://127.0.0.1:$port/api/library/theorem/XBOOLE_1:1" >"$json"
grep -q '"status":"mizar-source"' "$json"
grep -q 'html/xboole_1.html#T1' "$json"
curl -fsS -X POST "http://127.0.0.1:$port/api/library/search" -H 'content-type: application/json' \
  --data '{"query":"XBOOLE_1:1"}' >"$json"
SETTYP_MIZAR_JSON="$json" python3 - <<'PY'
import json, os
with open(os.environ['SETTYP_MIZAR_JSON']) as f: results = json.load(f)
assert len(results) == 1 and results[0]['id'] == 'XBOOLE_1:1'
PY
for name in sets proofs symbolic binary lambert prune maxflow ford deduction mizar lists algebra logic joins relational; do
  curl -fsS "http://127.0.0.1:$port/api/examples/$name" | grep -q '^#'
done
curl -fsS -X POST "http://127.0.0.1:$port/api/eval" -H 'content-type: application/json' \
  --data '{"source":"$ {x * x | x in [1, 2, 3]} $"}' >"$json"
grep -q '"output":"{1, 4, 9}\\n"' "$json"
curl -fsS -X POST "http://127.0.0.1:$port/api/prove" -H 'content-type: application/json' \
  --data '{"source":"#let xs = $ [1, 2, 3] $\n#theorem positive = $ forall(x, xs, x > 0) $"}' >"$json"
grep -q 'THEOREM positive' "$json"
grep -q 'checked 3 values' "$json"
curl -fsS -X POST "http://127.0.0.1:$port/api/prove" -H 'content-type: application/json' \
  --data '{"source":"#step a = $ X = X $ by refl\n#theorem t = $ X = X $ by exact a"}' >"$json"
grep -q 'THEOREM t' "$json"
grep -q 'VERDICT PROVED' "$json"
curl -fsS -X POST "http://127.0.0.1:$port/api/prove" -H 'content-type: application/json' \
  --data '{"source":"#cite MIZAR:XBOOLE_1:1"}' >"$json"
grep -q 'VERDICT EXTERNAL' "$json"
if grep -q 'VERDICT PROVED' "$json"; then exit 1; fi
curl -fsS -X POST "http://127.0.0.1:$port/api/export-typst" -H 'content-type: application/json' \
  --data '{"source":"#step a = $ X = X $ by refl\n#theorem t = $ X = X $ by exact a"}' >"$json"
grep -q '^= OpenSet deductive proof' "$json"
grep -q '^== Theorem `t`' "$json"
code=$(curl -sS -o "$json" -w '%{http_code}' -X POST "http://127.0.0.1:$port/api/prove" \
  -H 'content-type: application/json' \
  --data '{"source":"#theorem false_claim = $ forall(x, [1, 2, 3], x < 3) $"}')
test "$code" = 422
grep -q 'counterexample: x = 3' "$json"
curl -fsS -X POST "http://127.0.0.1:$port/api/eval" \
  -H 'content-type: application/json' -H 'Origin: https://openset.piprocess.org' \
  --data '{"source":"$ 1 $"}' >"$json"
grep -q '"output":"1\\n"' "$json"
SETTYP_TEST_PORT="$port" python3 - <<'PY'
import os, socket
port = int(os.environ["SETTYP_TEST_PORT"])
with socket.create_connection(("127.0.0.1", port), timeout=3) as sock:
    request = (
        "GET /ws HTTP/1.1\r\n"
        f"Host: 127.0.0.1:{port}\r\n"
        "Origin: https://openset.piprocess.org\r\n"
        "Upgrade: websocket\r\n"
        "Connection: Upgrade\r\n"
        "Sec-WebSocket-Version: 13\r\n"
        "Sec-WebSocket-Key: dGhlIHNhbXBsZSBub25jZQ==\r\n\r\n"
    )
    sock.sendall(request.encode())
    assert b"101" in sock.recv(1024).split(b"\r\n", 1)[0]
PY
code=$(curl -sS -o "$json" -w '%{http_code}' -X POST "http://127.0.0.1:$port/api/eval" \
  -H 'content-type: application/json' -H 'Origin: http://evil.example' \
  --data '{"source":"$ 1 $"}')
test "$code" = 403
curl -fsS -X POST "http://127.0.0.1:$port/api/render" -H 'content-type: application/json' \
  --data '{"source":"$ {x | x in [1, 2]} $"}' >"$png"
test "$(od -An -tx1 -N8 "$png" | tr -d ' \n')" = '89504e470d0a1a0a'
SETTYP_TEST_PORT="$port" node - <<'JS'
const url = `ws://127.0.0.1:${process.env.SETTYP_TEST_PORT}/ws`;
const caller = new WebSocket(url);
const observer = new WebSocket(url);
let callerReady = false, observerReady = false, result = false, activity = false;
const timeout = setTimeout(() => { console.error('WebSocket timeout'); process.exit(1); }, 5000);
function maybeRun() {
  if (callerReady && observerReady) {
    callerReady = observerReady = false;
    caller.send(JSON.stringify({source: '$ {x | x in [1, 2, 3], x > 1} $'}));
  }
}
function finish() {
  if (result && activity) { clearTimeout(timeout); caller.close(); observer.close(); }
}
caller.onmessage = event => {
  const message = JSON.parse(event.data);
  if (message.type === 'ready') { callerReady = true; maybeRun(); }
  if (Object.hasOwn(message, 'ok')) {
    if (!message.ok || message.output.trim() !== '{2, 3}') process.exit(1);
    result = true; finish();
  }
};
observer.onmessage = event => {
  const message = JSON.parse(event.data);
  if (message.type === 'ready') { observerReady = true; maybeRun(); }
  if (message.type === 'activity') { activity = true; finish(); }
};
caller.onerror = observer.onerror = () => process.exit(1);
JS
echo 'web tests passed'
