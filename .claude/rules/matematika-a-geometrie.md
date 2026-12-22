---
paths:
  - "GLibpp/src/Math/**"
  - "GLibpp/src/math/**"
  - "GLibpp/src/Engine/Geometry/**"
  - "GLibpp/src/App/DemoGame.h"
---

# Math conventions and triangle orientation

Math (`src/Math/`) uses **column vectors**: a point is transformed as `M * v`, matrices compose right-to-left (`projection * view * model`), and the translation sits in the last column (storage is row-major, `data[3]`, `data[7]`, `data[11]`). It has chained mutating builders — `Mtx4::Identity().translate(x,y,z).rotateY(a)` — which post-multiply, so that chain is `T * R`: the mesh is rotated first and translated second. `Quaternion` is used for orientation. `Mtx4::Identity()` returns a value, so the chain mutates a temporary, not a shared identity. `Mtx4::operator*` works on the raw array on purpose: `at()` is defined in `Mtx4.cpp` and is not inlined in Debug, so a product written with it cost 48 calls — with three products per draw call that was 0.6 ms of a frame at ~470 draws (measured 2026-12-09). Keep the left-to-right order of the additions; the reference images depend on the result bit for bit.

**Triangle orientation** (decided with backlog `Chyba-8`, contract at `Geometry::MeshData`): a triangle `(A, B, C)` has its **front** on the side its normal `(B − A) × (C − A)` points to — seen from the front the vertices run counter-clockwise, the same as OpenGL's default and the `.obj` format. Closed solids face **outward**; the flat `MeshFactory` shapes (quad, frame, triangle, grids, heightmap) lie in the XY plane facing **+Z**. Orientation decides lighting only: both backends compute the flat normal from the vertex order and the Lambert shaders light the front (`ShaderLambert::kLight*` is the direction *from the surface to the light*, +Z in view space because the camera looks down −Z). Nothing is culled, so a wrongly oriented mesh is still visible, just dark (ambient only). `test_meshfactory.cpp` pins every primitive. `MeshData::flipFaces()` is a tool for foreign data with the opposite orientation — no call site needs it today, and a `MeshFactory` primitive or an ordinary `.obj` that seems to need it means a bug somewhere else. A heightmap is laid flat in a Y-up world with `rotateX(−90°)` (+Z → +Y); `+90°` puts it face down *and* turns every hill into a hollow — the demo did exactly that until `Chyba-8`, so its relief is now the other way up than in older screenshots. The demo's objects stand on the y = 0 plane, not on the terrain; away from the flat road strip they sink into hills or hang over hollows (`Chyba-16`).
