---
paths:
  - "GLibpp/src/Engine/**"
  - "Examples/Auto/src/**"
  - "Examples/**"
---

# Separating the engine from the demo — agreed rules

The engine and the demo were entangled both ways. One direction is gone: until `Engine-3` the engine knew the demo scene (`Renderer` built its draw list, included `Scene.h` and carried its look settings); now `Renderer<Backend, Game>` takes the scene from a game type and no engine header includes anything from `Examples/Auto/src`. The other direction went with `Engine-5`: `App` used to double as the runtime the engine lacked (window wiring, render thread, fixed-step loop, publishing, shutdown order); that is now `Host::run` in the engine, and what the application supplies is a game type. Since `Engine-22` (2026-12-23) the demo is also a project of its own, `Examples/Auto`, and `GLibpp` is the engine alone. The goal is a general engine with an API through which the demo is just one client; the inventory and the proposed shape are in `docs/analyzy/2026-12-08-kvalita-a-architektura.md` (finding 1). The project owner agreed to four rules for that work on 2026-12-08 — follow them, and raise it with the owner before departing from any of them:

1. **A second client is the generality check.** An API designed around one demo bends to fit it. The separation is not done until a second, trivial client (a spinning cube, or a windowless test scene) runs on the same public API.
2. **Extract, don't design ahead.** The API contains only what the demo actually needs today. No speculative entry points.
3. **Tests first.** Tests of the current behaviour must exist before the host (window, threads, loop, publishing) starts moving out of `App`; otherwise nobody can tell what the move broke.
4. **Threads at the same time.** The host is where it is decided which thread the backend lives on, so that question is settled together with the host, not separately. (Settled in step 2 of `Engine-5`: the backend belongs to the render thread from creation to destruction.)

The second client exists since `Engine-9` (`Examples/Krychle`). Since `Engine-5` it runs entirely on the same public API as the demo (`Host::run` with its own game type). What an example still has to work around is listed at the top of its `main.cpp`. Since `Engine-6` (2026-12-15) Krychle's list is empty. The third client was the Tatras (`Funkce-13`, since `Funkce-94` a scene of `Svet`), chosen by the owner instead of the model viewer of `Engine-10`. Keep it that way: a new workaround in an example goes on its list and into the backlog.

Do not add new demo knowledge to the engine, and do not make an application reach into engine internals past `Host::run` and the two game concepts — if a client needs something the host does not offer, extend the host.
