---
name: glib-detect-machine
description: Detects which of the user's two GLibpp dev machines this session runs on and what follows from it - whether GLIB_HAS_CUDA will be defined, the vsync ceiling, the correct verifier-gui -MinLow gate, and which CLAUDE.md measurements are comparable. Use before measuring or comparing performance, before building, before choosing a backend (`[render] backend` / `--backend`), before running verifier-gui, and whenever a CUDA, AMD or GPU question depends on the local hardware.
---

# Na kterém stroji běžíme (GLibpp)

Repo se používá na dvou velmi odlišných strojích a **většina čísel a bran v `.claude/rules/` a ve skillech platí jen na jednom z nich**. Nejčastější past: `FPS: 60` na notebooku je vsync strop (60 Hz panel), zatímco na desktopu s ~200 Hz panelem by totéž znamenalo těžký propad.

## Použití

Spusť skript:

```powershell
& ".claude/skills/glib-detect-machine/machine-id.ps1"
```

Exit **0** = známý stroj, exit **3** = neznámý (vypíše, co doplnit).

Přepínače:
- `-Json` — strojově čitelný výstup (`machineId` + fingerprint)
- `-Raw` — jen fingerprint bez interpretace
- `-CpuOverride "..."` — pouze selftest výstupních větví, ne pro skutečnou identifikaci

Skript nepotřebuje žádné moduly ani instalace — jen `Get-CimInstance` a proměnné prostředí.

## Co skript odpoví

1. **Který stroj to je** — primární klíč je model CPU (`5825U` vs `9700X`), protože to obě mašiny rozliší nejčistěji. `COMPUTERNAME`, GPU, RAM, šasi, rozlišení a Hz se **měří**, netvrdí se z tabulky.
2. **Jestli půjde CUDA build** — přesně stejnou logikou jako sdílený `GlibCuda.props` (`PropertyGroup CudaDetection`): musí existovat `CUDA 13.1.props` v `BuildCustomizations` **a** být neprázdná `CUDA_PATH_V13_1`. Skript hlásí, která z podmínek chybí.
3. **Který backend si vybírá konfigurace** — `[render] backend` v `glibpp.ini` v kořeni repa (chybí = `auto`; `--backend` ho přebije) — a upozorní na nesoulad (`cuda` na stroji bez toolkitu skončí chybou při startu, `auto` tam vybere DIB).
4. **Vsync strop a správný prah pro `verifier-gui`** — dopočítaný z reálné refresh rate panelu.
5. **Které měření je srovnatelné** s čím.

## Známé stroje

| ID | CPU | GPU | CUDA | Panel | Role |
|---|---|---|---|---|---|
| `LAPTOP-5825U` | Ryzen 7 5825U (8C/16T) | Radeon iGPU **gfx90c** (Vega 8, 8 CU) | ❌ | 2560×1440 @ **60 Hz** | každodenní vývoj, **měřicí baseline** |
| `DESKTOP-9700X` | Ryzen 7 9700X | **RTX 5070 Ti** 16GB, 64 GB DDR5 | ✅ | 2560×1080 @ **199 Hz** | jediný stroj pro CUDA backend |

`LAPTOP-5825U` je ověřený (2026-08-31). `DESKTOP-9700X` je ověřený **částečně**: HW a práh pochází z naměřené tabulky ve `verifier-gui/SKILL.md` (2026-08-08), ale jeho `COMPUTERNAME` zatím neznáme.

**Při prvním běhu na desktopu:** doplň `COMPUTERNAME` do pole `verified` v tabulce `$machines`.

### Práh `-MinLow` neroste s refresh rate linearně

Past, na kterou skript upozorňuje: na 60Hz notebooku je zdravý podíl 1% Low / FPS ≈ 0,87 (52/60), ale na 199Hz desktopu je naměřené zdravé 1% Low jen ~95–105 při ~195 FPS, tedy podíl ~0,5. Vyšší refresh dřív odhalí jednotlivé vynechané kompozice. Proto se u známého stroje bere **naměřené** `minLow` z tabulky, ne přepočet — ten je jen záchranný odhad pro neznámý stroj a má se po prvním měření nahradit.

## Proč na tom záleží

- **Frame pacing.** Baseline pro frame budget je notebook, ne desktop (`.claude/rules/render-a-assety.md`, „Debug fill budget"). Měření z desktopu nesmí sloužit jako doklad, že něco stíhá.
- **CUDA čísla v `.claude/rules/backend-cuda.md`** (DIB ~100 FPS / CUDA ~200 FPS, world scale 8, „~200 Hz monitor") jsou **všechna z desktopu**. Na notebooku nejsou reprodukovatelná ani principiálně — není tu NVIDIA.
- **`verifier-gui` bere `-MinLow 52`** jako default. To je správný prah pro 60Hz notebook. Na 200Hz desktopu je bezcenný a musí se zvednout, jinak brána propustí i těžký regres.
- **Titulek okna začíná jménem backendu** (`Backend::kBackendName`). Je to jediný způsob, jak z běžícího okna poznat, která větev makra se přeložila — a na notebooku to bude vždy `[DIB]`.
- **Otázky typu „půjde tu Vulkan / OpenCL / HIP"** mají odpověď v `docs/analyzy/2026-08-31-amd-backend.md` (platí pro notebook: Vulkan a OpenCL ano, HIP ne — `gfx90c` není ROCm-capable).

## Přidání dalšího stroje

Nový řádek do `$machines` v `machine-id.ps1`: `id`, `match` (regex na model CPU), `desc`, `verified`, `gpuNote`, `minLow` (0 = dopočítat z Hz) a `notes`. Skript pak nový stroj pozná sám a exit přejde z 3 na 0.
