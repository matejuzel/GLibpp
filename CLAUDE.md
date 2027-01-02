# CLAUDE.md

GLibpp is a from-scratch **software 3D renderer** in C++20 on bare Win32 — no external dependencies in the default build and no GPU API needed: the CPU draws by default. Triangles are rasterized on the CPU into plain memory (backend `GuardedBackendDIB`, the committed default) or on the GPU (optional backend `GuardedBackendCUDA`, needs CUDA Toolkit 13.1; a third backend, `GuardedBackendGL` on OpenGL 4.6, can do everything DIB can; still in progress — `Funkce-4`, the finished picture goes through CPU memory; a fourth, `GuardedBackendD3D12` on Direct3D 12, can do everything DIB can as well; in progress — `Funkce-5`, shown straight from the card by its own presenter). The engine (`GLibpp/src/Engine`, `Platform`, `Math`) has five clients and an empty template for a new one (`Examples/Sablona`, created by `Examples/novy_klient.ps1 -Jmeno <Jmeno>`): the demo (`Examples/Auto/src` — a car on a terrain, arrow keys; a click locks the cursor and the mouse then looks around the car, the first ESC releases it; ESC quits), the example `Examples/Krychle` (a spinning cube), the example `Examples/Fontana` (cubes that keep appearing and disappearing), the example `Examples/Kulicky` (colliding balls, the simulation kept apart from what is drawn), and the example `Examples/Svet` (a free flight, WASD + mouse look, through a prepared 3D world — OBJ with materials converted by its `tools/priprav_svet.py`; described by `scena.json`, the engine's scene format (`Assets::SceneDescription`, `Funkce-97`); the data, e.g. a world extracted from the owner's copy of a game, sit in the gitignored `data/gothic/`; a small computed sample world is in git, `data/ukazkovy_svet`; the High Tatras, until `Funkce-94` a client of their own, are one of its scenes, real terrain data prepared outside this repo).

One owner works on it from two machines: a laptop without CUDA and a desktop with it. The skill `glib-detect-machine` tells which one a session is on. Everything a session needs must be in this repository — auto memory does not travel between the machines.

## Commands

Only **x64** builds; the `Win32`/`x86` configurations cannot compile, so never fix a build by switching platform. The MSVC toolchain is Czech-localized, diagnostics come back in Czech.

```sh
# build everything (engine, demo, tests, examples)
"/c/Program Files/Microsoft Visual Studio/2022/Community/MSBuild/Current/Bin/MSBuild.exe" \
  GLibpp.sln -p:Configuration=Debug -p:Platform=x64 -v:minimal -m

# tests: console runner, exit code 0 = all passed; only the groups whose tests are being written or changed (seconds):
./x64/Debug/GLibppTests.exe --only shadow,staticset
# all of them (over a minute): at the close of the work, with the owner's yes, see "When a change is done"
./x64/Debug/GLibppTests.exe
```

```powershell
# deliberate mistakes: do the tests catch them? (-Filter takes parts of mutation names, "a|b")
powershell -NoProfile -ExecutionPolicy Bypass -File GLibppTests\mutace.ps1 -Filter "logika:"
# only check that every mutation's pattern still matches the code (seconds, builds nothing)
powershell -NoProfile -ExecutionPolicy Bypass -File GLibppTests\mutace.ps1 -Check
# CUDA compile checks (machine without the toolkit): the DIB backend substituted, then the real CUDA code with stub headers
powershell -NoProfile -ExecutionPolicy Bypass -File .claude\skills\glib-cuda-check\check.ps1
# every engine header compiles on its own, without any client folder (~30 s; after adding or moving a header or changing #includes)
powershell -NoProfile -ExecutionPolicy Bypass -File .claude\skills\glib-check-headers\check.ps1
# no circle between the parts of the engine, dependency matrix in the schema matches the code (seconds;
# after changing #includes or moving a file; -Update rewrites the matrix)
powershell -NoProfile -ExecutionPolicy Bypass -File docs\schema\zavislosti.ps1
# GLSL of the OpenGL backend checked by glslangValidator (Vulkan SDK; skipped without it), after changing a shader;
# HLSL needs no check of its own, the build compiles it
powershell -NoProfile -ExecutionPolicy Bypass -File GlibShader.ps1 -Check
# the schema page still renders; -Tab 5 -Screenshot work\20261230\p5.png saves a picture of a tab,
# -Api racingwheel / -Mod input checks and pictures one interface or one unit
powershell -NoProfile -ExecutionPolicy Bypass -File docs\schema\over.ps1
```

**Build and test Debug only.** The owner builds Release himself when he wants it (2026-12-10); do not spend time on it unless he asks. While iterating, building just the test project is enough (`-t:GLibppTests`); build the whole solution once before a commit.

The windowed programs are `./x64/Debug/Auto.exe` (demo), `./x64/Debug/Krychle.exe`, `./x64/Debug/Fontana.exe`, `./x64/Debug/Kulicky.exe`, `./x64/Debug/Svet.exe` and `./x64/Debug/Sablona.exe`; run and measure them through the skill `verifier-gui` — after asking (next section).

## Rules that always apply

- **Ask before launching a windowed program** — `Auto.exe` (the demo, `GLibpp.exe` until `Engine-22`), `Krychle.exe`, `Fontana.exe`, `Kulicky.exe`, `Svet.exe`, `Sablona.exe`, any client made from it, or the `verifier-gui` script. Every launch needs its own yes from the owner; an earlier yes does not carry over. A delegated agent must not launch one, and whoever delegates passes this rule on in the brief. The console runner `GLibppTests.exe` needs no question. **Exception — the desktop with CUDA** (`DESKTOP-9700X`, `COMPUTERNAME` STOLAK; `glib-detect-machine` tells): there the owner allows every launch without asking (2026-12-23) — the main session runs windowed programs whenever a check needs it; a delegated agent still does not. The hook `.claude/hooks/spusteni_okna.py` can carry this out (on STOLAK it allows a command that only launches a window, elsewhere it forces the question), but no settings file registers it yet.
- **The window goes on the lower-resolution screen.** The demo takes it from `glibpp.ini` (`monitor`; never write `primary`), the examples from the host's default (`smallest`).
- **Start every new piece of work with `git fetch`** (owner, 2026-12-14): the owner works from two machines, and work done on a stale `main` collides at push time. Compare `main` with `origin/main`: behind with a clean working tree — `git pull --ff-only` (never an automatic merge); behind with uncommitted changes — pull nothing, tell the owner and wait for the decision; ahead or diverged — just report it. `glib-commit` fetches again before committing.
- **Commit and push only when the owner asks**; "commitni" means commit and push. Follow the skill `glib-commit`.
- **Source files are UTF-8 with BOM** (`GLibpp/src`, `GLibppTests/src`, `Examples/*/src`). Keep the BOM. GLSL and HLSL files are the exception: plain ASCII without BOM. If a file shows `U+FFFD`, do not edit it — recover the text from git first (skill `glib-check-encoding`).
- **Never edit `GLibpp/_old/`** and never copy patterns from it; it is an old iteration kept for reference.
- **Comments, commit messages, documentation and reports to the owner are in Czech.** Commit subjects follow `vyvoj - <co>`.
- **Answer in the chat.** Analyses and reports go inline in the reply, not into artifacts or new documents; what should outlive the conversation goes under `docs/` (indexed in `docs/README.md`).
- **Working outputs go to `work/`** (screenshots, logs, measurements, one-off scripts); **pictures into a subfolder named after the day**, `work/20261230/<what>.png` (owner, 2026-12-30: so that they are found quickly). It is gitignored; never write such files elsewhere in the tree or into the system temp directory.
- **Quality before features** (owner, 2026-12-08): clean architecture, conclusive tests and documentation come first; reworking an unusual design now is welcome. Take the next piece of work from `docs/backlog.md`: the highest-priority item with no open dependency, unless the owner says otherwise.
- **Do not close doors** (owner, 2026-12-30). The engine is built step by step to be robust, efficient, fast and rich in possible effects. Before settling a design ask what it will prevent later and what it costs when it is not used: a limit is a setting rather than a constant when that costs nothing, an effect that is switched off costs at most a branch, per-frame data go to the card once per frame and not with every draw call. When a shortcut would close a door, say so and offer the other way. This does not mean building ahead ("Extract, don't design ahead" below): leave room, do not fill it.
- **A backend is not held back to match the others** (owner, 2026-12-29). When a backend can cheaply draw something better (texture filtering above all), let it; do not switch the better way off only so that pictures agree. Tests tolerate such differences, scene by scene and with the reason written there. What must still agree is what is drawn and where: geometry, visibility, lighting, fog.
- **Extract, don't design ahead.** The engine's API contains what a client needs today; do not add demo knowledge to the engine, and do not make an application reach into engine internals past `Host::run` and the two game concepts.
- **The backend is chosen when the app starts** (backlog `Engine-15`) and the in-game console can change it while running (`set backend opengl`, `Engine-33`; the game state stays, a backend that fails to start gives way to the previous one): every backend the machine can build goes into the exe (DIB, OpenGL and Direct3D 12 always, CUDA with the toolkit), and `[render] backend = auto | dib | cuda | opengl | d3d12` in `glibpp.ini` picks one; `--backend` overrides it for one run (`verifier-gui -Backend`). An explicit choice that cannot run is a start-up error — never a silent switch to another backend; `auto` does not pick OpenGL or Direct3D 12 until `Funkce-4` / `Funkce-5` is finished; `auto` shows in the title (`[CUDA · auto]`) with its reason in the log. The presenter — GDI, a D3D11 flip-model swap chain that allows G-Sync, or with the D3D12 backend the same in Direct3D 12 straight from the card — is chosen the same way (`[render] present = auto | gdi | d3d11 | d3d12`, `--present`; backlog `Present-2`) and follows the backend in the title (`[CUDA · auto · D3D11]`). The window title starts with the backend actually running — check it before comparing measurements (`verifier-gui -Backend` does), and compare only numbers measured in the same session on the same machine.
- `App.h` contains `if (0)` / `if (false)` scratch blocks used as debug probes. They are intentional; leave them unless asked.

## When a change is done

A change to the engine, the host or a backend is finished only when all of this holds. What does not hold is stated plainly in the commit message and in the backlog as "neověřeno" — never left out.

1. **Tests come from the contract**, not from what the code happens to do, and never pin a bug. Every new invariant has a deliberate mistake in `GLibppTests\mutace.ps1`, written with the test, and `mutace.ps1 -Check` passes (every pattern still matches the code). Running the mutations is not part of finishing a change (below). **Tests are written for the engine only** (owner, 2026-12-29): features of the engine, the host and the backends get tests; the applications (the demo, the examples, their data tools) need none for now. Their existing tests stay and must pass.
2. **An independent reviewer has read it before the commit**: the agent `glib-reviewer` (Opus 5.5, medium effort; "review", "code review" and "CR" all mean this). Its findings are fixed or recorded in the backlog.
3. **The whole solution builds in Debug without warnings and the tests written or changed with it pass** (`--only`). The full run comes at the close of the work (below). Release is the owner's to build.
4. **What shows in a window was run** through `verifier-gui` (after asking; on the desktop with CUDA without asking) and the screenshots were looked at.
5. **On the machine without CUDA**, after touching `Renderer`, `FramePipeline`, `Host::run`, `DemoGame` or the backend interface: `glib-cuda-check`. The same after touching CUDA code. That is "compiled with stand-ins", not "verified with CUDA".
6. **The written record matches the code, in the same change** (the docs for each item are written with the item, even inside a batch): `docs/backlog.md` (status with date and commit, the "Stav k" line, a row in *Změny*, new problems as new items), `docs/schema/aplikace.html`, the contract comment at every public declaration, and this file or a rule under `.claude/rules/` when a fact in it changed.

**Every task has a row in the table *Testy k úkolům* in `docs/backlog.md`** (owner, 2026-12-31): are tests for it written, and did they run on the code as it is now. Add the row with the first code of the task, update it whenever its tests are written or run, and put `znovu` there when the tested code changed after the last run. Report the same two facts when a task is handed over.

**While working, run only the tests being written; everything else at the end of the day** (owner, 2027-01-01; on both machines; replaces the rules of 2026-12-30 and 2026-12-31 on when tests run). While developing, run only the groups whose tests are being written or changed right now (`GLibppTests.exe --only <groups>`; an unknown name lists them), not every group the change could affect. Writing tests may wait for the end of a larger batch; until then the item's row in *Testy k úkolům* says `ne` or `návrh`.

- **The full run comes at the close of the work**, typically at the end of the day: say which rows wait and ask the owner whether to run it now. It still needs the owner's yes, and an earlier yes does not carry over.
- **When it was skipped, it comes before the next development**, for example the next morning, on whichever machine the work continues: the line *Celé testy* above the table *Testy k úkolům* in `docs/backlog.md` says whether the last state was tested. If it says they are owed, propose the run before starting new work. Update the line after every full run and whenever one is skipped.
- A commit made before the full run says "neověřeno: celé testy". A change that touches only an application, its data or the documentation needs no engine tests. Delegated agents follow the same rule.

**Checks run in batches** (owner, 2026-12-11). Work goes in batches of 3–4 backlog items. Per item: points 2, 3 and 6 — build, the reviewer and the docs (only the tests being written, above) — and `mutace.ps1 -Check` (seconds; a pattern the item broke is fixed at once, not found at the end of the batch). Once per batch, before its commits: `glib-cuda-check` (point 5), `docs/schema/over.ps1` and the encoding check.

**Ask before every launch: now, or later?** (owner, 2026-12-15). Before launching a windowed program, ask the owner whether to run it now or defer it to a later task or batch; a deferred launch is carried in the report and the backlog as "neověřeno" until it happens. Not on the desktop with CUDA (exception above): there launch without asking.

**Mutations are written always, run rarely** (owner, 2026-12-22; replaces the runs per batch). They test the tests, and the effort belongs to the structure of the engine: the 47 deferred mutations of two batches were all caught, while the two real holes of the next batch were found by the reviewer reading them. Run them in two situations only: **before a large rework of a part** — the mutations of that part (its filters), so that the tests are known to notice what the rework breaks — and **after a large update or before a milestone** — all of them, split with `-Part` into parallel worktrees (`.claude/rules/testy.md`). Do not ask about them after every batch, and say in the report when one of the two situations has come. Mutations that have not run yet are counted in one place, the backlog item `Test-15`, not as "neověřeno" at every item. A survivor is a hole in the tests: add the missing check, then rerun just that mutation. The commits come at the end of the batch, after its checks; if the owner asks for a commit earlier, run the batch checks first. Point 4 is asked for whenever an item changes what a window shows.

## How the engine is put together

The details live in the rule files listed at the end; this is the map.

- **Three threads.** The thread that calls `Host::run` owns the window and only pumps its messages. The logic thread runs the game's `setup` and then its `update` at a fixed 60 Hz. The render thread owns the backend from creation to destruction and draws. With `Settings::racingWheel` a fourth, optional thread reads the game controller (DirectInput) and must never bring the app down. For the whole of `Host::run` a low-priority thread (`Core::LogWriter`) writes out what the others report through `Core::Log`.
- **What crosses between them is explicit and lock-free**: key and mouse state (window → logic, `Input::Keyboard` and `Input::Mouse` — position, buttons, and with `Settings::mouseLook` relative motion, wheel and cursor lock), the wheel snapshot (controller thread → logic, `Input::ControllerState`; game reads `Input::RacingWheel`), the close request (window → logic), texture streaming requests, textures uploaded by the backend's uploader and failure reports (logic → a low-priority worker thread → render → logic, three `Core::SpscQueue`s, `Render::TextureStreaming` / `TextureStreamer`), the same for streamed meshes over a second worker thread (`Render::MeshStreaming` / `MeshStreamer`, `Streaming-20`), resize requests (window → render, a mailbox), a request to save the frame (F9, window → render, a flag; the read picture then goes to a short-lived saving thread, `Host::ScreenshotSaver`), the split view switch (F8, window → render, a flag), with the in-game console typed characters (window → logic), command lines from a file (its own thread → logic) and what the console shows (logic → render) — `Settings::console`, `Funkce-77`, world state (logic → render, `Render::LogicSnapshotBuffer`, a triple buffer of snapshot pointers with one writer and one reader; only the logic thread ever grows them), picture and title text (render → window). Do not add a second reader or writer anywhere.
- **The application is a game type**, fixed at compile time: `Host::runWithBackend(game, settings)` picks the backend and runs the game (from `Host::runMain`, the body of every client's `main`); rendering with one backend is a replaceable `Host::RenderSession`, so the console can change it while running (`Host::run<Backend, Game, OS>(game, settings)` is the same with one fixed backend, used by tests); `OS` is what the host needs from Windows (concept `Host::HostPlatform`, the only one is `HostPlatformWin32`). A game satisfies `Host::GameLogic` (`setup`, a const `update`) and `Render::DrawListSource` (`State`, `Slerp` / `Lerp` or `SlerpInto` / `LerpInto`, `buildDrawList`, optionally `drawListCapacity`); optionally its simulation is a separate type (`Simulation` + `publishState`), never copied. The demo's is `DemoGame`, the cube's is `CubeGame`, the fountain's and the balls' are `Game`, the world viewer's is `ViewerGame`.
- **Logic and a frame are step objects without a clock or a window** — `Host::LogicPipeline` and `Render::FramePipeline` — so tests drive them with invented times. `Renderer::runLoop` knows no window either (a presenter shows the picture) and is tested, and so is the whole `Host::run`, with a platform that has no window (`test_host_run.cpp`); the real Windows window has no automatic test.
- **Render rate ≠ logic rate**: the frame step interpolates between two published states. A field of `Scene` that moves over time must be handled in `friend Scene Slerp(...)` in `Examples/Auto/src/Scene.h`, or it stutters.
- **Backends are compile-time types too**: a backend is a plain class satisfying the concept `Render::RenderBackend`, and the engine talks to it only through its guarded wrapper `GuardedBackend<Backend>` (`GuardedBackendDIB`, `GuardedBackendCUDA`, `GuardedBackendGL<Context>`, `GuardedBackendD3D12<Context>`), which holds it as a member and adds what all share (failure reports, checks) — no vtable. Assets live once in `Assets::ResourceManager` (filled in `setup`, frozen when the render thread starts); each backend keeps its own copy keyed by handle. A frame is a list of draw commands built by the game and replayed by `Render::submitDrawList`, which merges runs of the same mesh into batches.
- **`Scene` owns no geometry** and stays trivially copyable — only what changes over time (camera, car). What to draw is a plain value, `Assets::MeshInstance`; unchanging ones are members of the game (`DemoGame::objects`), not state. Publishing and interpolating allocate nothing.

## Errors and reporting

Decided by the owner on 2026-12-10 (backlog `Stabilita-1`). Every failure is one of three kinds, and each kind has one treatment:

- **A programmer error** — a broken contract of the engine's API: registering an asset after the start, a full draw list, an invalid or foreign handle, an index out of range. Debug: `assert`, which stops at once. Release: checked only at the API boundary, where bad input from the game or the draw list would corrupt memory or crash — the call is skipped and reported once. Internal invariants stay Debug-only asserts. Never an exception. The mechanism is `Engine/Core/Contract.h` (`GLIBPP_CONTRACT_ASSERT`; report first, then the assert).
- **An environment failure** — Windows, the GPU, a driver, a file or memory says no. **At start-up** (window, backend, assets in `setup`) throw `std::runtime_error` saying what failed and where; the host cleans up and rethrows it on the caller's thread, and the application's `main` reports it and shows a message box (`Platform::reportFatalError`, called only by `Host::runMain`; nothing else in the engine shows one). **While running** (inside a frame, a logic step, on any thread) never throw: return the failure, keep the previous state (a target keeps its old size), report it, try again at the next natural opportunity or switch the feature off (no wheel, the CUDA device marked broken) — the app keeps going.
- **An exception from game code** (`setup`, `update`, `publishState`, `buildDrawList`) — the host shuts down in order and rethrows it on the caller's thread.
- **Cheap on the render path, never silent** (owner, 2026-12-11). Error handling on the render thread must cost as close to nothing as possible when nothing fails: nothing per pixel or per triangle, at most a read and a well-predicted branch per draw call, a branch per frame; work happens only on the failure path. But a failure is never swallowed: it is reported, and the program either goes on or stops in order with a message — it never dies silently.
- **`noexcept` means "does not fail by exception".** A `noexcept` function that calls something that may throw catches it itself and turns it into a failure return plus a report; it never lets the process terminate.
- **Reports go through `Core::Log`** (backlog `Stabilita-2`), never `std::cout` / `printf` in engine code — with two exceptions: `Platform::reportFatalError` also writes straight to `std::cerr` (the log-writer thread no longer runs by then; owner, 2026-12-23), and CUDA code still uses `printf` until `Chyba-13` (it cannot be compiled on the laptop). Levels: error, warning, info, debug. A call formats into a fixed-size record in a lock-free buffer — it never waits for another thread or touches the console (a console write can take milliseconds and stalls completely while text is selected in the console window), and for ordinary formats it does not allocate. A separate low-priority thread writes the records to stderr (error, warning) or stdout (info, debug) and to the Visual Studio output window. A full buffer drops the record and counts it. A message that can repeat every frame is rate-limited by its caller. The buffer is drained at the end of the run and on the fatal-error path; a hard crash may lose the last records.

## Conventions

- **Directory = namespace**, rooted at `GLibpp` (`GLibpp::Core`, `::Input`, `::Render`, `::Host`, …). Math types (`Mtx4`, `Vec4`, `Quaternion`) and the application layer (`Examples/Auto/src`) are global on purpose.
- **One statement per line, always in a block** (owner, 2026-12-30): the body of a function, a struct, an `if` or a loop is never on the line of its header, and a single command gets braces too. Holds for C++, HLSL and GLSL; details in `zdrojove-soubory.md`.
- **Readability before brevity** (owner, 2026-12-30): one variable per declaration, names that say what the value is, named methods instead of a clever `operator()`, long expressions split into named steps. Never at the cost of speed: a denser form stays on a hot path only when measured faster, with a comment why. Details in `zdrojove-soubory.md`.
- **Includes are flat** — `#include "Mtx4.h"`, never a relative path. A new file is added by hand to the `.vcxproj` and its `.filters`; a new engine folder gets one line in `Directory.Build.props`. Use the skill `glib-add-file`.
- **Interpolation is a hidden friend found by ADL**: `Lerp(a, b, t)` / `Slerp(a, b, t)`, always unqualified, never `T::Lerp`. Name it `Slerp` only where something is really spherical.
- **Math uses column vectors**: `M * v`, matrices compose right to left, translation in the last column.
- **A triangle's front is the side its vertices run counter-clockwise on**; solids face outward, flat shapes face +Z. Orientation decides lighting; the back is drawn too unless the material says `cullBack`.
- **Project skills carry the `glib-` prefix**; `verifier-gui` is the deliberate exception (an upstream naming contract).

## Where things are

| What | Where |
|---|---|
| What needs doing, with priorities and dependencies | `docs/backlog.md` |
| Diagram of layers, threads, the frame path, assets, the whole run by thread | `docs/schema/aplikace.html` |
| Every public interface: who calls it, on which thread, its members with a one-line contract | `docs/schema/aplikace.html`, tab 6 (`#p6`) |
| The engine by logical unit: what each offers and to whom, what it needs, its threads, promises and known problems | `docs/schema/aplikace.html`, tab 7 (`#p7`) |
| The analysis the backlog grew from | `docs/analyzy/2026-12-08-kvalita-a-architektura.md` |
| Index of documents and naming rules | `docs/README.md` |
| Engine documentation (hub, API, how it works, backends) and how to write it | `docs/index.html`, `docs/pravidla-dokumentace.html`, template `docs/sablona.html` |
| Run configuration of the demo | `glibpp.ini` (not in git; `Examples/Auto/src/AppConfig.h`) |

Detailed rules load by themselves when a matching file is read or edited. Read the relevant one first when planning work in its area:

| Rule file (`.claude/rules/`) | Covers | Loads with |
|---|---|---|
| `vlakna-a-hostitel.md` | threads, host, frame and logic steps, shutdown | `Engine/Host`, `Engine/Core`, `Engine/Input`, `Platform`, `Renderer.h`, `FramePipeline.h`, `Examples/Auto/src` |
| `render-a-assety.md` | game type, backend contract, assets, textures, capture, batching | `Engine/Render`, `Engine/Assets`, `Engine/Geometry` |
| `rasterizace.md` | depth, fixed-point rasterization, shaders, clipping, resize failure | `Backend/DIB`, `Backend/Common` |
| `backend-cuda.md` | CUDA build wiring, kernels, measurements | `Backend/CUDA` |
| `backend-opengl.md` | context, driver function table, errors, what is not drawn yet | `Backend/OpenGL`, `Platform/Win32/OpenGL` |
| `backend-d3d12.md` | command list and waiting, resource states, WARP and debug layer in tests | `Backend/D3D12`, `Platform/Win32/D3D12` |
| `zdrojove-soubory.md` | encoding history, namespaces, interpolation convention | all source trees |
| `matematika-a-geometrie.md` | matrix conventions, triangle orientation | `Math`, `Engine/Geometry` |
| `testy.md` | test runner, reference images, mutations | `GLibppTests` |
| `priklady.md` | what an example may use, the list in its header | `Examples` |
| `build.md` | `Directory.Build.props`, project files, adding a file | `*.vcxproj`, `Directory.Build.props` |
| `beh-a-konfigurace.md` | launching, which screen, `glibpp.ini`, frame pacing settings | `AppConfig.h`, `App.h`, `verifier-gui` |
| `oddeleni-enginu.md` | the four agreed rules for separating engine and demo | `Engine`, `Examples/Auto/src`, `Examples` |
| `dokumentace-a-backlog.md` | where documents go, backlog upkeep, when to edit the schema | `docs` |

Skills (`.claude/skills/`): `glib-commit`, `glib-add-file`, `glib-check-encoding`, `glib-check-headers`, `glib-cuda-check`, `glib-detect-machine`, `verifier-gui`. Agent (`.claude/agents/`): `glib-reviewer`.
