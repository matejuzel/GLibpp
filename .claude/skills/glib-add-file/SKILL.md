---
name: glib-add-file
description: Add a new .cpp/.h source file to the GLibpp build correctly - vcxproj entry, vcxproj.filters entry, include directory for a new engine folder (one line in Directory.Build.props), UTF-8 BOM. Use whenever creating a new source file in this repo.
---

# Přidání nového souboru do buildu (GLibpp)

MSBuild negloboje — každý soubor se přidává ručně. Kroky 2 a 3 platí pro engine; soubor klienta (i dema `Examples/Auto`) patří do `.vcxproj` a `.filters` toho klienta. Vynechání kteréhokoli = soubor se nekompiluje, nenajde v IDE, nebo rozbije diakritiku.

## Checklist

1. **Vytvoř soubor s UTF-8 BOM** (konvence celého `GLibpp/src/`; `/utf-8` je zapnuté v obou konfiguracích). Nástroj Write BOM nezapisuje — po vytvoření ho doplň:
   ```powershell
   $p = "GLibpp\src\...\NovySoubor.h"; $b = [System.IO.File]::ReadAllBytes($p); if ($b.Length -lt 3 -or $b[0] -ne 0xEF) { [System.IO.File]::WriteAllText($p, [System.Text.Encoding]::UTF8.GetString($b), (New-Object System.Text.UTF8Encoding $true)) }
   ```
   Komentáře v souboru česky (bez diakritiky je v pořádku, většina kódu ji nepoužívá).

2. **Projekt**:
   - hlavička: `GLibpp/GLibpp.vcxproj`, `<ClInclude Include="src\...\NovySoubor.h" />` mezi sousedy
   - zdroják: jen `GlibEngine.props`, `<ClCompile Include="$(GlibEngineSrc)...\NovySoubor.cpp" />` – dostanou ho všechny projekty

3. **`GLibpp/GLibpp.vcxproj.filters`** — přidej hlavičce odpovídající entry s filtrem (zdrojáky z `GlibEngine.props` tam nejsou). Názvy filtrů jsou české (`Zdrojové soubory\Engine\Renderer` apod.) — okopíruj filtr od souseda ze stejného adresáře. Filters mají vliv jen na IDE, ale drž je konzistentní.

4. **Nový adresář?** Přidej ho jedním řádkem do `GlibEngineIncludeDirs` v `Directory.Build.props` v kořeni repa — platí pak pro aplikaci, testy i příklady, do `.vcxproj` se nic nepíše. Includes jsou **ploché** — kód píše `#include "NovySoubor.h"`, nikdy relativní cestu; bez include diru se soubor nenajde.

5. **Ověř buildem** (`Debug|x64`) — viz skill `verifier-gui`.

6. **Nová hlavička enginu se musí přeložit sama** — skill `glib-check-headers` (`-Filter <jméno>`). Vlož do ní všechno, co sama používá; nespoléhej na to, co vloží někdo před ní (backlog `Build-3`).

## Shadery OpenGL (.vert, .frag, .comp, .glsl) a Direct3D 12 (.vs.hlsl, .ps.hlsl, .hlsl, .hlsli)

- Čisté GLSL / HLSL v ASCII **bez BOM** (na rozdíl od C++), v `Backend/OpenGL/Shaders` a `Backend/D3D12/Shaders`. Hlavičku `<jméno>.h` z něj při sestavení vygeneruje `GlibShader.ps1`; do gitu nepatří.
- Shader enginu: řádek `<CustomBuild Include="..." />` v `GlibEngine.props` **i** v `GLibpp.vcxproj` + `.filters`. Část vkládaná přes `#include` i do tabulky v `ShaderSourceGL.h`.
- Vkládaná část `.hlsli` není `CustomBuild`: patří jako `ClInclude` do `GLibpp.vcxproj` + `.filters` a do `AdditionalInputs` v `GlibEngine.props`.
- Shader klienta: `<CustomBuild Include="src\MujShader.glsl" />` a totéž s `.hlsl` v jeho projektu (a v testech, když ho testují).
- Kontrola: `powershell -NoProfile -ExecutionPolicy Bypass -File GlibShader.ps1 -Check`.

## CUDA soubory (.cu)

- `.cu` enginu patří do **sdíleného `GlibCuda.targets`** v kořeni repa (podmíněný ItemGroup, cesta přes `$(GlibCudaSrc)`) jako `<CudaCompile Include="..." />` — nikdy jako `ClCompile`; dostane ho tak každý projekt, který CUDA zapíná (demo, krychle; backlog `Build-12`). Stejně tam patří cl-kompilované kontroly enginu závislé na CUDA (viz `InstantiateCUDA.cpp`). Kontrola, která patří jen jednomu projektu (`DemoGameCUDA.cpp`), zůstává v jeho podmíněném ItemGroup.
- Do `.vcxproj.filters` se soubory ze `GlibCuda.targets` nepíší – nejsou zapsané ve `.vcxproj`, projekt je dostane importem (ve Visual Studiu se ukážou bez filtru).
- BOM/UTF-8 pravidla platí stejně (nvcc dostává `-Xcompiler /utf-8`; `glib-check-encoding` kontroluje i `.cu`).
- Hlavičky CUDA backendu viditelné pro cl (`BackendCUDA.h` apod.) jdou do normálního nepodmíněného `ClInclude`.
- Do `.cu` nikdy neincluduj `windows.h` ani DIB hlavičky (`immintrin.h`) — hranici cl/nvcc drží fasáda `RasterizerCUDA.h`.

## Poznámky

- `Win32`/`x86` konfigurace se neupravují — jsou nefunkční záměrně.
- Testy a příklady překládají `.cpp` enginu přes sdílený `GlibEngine.props` v kořeni repa (Build-11). Nový `.cpp` enginu přidej jedním řádkem tam (jádro, nebo skupina okna) – projekty testů a příkladů se nemění.
- Nikdy nepřidávej nic z `GLibpp/_old/`.
