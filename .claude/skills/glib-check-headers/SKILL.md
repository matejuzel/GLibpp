---
name: glib-check-headers
description: Check that every GLibpp engine header compiles on its own - as the only #include of a translation unit, with only the engine include directories (no client folder). Use after adding or moving an engine header, after changing #include lines in the engine, and as part of the checks for engine restructuring (Engine-8, Engine-14).
---

# Kontrolní překlad hlaviček enginu (GLibpp)

Každá hlavička enginu se musí přeložit **sama** – jako jediný `#include` v překladové jednotce, jen se složkami enginu v cestách (`GlibEngineIncludeDirs` z `Directory.Build.props`, bez složek klientů). Hlavička, která spoléhá na to, že jí někdo něco vloží předem, neprojde. Za hlavičkou se v téže jednotce přeloží i `std::max(...)` a `std::min(...)`: hlavička, která po sobě nechá makra `min`/`max` (`<windows.h>` nebo jiná hlavička Windows bez `NOMINMAX`), neprojde také. Zavedeno backlogem `Build-3`; díky obojímu na pořadí `#include` hlaviček enginu nezáleží. Klient, který si `<windows.h>` vkládá sám, musí mít `NOMINMAX` definované dřív (všechny dnešní ho mají na prvním řádku).

```powershell
powershell -NoProfile -ExecutionPolicy Bypass -File .claude\skills\glib-check-headers\check.ps1
# jen některé hlavičky (část jména)
powershell -NoProfile -ExecutionPolicy Bypass -File .claude\skills\glib-check-headers\check.ps1 -Filter Backend
```

- Návratový kód 0 = všechny hlavičky se přeložily bez chyb a varování. Trvá asi půl minuty.
- Volby překladu jako v buildu Debug|x64 (C++20, `/utf-8`, `/W4`, `/sdl`, `/permissive-`, `_DEBUG`, `UNICODE`). Release (`NDEBUG`) se nekontroluje – žádná hlavička enginu na něm dnes nevětví. S toolkitem se všem hlavičkám definuje `GLIB_HAS_CUDA`; hlavičky čtené i nvcc (`HostDevice.h`, `ClipTriangle.h`, `RasterizerCUDA.h`) kontroluje jen cl.
- Hlavičky CUDA backendu (`Backend\CUDA`) se kontrolují jen na stroji s toolkitem (`CUDA_PATH`, pak i `GLIB_HAS_CUDA`); jinde se vypíšou jako `PRESKOCENO`.
- Pracovní soubory a logy jednotlivých překladů jsou v `work\hlavicky\` (`h_<Hlavicka>.log`). Dvě hlavičky stejného jména (includy jsou ploché, jedna by zastínila druhou) jsou chyba.

## Když hlavička neprojde

- Doplň do ní `#include` toho, co sama používá – ne do místa, odkud se vkládá.
- Na typ, který se jen drží odkazem nebo ukazatelem, stačí dopředná deklarace (tak `GuardedBackend.h` drží `Platform::WindowWin32`); plnou hlavičku vkládá ten, kdo typ opravdu používá.
- `<windows.h>` vždy s `#define NOMINMAX` před ním (`#ifndef NOMINMAX` … `#endif`), jinak makra `min`/`max` rozbijí `std::min`/`std::max`; v hlavičce, kde by to nešlo zaručit, piš `(std::max)(...)`.
- Nevkládej hlavičku jen proto, že ji potřebuje jiná hlavička – to byla přesně chyba, kterou `Build-3` uklidil (`FramePipeline.h` vkládal okno kvůli `GuardedBackend.h`).
