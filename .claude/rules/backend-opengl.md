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
- **Member order in `DeviceGL` is the lifetime**: context, function table, targets. Everything that owns GL objects comes after the context.
- **Errors**: creation (start-up or `targetResize`) checks `takeError` and throws, leaving nothing behind; drawing is checked once per frame in `finishFrame` — do not add `glGetError` per draw.
- **`auto` must not choose it** (`Host::chooseBackend`) until it draws everything DIB does.
- **Rows**: `PresentImage` is top-down, OpenGL's origin is at the bottom. Nothing handles it yet, because a single-colour picture has no orientation; the geometry stage must (and test it).
- **CI has no OpenGL 4.6**: the real-driver part of the tests prints `PRESKOCENO` and is skipped there. Failure paths belong to the fake driver, which runs everywhere.
