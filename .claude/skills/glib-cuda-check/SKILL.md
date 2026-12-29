---
name: glib-cuda-check
description: Stand-in compile check of the CUDA build branch on a machine without the CUDA toolkit - compiles the compile-check files of the shared GlibCuda.targets and Auto.vcxproj's conditional CUDA group with GuardedBackendDIB substituted for GuardedBackendCUDA, then the real CUDA code (.cu kernels, BackendCUDA.h) with stub CUDA headers. Use after changing Renderer, FramePipeline, Host::run, DemoGame or the backend interface on the laptop, before committing.
---

# Náhradní kontrola překladu pro CUDA (GLibpp)

Na stroji bez CUDA toolkitu se kontrolní soubory pro CUDA (ze sdíleného `GlibCuda.targets` a z podmíněné skupiny v `Auto.vcxproj`) vůbec nepřekládají. Změna v šablonách enginu (`Renderer`, `FramePipeline`, `Host::run`) nebo v typu hry dema tak může CUDA větev rozbít a na notebooku se to nepozná.

Skript ty soubory přeloží s `GuardedBackendDIB` dosazeným místo `GuardedBackendCUDA`:

```powershell
powershell -NoProfile -ExecutionPolicy Bypass -File .claude\skills\glib-cuda-check\check.ps1
```

Potom `nahrada.ps1` přeloží skutečný kód CUDA (`BackendCUDA.h`, všechny `.cu`, hostitele i hru dema nad `GuardedBackendCUDA`) překladačem `cl` s náhradními hlavičkami ze složky `nahrada/`: klíčová slova `nvcc` se smažou a kernel je obyčejná funkce. Když kód začne používat další funkci CUDA, přidej její deklaraci podle dokumentace do `nahrada/`.

- Soubory si bere z `GlibCuda.targets` a `Auto.vcxproj`, složky s hlavičkami z `Directory.Build.props`, nic se neudržuje ručně.
- Meziprodukty jdou do `work/cuda-nahrada/`.
- Návratový kód 0 a `PASS` = všechny soubory se přeložily bez chyb a varování.

## Co to dokazuje a co ne

- **Dokazuje:** šablony enginu a hra dema se přeloží proti rozhraní backendu (stejnému pro oba backendy).
- **Dokazuje:** v kódu CUDA nejsou překlepy, chybějící jména ani špatné typy.
- **Nedokazuje:** že kód přijme `nvcc` (co smí na GPU, `__shared__`, argumenty `<<<…>>>`) ani že běží a kreslí správně. To jde jen na stroji s toolkitem (skill `glib-detect-machine` řekne, na kterém jsi).

Do zprávy commitu a do backlogu proto piš „přeloženo s náhradou za CUDA", ne „ověřeno s CUDA".
