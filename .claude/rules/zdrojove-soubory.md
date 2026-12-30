---
paths:
  - "GLibpp/src/**"
  - "GLibppTests/src/**"
  - "Examples/**/src/**"
---

# Source files: encoding, namespaces, interpolation

## Source encoding — read this before editing any file with Czech comments

Everything under `GLibpp/src/`, `GLibppTests/src/` and `Examples/*/src/` is **UTF-8 with BOM**, and `/utf-8` is set on both x64 configurations. Keep the BOM when writing these files.

This matters because the history here was mixed: most files were Windows-1250 (the Czech ANSI codepage) with no BOM. A UTF-8 editing tool reading such a file decodes every diacritic as `U+FFFD` and writing it back **destroys the text permanently** — `Změří čas` becomes `Zm��� �as`, and the original bytes are gone. If you ever see `�` in a file, don't edit it: recover the line from git (`git show HEAD:<path>` decoded as CP1250) first.

Two places are still CP1250 on purpose or by neglect: `GLibpp/_old/` (reference-only, never compiled, never edit it) and the `worktree-remove_jitter` branch, whose `Renderer.h` already has mojibake committed.

## Namespaces: directory = namespace, rooted at `GLibpp`

Engine code lives in a namespace matching its directory: `GLibpp::Core` (`Engine/Core`, incl. `Datastruct/`), `GLibpp::Input` (`Engine/Input`, incl. `Keyboard/`, `Mouse/`, `Controller/`), `GLibpp::Geometry`, `GLibpp::Assets`, `GLibpp::Physics`, `GLibpp::Render` (`Engine/Render`), `GLibpp::Host` (`Engine/Host`), `GLibpp::Platform` (`Platform/Win32`, incl. `Window/`, `Input/`, `Image/`), `GLibpp::Math` (free functions). Cross-subsystem references inside the engine use relative qualification (`Geometry::MeshData`, `Assets::MeshHandle`, `Core::TimeManager`) — lookup ascends to the common `GLibpp` root.

Two deliberate exceptions to the rule: **math types** (`Mtx4`, `Vec4`, `Quaternion`) are global for ergonomics — they appear in nearly every file; and the **application layer** (`App`, `DemoGame`, `Scene`, `Car` in `Examples/Auto/src/`) is global, being the leaf consumer. `DemoGame` pulls short engine names in through aliases inside the struct — don't add file-level `using` declarations to engine headers.

Project skills in `.claude/skills/` use the **`glib-` prefix** (`glib-add-file`, `glib-check-encoding`, `glib-commit`, `glib-detect-machine`) so they never collide with built-in skill names (`run`, `review`, `init`, ...). Names that are an upstream protocol contract are the deliberate exception and stay canonical: `verifier-gui` follows the bundled `/verify` protocol's `verifier-*` convention (checked first as the repo's evidence-capture recipe); the same would apply to future `run-*` skills or a persisted `verify` recipe.

## Layout: bodies on their own lines, always in braces (owner, 2026-12-30)

All code in C++, HLSL, GLSL and CUDA is written like this, however short it is (the whole tree was converted 2026-12-30):

```cpp
float4 block(int i)
{
    return u[11 + i];
}

if (!ready)
{
    return false;
}
```

- The body of a function, a struct, an `if` / `else`, a loop never shares a line with its header, and both braces have their own line.
- An `if`, `else`, `for` or `while` with a single command gets a block too.
- The opening `{` has its own line everywhere a block of code or a type starts: namespaces, classes, `switch`, `try` / `catch`, `case X:` with a block, lambdas longer than one line. Not in initializer lists (`= {`, `MeshInstance{`) and `requires` expressions.
- One statement per line. A comment about a whole short function or type goes above it, not behind it.
- A blank line separates functions.
- **May stay on one line:** a lambda with a single simple statement (`[](int a) { return a * 2; }`), `case X: return y;` with a single statement, an empty body (`{}`), a short `enum`.
- New lines are at most 120 characters; older longer ones are not broken only for that.
- Spaces, never tabs (4 per level); nothing at the end of a line; `T* x`, not `T *x`.
- A long call or expression is split one argument per line where that shows its structure (the rows of a matrix).

A pattern in `GLibppTests/mutace.ps1` is an exact piece of code, so after changing the layout run `mutace.ps1 -Check` and fix the patterns it reports.

## Readability before brevity (owner, 2026-12-30)

Code is written for the person who reads it later. When a shorter and a clearer way differ, the clearer one wins, as long as the program does the same work. Holds for C++, HLSL, GLSL, CUDA and the tests.

```cpp
// no: what does dice() return, and how many things happen on this line?
const float y = dice() * 2.0f - 1.0f, a = dice() * 6.2831853f, flat = std::sqrt(1.0f - y * y);

// yes
const float height = random.next01() * 2.0f - 1.0f;
const float angle = random.next01() * kTwoPi;
const float ringRadius = std::sqrt(1.0f - height * height);
```

- **One variable per declaration**, each on its own line.
- **A name says what the value is**: `angle`, `ringRadius`, not `a`, `flat`. One letter only where it is the usual notation: `x y z`, `u v`, `i` in a short loop, `t` in an interpolation, `a b` of a symmetric operation, `M * v`. No private abbreviations.
- **A named function instead of an overloaded operator**, unless the operator has its ordinary meaning (`Vec4 + Vec4`) or a standard algorithm calls it (a comparator, a hash). `random.next01()`, not `dice()`.
- **A number with a meaning gets a name** (`kTwoPi`) or a comment saying where it comes from.
- **A long expression is split into named steps.** No nested `?:`, no assignment or `++` hidden inside a larger expression, no condition that relies on a side effect.
- **Intent is visible at the call**: `std::move` or a written copy; an `enum` or a named constant instead of a bare `true, false, 0`.
- **An object is initialized one member per line, with the names written** (`.count = 1400,`), each line ending with a comma. A short value whose parts everybody knows stays on one line: `Vec4(x, y, z, 1.0f)`, a colour, `{ 0, 1, 2 }`. A longer list of the same kind of values is broken by its structure (a row of a matrix, a triangle per line). The members of a struct are declared one per line too, with the unit or meaning where the name does not say it.
- **A lambda is for something small and local**; a longer one, or one used from several places, is a named function.
- **Not at the cost of speed.** Named locals and small inline functions cost nothing in an optimized build, so they are no reason for dense code. On a hot path (per pixel, per triangle, shaders) a less readable form may stay when a measurement shows it is faster; a comment then says what it does and why it is written so.

Older code is brought to this when it is being changed anyway, not in one sweep; a function that is edited is left readable as a whole.

## Words with a fixed meaning in names (backlog `Engine-27`)

- **Render** = rendering as a whole: the frame, its loop, what is drawn into (`Renderer`, `RenderTargetDIB`); **Draw** = one draw in it (`DrawCommand`, `drawMesh`).
- **Backend** = an implementation behind a common interface; for rendering, the class that draws (`BackendDIB`) and the same thing as the engine uses it, wrapped: `GuardedBackend<BackendDIB>` = `GuardedBackendDIB` (backlog `Engine-28`). Outside `Render/Backend` it is always the guarded one, called just `Backend` / `backend` in templates. The choice between them is `Host::BackendKind`.
- **Device** = real hardware only (card, wheel, monitor), never the object that draws.
- **Context** = a live connection to a system or a driver (`GLContext`, `ContextWGL`); a plain value is not called that — what the next draw uses is `DrawingState`. Exceptions: `SetupContext`, `TriCtx` in the shaders, and a local helper handed through a C callback or an error message (`ControllerDirectInput.cpp`, `CudaUtil.h`).
- **Check a new global-looking name against `<windows.h>`**: its function names are macros (`DrawState` → `DrawStateW`), so a type of that name breaks in whichever file includes Windows, namespace or not.

## Interpolation: hidden friends found by ADL, never static members

Every interpolatable type exposes its interpolation as a **`friend` function defined inline in the class** — `friend T Lerp(const T& a, const T& b, float t)` and/or `Slerp` — so **every call site is unqualified**: `Lerp(a, b, t)`, `Slerp(a, b, t)`, never `T::Lerp(a, b, t)`. Overload resolution picks the right one by argument type (ADL). Types following this today: `Vec4` (Lerp), `Quaternion` (Slerp), `CarWheel` (Lerp), `Camera` (Lerp), `Physics::BicycleModel` (Slerp — heading spherically, position, steering angle and speed linearly), `Car` (Slerp), `Scene` (Slerp). The canonical explanation lives at the top of the interpolation block in `src/Math/Vec4.h`.

Why this and not static members: the operation is symmetric in `a`/`b` so it doesn't belong inside one type's scope; unqualified calls make the delegation chain `Scene` → `Car` → `Quaternion`/`Vec4` read uniformly and let generic code interpolate a `T` it doesn't know the name of; and a friend defined in-class is invisible to ordinary lookup, so global-namespace math types add no name collisions.

**Name honestly** — `Slerp` only where something is genuinely spherically interpolated (a quaternion), `Lerp` otherwise. Don't add a `Slerp` that just forwards to `Lerp`; `Camera` had one and it was deleted.
