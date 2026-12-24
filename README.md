# OpenSet

Run set-builder expressions, check proofs, and read typeset mathematics in a
terminal. The browser editor, [MCP tools](#connect-an-agent-with-mcp), and
[terminal viewer](#terminal-viewer) share one facil.io server on port **7980**.

[Quick start](#quick-start) · [Kitty and tmux](#kitty-and-tmux) · [Write a proof](#write-a-proof) · [Network flow](#two-network-flow-proofs) · [Mizar](#mizar-mathematical-library) · [HTTP API](#http-api) · [Native build](#native-build-and-tests) · [Finite programs](#finite-program-reference) · [Troubleshooting](#troubleshooting)

## Quick start

Run these commands from the repository root. Docker Compose builds the server,
including the Mizar index, Pandoc, and Typst. The examples need only Python 3
on the viewer machine. [Chat](#ask-codex-in-the-viewer) uses your local
Codex CLI and login by default.

```sh
docker compose up --build -d
curl -fsS --retry 5 --retry-connrefused http://127.0.0.1:7980/api/health
./openset --demo
```

A healthy server returns `{"ok":true,"engine":"openset","server":"facil.io"}`.
The demo checks the max-flow min-cut theorem and displays its explanation.
The last line should read `OpenSet  PROVED  max_flow_min_cut`.

If the server is already running, start with `./openset` or open the
[web editor](http://127.0.0.1:7980/). To try a finite check, open
[Finite proofs](http://127.0.0.1:7980/?example=proofs), press **Run**, and
select **Proof**. Look for the witness `x = 4` under `contains_four`.

![OpenSet editor with three finite claims on the left and their checked cases, witness, and VERIFIED verdicts on the right](docs/editor-proofs.png)

Explore the [example catalog](http://127.0.0.1:7980/examples.html) or jump
directly to a task.

| What you want to do | Where to start |
| --- | --- |
| Evaluate a set comprehension | [Set builder](http://127.0.0.1:7980/?example=sets) |
| Trace binary search and check the invariant | [Candidate sets](http://127.0.0.1:7980/?example=binary) and [deductive proof](http://127.0.0.1:7980/?example=prune) |
| Prove an identity for arbitrary sets | [Symbolic set proofs](http://127.0.0.1:7980/?example=symbolic) |
| Read a proof that uses Mizar | [Ford–Fulkerson](http://127.0.0.1:7980/?example=ford) |
| Check max-flow min-cut for real capacities | [General theorem](http://127.0.0.1:7980/?example=maxflow) |
| Look up a theorem or read its original proof | [Mizar library](http://127.0.0.1:7980/theorems.html) |
| Run and edit a multi-turn program | [Agent lab](http://127.0.0.1:7980/agents.html) |

To stop the server, run `docker compose down`. The named `proofs` volume
survives a normal shutdown. To run without Docker, see the
[native build](#native-build-and-tests).

## Terminal viewer

### Kitty and tmux

In a Kitty window, run the command below. **Inside tmux**, the viewer enables
graphics passthrough in its own pane and restores the previous setting on
normal exit. Tested in Kitty 0.32.2 with tmux 3.4.

```sh
./openset --graphics kitty
```

At the `openset>` prompt, type a question or try `/binary`, `/ford`, or
`/demo`. To go straight to a proof from the shell, run `./openset --graphics kitty --ford`.

![Ford–Fulkerson in Kitty and tmux with inline equations, a transparent background, and the three Mizar dependencies](docs/terminal.png)

The server converts Markdown and TeX math to Typst with Pandoc, then compiles
a transparent PNG. Kitty shows your terminal background through the image.
The light text and colored equations work best on a dark theme.

The viewer sends [Kitty graphics placeholders](https://sw.kovidgoyal.net/kitty/graphics-protocol/#unicode-placeholders)
as rows in normal terminal history. Scroll back with tmux copy mode
(default `Ctrl-b` then `[`, press `q` to leave). The verdict and theorem IDs
remain selectable text. Terminal image cache eviction or reattachment can
remove images from older rows. Run the command again to redraw them.

### Ask Codex in the viewer

Install the Codex CLI on the machine running the viewer. Run `codex login`
once if you haven't signed in. Start the viewer in Kitty as shown above,
then type directly at the prompt.

```text
openset> Explain binary search in set theory. Use zero-based indices.
openset> What changes if the target occurs twice?
openset> /new
openset> Give a mechanical proof that the intersection of two sets is a subset of the first.
```

For one answer from the shell, run

```sh
./openset --graphics kitty --ask "Explain binary search in set theory."
```

While Codex works, the viewer shows elapsed time, public updates and a
three-line live preview. The typeset reply replaces the preview in normal
scrollback. Proofs and other fenced code stay selectable with syntax
highlighting. Set `NO_COLOR=1` to turn off terminal text colors. Redirected
output contains the final answer and any verdict without progress or ANSI
escapes. Press `Ctrl-c` while Codex is working to cancel the request.

![A live Codex conversation in Kitty and tmux with typeset equations, highlighted OpenSet source and a PROVED verdict](docs/terminal-codex.png)

Each question starts the local [Codex app server](https://learn.chatgpt.com/docs/app-server)
over private standard input and output pipes with `--approve-for-me` and
[automatic approval review](https://learn.chatgpt.com/docs/developer-commands?surface=cli).
The viewer requests an ephemeral thread in a temporary directory. It uses
your local login and model settings, with shell commands, hooks, plugins,
MCP servers, apps, web search and subagents disabled for the call. Tested
with Codex CLI 0.179.0. No additional port is opened.

OpenSet prepares the conversation for Codex and typesets the final reply.
Both services see the conversation. OpenSet keeps the last
eight messages, including proof feedback, and clears inactive sessions after
a day on the next successful chat. Use `/new` for fresh context. The first
fenced `openset` or `typ` block beginning with `#proof` is checked and remains
selectable in scrollback. The verdict applies only to that block. Saving a
proof requires an explicit upload.

For a repeatable example without a model call, run `./openset --binary`.
The [lesson](proofs/binary-search.md) explains the halving bound. The
[proof](proofs/binary-search.typ) checks that a failed comparison shrinks the
candidate set while preserving every match, and that exhaustion implies absence.
In the [finite trace](examples/binary-search.typ), change the target from 18
to 17 to try an unsuccessful search.

### Commands

| At the `openset>` prompt | From the shell | Result |
| --- | --- | --- |
| `/binary` | `./openset --binary` | Check and explain the binary search invariant. |
| `/demo` | `./openset --demo` | Check and explain real-capacity max-flow min-cut. |
| `/ford` | `./openset --ford` | Check and explain the Mizar-backed Ford–Fulkerson proof. |
| `/render notes.md` | `./openset --render notes.md` | Typeset a local Markdown file on the server. |
| `/check proof.typ` | `./openset --check proof.typ` | Check a symbolic proof without saving it. |
| `/upload proof.typ` | `./openset --upload proof.typ` | Check, store, and print the proof ID. |
| `/list` | `./openset --list` | Show the latest 50 stored IDs and theorem names. |
| `/get ID` | `./openset --get ID` | Retrieve the source and check it again. |
| Type a question | `./openset --ask "Explain a cut"` | Ask Codex or the [optional server model](#optional-model-connector). |
| `/new` or `/quit` | | Start a fresh conversation or close the viewer. |

Use `--graphics auto` (the default), `kitty`, `iterm`, or `text`.
Direct iTerm2 and WezTerm sessions can use `--graphics iterm`. Text mode
preserves the TeX source for copying and logs. Automatic mode uses text when
stdout is redirected.

If the server runs elsewhere, copy the [openset script](openset) to the
viewer machine. Set `OPENSET_URL` or pass `--url` with
the server's base URL, without `/mcp`. Files passed to the viewer are read
locally and sent to that server for checking or rendering.

### Render your own notes

Pipe Markdown to the viewer or pass a file with `--render`. Use single dollar
signs for inline math and double dollar signs for a displayed equation. The
quoted delimiter below keeps the shell from expanding the dollar signs.

```sh
./openset <<'MATH'
For a finite set $V$, take $A \subseteq V$. Its complement contains
exactly the elements of $V$ outside $A$.

$$V \setminus A = \{x \in V \mid x \notin A\}$$
MATH
```

Rendering displays the prose and equations. To check a claim mechanically,
send an OpenSet program instead.

## Write a proof

The two program formats both use the `.typ` extension. Put `#proof` on
the first line to select the symbolic checker.

| Input | Syntax | How to run it |
| --- | --- | --- |
| Finite program | Typst-style expressions with explicit domains, `#let`, `#eval`, `#assert`, `#theorem` | Web editor, `./settyp`, or `openset_eval` |
| Symbolic proof | `#proof` on line one, then typed declarations and proof commands | Web editor, `./openset --check`, `./settyp --prove`, or `openset_prove` |
| Explanatory notes | Markdown with TeX math | `./openset --render` or standard input |

Here is a complete proof that the intersection of two sets is a subset of
the first set. Run it against the server from your shell.

```sh
./openset --check - <<'PROOF'
#proof
#theorem restrict(A:Set,B:Set) = $ subset(intersection(A,B),A) $
intro x
auto
qed
PROOF
```

The expected result is `OpenSet  PROVED  restrict`. The parameters `A` and
`B` range over arbitrary subsets of the same finite universe. `intro x` fixes
an arbitrary element. `auto` checks that membership in both sets implies
membership in `A`. `qed` succeeds only after every goal closes.

Try replacing `intersection` with `union`. The checker rejects line 4
because an element of `B` alone can belong to the union. A rejected proof
can also mean that a step needs more evidence.

For quantified predicates, scoped assumptions, list induction, finite extrema,
and exact linear arithmetic, see the [proof language guide](docs/proofs.md)
and [working examples](proofs/sets.typ). The checker is experimental. Its
own implementation has not been independently verified.

### Read the verdict

| Verdict | What OpenSet established |
| --- | --- |
| `VERIFIED` | A finite claim passed on the supplied data and domains. |
| `PROVED` | The proof closed under OpenSet's deduction rules without imported Mizar premises. |
| `INHERITED` | A checked derivation relies on one or more typed Mizar imports. The report lists their IDs, including dependencies through lemmas. |
| `EXTERNAL` | A citation resolved to a record in the pinned Mizar index. |
| `FAILED` | A check failed. Inspect the offending step or the finite counterexample. |

### Upload and retrieve proofs

Use `--check` to verify a draft on the server without storing it. For a
local-only check, use `./settyp --prove` with the file path. An upload makes
the source available to everyone who can reach the [shared proof store](#storage-and-limits).

```sh
./openset --check proofs/max-flow-min-cut.typ
./openset --upload proofs/max-flow-min-cut.typ
./openset --list
```

Copy the full 64-character ID from the output and replace `ID` in
`./openset --get ID`. The server checks the retrieved source with the
current checker. The ID is the SHA-256 digest of the submitted source.
Identical submissions share one record. Changing a comment changes the ID.

Uploads accept complete `#proof` programs with at least one closed theorem.
Both `PROVED` and `INHERITED` proofs can be stored. A citation alone, a
finite test, or an unfinished proof cannot be uploaded. The viewer and
MCP clients share the same store.

## Two network flow proofs

For distinct vertices $s,t$ in a finite directed network, a separating cut
is a subset $S$ containing $s$ and excluding $t$. Write $\delta^+(S)$ for
the edges leaving $S$ and $c_e$ for each edge's capacity. The largest
feasible flow value $|f|$ equals the smallest cut capacity.

$$
\max_{f\ \mathrm{feasible}} |f|
= \min_{\substack{S\subseteq V\\s\in S,\ t\notin S}}
\sum_{e\in\delta^+(S)} c_e
$$

| Demo | Assumptions and conclusion | Evidence |
| --- | --- | --- |
| `./openset --ford` | Natural-number capacities and edge flows. Mizar's Ford–Fulkerson computation terminates and returns a maximum flow bounded by every separating cut. | `INHERITED` from `GLIB_005:12`, `:17` and `:19`. [Proof](proofs/ford-fulkerson.typ) · [Explanation](proofs/ford-fulkerson.md) |
| `./openset --demo` | Nonnegative real capacities and real edge flows. A feasible flow and a cut attain the same value, including on networks with loops and parallel edges. | `PROVED` by eight lemmas and induction on the edge list. [Proof](proofs/max-flow-min-cut.typ) · [Explanation](proofs/max-flow-min-cut.md) |

The distinction matters because [Mizar's `FF:ELabeling`](third_party/mizar/mml/glib_005.miz#L127)
requires natural-valued flows even in theorems 11 and 12, which allow real
edge weights. The real-capacity proof establishes equality and attainment
directly. It makes no termination claim for arbitrary real-capacity
augmenting paths. Inspect the [network definitions](proofs/network.typ)
and the [Ford–Fulkerson interpretation](proofs/ford.typ).

Run `./openset --graphics kitty --demo` to read the argument and see the
checker’s verdict beneath it.

![Max-flow min-cut in Kitty and tmux, with the cut bound, induction argument, and OpenSet PROVED verdict](docs/terminal-max-flow.png)

## Mizar Mathematical Library

The repository includes the [original articles](third_party/mizar/mml)
from release `8.1.15_5.106.1517`. The index lists 1,525 articles, 76,668
theorem declarations, and 858,162 source citation occurrences.
See [license and provenance](third_party/mizar/NOTICE.md).

In the [library browser](http://127.0.0.1:7980/theorems.html), search for
`Ford Fulkerson` or a canonical ID such as `GLIB_005:19`.

![Mizar search result for GLIB_005:19 showing the maximum flow theorem and the Read proof and Copy citation controls](docs/mizar-search.png)

Click **Read proof** or [open theorem 19 directly](http://127.0.0.1:7980/theorems.html?theorem=GLIB_005%3A19).
The source viewer jumps to line 4961. The next line gives the
`natural-weighted` hypothesis.

<details>
<summary>See the theorem in the original Mizar source</summary>

![Source viewer highlighting line 4961 in glib_005.miz, followed by the hypotheses and the start of the proof](docs/mizar-source.png)

</details>

**Cite a record.** Add `#cite MIZAR:XBOOLE_1:1` to a finite program.
OpenSet displays its statement, source location, and `EXTERNAL` verdict.
See [examples/mizar.typ](examples/mizar.typ).

**Use a theorem as a premise.** A symbolic proof can import a registered
rule and instantiate it with typed arguments.

```typst
#proof
#import MIZAR:XBOOLE_1:1 as transitive
#theorem nested(A:Set,B:Set,C:Set) = $ imp(subset(A,B) and subset(B,C),subset(A,C)) $
use rule = transitive(A,B,C)
auto rule
qed
```

This returns `INHERITED`. The [bridge](src/mizar_bridge.py) checks the pinned
article and statement digests. OpenSet trusts the hand-written interpretation
and checks how the proof uses it. It does not replay the original Mizar proof.
Only [registered mappings](docs/proofs.md#inheriting-a-mizar-result) can
supply premises. Click a dependency in the editor's **Proof** tab to inspect
the Mizar source.

## Connect an agent with MCP

Use **Streamable HTTP** at `http://127.0.0.1:7980/mcp`. The same server
handles the web app and terminal requests.

[.codex/config.toml](.codex/config.toml) registers `openset` for Codex in
this repository. With the server running, open a new Codex session here.
Run `codex mcp get openset` in the shell to inspect the configuration.
You can test the endpoint independently with this request.

```sh
curl -fsS http://127.0.0.1:7980/mcp \
  -H 'Content-Type: application/json' \
  --data '{"jsonrpc":"2.0","id":1,"method":"tools/call","params":{"name":"openset_eval","arguments":{"source":"$ {x * x | x in [1, 2, 3, 4], x > 2} $"}}}'
```

Look for `{9, 16}` in `result.structuredContent.output` and `isError: false`.
To try a complete proof workflow, give your agent this prompt.

> Fetch the `maxflow` example with `openset_examples`. Pass the returned
> source unchanged to `openset_prove`. If the theorem is PROVED, store it with
> `openset_upload_proof`. Retrieve it with `openset_get_proof` and report
> the proof ID, theorem name, verdict, and any Mizar dependencies.

| Tool | Arguments | Result |
| --- | --- | --- |
| `openset_examples` | `{}` or `{"slug":"maxflow"}` | List examples or fetch `source`. Try `symbolic`, `ford`, or `maxflow`. Use `network` and `forddefs` for their definitions. |
| `openset_eval` | `source` | Evaluate a finite program. |
| `openset_prove` | `source` | Return a proof transcript, finite evidence, or a diagnostic. |
| `openset_search_mizar` | `query` | Find up to 30 entries by title, statement, or ID. |
| `openset_upload_proof` | `source` | Check and store a symbolic proof. Return `id`, `verdict`, `theorems`, `imports`, and per-declaration `results`. |
| `openset_list_proofs` | `{}` | List the latest 50 stored IDs and theorem names. |
| `openset_get_proof` | `id` | Return the complete source and fresh verification results. |
| `openset_render` | `source` | Render a C evaluator program as a PNG image block. |
| `openset_export_typst` | `source` | Export checked `#step` deductions as a Typst document. |

Pass a complete program as the `source` string on each call. Bindings last
for one run. Check `isError` before using a tool result. For an upload,
inspect `structuredContent.verdict` and `imports` before relying on the claim.

## Optional model connector

To use a server model, launch `./openset --provider server` or set
`OPENSET_PROVIDER=server`. This route works without a local Codex CLI.
The browser's
[agent lab](http://127.0.0.1:7980/agents.html) can ask the same provider to
propose finite OpenSet source. Both features are optional.

| Environment variable | Where to set it | Purpose |
| --- | --- | --- |
| `OPENSET_MODEL_URL` | Server | Full OpenAI-compatible chat completions URL or Ollama `/api/chat` URL. |
| `OPENSET_MODEL_NAME` | Server | Model identifier accepted by the provider. |
| `OPENSET_MODEL_ACCESS_TOKEN` | Server and viewer | Shared token for model requests. In the browser, enter it in the agent lab. |
| `OPENSET_MODEL_API_KEY` | Server only | Provider bearer key, if required. |

Export these settings before starting the server. Compose forwards them to
the container. Use `host.docker.internal` in the URL for a provider on the
Docker host. After changing the settings, rerun `docker compose up -d`.

```sh
curl -fsS http://127.0.0.1:7980/api/agents/model/status
./openset --provider server --ask "Explain why the capacity of every cut bounds a feasible flow."
```

The server model and local Codex use separate session histories. The
browser's agent lab uses the server connector only.

In the browser, **Ask Model** adds a proposed turn for review. **Run All**
executes the transcript. Later turns can reuse earlier bindings. The three
included demos run locally, and you can save the program or a JSON trace.

![The Square Workshop in the agent lab, with editable planner source and a checked execution trace for the planner, builder, and verifier](docs/agent-lab.png)

## HTTP API

Use `http://127.0.0.1:7980` as the base URL. Send JSON with
`Content-Type: application/json` for POST requests.

```sh
curl -fsS http://127.0.0.1:7980/api/eval \
  -H 'Content-Type: application/json' \
  --data '{"source":"$ {x * x | x in [1, 2, 3]} $"}'

curl -fsS http://127.0.0.1:7980/api/harness \
  -H 'Content-Type: application/json' \
  --data '{"action":"check","source":"#proof\n#theorem restrict(A:Set,B:Set) = $ subset(intersection(A,B),A) $\nintro x\nauto\nqed\n"}'
```

| Endpoint | Request and response |
| --- | --- |
| `GET /api/health` | Server and engine status. |
| `GET /api/examples` and `GET /api/examples/{slug}` | Example catalog and source. |
| `POST /api/eval` and `POST /api/prove` | Pass `source`. Read `ok`, `output`, and `ms`. Failed checks return HTTP 422 with a diagnostic. |
| `POST /api/render` and `POST /api/export-typst` | Pass C evaluator source for PNG output or a checked `#step` program for a Typst document. |
| `POST /api/harness` | Viewer actions described below. Inspect `ok` and any `error` or rendering `warning` in the JSON response. |
| `POST /mcp` | MCP JSON-RPC requests. |
| `GET /api/library/stats` | Pinned release and index counts. |
| `POST /api/library/search` | Send `{"query":"Ford Fulkerson"}` for up to 30 matches. |
| `POST /api/library/browse` | Send `{"page":"0"}` for 40 articles. Add `"article":"GLIB_005"` to browse its theorems. |
| `GET /api/library/theorem/GLIB_005:19` and `GET /api/library/source/GLIB_005` | Theorem metadata and full article text. |
| `GET /api/agents/model/status` and `POST /api/agents/model` | Inspect model availability or request a proposed turn with `token`, `task`, and optional `context` and `feedback`. |
| `WS /ws` | Send `{"source":"...","mode":"prove"}` or omit `mode` to evaluate. Receive status, result, and generic activity messages. |

The harness accepts `check` and `upload` with `source`, `get` with `id`,
and `list` without arguments. For typeset output, use `demo`, `ford`, `binary`,
`render` with `markdown`, or `ask` with `prompt` and `token` for the server model.
Local Codex clients send `codex_prompt` with `prompt`, pass the returned
`prompt` to Codex, then send `codex_reply` with the original question in
`prompt` and the answer in `markdown`. Include the previous reply's `session`
in both requests for follow-ups. Set `columns` to the terminal width. With
graphics enabled, read `png` for a short answer or ordered `parts` for longer
answers and fenced code. Each part has either `png` and `markdown`, or
`source` and `language`. If rendering fails for a section, its Markdown is
returned as source alongside the other typeset sections. Set `graphics` to
`false` to omit images.

### Storage and limits

- Compose publishes the listener on loopback. **Proof storage is shared and
  unauthenticated.** Anyone with access can upload and retrieve proofs.
  Restrict access to trusted clients if you expose the server through a proxy.
  The model access token applies only to the server model connector.
- The Compose `proofs` volume mounts at `/app/state`. A native server uses
  `OPENSET_STATE_DIR` or `./state`. The SQLite database stores proofs and
  model sessions, with a 64 MiB limit at the default page size.
- Programs are limited to 32,768 UTF-8 bytes. The harness accepts 16,000 bytes
  of Markdown or 2,000 bytes per model prompt. Evaluation and `/api/prove`
  have a five-second wall limit. Each harness request has 28 seconds.
  The viewer allows up to 180 seconds for local Codex between requests.
- The server runs workers with CPU, memory, and output limits. Browser
  requests and WebSocket connections support the same origin and
  `https://openset.piprocess.org`. The vendored facil.io revision is recorded
  in [vendor/facil-io-commit.txt](vendor/facil-io-commit.txt).

## Native build and tests

On Linux, install a C11 compiler, Make, pkg-config, FreeType and libpng
development files, SQLite 3, DejaVu fonts, and Python 3. The build links
`libsqlite3.so.0` by default. Override `SQLITE_LIBS` for a different library.
The native server needs Pandoc and Typst on its `PATH` for graphical viewer
output. The Docker image includes Pandoc 3.15 and Typst 0.15.1.

```sh
make all mml-index
./settyp examples/sets.typ
./settyp --prove examples/proofs.typ
./settyp --prove proofs/sets.typ
./settyp --prove proofs/ford-fulkerson.typ
./settyp --prove proofs/max-flow-min-cut.typ
make serve
```

`./settyp` runs locally without a server. `./settyp-web` serves the editor,
MCP, and harness. `make serve` binds to `127.0.0.1:7980`. To run alongside
Compose, use `./settyp-web 127.0.0.1:7981` and point the viewer at it with
`./openset --url http://127.0.0.1:7981 --demo`.

Run `make test` for evaluator, proof, and Mizar checks. Run `make test-web`
for HTTP, MCP, WebSocket, terminal, and model tests. Web tests also use curl,
Node.js, and Python 3. Put Pandoc, Typst, and tmux on the test machine's
`PATH` to exercise rendering and scrollback. Model tests use a local fake provider.

### Browser and offline use

The editor runs the finite C evaluator and PNG renderer in a WebAssembly
worker, with HTTP and WebSocket fallback. The installable web app caches
the editor, examples, engine assets, and previously fetched Mizar citation
records. It saves drafts locally. Symbolic `#proof` checks, library searches,
article browsing, uploads, and model calls require the server.

The repository includes the generated WebAssembly files. Rebuild with
`make wasm` if `emcc` is installed, or use the pinned Emscripten image.

```sh
docker run --rm -v "$PWD":/src -w /src emscripten/emsdk:3.1.74 make wasm
```

## Finite program reference

The C evaluator accepts a small ASCII subset of Typst-style math with OpenSet
extensions. It evaluates expressions over explicit finite domains. It does
not execute arbitrary Typst scripts, macros, or layout commands.

### Expressions

Write one statement per line. Blank lines and `//` comments are allowed.
`#let` binds a value. A bare equation or `#eval` prints a result. `#assert`
and `#theorem` check predicates and fail on a false claim.

```typst
#let nums = $ range(1, 10) $
#let evens = $ {x | x in nums, x % 2 = 0} $
#eval $ evens $                         // {2, 4, 6, 8}
$ [x * x | x in nums, x < 5] $          // [1, 4, 9, 16]
$ {x: x * x | x in nums, x < 5} $       // {1: 1, 2: 4, 3: 9, 4: 16}
$ {x + y | x in [1, 2], y in [10, 20]} $
#assert $ len(evens) = 4 $
#theorem only_even = $ forall(x, evens, x % 2 = 0) $
```

- A comprehension generates values, filters them by predicates, and evaluates
  the expression before `|`. Sets remove duplicates in first-seen order.
  Lists keep duplicates. Later dictionary entries replace earlier values
  with the same key.
- Generators form nested loops. Later domains can refer to earlier bindings.
  Parenthesize a membership test such as `(x in allowed)` inside a predicate
  to distinguish it from a generator.
- Literals include signed integers, quoted strings, lists, sets, and
  dictionaries. Operators include `+ - * / %`, `= == != < <= > >=`, `in`,
  and `and or not`. Division truncates. Booleans print as `0` or `1`.
- Use `range(stop)` or `range(start, stop, step)` with optional step.
  The stop value is excluded. Other built-ins include `len`, `union`,
  `intersection`, and `difference`. Domains must be finite lists or sets.
  Collections are capped at 100,000 elements. Overflow and division by zero
  raise errors.

### Finite proof checks

`./settyp --prove examples/proofs.typ` reports comparisons, quantifier
cases, witnesses, and counterexamples. The transcript displays at most
32 cases per quantifier. A failed claim gives a nonzero exit status.

The C evaluator also checks short symbolic deductions such as those in
[examples/deduction.typ](examples/deduction.typ).

```typst
#step identity_a = $ A = A $ by refl
#step identity_b = $ B = B $ by refl
#step both = $ (A = A) and (B = B) $ by and_intro identity_a, identity_b
#theorem both_equalities = $ (A = A) and (B = B) $ by exact both
```

These rules compare syntax trees for equalities and conjunctions. They
support `refl`, `exact`, `symm`, `trans`, `and_intro`, `and_left`, and
`and_right`. Each cited premise must already be checked. Use the
[symbolic proof language](docs/proofs.md) for quantified proofs and induction.

### Rendering

```sh
./settyp --png examples/sets.typ sets.png
./settyp --png examples/relational.typ relational.png
./settyp --export-typst examples/deduction.typ deduction-proof.typ
```

The C renderer lays out source equations and results with FreeType and
libpng. Its default font is DejaVu Serif. Set `OPENSET_FONT` to another
TrueType font path to override it. The export command writes a Typst
document from checked steps. For typeset prose with inline math, use
[the viewer's Markdown input](#render-your-own-notes).

### Finite domain relational calculus

A relation is a set of equal-length tuples such as
`{["Captain", "Kirk", 1], ["Science", "Spock", 2]}`.

| Function | Meaning |
| --- | --- |
| `domain(R)` | Set of atomic values in the relation. |
| `holds(R, a, b, ...)` | Test whether a tuple occurs in the relation. |
| `exists(x, D, P)` and `forall(x, D, P)` | Bind `x` over the finite domain `D` and check `P`. |
| `select_eq(R, column, value)` and `project(R, column, ...)` | Select matching tuples and project columns by zero-based index. |
| `join_eq(A, a_column, B, b_column)` | Concatenate matching tuples from both relations. |

[examples/relational.typ](examples/relational.typ) compares finite, guarded
[domain relational calculus](https://en.wikipedia.org/wiki/Domain_relational_calculus)
queries with their relational algebra equivalents. The checked examples
illustrate [Codd's theorem](https://en.wikipedia.org/wiki/Codd%27s_theorem).
Their assertions cover the supplied relations.

The native CLI can read `sqlite("database.sqlite", "SELECT ...")` into a
set of tuples. Use a single read-only query with integer or text columns.
Duplicate rows collapse. Server-side OpenSet programs can query only
`third_party/mizar/mml.sqlite`, the public Mizar index.

## Troubleshooting

| Symptom | What to check |
| --- | --- |
| Connection refused | Run `docker compose ps` and `docker compose logs --tail 50 settyp`. Check `/api/health` on the same port as the viewer. |
| Raw TeX appears in Kitty | Run `./openset --graphics kitty --demo` in a terminal. In tmux, enable passthrough in that pane. Check any rendering warning from the server. |
| A proof file appears as prose | Piped input defaults to Markdown. Use `./openset --check - < proofs/sets.typ` to check a program from stdin. |
| A citation resolves but an import fails | Only registered typed mappings can be imported. On a native install, run `make mml-index` and check the ID and required definitions. |
| Opening `/mcp` in a browser returns 405 | The endpoint accepts POST. Try the [JSON-RPC example](#connect-an-agent-with-mcp). |
| Codex chat fails | Check `codex login status` and `codex --approve-for-me app-server --help`. The proof demos run without Codex. |
| Server model is unavailable | Inspect `/api/agents/model/status` and the [connector settings](#optional-model-connector). |
