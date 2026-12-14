---
name: glib-add-file
description: Add a new .cpp/.h source file to the GLibpp build correctly - vcxproj entry, vcxproj.filters entry, include directory for a new engine folder (one line in Directory.Build.props), UTF-8 BOM. Use whenever creating a new source file in this repo.
---

# Přidání nového souboru do buildu (GLibpp)

MSBuild negloboje — každý soubor se přidává ručně na **čtyři** místa. Vynechání kteréhokoli = soubor se nekompiluje, nenajde v IDE, nebo rozbije diakritiku.

## Checklist

1. **Vytvoř soubor s UTF-8 BOM** (konvence celého `GLibpp/src/`; `/utf-8` je zapnuté v obou konfiguracích). Nástroj Write BOM nezapisuje — po vytvoření ho doplň:
   ```powershell
   $p = "GLibpp\src\...\NovySoubor.h"; $b = [System.IO.File]::ReadAllBytes($p); if ($b.Length -lt 3 -or $b[0] -ne 0xEF) { [System.IO.File]::WriteAllText($p, [System.Text.Encoding]::UTF8.GetString($b), (New-Object System.Text.UTF8Encoding $true)) }
   ```
   Komentáře v souboru česky (bez diakritiky je v pořádku, většina kódu ji nepoužívá).

2. **`GLibpp/GLibpp.vcxproj`** — přidej do správného ItemGroup (abecedně mezi sousedy):
   - hlavička: `<ClInclude Include="src\...\NovySoubor.h" />`
   - zdroják: `<ClCompile Include="src\...\NovySoubor.cpp" />`

3. **`GLibpp/GLibpp.vcxproj.filters`** — přidej odpovídající entry s filtrem. Názvy filtrů jsou české (`Zdrojové soubory\Engine\Renderer` apod.) — okopíruj filtr od souseda ze stejného adresáře. Filters mají vliv jen na IDE, ale drž je konzistentní.

4. **Nový adresář?** Přidej ho jedním řádkem do `GlibEngineIncludeDirs` v `Directory.Build.props` v kořeni repa — platí pak pro aplikaci, testy i příklady, do `.vcxproj` se nic nepíše. Includes jsou **ploché** — kód píše `#include "NovySoubor.h"`, nikdy relativní cestu; bez include diru se soubor nenajde.

5. **Ověř buildem** (`Debug|x64`) — viz skill `verifier-gui`.

6. **Nová hlavička enginu se musí přeložit sama** — skill `glib-check-headers` (`-Filter <jméno>`). Vlož do ní všechno, co sama používá; nespoléhej na to, co vloží někdo před ní (backlog `Build-3`).

## CUDA soubory (.cu)

- `.cu` patří do **podmíněného** ItemGroup (`Condition="'$(GlibHasCuda)' == 'true' And '$(Platform)' == 'x64'"`) jako `<CudaCompile Include="..." />` — nikdy jako `ClCompile`. Stejná podmínka platí pro cl-kompilované soubory závislé na CUDA (viz `InstantiateCUDA.cpp`).
- Ve `.vcxproj.filters` má položka také typ `<CudaCompile>`.
- BOM/UTF-8 pravidla platí stejně (nvcc dostává `-Xcompiler /utf-8`; `glib-check-encoding` kontroluje i `.cu`).
- Hlavičky CUDA backendu viditelné pro cl (`DeviceCUDA.h` apod.) jdou do normálního nepodmíněného `ClInclude`.
- Do `.cu` nikdy neincluduj `windows.h` ani DIB hlavičky (`immintrin.h`) — hranici cl/nvcc drží fasáda `RasterizerCUDA.h`.

## Poznámky

- `Win32`/`x86` konfigurace se neupravují — jsou nefunkční záměrně.
- Testy (`GLibppTests/GLibppTests.vcxproj`) a příklady (`Examples/*/*.vcxproj`) si potřebné `.cpp` enginu překládají samy. Nový `.cpp` enginu, na kterém závisí, přidej i do jejich projektu, jinak neprojde linkování.
- Nikdy nepřidávej nic z `GLibpp/_old/`.
