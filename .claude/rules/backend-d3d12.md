---
paths:
  - "GLibpp/src/Engine/Render/Backend/D3D12/**"
  - "GLibpp/src/Platform/Win32/D3D12/**"
  - "GLibppTests/src/test_d3d12.cpp"
---

# Direct3D 12 backend (backlog `Funkce-5`, stage 1 of 5)

How it works and what is left: `docs/backendy/direct3d12.html`. What must not be broken:

- **The only backend that sees Windows headers** (`D3D12Api.h`): Direct3D exists nowhere else. It still knows no window and picks no adapter: the device comes as a type (concept `Render::D3D12Context`), the real one is `Platform::ContextD3D12`, plugged in by `HostBackends.h`. `D3D12Api.h` is the only file here that includes `<windows.h>` / `<d3d12.h>`.
- **Nothing runs until `CommandQueueD3D12::submitAndWait`**, and outside it the GPU is idle. A resource referenced by recorded commands may die only after the next `submitAndWait` (`targetResize` does that first). The debug layer catches a violation; the card often does not.
- **Between backend calls every target is in its drawing state** (`drawState()`). Whoever needs another state puts it back in the same command list, so no state is tracked anywhere.
- **`list()` may be null** (a lost card could not reopen the list): skip the call, never assert. The next `submitAndWait` then fails too, so an old picture never passes for a new one.
- **Plain barriers, feature level 12_0**: the Radeon in the laptop has 12_1 and shader model 6.7, but no enhanced barriers, ray tracing or mesh shaders (probed 2026-12-29). WARP has all of them. Anything beyond 12_0 is checked with `CheckFeatureSupport`.
- **A software adapter is never picked for the application** — it would be silently slow.
- **`auto` must not choose it** (`Host::chooseBackend`) until the owner decides so.
- **Tests run on WARP**, so they need no card, with the debug layer on where it is installed; every new part ends with `checkDebugLayer`. Devices are singletons per adapter: a device removed in a test (`RemoveDevice`) stays removed until every backend on it is gone.
- A copied picture has padded rows (`RowPitch`) except the last one, which ends with the pixels.
