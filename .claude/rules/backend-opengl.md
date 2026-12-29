---
paths:
  - "GLibpp/src/Engine/Render/Backend/OpenGL/**"
  - "GLibpp/src/Platform/Win32/OpenGL/**"
  - "GLibppTests/src/test_opengl.cpp"
---

# OpenGL backend (backlog `Funkce-4`, in progress)

How it works and what is left: `docs/backendy/opengl.html`. What must not be broken:

- **The backend knows no Windows.** `DeviceGL<Context>` gets its context as a type (concept `Render::GLContext`); `Platform::ContextWGL` is the real one and `HostBackends.h` plugs it in through `HostPlatformWin32::GLContext`. No `<windows.h>` and no `<GL/gl.h>` under `Backend/OpenGL`: a new driver function is a pointer in `GLApi` plus a line in `GLApi::load`, a new constant goes to `Render::gl` — and the function also into `FakeGL` in `test_opengl.cpp`, or the fake driver makes the device fail at start.
- **The context's window is message-only (`HWND_MESSAGE`) on purpose.** The render thread pumps no messages; an ordinary hidden window there would block everyone who broadcasts a message to all top-level windows.
- **Member order in `BackendGL` is the lifetime**: context, function table, then what lives on the GPU (geometry, targets, meshes). Everything that owns GL objects comes after the context.
- **Errors**: creation (start-up or `targetResize`) checks `takeError` and throws, leaving nothing behind; drawing is checked once per frame in `finishFrame` — do not add `glGetError` per draw.
- **`auto` must not choose it** (`Host::chooseBackend`) until the owner decides so; since stage 4 it can do everything DIB can.
- **Rows**: `glClipControl(GL_UPPER_LEFT)` puts row 0 at the top, like `PresentImage`; nothing flips anything.
- **Parts**: `BackendGL` (`DeviceGL` is its wrapped name for the host) turns handles into targets and meshes, `GeometryPipelineGL` owns programs and state, `MeshGL` one mesh's buffers, `TextureGL` one texture that is only sampled (static or streamed; a dynamic one is a `DeviceTargetGL`), `TriangleCounterGL` the triangle statistics, `ShaderSourceGL.h` the GLSL. The GLSL is a second copy of `Backend/Common/Shaders` and `Fog.h`: change both; `test_opengl.cpp` compares the same scenes on both backends (one level of rounding, one pixel on edges, two for lines).
- **One program per vertex shader draws every material**, fog included; a uniform picks the branch. Programs (drawing and triangle statistics) are compiled when the assets are uploaded (`vertexShaderRegister`), so nothing compiles while running; a shader without GLSL is a start-up error, a draw with an unregistered one is skipped. The shader's GLSL (`vertexPosition`, helpers `transformed` and `block`) is inserted between `kMeshGeometryGL` and `kMeshVertexAtGL`. Colours are computed in whole levels 0..255 (truncation and all) because DIB does; do not "simplify" to floats. Only minified filtering differs on purpose: the card's mipmaps and 16x anisotropy instead of RIP maps.
- **Every mesh draw is a batch** (`drawMeshBatch`; one item = batch of one), up to 256 instances per call, uploaded with `glNamedBufferSubData`. The C++ `Instance` and the GLSL `Instance` must keep the same layout. Every storage block needs a buffer even when the shader does not read it (undefined otherwise), hence positions stand in for missing normals and a mesh without UVs gets zeros.
- **Vertices are pulled from buffers in the shader** (no vertex array): each corner sees its whole triangle, so flat lighting is computed per triangle exactly as on DIB. The drawn position must come from one place in the code for all three corners, or neighbours could crack.
- **`glViewport` is always the whole target**; the game's viewport is applied in the vertex shader, because the contract says a viewport does not clip triangles. Axes are clipped to it (scissor).
- **Persistent GL state** is set in the `GeometryPipelineGL` constructor; what a draw changes (polygon mode, scissor) it puts back, since `clear` obeys the scissor. After recreating a target call `forgetTargets()`: the driver may reuse the texture number.
- **CI has no OpenGL 4.6**: the real-driver part of the tests prints `PRESKOCENO` and is skipped there. Failure paths belong to the fake driver, which runs everywhere.
- **Capture and render-to-texture**: a dynamic texture is a target, copied to on the GPU and sampled directly. Sampling the texture being drawn into is undefined in GL, so `BackendGL` drops the texture for that draw. Removing a target needs `forgetTargets()` too. The card stores depth as 0..1, not NDC -1..1.
- **Triangle statistics** come from a compute shader with the same outcode test as DIB (`clipOutcode`), not from GL queries: those count the pieces after clipping. The dispatch changes the active program, so the draw sets its own again.
- **Streamed textures are uploaded by the render thread** (default uploader); moving that to another thread is `Streaming-16`.
