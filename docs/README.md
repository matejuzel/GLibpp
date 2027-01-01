# Dokumentace GLibpp

Sem patří výstupy, které mají přežít jednu konverzaci: analýzy, rozvahy a schémata.
Pravidla pro práci v repu jsou v [`CLAUDE.md`](../CLAUDE.md) v kořeni (příkazy, co platí vždy, kdy je změna hotová) a podrobnosti k jednotlivým částem kódu v [`.claude/rules/`](../.claude/rules/).

## Co kde je

**[`backlog.md`](backlog.md)** – co je potřeba udělat: položky s prioritou, závislostmi a stavem. Je to živý dokument; odtud se bere další práce.

| Adresář | Co obsahuje | Pojmenování |
|---|---|---|
| [`analyzy/`](analyzy/) | Analýzy kódu a rozhodovací rozvahy. Každá zachycuje stav k jednomu datu. | `RRRR-MM-DD-tema.md`; schéma ke dni jako `RRRR-MM-DD-tema.html` |
| [`schema/`](schema/) | Schémata a diagramy toho, jak aplikace funguje. Popisují současný stav a průběžně se aktualizují. | `tema.html` |
| [`mereni/`](mereni/) | Skripty pro měření plynulosti dema po snímcích a návod k nim ([`README.md`](mereni/README.md)). Výstupy měření patří do `work/`. | – |

### Dokumentace enginu

Dokumentace se píše zároveň s kódem jako ručně psané HTML stránky (rozhodnutí Volba-4). Vstup je **[rozcestník `index.html`](index.html)** – otevři v prohlížeči. Strukturu založila položka `Dokumentace-1`; obsah sekcí doplní `Dokumentace-2` až `Dokumentace-6`.

| Soubor nebo adresář | Co obsahuje |
|---|---|
| [`index.html`](index.html) | Rozcestník celé dokumentace. |
| [`api/`](api/index.html) | Veřejné rozhraní enginu a návod, jak nad ním postavit aplikaci. Hlavní část dokumentace. |
| [`engine/`](engine/index.html) | Jak engine funguje uvnitř: vrstvy, vlákna, cesta snímku, interpolace, assety, chyby. |
| [`backendy/`](backendy/index.html) | Jednotlivé backendy (DIB, CUDA, později další) a kontrakt, který musí backend splnit. |
| [`pravidla-dokumentace.html`](pravidla-dokumentace.html) | Co má stránka obsahovat, kam patří, jak se pojmenovává a jak se píše kontraktový komentář u veřejné deklarace; jaké kontroly práce na dokumentaci potřebuje. |
| [`sablona.html`](sablona.html) | Šablona nové stránky. |
| [`styl.css`](styl.css), [`barvy.css`](barvy.css) | Společný styl stránek; barvy sdílí i schéma aplikace. |

## Analýzy

| Datum | Dokument | Stav |
|---|---|---|
| 2027-01-01 | [Subsystém úloh a přidělování jader](analyzy/2027-01-01-ulohy-a-jadra.md) | návrh Engine-44, schválený 2027-01-01 |
| 2026-12-14 | [Engine-1: jakých závislostí na zařízení jsme se zbavili](analyzy/2026-12-14-engine-1-zavislosti.html) | **aktuální** – schéma před a po (HTML, otevři v prohlížeči); kapacita draw listu varianta B |
| 2026-12-31 | [Revize API enginu z pohledu klienta](analyzy/2026-12-31-revize-api.md) | **aktuální** – původní znění; úkoly Engine-34 až 43 a Funkce-91 až 93 |
| 2026-12-31 | [Revize konzole a jejích příkazů](analyzy/2026-12-31-revize-konzole.md) | **aktuální** – původní znění; úkol Funkce-90 |
| 2026-12-10 | [Volant G27 / G29 – návrh API](analyzy/2026-12-10-volant-api.md) | **aktuální** – návrh Funkce-6 po nezávislé revizi; podle něj se implementuje |
| 2026-12-08 | [Kvalita a architektura](analyzy/2026-12-08-kvalita-a-architektura.md) | **aktuální** – nálezy, nezávislé přezkoumání a doporučené pořadí prací |
| 2026-08-31 | [GPU backend pro AMD Radeon](analyzy/2026-08-31-amd-backend.md) | rozvaha, nic z ní není implementováno |
| 2026-08-07 | [Analýza codebase](analyzy/2026-08-07-codebase.md) | z velké části překonaná; většina jejích chyb je opravená, otevřené body přebírá analýza z 2026-12-08 |

## Schémata

| Dokument | Obsah |
|---|---|
| [Schéma aplikace](schema/aplikace.html) | Vrstvy a závislosti modulů, vlákna a sdílená data, cesta jednoho snímku, životní cyklus assetů, průchod celým během po vláknech (smyčky, volání, co si vlákna předávají) přehled všech rozhraní s metodami (záložka 6 · API, konkrétní rozhraní adresou `#p6-`*zkratka*) a engine po logických celcích s jejich API, závislostmi a problémy (záložka 7 · Moduly, `#p7-`*zkratka*). Otevři v prohlížeči. |
| [`zavislosti.ps1`](schema/zavislosti.ps1) | Kontrola závislostí mezi moduly z `#include`: žádný kruh a matice ve schématu odpovídá kódu (`-Update` ji přepíše). Běží i v CI. |
| [`over.ps1`](schema/over.ps1) | Skript, který ověří, že se schéma v prohlížeči opravdu vykreslí (matice závislostí má všechny buňky, mapa API všechna rozhraní, mapa modulů všechny celky), a umí uložit snímek zvolené záložky nebo detailu rozhraní či celku (`-Api`, `-Mod`). |

Schéma se udržuje spolu s kódem: kdy a co v něm upravit, říká oddíl *Keep `docs/schema/aplikace.html` in step with the code* v `.claude/rules/dokumentace-a-backlog.md`. Že se stránka po úpravě vykreslí, ověří `docs/schema/over.ps1`.

## Jak přidávat

- **Analýza** je snímek v čase. Novou analýzu ulož jako nový soubor s datem; starou nepřepisuj, jen jí v tabulce výše změň stav.
  V hlavičce uveď commit, ke kterému se vztahuje, a co bylo ověřeno (build, testy, spuštění) a co jen přečteno.
- **Schéma** popisuje současný stav. Když se kód změní, uprav existující soubor a datum v jeho úvodu.
- Nový dokument vždy zapiš do tabulky v tomto souboru.
- Pokud se dokument přejmenuje nebo přesune, oprav odkazy: hledej jeho název v `CLAUDE.md`, `.claude/rules/`, `.claude/skills/` a v komentářích zdrojáků.
