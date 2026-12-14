---
paths:
  - "Examples/**"
---

# Examples — other clients of the engine

`Examples/` holds small programs that use the engine next to the demo. Each is its own project in the solution, built by the solution build into `x64/<Config>/`. Today there is one: **`Examples/Krychle`** (a spinning cube, backlog `Engine-9`), run as `./x64/Debug/Krychle.exe`. It is a windowed program, so the ask-first rule above applies; ESC or closing the window quits. The verifier measures it with `-App Krychle`.

An example is the generality check from the separation rules below. It must build with the **engine include directories only** — its project adds nothing of its own, and must never get `$(GlibAppIncludeDirs)` — and it uses the engine the way the demo does: the host's threads, a fixed logic step, interpolation between states. It runs on the same host as the demo — `Host::runWithBackend` with `auto`, then `Host::run<Device, Game>`; its project imports the shared CUDA part (`GlibCuda.props` / `.targets`, `Build-12`), so with the toolkit that means CUDA (`[CUDA · auto]`), without it DIB — and consists of nothing but its game type (`CubeGame`: state, interpolation, asset setup, logic step, draw-list builder) and one call (since `Engine-5`; before that it carried a copy of the host, and before `Engine-3` of the render loop too).

**The comment at the top of `Examples/Krychle/src/main.cpp` lists what the example could use as it is and everything it still has to bypass.** That list is the working specification for the separation, so keep it true: when an engine change makes one of its points obsolete, delete the copied code from the example and the point from the list in the same change. When an engine interface the example uses changes, the example changes with it — the solution build fails otherwise. The end state is `Engine-6`: no example bypasses anything.

The engine `.cpp` files an example needs are compiled straight into its project, as in the tests. A new engine `.cpp` that an example depends on must be added to its `.vcxproj` too.
