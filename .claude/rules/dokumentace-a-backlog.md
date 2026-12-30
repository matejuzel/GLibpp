---
paths:
  - "docs/**"
---

# Written outputs, the backlog, documentation and the schema

## Where written outputs go: `docs/`

Analyses, decision write-ups and diagrams that should outlive a conversation live under `docs/`, indexed by `docs/README.md` (read it for the naming rules): dated snapshots in `docs/analyzy/` as `RRRR-MM-DD-tema.md`, living diagrams in `docs/schema/`. Never drop such files into the repo root, and add every new document to the table in `docs/README.md`. The current analysis is `docs/analyzy/2026-12-08-kvalita-a-architektura.md`.

**Working outputs go to `work/`** (owner's instruction, 2026-12-08): screenshots, logs, measurement results, run directories and one-off helper scripts produced while verifying something belong in the `work/` folder in the repo root, not in the system temp directory or anywhere else in the tree. Pictures (screenshots, previews) go into a subfolder named after the day, `work/YYYYMMDD/` (owner, 2026-12-30). The folder is in `.gitignore` and is never committed; anything worth keeping moves to `docs/`.

## The backlog: `docs/backlog.md`

`docs/backlog.md` is the list of what needs doing — each item has a stable ID made of its group's full name and a number (`Build-`, `Chyba-`, `Test-`, `Stabilita-`, `Engine-`, `Registr-`, `Dokumentace-`, `Funkce-`, `Streaming-`; decisions are `Volba-`), a priority (P1–P3), the items it depends on and a status. Take the next piece of work from it: the highest-priority item with no open dependency, unless the owner says otherwise. Keep it current as part of the work itself: when an item is finished, set its status to `hotovo` with the date and commit and see what that unblocks; record a newly found problem as a new item with priority, dependencies and source; when a priority or dependency changes, change it there and say why in one sentence. Refer to items by ID in commit messages and summaries.

## Documentation is part of the work

The owner wants the engine documented well, and written **together with the code, not afterwards** (stated 2026-12-08). In order of importance: the **engine API** (how an application uses the engine), **how the engine works** inside, and **its backends**.

- **Form:** hand-written HTML pages in this repo, in the same style as `docs/schema/aplikace.html` (static files, no generator, no external dependency) — under `docs/api/`, `docs/engine/`, `docs/backendy/`, linked from `docs/README.md`. Text in Czech. In addition, every declaration that is part of the engine's public interface carries a comment stating its contract (what it does, preconditions, which thread may call it, what happens on failure).
- **Definition of done:** a change that adds or alters a public engine interface, the way the engine works (threads, frame path, asset lifecycle, interpolation, batching) or a backend is not finished until the matching page says so too — same change, same commit, exactly like the diagram rule below. A new public interface without documentation is not mergeable work.
- **What a page must do:** explain to a reader who was not there *why* it works that way, not only what the code does; give a short working example for anything a user of the engine calls; state limits and known deviations plainly.
- **The structure exists** (backlog `Dokumentace-1`, 2026-12-14): the hub `docs/index.html`, section indexes `docs/api/index.html`, `docs/engine/index.html`, `docs/backendy/index.html` (each lists its planned pages), the shared stylesheet `docs/styl.css` with the colours in `docs/barvy.css` (also loaded by the schema — change colours only there), the page template `docs/sablona.html` and the rules in `docs/pravidla-dokumentace.html` (what a page contains and in which order, file naming, how a contract comment at a public declaration is written). Read that page before writing a page or a contract comment. A new page starts from the template (fix every path with `../` when it goes into a subfolder) and is entered in its section index. The catch-up items for what already exists are `Dokumentace-2` to `Dokumentace-6`.
- **Checks for documentation work** (owner, 2026-12-14 — the robust checks belong where the engine is changed substantially): pages in `docs/` only (HTML, CSS, Markdown) — no build, tests or mutations; an independent read-through by the `glib-reviewer` agent and a look at the pages in a browser are enough. Contract comments in headers are source changes — build, tests and the encoding check, but no mutations. Schema data — `docs\schema\over.ps1` as well.
- In the summary of a change, say which page was updated or why none needed to be.

## Keep `docs/schema/aplikace.html` in step with the code

`docs/schema/aplikace.html` is the diagram of how the app is put together (seven tabs: layers and dependencies, threads and shared data, the path of one frame, the asset lifecycle, the whole run as thread lanes with their loops and calls, the API by interface, and the engine by logical unit). **After every code change, check whether it still tells the truth, and if not, update it in the same change** — a diagram that lies is worse than none. Most changes need nothing (bug fixes, shader math, tuning, tests). Edit it when a change:

- adds, removes, renames or moves a module, a key class or a file named in a block — tab 1 blocks and the `M` object in the page's `<script>` (per-module description, files, notes);
- adds or removes an `#include` that crosses modules — tab 1 matrix. Regenerate it with `& "docs\schema\zavislosti.ps1" -Update`; `-List` prints the line counts per module for the block labels. Without a switch the script checks the matrix (also in CI);
- changes what crosses between the threads, who owns what, or the start-up / shutdown order — tab 2;
- changes the steps of a logic tick or a rendered frame — tab 3;
- changes how assets are loaded, registered, uploaded to a backend or drawn — tab 4;
- changes what a thread calls during start-up, inside its loop or during shutdown, or what one thread hands to another — tab 5 (the lanes name real functions, so a rename there needs an edit too);
- adds, removes or renames a public type, function or member, or changes its contract, its thread or who calls it — tab 6. Its data are the `ROWS` (the map: groups and which interfaces sit in them) and `API` objects in the `<script>`: one entry per interface with `t` title, `s` short line under it on the map, `k` kind, `f` file, `d` description, `fl` the flow drawing (columns of `[text, thread(, 1 = this interface)]` nodes alternating with arrow labels; threads `window`, `logic`, `render`, `ctrl`, `shared`), `m` member rows `[signature, contract, thread]` or `[group heading]`, optional `ex` example and `n` notes. The contract column condenses the comment at the declaration — that comment stays binding — and says "(bez komentáře)" where the declaration has none; an id in `ROWS` must exist in `API` and vice versa;
- changes what a logical unit offers, needs or promises, or moves code between units — tab 7. Its data are `LAYERS` and `MODS`: per unit `t`, `s`, `dir` (folders today), `ns`, `d`, `api` groups of `[name, what it gives, tab-6 id or null]` by consumer, `inside` (same shape, not part of the unit's API), `needs` `[unit, what for]` (who uses it is derived from the others' `needs`), `thr`, `rules`, `ext`, `iss` `[bad | note, text]`. `needs` must match the `#include` matrix of tab 1 with Core split into Input and the rest; the only intended difference is Input → time (one folder today);
- **fixes one of the marked problems** (red = problem, amber = note; in tab 1 also the `BAD` / `NOTE` maps and the numbered arrows) — remove the mark, and add one when a change knowingly introduces a new cross-layer dependency.

Also bump the commit and date in the page's intro, and check it still renders: `docs\schema\over.ps1` opens it in a headless browser, counts the cells of the dependency matrix and can save a screenshot of a tab (`-Tab 5 -Screenshot work\p5.png`); it also checks that the API map shows every interface, and the module map every unit; `-Api <id>` / `-Mod <id>` check and photograph one detail. It is a single static file, no build; a tab opens directly with `#p1` … `#p7` at the end of the address, one interface with `#p6-<id>`, one unit with `#p7-<id>`. Do not skip this after touching the `<script>` data: one stray bracket stops the whole script, and the page then shows the blocks but an empty dependency matrix and dead click targets. In the summary of the change, say whether the diagram was updated or why it did not need to be.
