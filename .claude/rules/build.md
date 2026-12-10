---
paths:
  - "Directory.Build.props"
  - "**/*.vcxproj"
  - "**/*.vcxproj.filters"
  - "GLibpp.sln"
---

# Build system and adding a file

There is no lint config and no CMake — MSBuild, the three `.vcxproj` files (demo, tests, the `Krychle` example) and the shared `Directory.Build.props` in the repo root are the whole build system. The MSVC toolchain here is Czech-localized, so compiler diagnostics come back in Czech.

New `.cpp`/`.h` files must be added to `GLibpp/GLibpp.vcxproj` by hand — MSBuild lists sources explicitly and will not glob. Includes are **flat**: code writes `#include "Mtx4.h"`, never a relative path, so a new engine directory must be on the include path — add **one line** to `GlibEngineIncludeDirs` in `Directory.Build.props` (repo root) and every project gets it.

**`Directory.Build.props` holds everything the projects share** (backlog `Build-1`): the list of engine include directories, the x64 compiler and linker settings (C++20, `/utf-8`, warning level, `_DEBUG`/`NDEBUG`, console subsystem) and the toolset (`GlibPlatformToolset`). MSBuild picks the file up by itself — it searches upward from each project's folder and takes the first one it finds — so no project imports it and a new project under the repo inherits the settings just by being there (`Examples/Krychle/Krychle.vcxproj` has no compile settings at all). A project file keeps only what is its own: its source list, its extra include directories (`$(GlibAppIncludeDirs)` = `src/App` for the demo and the tests — the app folder is deliberately *not* part of the shared engine list) and, in `GLibpp.vcxproj`, the whole CUDA part. Do not put the include list or the common flags back into a `.vcxproj`. Two things to know: an old working copy under `.claude/worktrees/` whose branch predates the file would find the main copy's file on the way up, so the file switches itself off for such projects (`GlibSharedBuild`); and the CUDA build reads the same compile settings — it cannot be built on the laptop, but it was rebuilt and run on the CUDA rig on 2026-12-09 (with the host, the three threads and the three compile checks in), so the shared settings are confirmed there too. After any change to them, or to `Host::run` / `Renderer`, the laptop can only compile the CUDA checks with the DIB device substituted; the real build needs the rig again. `.cu` files are different: they go into the **conditional** `<CudaCompile>` ItemGroup, never into `ClCompile` — see the `glib-add-file` skill.
