---
paths:
  - "GLibpp/src/Engine/Render/Backend/D3D12/**"
  - "GLibpp/src/Platform/Win32/D3D12/**"
  - "GLibppTests/src/test_d3d12.cpp"
  - "GLibppTests/src/BackendScenes.h"
---

# Direct3D 12 backend (backlog `Funkce-5`, stages 1 to 4 of 5 and direct display from stage 5)

How it works and what is left: `docs/backendy/direct3d12.html`. What must not be broken:

- **The only backend that sees Windows headers** (`D3D12Api.h`): Direct3D exists nowhere else. It still knows no window and picks no adapter: the device comes as a type (concept `Render::D3D12Context`), the real one is `Platform::ContextD3D12`, plugged in by `HostBackends.h`. `D3D12Api.h` is the only file here that includes `<windows.h>` / `<d3d12.h>`.
- **Nothing runs until `CommandQueueD3D12::submitAndWait`**, and outside it the GPU is idle. A resource referenced by recorded commands may die only after the next `submitAndWait` (`targetResize` does that first). The debug layer catches a violation; the card often does not.
- **Between backend calls every target is in its drawing state** (`drawState()`). Whoever needs another state puts it back in the same command list, so no state is tracked anywhere.
- **`list()` may be null** (a lost card could not reopen the list): skip the call, never assert. The next `submitAndWait` then fails too, so an old picture never passes for a new one.
- **Upload memory (constants, instances) is reused from the start after every submit** of the backend (`BackendD3D12::submitAndWait` resets it). A piece must not be kept across a submit. `MeshD3D12` submits on its own, but only at start-up, when no draw is recorded.
- **A draw sets the whole state** (root signature, pipeline, targets, viewport, scissor): a command list starts with none. Root arguments follow the order of `MESH_ROOT` in `MeshCommon.hlsli`; the root signature is compiled into the vertex shader, so the C++ side has no copy of it.
- **HLSL is compiled at build time** by `dxc` (`GlibShader.ps1`, `.claude/rules/build.md`). `u[]` has the same layout as in GLSL and is filled by `Backend/Common/DrawConstants.h` for both backends; change `MeshCommon.glsl` and `MeshCommon.hlsli` together. Clip z is remapped from -1..1 to 0..1 in the shader, after the vertex shader of the material.
- **One descriptor table for all textures** (`ResourceViewsD3D12`, 4096 slots; slot 0 = no texture): the card can have only one bound. A slot is owned by `ResourceViewsD3D12::Slot` and may be freed or rewritten only while the GPU is idle.
- **Textures are RGBA8 holding B, G, R, A bytes**; the view swaps the channels. The mipmap compute shader writes them and typed writes to BGRA8 are optional in Direct3D 12.
- **What recorded commands still need is handed to `CommandQueueD3D12::keep`** (evicted textures, staging buffers, old mesh data); it is released after the next submit. So streaming never waits for the GPU. Everything that can throw comes before the first recorded command. At start-up a mesh, a texture and a dynamic texture submit and wait, so that copies do not pile up.
- **A dynamic texture is a target** (`RenderTargetD3D12`, one level). It is sampled by switching its state around the one draw and back, and never while it is being drawn into. Targets that can be read (textures, depth) have a slot in the descriptor table; the window colour has none.
- **Anisotropic filtering stays on for every texture**, also those without mipmaps (owner, 2026-12-29: a backend is not held back to match DIB). The test scene for it has a wider tolerance on Direct3D 12.
- **`meshUpdate` puts new data into upload memory and the shader reads them from there**; a copy would need the state of a buffer that changes by itself.
- **Where the finished frame goes is a type parameter** (`FrameOutputD3D12`): `Memory` reads it back for the GDI presenter and the tests, `Card` hands out the target itself (`PresentImage::d3d12`, `FrameD3D12.h`) and `HostBackends.h` pairs it with `Platform::PresenterD3D12` only. The presenter has its own queue on the backend's device, copies the frame into the back buffer, puts the texture back into its state and waits for the card before it returns, so "the GPU is idle outside" still holds. It creates the swap chain with the first frame, because the backend picks the card, and builds everything again after a failure. It is a member of `Renderer` after the backend, so it dies first, and it waits for its last `Present` before it drops the swap chain.
- **Material switches** (`Funkce-32` to `Funkce-34`): the alpha test asks the nearest texel of level 0; vertex colours are root parameter 7; blending is two more pipelines (with and without depth), less-or-equal and no depth write.
- **Antialiasing** (`Funkce-40`): `RenderTargetD3D12::resolved` holds the picture of a multisampled colour target, `picture()` is what is read or shown, `resolveTo` leaves both in the drawing state. A pipeline is bound to a sample count, so `prepareSamples` builds the set when such a target is created, never while drawing. The alpha test per sample goes through `SV_Coverage`, as in the OpenGL rule.
- **The shadow map is the exception to the drawing state**: a depth target with `ShaderResource` usage rests in `PIXEL_SHADER_RESOURCE` (`drawState()`) and is drawable only between `shadowMapBegin` and `shadowMapEnd`. It has its own pipelines without a colour target (`shadow`, `shadowTested`) and root parameter 8 for reading; `u[9].w` = 0 tells the pixel shader it is the shadow pass.
- **Point lights** are a piece of the upload memory (`GeometryPipelineD3D12::lights`, root parameter 10, kept in `lightList` and uploaded by the first draw that needs it, again after every added light and after every submit — `memoryReset`); without memory the draw gets a light count of 0. Their shadow map is root parameter 9. A root SRV needs a valid address even when unused — the mesh positions stand in.
- **The copy for distortion** (`RenderTargetD3D12::behind`, `Funkce-70`) is an ordinary one-sample target with a slot in the descriptor table, root parameter 14; it is switched to reading around the draw like a dynamic texture.
- **Triangle statistics**: a compute shader compiled together with each vertex shader (`TriangleCount.hlsli` + the material's `.hlsl` = `DxilVertexProgram::count`). The counter on the card is never cleared, the difference is reported. It changes the pipeline, so the draw sets its own again.
- **Plain barriers, feature level 12_0**: the Radeon in the laptop has 12_1 and shader model 6.7, but no enhanced barriers, ray tracing or mesh shaders (probed 2026-12-29). WARP has all of them. Anything beyond 12_0 is checked with `CheckFeatureSupport`.
- **A software adapter is never picked for the application** — it would be silently slow.
- **`auto` must not choose it** (`Host::chooseBackend`) until the owner decides so.
- **Tests run on WARP**, so they need no card, with the debug layer on where it is installed; every new part ends with `checkDebugLayer`. Devices are singletons per adapter: a device removed in a test (`RemoveDevice`) stays removed until every backend on it is gone.
- A copied picture has padded rows (`RowPitch`) except the last one, which ends with the pixels.
