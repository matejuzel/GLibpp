---
paths:
  - "GLibppTests/**"
---

# Tests, reference images and mutations

The solution holds a second project, **`GLibppTests`** (`GLibppTests/`, x64 only) — a console runner with no framework: `src/TestRunner.h` gives `check()`/`section()` and counts failures, each suite is one `runXxxTests()` called from `src/main.cpp`, exit code 0 means everything passed. The solution build above builds it too; run it with:

```sh
./x64/Debug/GLibppTests.exe
```

It tests the **real** engine headers, not copies of the algorithms — `test_rasterizer.cpp` builds actual `DeviceTargetDIB` targets (a small 40×40 DIB section plus a depth target) and calls the shipping `RasterizerDIB`. The engine's few `.cpp` files it needs (`Mtx4`, `Vec4`, `Mesh`, `MeshFactory`) are compiled straight into the test project; there is no static library. Add new suites by declaring `runXxxTests()` in `TestRunner.h`, calling it from `main.cpp`, and adding the file to `GLibppTests.vcxproj` (+ `.filters`).

**The DIB backend runs without a window, and `test_device.cpp` uses that** to test the whole path mesh → pixels through the public `DeviceBase` interface (register a mesh and a texture, set up a context, `drawMesh` / `drawAxis` / `clear`, read the pixels back from the target). A `WindowWin32` object is handed to the device but never built — only `present` would touch it. This is how to render a picture from the backend with no application around it.

**One whole frame runs without a window too, and `test_framepipeline.cpp` uses that** (backlog `Engine-4`, `Test-10`): states published by the logic → `FramePipeline::step(time)` → pixels. The test owns a `DeviceDIB` on an unbuilt window, a tiny game (a square whose x position is the whole world state) and a `LogicSnapshotBuffer`; it publishes states with chosen timestamps, calls the step with a chosen time and checks where the square landed. Times and positions are exact binary fractions and the squares' edges fall on pixel boundaries, so the pictures are compared exactly. Only the loop around the step (`Renderer::runLoop`: real clock, present, vsync, title) still needs a window and has no test.

Every scene there is checked twice. First by **checks computed from the contract** — where a face must land on screen, which colour it must have, what hides what — using the test's own projection model, not engine code; those say the picture is *right*. Then by a **reference image** (`GLibppTests/reference/<name>.png`, helper in `src/ReferenceImage.h`), compared exactly; that only says the picture did not *change*, so a reference alone is never enough for a new scene. On a mismatch the runner writes the actual picture and a difference picture to `work/test-obrazky/`. A changed reference is accepted on purpose: run `GLibppTests.exe --update-references`, look at the new images (the commit diff shows them), and commit them with the change that caused them — that run always exits non-zero so it cannot pass for a green test run.

The reference scenes must come out bit-identical on every machine and in Debug and Release, so they avoid everything whose result depends on the C runtime: no `sin`/`cos`/`tan` (rotations are built from exact constants such as 0.6/0.8, the projection matrix is written by hand), and only primitives without trigonometry (cube, icosphere, quad, heightmap — not sphere or cylinder). Keep that rule when adding a scene. Also give a scene that crosses the near plane a near distance other than 1: a vertex created by clipping has `w = near`, and at 1 a missing perspective correction is invisible (a mutation found exactly that).

**Tests must be conclusive, and must not pin bugs.** Write a test from what the code promises (its contract, the comment at the declaration), not from what it happens to do today; if the promise and the behaviour disagree, that is a bug to fix, not a value to assert. Do not assert accidental behaviour nobody relies on. And prove that a test can fail: `GLibppTests\mutace.ps1` holds a list of deliberate mistakes (mutations) — it plants each one in the engine source, rebuilds the tests and checks that at least one check fails, then restores the file:

```powershell
# all mutations, ~5 s each; exit 0 = all caught and the unmodified code passes
powershell -NoProfile -ExecutionPolicy Bypass -File GLibppTests\mutace.ps1
powershell -NoProfile -ExecutionPolicy Bypass -File GLibppTests\mutace.ps1 -Filter "registr"
```

It rewrites source files while it runs and restores them at the end (also after Ctrl+C, and on its next start after a crash) — do not edit the covered headers or run a second copy while it is running.

A mutation that survives is a hole in the tests. When you add a suite for engine logic, add a mutation for each invariant it pins (a mistake a person could plausibly make: swapped order, a skipped step, the wrong direction), and when you change code that a mutation's `Old` text matches, update the mutation — the script reports it as `NEPLATNA` otherwise. Run it before committing changes to the structures it covers (today: `ZeroAllocTripleBuffer`, `ZeroAllocStateHistory`, `AtomicMailbox`, `RunState`, `StableRegistry`, `selectSnapshotPair`, `submitDrawList`, the orientation of the `MeshFactory` primitives, the light direction of `ShaderLambert`, the mesh → pixels path of `DeviceDIB`, the default `DeviceBase::drawMeshBatchImpl`, the `DrawListSource` concept, the demo's `DemoGame::buildDrawList`, the frame step `FramePipeline`, and the host's testable parts: `Keyboard`, the `GameLogic` concept, the logic step `LogicPipeline`, `selectMonitor` and `OwnedThread`, and the racing wheel: `ControllerState`, `AxisMapping`, `WheelProfiles`, `RacingWheel`, `ControllerSession` and the `DIJOYSTATE2` conversion — filter `volant`; the reports `Core::LogBuffer`, `Core::Log` and `Core::LogWriter` — filter `hlaseni`; the Windows key table `KEYMAP` — filter `klavesy`; what a failing device does, in `DeviceBase` and `FramePipeline::resize` — filter `selhani`).

Some mutations crash the runner on purpose (an exception escaping a `noexcept` function, a failed `assert`). The runner's `main` therefore switches off the Debug CRT's "Debug Error" window: a crash prints `PAD: ...` to stderr and ends with a non-zero code, and `mutace.ps1` counts it as caught ("testy nedobehly"). Keep it that way — a dialog would wait on the owner's desktop until the script's timeout. The older suites (rasterizer, clipping, shaders, textures, math, config) have no mutations yet — backlog `Test-11`.
