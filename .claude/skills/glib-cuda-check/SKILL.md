---
name: glib-cuda-check
description: Stand-in compile check of the CUDA build branch on a machine without the CUDA toolkit - compiles the compile-check files of the shared GlibCuda.targets and GLibpp.vcxproj's conditional CUDA group with DeviceDIB substituted for DeviceCUDA. Use after changing Renderer, FramePipeline, Host::run, DemoGame or the device interface on the laptop, before committing.
---

# Náhradní kontrola překladu pro CUDA (GLibpp)

Na stroji bez CUDA toolkitu se kontrolní soubory pro CUDA (ze sdíleného `GlibCuda.targets` a z podmíněné skupiny v `GLibpp.vcxproj`) vůbec nepřekládají. Změna v šablonách enginu (`Renderer`, `FramePipeline`, `Host::run`) nebo v typu hry dema tak může CUDA větev rozbít a na notebooku se to nepozná.

Skript ty soubory přeloží s `DeviceDIB` dosazeným místo `DeviceCUDA`:

```powershell
powershell -NoProfile -ExecutionPolicy Bypass -File .claude\skills\glib-cuda-check\check.ps1
```

- Soubory si bere z `GlibCuda.targets` a `GLibpp.vcxproj`, složky s hlavičkami z `Directory.Build.props`, nic se neudržuje ručně.
- Meziprodukty jdou do `work/cuda-nahrada/`.
- Návratový kód 0 a `PASS` = všechny soubory se přeložily bez chyb a varování.

## Co to dokazuje a co ne

- **Dokazuje:** šablony enginu a hra dema se přeloží proti rozhraní zařízení (stejnému pro oba backendy).
- **Nedokazuje:** že se přeloží kód CUDA backendu (`DeviceCUDA.h`, `.cu` soubory) ani že běží. To jde jen na stroji s toolkitem (skill `glib-detect-machine` řekne, na kterém jsi).

Do zprávy commitu a do backlogu proto piš „přeloženo s DIB jako náhradou", ne „ověřeno s CUDA".
