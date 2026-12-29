# Měření plynulosti dema

Skripty, kterými se 9. 12. 2026 hledala příčina propadů snímkové frekvence s backendem CUDA
(výsledek je v `.claude/rules/backend-cuda.md`, a v řádku z 2026-12-09 v oddílu *Změny* v [backlogu](../backlog.md)).

| Soubor | Co dělá |
|---|---|
| [`run.ps1`](run.ps1) | Spustí demo, nechá ho běžet, vzorkuje titulek okna, volitelně ukládá snímky okna (bez popředí, přes `PrintWindow`) a nakonec okno zavře. Na dobu běhu upraví `glibpp.ini` v kořeni repa (rozměr okna, vsync) a hned po startu ho vrátí. Výstupy píše do `work\trace\`. |
| [`stat.py`](stat.py) | Vyhodnotí záznam časů po snímcích (CSV): průměr a percentily každé části snímku, histogram délky snímku, nejhorší snímky, průběh po sekundách a rozpad času GPU. |

Spouští okenní program, takže platí pravidlo z `CLAUDE.md`: nejdřív se zeptat vlastníka.

## Co v repu chybí

**Měřicí kód, který záznam vytváří, v repu není.** Byl dočasný a po nalezení příčiny se odstranil; jeho trvalá podoba je položka `Streaming-1` v backlogu.
Bez něj `run.ps1` demo jen spustí a vypíše titulky, přepínače `-Drive` a `-Split` nic neudělají a `stat.py` nemá co číst.

Aby skripty fungovaly beze změny, má měřicí kód číst tyto proměnné prostředí (nastavuje je `run.ps1`):

| Proměnná | Význam |
|---|---|
| `GLIB_FRAME_TRACE` | Cesta k CSV. Vykreslovací smyčka zapisuje časy do předem alokovaného pole a soubor vypíše až po skončení smyčky, aby měření samo nezdržovalo. |
| `GLIB_GPU_SPLIT` | Po každé fázi kreslení meshe synchronizuje stream a čas připíše fázi. Zpomaluje, slouží jen k porovnání podílů. |
| `GLIB_AUTODRIVE` | Jízda bez klávesnice přímo v kroku logiky dema: plyn stále, každých 5 s na 1,5 s zatočí, střídavě vlevo a vpravo. Vstřikování kláves do okna z měřicího skriptu se neosvědčilo (potřebuje popředí). |

Sloupce CSV, jeden řádek na snímek, časy v milisekundách:

| Sloupec | Význam |
|---|---|
| `step` | `FramePipeline::step` – stavba draw listu a jeho odeslání do backendu |
| `present` | `backend.present`; z toho `sync` čekání na GPU včetně přenosu obrazu a `blit` kopie do okna |
| `title` | blok s titulkem okna a výpisy (jednou za sekundu) |
| `flush` | čekání na kompozitor (`DwmFlush`) |
| `tVtx`, `tPre`, `tShade` | jen s `GLIB_GPU_SPLIT`: terén – vrcholy, hloubkový průchod, barva |
| `oVtx`, `oPre`, `oShade` | totéž pro ostatní meshe |
| `build`, `submit`, `fill`, `api` | hostitel: stavba draw listu, jeho přehrání, z toho matice instancí a volání CUDA |

`stat.py` potřebuje prvních šest sloupců; ostatní jsou volitelné.

## Jak se měřilo

```powershell
& "docs\mereni\run.ps1" -Name pokus -Seconds 50 -Drive -Width 1920 -Height 1000
python docs\mereni\stat.py work\trace\pokus.csv
```

- Porovnávat jen běhy ze stejného stroje a stejného sezení. Autopilot jede pokaždé stejnou trasu, takže průběhy po sekundách jdou položit vedle sebe.
- S vsync je délka snímku násobek periody obrazovky; propad se pozná jako snímek dvojnásobné délky (sloupec „snímků > 5.6 ms“ platí pro 200 Hz).
- `-NoVsync` ukáže, kolik práce snímek opravdu stojí, bez čekání na obrazovku.
- Větší okno (`-Width`, `-Height`) zvýrazní všechno, co roste s počtem pixelů.
