# Rozvaha: GPU backend pro AMD Radeon

> **Stav k commitu:** `de6f205` — *parametry sceny*, 2026-08-29, větev `main`
> **Datum rozvahy:** 2026-08-31
> **Rozsah:** volba API pro druhý GPU backend na stroji s integrovanou Radeon; odhad pracnosti proti stávajícímu `DeviceCUDA`
> **Charakter dokumentu:** rozhodovací rozvaha, **nic z toho není implementované**

---

## Shrnutí na jednu obrazovku

Na testovacím notebooku (Ryzen 7 5825U, iGPU **gfx90c** / Vega 8) je situace tato:

- **HIP je mimo hru.** ROCm 7.1 je nainstalované, ale `gfx90c` není ROCm-capable zařízení. To je smůla, protože HIP by byl nejlevnější port vůbec (~2–3 dny, hipify stávajícího CUDA kódu). **Zůstává jako varianta pro diskrétní Radeon (RDNA2/3).**
- **Funguje Vulkan 1.3, OpenCL 2.0, OpenGL a D3D12.** Ověřeno spuštěním, ne odhadem.
- **Skutečná cena portu nejsou volání API, ale shadery.** CUDA backend byl levný, protože CUDA *je* C++ a `GLIB_HD` rodina se sdílí s DIB. Žádné další API tohle neumí — sedm shaderů, `ClipTriangle.h` a fixed-point setup se musí napsat podruhé v jiném jazyce.
- **Doporučení:** krátkodobě **OpenCL 2.0** (nejmenší host kód, present cesta 1:1), dlouhodobě **OpenGL 4.6 compute** (za srovnatelnou práci navíc rozjede plánovaný GL backend). Vulkan jen když tě zajímá Vulkan sám.

---

## 1. Co je v testovacím stroji

Zjištěno empiricky 2026-08-31 (`Win32_VideoController`, `hipInfo`, `vulkaninfoSDK`, vlastní OpenCL probe přes dynamický load ICD loaderu).

| | |
|---|---|
| CPU | AMD Ryzen 7 5825U |
| GPU | **AMD Radeon (TM) Graphics**, PCI `0x15E7` → **gfx90c** (Vega 8, GCN 5.1, **8 CU**), integrovaná |
| NVIDIA | **žádná** — CUDA čísla v `CLAUDE.md` pocházejí z druhého stroje (desktop) |
| Paměť GPU | 12 359 MB (sdílená s RAM), LDS 32 KB, **wave64** |

### Dostupné runtimes

| API | Stav | Detail |
|---|---|---|
| **Vulkan 1.3.260** | ✅ funguje | AMD proprietary driver, SDK 1.4.341.1 v `C:\VulkanSDK` (glslc, dxc, slangc, spirv-*) |
| **OpenCL 2.0** | ✅ funguje | platforma „AMD Accelerated Parallel Processing" (AMD-APP 3584.0), zařízení `gfx90c`, 8 CU, max WG 256, local mem 32 KB. Hlavičky ani `OpenCL.lib` **nainstalované nejsou** |
| **HIP / ROCm 7.1** | ❌ **nefunguje** | SDK je nainstalované (`HIP_PATH`, `hipcc`, `hipInfo`, VS integrace), ale `hipInfo` hlásí `no ROCm-capable device is detected` a `amdgpu-arch` skončí na `Failed to get device count` |
| D3D12 / D3D11 / OpenGL | ✅ dodává driver | GL verze **neověřena** (viz Otevřené otázky) |

### Ověřené vlastnosti zařízení, na kterých port stojí

Dvě věci by port zabily, a obě vycházejí dobře:

- **`shaderInt64 = true`** (Vulkan) / `long` je v OpenCL C nativní. Kdyby ne, byly by hranové funkce v troubě: součin v `area2` je řádově 4,6·10¹³ a do int32 se nevejde, takže by se musel emulovat po 32bitových půlkách.
- **LDS se vejde s velkou rezervou.** Součet `__shared__` v `kRasterShade`: `ClipPolyCUDA` 232 B + `ClipWorkCUDA` 876 B + `TriSetup` ~232 B + `TriCtx` ~80 B ≈ **1,4 KB na workgroup** proti limitu **32 KB**. Occupancy limitovaná LDS by byla ~22 workgroups/CU.

Dále: `maxComputeWorkGroupInvocations = 1024` (blok 16×8 = 128 se vejde), `VK_EXT_shader_atomic_float` i `VK_KHR_shader_atomic_int64` k dispozici (atomický float min by tedy šel i nativně, ne jen přes int trik), `fragmentStoresAndAtomics`, `maxStorageBufferRange` 4 GB.

---

## 2. Varianty a pracnost

Odhady vztažené k tomu, co CUDA backend reálně je: ~1 900 řádků (`DeviceCUDA.h` 732 + `RasterizerCUDA.cu` 856 + targety/registry/util ~240). Odhady platí pro člověka, který danou API ještě nedělal; s Vulkanem v ruce je to půlka.

| Varianta | Host boilerplate | Kernely | Celkem | Poznámka |
|---|---|---|---|---|
| **OpenCL 2.0** | malý (~400 ř.) | přepis do OpenCL C | **~1–2 týdny** | žádný SDK, jen Khronos hlavičky; present cesta 1:1 |
| **OpenGL 4.6 compute** | malý (~500 ř.) | přepis do GLSL | **~1,5–2 týdny** | zároveň základ pro plánovaný GL backend |
| **Vulkan compute** | velký (~2 000 ř.) | GLSL/HLSL/Slang → SPIR-V | **~3–5 týdnů** | nejvyšší strop, SDK připravený |
| **D3D12 compute** | velký (~1 500 ř.) | HLSL SM 6.x | **~3–4 týdny** | `int64` vyžaduje SM 6.0, tedy D3D12 — D3D11 končí na SM 5.0 **bez int64** |
| HIP | ~0 | ~0 | ~2–3 dny | **na této GPU nefunguje** |

---

## 3. Skutečná cena není host kód, ale shadery

Tohle je jádro celé rozvahy.

**CUDA backend byl levný proto, že CUDA *je* C++.** `GLIB_HD` funguje, `template <FragmentShader Shader>` funguje, `Shader::setup/shade` se inlinuje do vnitřní smyčky, `ClipTriangle.h` běží bit-shodně na CPU i GPU a **host testy pinují matematiku, kterou skutečně jede GPU**. To je největší architektonická výhra backendu.

**Žádná z ostatních variant to neumí.** OpenCL C je C bez templatů, GLSL/HLSL jsou samostatné jazyky kompilované driverem. Ve všech případech se sedm shaderů + `ClipTriangle.h` + `triangleSetupFromPoly` musí napsat podruhé a od té chvíle hlídat proti rozjezdu. **To je ta práce, ne `vkCreateDescriptorSetLayout`.**

Tři možné odpovědi:

1. **Duplikovat a pinovat.** Shadery v GLSL/OpenCL C jako druhá rodina, korektnost držet golden-image testem (oba backendy vykreslí tutéž scénu, porovná se s tolerancí). Poctivé, cena je údržba. Duplikace *shaderů* je vlastně levná — `ShaderLambert` je v GLSL čtyři řádky, `ShaderTextured` je `texture()`.
2. **Transliterovat pečlivě jen to nebezpečné.** Rizikový není Lambert, ale fixed-point setup, top-left rule, clipper a bitová rovnost hloubky mezi prepassem a shade passem. To je ~300 řádků, které se musí přenést doslova a pokrýt testy — přesně to, co dnes dělá `test_clipping.cpp` a `test_rasterizer.cpp`.
3. **Jeden C++ zdroj → SPIR-V.** V ROCm složce leží `amd-llvm-spirv.exe` a clang, který umí `-cl-std=clc++`. C++ for OpenCL má templaty a SPIR-V spolkne **jak Vulkan** (`vkCreateShaderModule` bere SPIR-V přímo) **tak OpenCL** (`clCreateProgramWithIL`). Kdyby to vyšlo, `GLIB_HD` rodina by přežila. Je to ale mimo vyšlapanou cestu (Vulkan a OpenCL mají různá SPIR-V execution environments) — **research, ne plán.**

---

## 4. Co se naopak přenese beze změny

Dobrá zpráva, a je toho hodně:

- **Celá present cesta.** OpenCL ani compute-only Vulkan nepotřebují swapchain. `DeviceTargetCUDA` s `d_pixels` + pinned `h_present` + `SetDIBitsToDevice` funguje identicky — jen `cudaMemcpyAsync` D2H se stane `clEnqueueReadBuffer` / `vkCmdCopyImageToBuffer`. **Žádná práce s okny ani surfacem.**
  - **APU bonus:** na integrované GPU jde framebuffer alokovat jako host-visible device memory a readback vypustit úplně — je to fyzicky tatáž DDR4. Na diskrétní kartě by to nešlo.
- **Architektura backendu.** `DeviceTraits`, `DeviceBase` CRTP, `...Impl` metody, `RegistryXxx` s big arrays + range tabulkou, `TargetHandle`, `FragmentShaderId` LUT, lazy `meshesFlush`, prstenec instancí s frame fence — všechno API-neutrální, jen se překlopí na jiná volání.
- **`Renderer`, `DrawCommand`, dávkování, `ResourceManager`.** Nula změn.
- **Jeden stream = pořadí commandů.** OpenCL in-order command queue má tutéž semantiku. Vulkan potřebuje explicitní bariéry mezi dispatchi — jeden řádek na dispatch, ale nesmí se zapomenout.

---

## 5. Mapování konstruktů

| CUDA | OpenCL C | GLSL compute |
|---|---|---|
| `__global__` | `__kernel` | `layout(local_size_x=16, local_size_y=8) in;` |
| `__shared__` | `__local` | `shared` |
| `__syncthreads()` | `barrier(CLK_LOCAL_MEM_FENCE)` | `barrier()` |
| `blockIdx` / `threadIdx` | `get_group_id()` / `get_local_id()` | `gl_WorkGroupID` / `gl_LocalInvocationID` |
| `long long` (hranové funkce) | `long` (nativní) | `int64_t` (`shaderInt64` ✅) |
| `atomicMin(int*)` | `atomic_min` | `atomicMin` na SSBO |
| `__float2int_rn` | `convert_int_rte` | `int(roundEven())` |
| `__fmaf_rn` | `fma()` (IEEE) | `fma()` — pozor na optimalizátor, viz níže |
| params ve struktuře s pointery | ❌ nejde — ~25 samostatných `clSetKernelArg`, nebo SVM (CL 2.0 ✅) | ❌ — SSBO bindingy + uniform blok |

### Pasti k pořešení

- **Bitová rovnost hloubky.** Prepass i shade pass musí spočítat `z` identicky, jinak přestane fungovat vlastnictví pixelu (symptom: blikající díry). V CUDA to drží explicitní `__fmaf_rn` a zákaz `--use_fast_math`. V GLSL/OpenCL je ekvivalent zakázat rychlou matematiku (`-cl-fp32-correctly-rounded-divide-sqrt`, `precise` kvalifikátory, ve Vulkanu `SPV_KHR_float_controls`) — **tohle je nejsubtilnější riziko celého portu**.
- **wave64 vs warp32.** Blok 16×8 = 128 vláken je na AMD **2 waves** místo 4 warpů. Vlna pokrývá 16×4 sub-tile, což je koherenčně v pořádku, ale za zvážení stojí blok **8×8 = 64 = přesně jedna vlna** — pak jsou `barrier()` volání v podstatě zdarma a `s`/`triCtx` v LDS nepotřebují cross-wave synchronizaci vůbec.
- **Parametry kernelu.** `DrawMeshParamsCUDA` je ~150 B POD s dvanácti device pointery. Vulkan má `maxPushConstantsSize = 128 B`, OpenCL neumí pointery ve struktuře předávané hodnotou. V obou případech se to rozpadne na bindingy plus malý blok skalárů — mechanická, ale nudná práce.
- **`ClipWorkCUDA` musí zůstat v LDS / `__local`.** V CUDA to jako lokálky stálo **desetinásobek výkonu** (792 B/vlákno ≈ 100 kB na blok). Na AMD s wave64 by to bylo ještě horší.

---

## 6. Doporučení

**Krátkodobě, na tomto stroji: OpenCL 2.0.** Nejmenší host kód, in-order queue má stejnou semantiku jako jeden CUDA stream, present cesta se nemění vůbec, žádný SDK (jen Khronos hlavičky, header-only — lehčí dependency než CUDA toolkit) a driver je ověřeně funkční. Cena je přepis kernelů do C bez templatů.

**Dlouhodobě, s ohledem na plánovaný GL backend: OpenGL 4.6 compute.** Za srovnatelnou práci dostaneš compute backend *a* rozjezd GL cesty (kontext na existujícím HWND, SSBO, `glDispatchCompute`, present buď `glReadPixels` + stávající `SetDIBitsToDevice`, nebo rovnou textura + fullscreen quad + `SwapBuffers`). GLSL shadery se pak dají použít i pro budoucí GL *graphics* backend, takže duplikace se amortizuje na dvě věci místo jedné.

**Vulkan jen pokud tě zajímá Vulkan.** Technicky nejlepší (jediné SPIR-V pro compute i graphics, vendor-neutral, SDK připravený, a existuje čistá etapizace: nejdřív compute-only se stávajícím presentem, swapchain až potom). Ale host boilerplate je násobek všeho ostatního a k obrazu na téhle GPU tě nedostane rychleji.

**D3D12 vynechat** — proti Vulkanu nic nezíská a `int64` vyhání z jednoduššího D3D11.

**HIP si nechat pro diskrétní kartu.** Až bude v desktopu RX 6600/7600 nebo podobná, je to nejlevnější existující cesta k druhému GPU backendu.

---

## 7. Reality check na výkon

8 CU Vega na sdílené DDR4 není RTX. Nečekat těch 200 FPS z `CLAUDE.md` — ta čísla jsou z jiného stroje. Ale workload je fill-bound a `/Od` DIB dělá to samé jedním CPU vláknem skalárně, takže i 8 CU by mělo dát znatelný skok proti dokumentovaným ~40 FPS na scale 1.

Titulek okna (`Device::kBackendName` + FPS / 1% Low) tuhle otázku umí odpovědět měřením hned, jak první backend poběží. APU trik s host-visible framebufferem může readback smazat z rozpočtu úplně.

---

## 8. Související krok: vyčlenit shadery z DIB

Kterákoli varianta výše zvýrazní věc, která je špatně už dnes: **sedm shaderů + kontrakt leží v `Backend/DIB/Shaders/`, ale sdílí je i CUDA** (`RasterizerCUDA.cu` je includuje přímo). Fyzická závislost do DIB je přitom **jediná** — `RipMapDIB.h` kvůli jedné funkci `GLIB_HD ripLevelSize`; zbytek toho souboru je host-only builder, který používají oba backendy.

Precedens pro cíl je v repu: `ClipTriangle.h` je taky `GLIB_HD`-sdílený DIB+CUDA a leží v `Backend/Common/`.

Plán (žádná funkční změna, protože includy jsou ploché — nemění se ani jeden `#include` řádek kromě přejmenování `RipMapDIB.h`):

1. **`git mv`**: `Backend/DIB/Shaders/` → `Backend/Common/Shaders/` (kontrakt + 7 shaderů); `Backend/DIB/RipMapDIB.h` → `Backend/Common/RipMap.h`. `FragmentShaderId.h` zůstává, kde je — už je backend-agnostický.
2. **Build wiring**: v `GLibpp.vcxproj` nahradit `Backend\DIB\Shaders` za `Backend\Common\Shaders` v `AdditionalIncludeDirectories` **obou** x64 konfigurací; totéž v makru `EngineIncludes` v `GLibppTests.vcxproj`; přesunout `ClInclude` položky a `.filters`. Přejmenování `RipMapDIB.h` → `RipMap.h` se dotkne 5 míst (2 shadery, `DeviceDIB.h`, `DeviceCUDA.h`, `test_texture.cpp`).
3. **Dokumentace a invariant**: hlavička `FragmentShader.h` začíná „fragment shadery DIB backendu" → přepsat na backend-neutrální kontrakt. Zapsat pravidlo, které dnes platí jen implicitně: **v `Common/Shaders/` nesmí přijít `windows.h`, `immintrin.h` ani `cuda_runtime.h`.** Upravit cesty v `CLAUDE.md`.
4. **V DIB záměrně zůstane**: `RasterizerDIB.h` s `rasterizeTriangleT` a `kFragmentDispatch` (to je *dispatch backendu*, protějšek `kShadeDispatch` v `.cu`) a SIMD kernely `clearFill` / `convertDepthToGray*` (`immintrin.h` se do nvcc TU nesmí dostat nikdy).

Gate: `GLibppTests.exe` exit 0, build s `-p:GlibHasCuda=false`, CUDA build, `verifier-gui` screenshot, `glib-check-encoding`.

---

## 9. Poznámka k OpenGL/DirectX *graphics* backendu

Pro odlišení od compute variant výše: kdyby vznikl klasický GL/DX **graphics** backend (HW rasterizér, ne compute), **tyto C++ shadery se použít nedají a velká část jejich obsahu je tam navíc bezpředmětná**:

- Driver kompiluje GLSL/HLSL, C++ strukturu se statickými metodami mu podat nelze.
- `PixelInput` nese `u/w, v/w, 1/w` a shader dělí sám; `ShaderTexturedAniso::setup` počítá gradienty analyticky přes `screenGradient`, protože nemáme 2×2 quady. V GLSL je interpolace hotová a `dFdx` zdarma — celá tahle vrstva zmizí.
- RIP-mapy nemají v GL/D3D protějšek jako typ textury, zato `GL_TEXTURE_MAX_ANISOTROPY` / `D3D11_FILTER_ANISOTROPIC` je jeden řádek sampler state, který nahradí celý `ShaderTexturedAniso`.
- Fixed-point hranové funkce, top-left rule, clipping, dvoufázová bit-rovná hloubka — to všechno je práce hardwaru.

**Co se přenese:** `FragmentShaderId` (jeho komentář to už předjímá doslova: „DIB: ukazatel na instanciaci rasterizační smyčky, budoucí GL: program"), semantika `ShaderUniforms` → UBO, matematika transliterovaně, a **konstanty** (`kAmbient`, `kDiffuse`, směr světla) v jedné hlavičce vstříknuté do GLSL jako `#define` prefix generovaný z `constexpr` hodnot. Sdílet víc než konstanty nemá cenu.

Vyčlenění do `Common/Shaders/` tedy dělat kvůli tomu, čím je — DIB a CUDA jsou jedna rodina (vlastní rasterizér, C++ na obou stranách). Ne kvůli tomu, že by se k té rodině přidal GL.

---

## 10. Otevřené otázky (neověřeno)

1. **GL verze driveru.** gfx90c je GCN 5.1 a AMD dodává GL 4.6 na GCN od 2017, takže je to skoro jistota — ale je to inference, ne měření. Ověří to ~15 řádků: `wglCreateContext` + `glGetString(GL_VERSION)`.
2. **Zvládne tenhle OpenCL driver `clCreateProgramWithIL`** (SPIR-V vstup)? Rozhoduje o tom, jestli je varianta „jeden C++ zdroj → SPIR-V" (bod 3 v sekci 3) vůbec na stole.
3. **Reálný výkon.** Bez prototypu jednoho kernelu je odhad v sekci 7 jen odhad.
