# openset: executable set-builder math in C

openset compiles a small, finite subset of Typst-style math into an AST and
evaluates it in C. It treats set-builder notation as a program: a generator
chooses values from a finite domain, optional predicates filter them, and the
expression before `|` produces the result. This follows the usual mathematical
forms `{x | x in E, P(x)}` and `{f(x) | x in E, P(x)}`.

This is an **experimental language subset**, not a port of the Typst compiler
or a general Typst document evaluator. Typst normally *typesets* math; this
program assigns execution semantics to selected equations. It does not run
Typst layout, macros, arbitrary code blocks, or unbounded domains such as `RR`.

## Build and run

```sh
make
./settyp examples/sets.typ
./settyp --png examples/sets.typ examples/sets.png
chafa examples/sets.png
./settyp examples/relational.typ
./settyp --png examples/relational.typ examples/relational.png
./settyp --prove examples/proofs.typ
./settyp --prove examples/deduction.typ
./settyp --export-typst examples/deduction.typ deduction-proof.typ
make test
```

## General deduction and the terminal viewer

A program beginning with `#proof` uses OpenSet's symbolic proof checker.
See the [proof language, trust boundary and Mizar mappings](docs/proofs.md).
The native CLI and server worker for these proofs require Linux and Python 3.
The web editor checks them on the server, so this mode requires a connection.
The older finite evaluator remains available in browser WebAssembly.

```sh
make all mml-index
./settyp --prove proofs/sets.typ
./settyp --prove proofs/ford-fulkerson.typ
./settyp --prove proofs/max-flow-min-cut.typ
docker compose up --build -d
./openset --ford
./openset --demo
./openset --upload proofs/max-flow-min-cut.typ
./openset --list
```

The first graph proof inherits Ford–Fulkerson correctness from a pinned
Mizar interpretation. The second proves max-flow min-cut for arbitrary
nonnegative real capacities by induction on the edges. Select **Run** in
the [Ford–Fulkerson](http://127.0.0.1:7980/?example=ford) or
[max-flow min-cut](http://127.0.0.1:7980/?example=maxflow) editor.
Click an inherited theorem ID to open the local Mizar source at its proof.

The `openset` executable needs only Python's standard library. Run it without
arguments for interactive input. Use `--url` or `OPENSET_URL` to select a
different server. Compose includes Pandoc 3.15 and Typst 0.15.1. For a native
server, put both binaries on the server's PATH to enable graphical output.

| Command | What it does |
| --- | --- |
| `./openset --render notes.md` | Typeset Markdown with inline `$...$` and display `$$...$$` TeX math. Piped input works too. |
| `./openset --check file.typ` | Check a complete symbolic proof without storing it. |
| `./openset --upload file.typ` | Check and store a proof. Repeat submissions of identical source return the same ID. |
| `./openset --get ID` | Retrieve the complete source and recheck with the current kernel. |
| `./openset --ask "Explain a cut"` | Use the server's optional model connector with `OPENSET_MODEL_ACCESS_TOKEN`. |

The server keeps the eight most recent model messages and removes inactive
sessions after a day on the next successful chat. Use `/new` to start over.
Model responses can include a fenced `openset` proof. The server checks the
first such block and returns evidence for the next turn. Upload is explicit.
Only the formal program receives a verdict. Prose is explanatory.

Rendered equations and prose have a transparent background by default.
The foreground colors work best on a dark terminal theme.

For Kitty in tmux, use a true-color client and enable passthrough in the
viewer pane. The client emits ordinary scrollback rows using Kitty graphics
placeholders and leaves the alternate screen alone.

```sh
tmux set -p allow-passthrough on
./openset --graphics kitty --demo
```

Kitty and compatible terminals use the [graphics protocol](https://sw.kovidgoyal.net/kitty/graphics-protocol/#unicode-placeholders).
Direct iTerm2 and WezTerm sessions can use `--graphics iterm`. Unsupported
terminals, redirection and tmux without passthrough use text with TeX source.
Use `--graphics text` for copyable equations or logs. Images depend on the
terminal image cache and may disappear on reattach or eviction.

[View the Kitty and tmux screenshot](docs/terminal.png)

## Local web app

`make serve` builds and starts the facil.io web server at
`http://127.0.0.1:7980`. The editor and output sit side by side on desktop.
The arrow in the editor header expands it to full width with output below;
press it again to restore the two-column layout.
The editor highlights the executable Typst subset, runs `.typ` source, shows
text results, checks finite claims in the Proof tab, and displays a downloadable PNG
rendered by the C engine. No hosted Site or external service is involved.
Browse the example catalog at `/examples.html`. Each example opens in
the editor.
The `/theorems.html` page opens with the complete browsable Mizar article index.
It also shows the claims in OpenSet examples with finite-domain evidence or
deductive rules, verdicts, and links back to the source.

The `/agents.html` lab runs multi-turn experiments in the same C evaluator,
compiled to WebAssembly in the browser. Each turn is a `.typ` fragment. The
demos make speech and a **public** reasoning note executable data with
`#let say` and `#let reason`; later turns reuse earlier bindings and add
comprehensions, queries, citations, and proof checks. Edit or add a turn, run
the full transcript, then save the executable `.typ` program or a JSON trace.
The page runs three demos automatically and works offline after PWA caching.
It does not expose any model's private reasoning.

An optional chat model can propose a new turn for review. Configure the server
with `OPENSET_MODEL_URL` (a full OpenAI-compatible chat completion or Ollama
`/api/chat` URL), `OPENSET_MODEL_NAME`, and `OPENSET_MODEL_ACCESS_TOKEN`.
Set `OPENSET_MODEL_API_KEY` when the provider requires a bearer key. Docker
Compose passes these variables through; `host.docker.internal` reaches a model
running on the Docker host. Enter the access token on the Agents page and
press **ASK MODEL**. The proposal is added to the editor and is only executed
when **RUN ALL** is pressed. The provider key stays on the server.

The web app is installable as a Progressive Web App. Its service worker keeps
the editor, examples, and engine assets available offline. The editor stores
your current draft locally. The browser runs the same C evaluator and PNG
renderer compiled to WebAssembly in a worker; it falls back to the HTTP and
WebSocket server if WebAssembly cannot start. A Mizar citation can run offline
after its theorem record has been fetched once. Library search, article
browsing, and uncached Mizar records still require the server.

The committed `web/settyp-wasm.js` and `.wasm` files are generated with
Emscripten 3.1.74. Rebuild them with `make wasm` when `emcc` is installed, or:

```sh
docker run --rm -v "$PWD":/src -w /src emscripten/emsdk:3.1.74 make wasm
```

To run the same app in Docker instead:

```sh
docker compose up --build -d
docker compose logs -f settyp
```

Compose publishes `127.0.0.1:7980`, so open `http://127.0.0.1:7980`.
Stop it with `docker compose down`. The image builds both C executables and
the browser WebAssembly engine, including the font and runtime libraries needed
for PNG output.

The web app and agents share one facil.io listener.

| Endpoint | Purpose |
| --- | --- |
| `GET /api/health` | Check that the server is running. |
| `POST /mcp` | Connect an agent using MCP over Streamable HTTP. |
| `POST /api/harness` | Send an action (`check`, `upload`, `get`, `list`, `demo`, `ford`, `render`, `ask`). Use `source`, `id`, `markdown` or `prompt` for the corresponding input. Responses include `ok`. |
| `GET /api/examples` | List the example repository. |
| `GET /api/examples/{slug}` | Load one listed example's source. |
| `POST /api/eval` | Evaluate `{ "source": "..." }` and return `{ok, output, ms}`. |
| `POST /api/prove` | Check finite claims and deductive steps; return their transcript as `{ok, output, ms}`. Invalid or false claims return HTTP 422. |
| `POST /api/export-typst` | Check deductive steps and return a readable Typst proof document as plain text. Invalid steps return HTTP 422. |
| `POST /api/render` | Render the same JSON source and return `image/png`. |
| `WS /ws` | Send `{ "source": "..." }` for evaluation or `{ "source": "...", "mode": "prove" }` for finite verification; receive status and result JSON. |

For example:

```sh
curl -s http://127.0.0.1:7980/api/eval \
  -H 'content-type: application/json' \
  --data '{"source":"$ {x * x | x in [1, 2, 3]} $"}'
```

facil.io serves static assets, handles JSON and WebSockets, and uses local
Pub/Sub to fan out generic activity updates. openset runs in a child process
with source, output, memory, and time limits. The server binds to loopback by
default; pass a different `host:port` to `./settyp-web` if needed. The
browser API and WebSocket accept `https://openset.piprocess.org` as an origin.
The vendored facil.io single header is pinned to the commit recorded in
`vendor/facil-io-commit.txt`, with its license alongside it.

Run `make test-web` for HTTP, MCP, PNG, WebSocket, Pub/Sub, and browser-origin API
checks. This test uses `curl`, Node.js, and Python 3 in addition to the C
build dependencies.

### Connect an MCP client

Start the app with `make serve` or `docker compose up --build -d`. The same
facil.io process serves the editor and **`http://127.0.0.1:7980/mcp`**.
The project configuration in [`.codex/config.toml`](.codex/config.toml) registers
it as `openset` for Codex in this repository. Start a new Codex session here
after the server is running. For other agents, select Streamable HTTP and
enter the same URL. The endpoint accepts JSON-RPC over POST. Opening it with
a browser GET returns HTTP 405.

| Tool | Arguments | Result |
| --- | --- | --- |
| `openset_examples` | `{}` or `{"slug":"deduction"}` | List the catalog or retrieve a runnable program. |
| `openset_search_mizar` | `query` | Find up to 30 pinned Mizar entries by title, ID or statement. Try `Ford Fulkerson`. |
| `openset_upload_proof` | `source` | Check a `#proof` program, save only successful proofs and return the full SHA-256 source ID, statements, steps and dependencies. |
| `openset_get_proof` | `id` | Retrieve and recheck the exact program, including imported dependencies. |
| `openset_list_proofs` | `{}` | Return the 50 most recently stored proof IDs and theorem names. |
| `openset_eval` | `source` | Evaluate a finite OpenSet program and return its output. |
| `openset_prove` | `source` | Check claims and deductions, including witnesses and counterexamples. |
| `openset_render` | `source` | Return a PNG as an MCP image block. |
| `openset_export_typst` | `source` | Return a checked deductive proof as Typst text. |

For example, call `openset_eval` with the following arguments to get `{9, 16}`.

```json
{"source":"$ {x * x | x in [1, 2, 3, 4], x > 2} $"}
```

Send a complete program on each call. Bindings last for one run. Use ASCII
operators such as `in` and keep the source within 32,768 UTF-8 bytes. Use slugs `symbolic`, `ford` and `maxflow` for symbolic programs.
Fetch `network` and `forddefs` to inspect their definitions. Evaluation
and proof checks have a five-second limit. The harness worker has a
28-second wall limit including model and rendering subprocesses. Evaluation, proof and
export results include text and `structuredContent` with `ok`, `output` and
`ms`. Check `isError` for tool failures and read the returned diagnostic
before retrying. For a proof example, pass the `source` from
`openset_examples({"slug":"deduction"})` to `openset_prove`.

The proof store uses the Compose `proofs` volume or the native
`OPENSET_STATE_DIR` directory (default `./state`). The shared SQLite
database has a 64 MiB limit with default page size. The server restricts
programmatic SQLite queries to the public Mizar index. The local CLI
retains read-only access to user-specified databases.

Proof uploads and retrieval have no authentication. All clients with access
can read shared proofs. Compose publishes the listener on loopback.
If you forward the web app through a proxy, restrict access to `/mcp` and `/api/harness` to
trusted clients. The evaluator can read SQLite databases visible to the
server process.

### Rendering

The PNG is rendered inside the C executable with FreeType and libpng. It
contains each source equation and its evaluated result. It is a focused
set-builder renderer, not a replacement for Typst's page layout engine.
openset does not read or reverse-engineer a rendered PDF. The example uses an
explicit finite domain because `range(...)` without `#` is not available
directly in Typst math mode.

Building the PNG renderer requires the `freetype2` and `libpng` development
packages discoverable through `pkg-config`. The default font is DejaVu Serif;
set `OPENSET_FONT=/path/to/font.ttf` to use another TrueType font.

Typst's Rust compiler separates parsing, evaluation, layout into frames, and
raster export. openset currently parses its smaller language, evaluates it,
then lays out rows of equations and values for raster export. It does not
implement Typst's general content model, page frames, or full math layout.

## Finite domain relational calculus

A relation is a set of equal-length list tuples, such as
`{["Captain", "Kirk", 1], ["Science", "Spock", 2]}`. The new functions are:

- `domain(R)` returns the set of atomic values occurring in relation `R`.
- `holds(R, a, b, ...)` tests whether a tuple occurs in `R`.
- `exists(x, D, P)` and `forall(x, D, P)` bind `x` over finite domain `D`
  while evaluating predicate `P`.
- `select_eq(R, column, value)`, `project(R, column, ...)`, and
  `join_eq(A, a_column, B, b_column)` provide relational algebra counterparts.
  Columns use zero-based indexes. A join concatenates the two matched tuples.

For example, `examples/relational.typ` computes captains with domain variables
and `holds`, then computes the same relation using `project(select_eq(...))`.
It also compares a calculus query with an algebraic join query. The equality
assertions pass. This demonstrates a finite, guarded fragment of
[domain relational calculus](https://en.wikipedia.org/wiki/Domain_relational_calculus)
and the correspondence described by
[Codd's theorem](https://en.wikipedia.org/wiki/Codd%27s_theorem). It is not a
proof or a complete implementation of every safe calculus expression.

Like the [Typst SQLite plugin](https://github.com/jrossi/typst-wasm-sqlite),
openset can turn query rows into values used by later equations. Its C runtime
also accepts `sqlite("database.sqlite", "SELECT ...")`, returning a set of
tuples. The database is opened read-only and each column must be integer or
text. Duplicate SQL rows collapse under set semantics. This native loader
uses the SQLite C library already installed on the machine; it is not a WASM
plugin. SQL functions, aggregate queries, and null handling are outside the
calculus correspondence tested here.

The relational built-ins (`domain`, `holds`, quantifiers, algebra, and
`sqlite`) are openset extensions. They are rendered by openset's C PNG renderer;
stock Typst does not provide these functions by default. The SQLite loader
currently links the installed Linux `libsqlite3.so.0`; set `SQLITE_LIBS` when
building against a different SQLite library.

One statement goes on each line. Blank lines and `//` comments are allowed.
The executable forms are:

```typst
#let name = $ expression $
$ expression $
#eval $ expression $
#assert $ predicate $
#theorem name = $ predicate $
```

`#let` binds a result for later lines. A bare equation or `#eval` prints a
result. `#assert` and `#theorem` exit with an error if their predicates are
false during normal evaluation. `#eval`, `#assert`, and `#theorem` are openset
commands, not standard Typst functions.

## Finite proof checks

Use `./settyp --prove examples/proofs.typ` or open the Proof tab after running
an example. The C evaluator checks named `#theorem` claims and `#assert`
statements against the values in the program. It shows the values counted by
`len(...)`, the evaluated sides of a comparison, and cases for `forall` and
`exists`. A failed universal claim shows a counterexample; a true existential
claim shows a witness. Each explicit quantifier domain is finite. The output
shows at most 32 cases per quantifier, while checking all values in that domain
within the server's execution limits. Other predicates receive an evaluated
truth value. A false claim produces a nonzero exit status.

The `examples/deduction.typ` program also shows symbolic deductive steps.
Each step names its claim and cites an inference rule and, when needed,
previously checked steps:

```typst
#step identity_a = $ A = A $ by refl
#step identity_b = $ B = B $ by refl
#step both = $ (A = A) and (B = B) $ by and_intro identity_a, identity_b
#theorem both_equalities = $ (A = A) and (B = B) $ by exact both
```

The C checker compares syntax trees for `refl`, `exact`, `symm`, `trans`,
`and_intro`, `and_left`, and `and_right`. It rejects unknown or later citations,
duplicate names, unsupported formulas, and steps that do not follow from the
cited premises. This first deductive fragment accepts equality of symbolic
names or integers and conjunctions of such equalities. It does not evaluate
symbolic names, and it reports `VERDICT PROVED` rather than the finite checker’s
`VERDICT VERIFIED`. `--export-typst` writes a readable Typst document from
checked deductive steps; `--png` renders them using the C renderer.

The finite mode is bounded verification by execution, not a general proof assistant.

## Mizar Mathematical Library

The pinned Mizar release `8.1.15_5.106.1517` is included in
`third_party/mizar/mml/`: 1,525 original `.miz` articles containing their
proof sources. Run `make mml-index` to rebuild the ignored SQLite index. It
indexes 76,668 theorem declarations and 858,162 source citation occurrences.
The index is a source-level search aid, not an independent Mizar parser or
proof checker. See [third_party/mizar/NOTICE.md](third_party/mizar/NOTICE.md)
for provenance and license terms.

Use the Theorems page to browse all 1,525 articles, page through every indexed
theorem in an article, and read or download each original `.miz` proof source.
Its source viewer jumps to the theorem's line with line numbers and Mizar syntax
highlighting. Search statements or canonical
`ARTICLE:number` identifiers, then copy a citation into an OpenSet program:

```typst
#cite MIZAR:XBOOLE_1:1
```

`./settyp --prove examples/mizar.typ` reports the imported statement and its
source line with `VERDICT EXTERNAL`. `--png` renders the reference, and
`--export-typst` includes it in an export. The C checker confirms that the
reference exists in the pinned index. It does **not** parse the Mizar proof,
recheck it, or admit the statement as a premise for OpenSet's deductive rules.
The `examples/mizar.typ` program pairs a citation with a separate finite claim
that OpenSet checks itself.

Library API: `GET /api/library/stats`,
`POST /api/library/search` with `{"query":"subset"}` (up to 30 results), and
`GET /api/library/theorem/XBOOLE_1:1` for exact lookup and source links.
`POST /api/library/browse` with `{"page":"0"}` lists 40 articles at a time;
add `"article":"XBOOLE_1"` to page through its theorem entries. The original
source is available at `GET /api/library/source/XBOOLE_1`.

## Expressions

```typst
#let nums = $ range(1, 10) $
#let evens = $ {x | x in nums, x % 2 = 0} $
$ evens $                              // {2, 4, 6, 8}
$ [x * x | x in nums, x < 5] $         // [1, 4, 9, 16]
$ {x: x * x | x in nums, x < 5} $      // {1: 1, 2: 4, 3: 9, 4: 16}
$ {x + y | x in [1, 2], y in [10, 20]} $
```

- `{projection | variable in domain, predicate, ...}` produces a set and
  removes duplicates, keeping first occurrence order in printed output.
- `[projection | ...]` produces a list and keeps duplicates.
- `{key: value | ...}` produces a dictionary. Later values replace earlier
  values for the same key.
- Multiple generators form a nested loop. Each domain can refer to variables
  bound by earlier generators.
- Literals include signed integers, quoted strings, lists, sets, and
  dictionaries. Parentheses group expressions.
- Operators: `+ - * / %`, `= == != < <= > >=`, `in`, `and or not`.
  Division is truncating integer division. Boolean results print as `0` or `1`.
- Built-ins: `range(stop)`, `range(start, stop[, step])`, `len(value)`,
  `union(a, b)`, `intersection(a, b)`, and `difference(a, b)`.

Domains must be finite lists or sets. `range` excludes its stop value. Results
are capped at 100,000 elements per collection; arithmetic overflow and division
by zero are errors. For a membership test inside a comprehension predicate,
write parentheses, for example `(x in allowed)`, so it is distinguished from
a generator clause.

The parser intentionally supports one equation per line and a narrow ASCII
notation. Typst Unicode symbols, implicit multiplication, attachments,
fractions, arbitrary Typst scripting, and multiline equations are future work.
