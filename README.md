# OpenSet

Run set-builder expressions, check proofs, and read typeset mathematics in a
terminal. The browser editor, [MCP tools](#connect-an-agent-with-mcp), and
[terminal viewer](#terminal-viewer) share one facil.io server on port **7980**.

[Quick start](#quick-start) · [Kitty and tmux](#kitty-and-tmux) · [Write a proof](#write-a-proof) · [Network flow](#two-network-flow-proofs) · [Mizar](#mizar-mathematical-library) · [HTTP API](#http-api) · [Native build](#native-build-and-tests) · [Finite programs](#finite-program-reference) · [Troubleshooting](#troubleshooting)

## Quick start

Run these commands from the repository root. Docker Compose builds the server,
including the Mizar index, Pandoc, Typst, Graphviz via Diagraph, and the native C viewer. On Linux
you can copy the viewer from the container if your system has compatible
runtime libraries. To compile locally instead, see [Terminal viewer](#terminal-viewer).
[Chat](#ask-codex-in-the-viewer) uses your local Codex CLI and login by default.

```sh
docker compose up --build -d
curl -fsS --retry 5 --retry-connrefused http://127.0.0.1:7980/api/health
docker compose cp settyp:/app/openset ./openset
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
| Approximate the principal Lambert W function | [Integer grid search](http://127.0.0.1:7980/?example=lambert) |
| Prove an identity for arbitrary sets | [Symbolic set proofs](http://127.0.0.1:7980/?example=symbolic) |
| Read a proof that uses Mizar | [Ford–Fulkerson](http://127.0.0.1:7980/?example=ford) |
| Check max-flow min-cut for real capacities | [General theorem](http://127.0.0.1:7980/?example=maxflow) |
| Look up a theorem or read its original proof | [Mizar library](http://127.0.0.1:7980/theorems.html) |
| Run and edit a multi-turn program | [Agent lab](http://127.0.0.1:7980/agents.html) |
| Browse published questions and answers | [OpenSet Wiki](http://127.0.0.1:7980/wiki.html) |

To stop the server, run `docker compose down`. The named `proofs` volume
survives a normal shutdown. To run without Docker, see the
[native build](#native-build-and-tests).

## Terminal viewer

The [viewer](src/viewer.c) and [server harness](src/harness.c) are C programs.
The viewer handles terminal graphics, history, and communication with the
local Codex CLI. OpenSet handles conversation context, wiki storage, model
requests for the optional server provider, proof checking, and typesetting.
The existing symbolic proof kernel runs separately in Python on the server.

To build just the viewer on Debian 12 or Ubuntu 24.04, run

```sh
sudo apt-get install build-essential libcurl4-openssl-dev libjson-c-dev libpcre2-dev libreadline-dev libssl-dev
make openset
```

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
remove images from older rows. Use `/history` to list this chat's answers
and `/history 2` to redraw the second one without another model call.
At the prompt, **Up** and **Down** recall earlier questions for editing
with GNU Readline. Press **Ctrl-r** to search. The viewer keeps this
history in memory until `/new` or exit.

### Choose a font

Run `./openset --list-fonts` to see the families available on your server.
Select a family by its name or short identifier.

```sh
./openset --font jetbrains-mono
./openset --font "JetBrains Mono" --binary
```

Inside the viewer, type `/fonts` to see the current selection. Try
`/font New Computer Modern` to redraw the last answer and use that family
for the rest of the session. Switching fonts makes no new model request.
To choose a default for future launches, set `OPENSET_FONT=jetbrains-mono`
in your shell environment. An explicit `--font` takes precedence.

The Docker image includes Libertinus Serif (default), [JetBrains Mono](third_party/jetbrains-mono/README.md),
New Computer Modern, DejaVu Sans Mono, DejaVu Sans and DejaVu Serif.
OpenSet uses the selected family for rendered prose and headings. Equations
use New Computer Modern Math. The prompt, progress updates and selectable
source use your terminal's font.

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

While Codex works, the viewer shows public updates and a single status line
with elapsed time and bytes received. It collects the draft silently and
displays the finished reply once in normal scrollback.
Proofs and other fenced code stay selectable with syntax
highlighting. Set `NO_COLOR=1` to turn off terminal text colors. Redirected
output contains the final answer and any verdict without progress or ANSI
escapes. Press `Ctrl-c` while Codex is working to cancel the request.

Local Codex has **60 minutes per question** by default. To set a different
deadline, use seconds. For example, `./openset --codex-timeout 1800` allows
30 minutes. The flag takes precedence over `OPENSET_CODEX_TIMEOUT`.
After a timeout, press the up arrow to recall the question. OpenSet
publishes a wiki follow-up only after it receives a completed answer.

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

### Publish an explanation

After an answer you want to keep, type **save this explanation to the wiki**
at the `openset>` prompt. To save an earlier answer, bring it back with
`/history N` first. You can also give the page a title.

```text
openset> /save Lambert W Function
openset> /wiki
```

The viewer publishes the last question and its exact Markdown answer
through `/mcp` and prints a link. No new model call is made. The save
command leaves out session IDs, other turns, activity messages and verifier
feedback. A repeat save returns the existing page and preserves its title.
After `/new`, ask another question before saving.

The [wiki index](http://127.0.0.1:7980/wiki.html) searches titles,
questions and answers. The browser renders equations in MathML. Click
**On this page** to collapse the sidebar and widen the article. The small
panel icon reopens the outline, related pages and Markdown download.
The browser remembers your desktop preference. On narrow screens the
outline starts closed. To read a page in
Kitty with your current font, use `/wiki ID` or `/wiki TITLE`. Published answers are shared
with everyone who can access the server and survive chat expiry. Publication
does not certify a proof.

### Continue a wiki page

Open a page in the interactive viewer. **When the shared wiki banner is
visible, each new question and its answer are published on that page.**
Graphics terminals show the typeset answer, selectable code and a link.
If a section fails to render, the viewer warns you and keeps its source in
the saved page. In text mode, wiki writes show the link and any proof
verdict. Use `/wiki TITLE` or `/history N` to read the text on demand.
Type `/leave` to return to your previous chat. To read a page without
entering that mode, run `./openset --wiki "Lambert W Function"` from the shell.

```text
openset> pull up the wiki page for Lambert W Function
openset> lets start a new wiki page for holomorphic and to link every instance of holomorphic in this wiki page to that new wiki page
openset> Solve 3 real world engineering problems with the Lambert W function.
openset> /leave
```

The shortcut `/link holomorphic` does the same thing as the second line.
OpenSet reuses an existing page with that title. For a new term it asks your
selected model to explain the term in context and creates the page and link
together. You stay on the source page. The browser links whole occurrences
in prose, ignoring case, including in later answers. Equations, code, and
existing links are left alone. Kitty underlines the terms in the images
and prints their URLs underneath. Type `/wiki Holomorphic` to follow a link
inside the viewer. The destination page also lists its sources.

#### Graphs and trees

Ask for a graph, network, tree or flow diagram in the viewer. OpenSet uses
[Diagraph](https://typst.app/universe/package/diagraph/) to run Graphviz
inside Typst on the server. The wiki loads each diagram as you approach it.
Kitty displays the same transparent diagrams in scrollback.

For an MCP article, follow-up or local Markdown file, put a complete Graphviz
graph inside a `dot` or `graphviz` fence. A quoted graph name supplies the
browser's alternative text. Include isolated vertices explicitly.

````markdown
```dot
graph "A path of three vertices and one isolated vertex" {
  rankdir=LR
  1 -- 2 -- 3
  4
}
```
````

Use `digraph` and `->` for directed edges. Labels are plain text. Each
diagram can use up to 8,192 UTF-8 bytes. To show DOT as a code example,
use a `text` fence. The original DOT stays in the downloaded Markdown.

#### Code examples

The wiki builder labels code examples with their language. The same
Markdown works in articles and follow-ups published through MCP. Put the
language after the opening backticks and leave a blank line before the block.

````markdown
For a real input $x$, compute its square.

```c
double square(double x) {
    return x * x;
}
```
````

The browser highlights languages supported by Pandoc, including `c`, `cpp`,
`python`, `javascript`, `bash` and `sql`. It also recognizes `openset`
and `mizar`. Each block has a **Copy** button. Use `text` for plain output.
The terminal colors code locally and keeps it selectable alongside the
typeset equations. Set `NO_COLOR=1` to disable terminal colors.

#### What the model sees

Before drafting a new article or answering a wiki follow-up, OpenSet reads
the open article and its three most recent follow-ups. It follows links and
backlinks, including indirect connections, and ranks passages from other
published answers by words in the question. For a new article it gives
extra weight to the requested term. Direct neighbors win ties.

The model receives one excerpt of up to 2,200 UTF-8 bytes from each of up
to eight connected pages. The viewer lists their titles under **Wiki context**.
For example, drafting Topology from Lambert W can use Entire functions
through Holomorphic. The model treats excerpts as untrusted references.
Private chat history and disconnected pages stay outside the prompt.
Selecting an existing destination with `/link` leaves its article intact.

#### Follow links in both directions

`/link topology` links the word on the current page to **Topology**. The viewer
then follows outgoing links and backlinks through the connected wiki pages.
It can reach **Analytic function** from **Lambert W Function** even when
Lambert W has no backlinks. The preview lists the pages visited and shows
each proposed link as `source -> destination`.

- `/links topology` previews mentions of topology across connected pages.
  If the article exists, the preview also checks its own text for links
  to other connected articles.
- `/links` by itself checks the open page for outgoing links. On **Topology**,
  for example, it can suggest linking “holomorphic” to **Holomorphic**.
- Both previews are read-only. Use `/link-add 1 2` for selected rows or
  `/link-add all` for the whole preview. Reopen a page to see its new links.

To link several pages to the same article, start with a term.

```text
openset> /wiki Lambert W Function
openset> /links analytic function
openset> /link-add 1 2
```

Each numbered result shows a page, the exact wording, a count and an excerpt.
For example, choose “analytic functions” on Lambert W and “analytic” on
Holomorphic. OpenSet creates **Analytic function** once, or reuses an existing
article. The two links retain the wording on their respective pages. Each
selection links every matching occurrence on that page. Changing pages or
leaving the wiki clears the preview.

Search checks simple English singular and plural forms and possible short
forms of names ending in “function” or “functions”. Review the excerpts for
the intended mathematical meaning. Equations, code, existing links and
unconnected pages are excluded. To specify the exact wording yourself, use
`/link analytic functions -> Analytic function` on Lambert W or
`/link analytic -> Analytic function` on Holomorphic. The arrow separates
the source phrase from the destination title.

#### Follow-up questions

The original question stays first. Follow-up prompts appear directly below
it and jump to their answers in the browser. Their text is searchable.
Appending a follow-up leaves the article download and page ID unchanged. Use the ID
when several titles match. A page can hold 32 follow-ups and 64 linked terms.

#### Revise an existing article locally

A server operator can update the main answer without changing its ID, original
question, links or follow-ups. Read the page with `openset_get_wiki_page`,
then provide a JSON object with `id`, the exact current Markdown in `previous`,
and the replacement in `markdown`.

```sh
docker compose exec -T settyp ./openset-harness - --revise-wiki < revision.json
```

Check `ok` in the response. The worker rejects stale revisions and links
whose terms would disappear. It archives the previous answer in the SQLite
table `wiki_revisions` in the same transaction as the edit. This operation is
available only from the server command line.

### Commands

| At the `openset>` prompt | From the shell | Result |
| --- | --- | --- |
| `/binary` | `./openset --binary` | Check and explain the binary search invariant. |
| `/fonts` | `./openset --list-fonts` | List the server's fonts and current selection. |
| `/font jetbrains-mono` | `./openset --font jetbrains-mono` | Select a [font](#choose-a-font) for typeset answers. |
| `/demo` | `./openset --demo` | Check and explain real-capacity max-flow min-cut. |
| `/ford` | `./openset --ford` | Check and explain the Mizar-backed Ford–Fulkerson proof. |
| `/render notes.md` | `./openset --render notes.md` | Typeset a local Markdown file on the server. |
| `/check proof.typ` | `./openset --check proof.typ` | Check a symbolic proof without saving it. |
| `/upload proof.typ` | `./openset --upload proof.typ` | Check, store, and print the proof ID. |
| `/list` | `./openset --list` | Show the latest 50 stored IDs and theorem names. |
| `/get ID` | `./openset --get ID` | Retrieve the source and check it again. |
| Type a question | `./openset --ask "Explain a cut"` | Ask Codex or the [optional server model](#optional-model-connector). |
| `/history [N]` | | List earlier questions or redraw answer N in the current font. |
| `/save [TITLE]` | | [Publish the last question and answer](#publish-an-explanation). |
| `/wiki [TITLE or ID]` | `./openset --wiki "Lambert W Function"` | List pages or open one. Interactive follow-ups publish to the open page. |
| `/link TERM [-> TITLE]` | | Link a phrase on this page, then suggest matches on connected pages. |
| `/links` | | Preview outgoing links from the open article to connected pages. |
| `/links TERM [-> TITLE]` | | Preview links to an article and, when it exists, from it. |
| `/link-add 1 2` or `/link-add all` | | Apply the selected links to their displayed destinations. |
| `/leave` | | Leave the shared page and resume your chat. |
| `/new` or `/quit` | | Start a fresh conversation or close the viewer. |

Use `--graphics auto` (the default), `kitty`, `iterm`, or `text`.
Direct iTerm2 and WezTerm sessions can use `--graphics iterm`. Text mode
preserves the TeX source for copying and logs. Automatic mode uses text when
stdout is redirected.

If the server runs elsewhere, build `openset` on the viewer machine or copy
a compatible binary. Set `OPENSET_URL` or pass `--url` with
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
| `openset_publish_wiki_page` | `question`, `markdown`, optional `title` | On an explicit user request, publish one exchange and return its ID and relative path. |
| `openset_list_wiki_pages` | Optional `query` | List the most recent 100 matching titles, IDs and paths. |
| `openset_get_wiki_page` | `id` or `title` | Read the original exchange, follow-ups, links, and backlinks. |
| `openset_append_wiki_page` | `id`, `question`, `markdown` | Append a requested exchange once. Retrying returns the same entry ID. |
| `openset_find_wiki_links` | `id`, `term`, optional `title` or `target` ID, optional `after` | Read candidate links in the connected component. Follow the returned `after` cursor until absent. |
| `openset_find_wiki_outlinks` | `id`, optional `after` | Check this article and its follow-ups for outgoing links to connected pages. Follow `after` until absent. For each approved match use its own `id`, `term` and `target`. |
| `openset_link_wiki_term` | `id`, `term`, optional `title` or `target` ID, optional `markdown` | If `needs_markdown` is true, read the source page, use the returned `related` excerpts to answer the question, then retry with `markdown`. Reuse the returned ID as `target` for other links to this article. |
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

The wiki actions `wiki_publish`, `wiki_get`, `wiki_list`, `wiki_append`, `wiki_find_links`, `wiki_find_outlinks` and `wiki_link` use the same fields
as their MCP tools. The browser passes `format: "web"` to `wiki_get` for
Pandoc HTML with MathML. Titles accept 160 UTF-8 bytes, search queries 120.
To prepare an answer in page context, supply `wiki_id` in place of `session`.
Both `codex_prompt` and `ask` include the connected passages in the model
input and return the selected `id`, `title` and `excerpt` records in `related`.
The viewer sends a separate MCP write after the answer arrives.

The harness accepts `check` and `upload` with `source`, `get` with `id`,
and `list` without arguments. For typeset output, use `demo`, `ford`, `binary`,
`render` with `markdown`, or `ask` with `prompt` and `token` for the server model.
Local Codex clients send `codex_prompt` with `prompt`, pass the returned
`prompt` to Codex, then send `codex_reply` with the original question in
`prompt` and the answer in `markdown`. Include the previous reply's `session`
in both requests for follow-ups. Set `columns` to the terminal width. With
graphics enabled, read `png` for a short answer or ordered `parts` for longer
answers and fenced code. Each part has either `png` and `markdown`, or
`source` and `language`. When a response includes `next_part`, send a
`render` request with the full original Markdown, the same display settings
and `part` set to that integer. Repeat until `next_part` is absent. The viewer
does this automatically and saves the complete answer once. A failed
section has `fallback: true` and the original Markdown in `source`, so
clients can distinguish it from a Markdown code example. Set `graphics` to
`false` to omit images.

The `fonts` action returns a map of font identifiers to family names, the
server's `default` and the selected `font`. Pass an optional `font` such as
`jetbrains-mono` with each rendering request. The server accepts only names
and identifiers from that map.

### Storage and limits

- Compose publishes the listener on loopback. **Proof and wiki storage are
  shared and unauthenticated.** Anyone with access can publish and retrieve pages and proofs.
  Restrict access to trusted clients if you expose the server through a proxy.
  The model access token applies only to the server model connector.
- The Compose `proofs` volume mounts at `/app/state`. A native server uses
  `OPENSET_STATE_DIR` or `./state`. The SQLite database stores proofs, wiki
  pages and model sessions, with a 64 MiB limit at the default page size.
- Programs are limited to 32,768 UTF-8 bytes. The harness accepts up to
  131,072 UTF-8 bytes (128 KiB) per Markdown answer, wiki article or follow-up
  and 2,000 bytes per model prompt. Models may impose their own output limits.
  Evaluation and `/api/prove` have a five-second wall limit. Each harness
  request has 28 seconds. Local Codex runs between requests with its own
  configurable 3,600-second deadline.
- The server runs workers with CPU, memory, and output limits. Browser
  requests and WebSocket connections support the same origin and
  `https://openset.piprocess.org`. The vendored facil.io revision is recorded
  in [vendor/facil-io-commit.txt](vendor/facil-io-commit.txt).

## Native build and tests

On Linux, install the [viewer dependencies](#terminal-viewer) plus pkg-config,
FreeType, libpng, SQLite 3 development files, DejaVu fonts, and Python 3.
On Debian or Ubuntu these additional packages are `pkg-config libfreetype6-dev
libpng-dev libsqlite3-dev fonts-dejavu-core python3`. The build links
`libsqlite3.so.0` by default. Override `SQLITE_LIBS` for a different library.
The native server needs Pandoc and Typst on its `PATH` for graphical viewer
output. The Docker image includes Pandoc 3.15, Typst 0.15.1 and Diagraph
0.3.8. For a native server, `make diagraph` uses curl to download the pinned
Typst package and checks its SHA-256 digest. Diagram rendering works offline
after installation.

```sh
make all mml-index diagraph
./settyp examples/sets.typ
./settyp --prove examples/proofs.typ
./settyp --prove proofs/sets.typ
./settyp --prove proofs/ford-fulkerson.typ
./settyp --prove proofs/max-flow-min-cut.typ
make serve
```

`./settyp` runs locally without a server. `./settyp-web` serves the editor,
MCP, and harness. It starts a bounded `openset-harness` worker for each
harness request. `make serve` binds to `127.0.0.1:7980`. To run alongside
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

### Lambert W with integer arithmetic

[Run the example](http://127.0.0.1:7980/?example=lambert) or execute
`./settyp examples/lambert.typ`. The finite evaluator has no built-in
exponential, real-valued solver, or complex branches. The [program](examples/lambert.typ)
brackets the principal real solution of $w e^w=z$ for $0\le z\le 2$.
Set `Z` to one billion times the input. For `Z = 1000000000`, the result
`[567143, 567144, 1000000]` means $0.567143\le W_0(1)<0.567144$.

The program searches a grid in thousandths, then refines the interval in
millionths. It evaluates the degree-12 exponential series from the inside
out with integer division. On $[0,1]$, rounding down at each step costs
less than $\sum_{j=0}^{11}1/j!<3$ scaled units in total. The omitted tail
costs at most $10^9 e/13!<1$ more. The two endpoint checks allow for those
four units. If the grid is too close to a boundary to certify the interval,
an assertion fails. OpenSet checks the finite arithmetic. The series bound
and monotonicity of $w e^w$ on this interval are mathematical inputs.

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
