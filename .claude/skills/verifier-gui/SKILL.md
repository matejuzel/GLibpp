---
name: verifier-gui
description: GUI evidence-capture verifier for GLibpp - build (x64), run the exe, gate on frame pacing (FPS / 1% Low from the window title), simulate driving (arrow keys), capture screenshots and test ESC shutdown. Use to verify any change at the app's window surface (renderer, timing, Slerp, Scene, per-frame work).
---

# Verifikace na GUI povrchu (GLibpp)

Standardní gate po každé změně kódu. Dva kroky: build, pak měřicí skript.

> **Nejdřív zjisti stroj.** Default `-MinLow 52` je kalibrovaný na 60Hz notebook. Na desktopu s ~200 Hz panelem propustí i těžký regres — prah se tam musí zvednout (~174). Spusť `glib-detect-machine`, který stroj pozná a správný prah dopočítá z reálné refresh rate.

## 1. Build

```powershell
& "C:\Program Files\Microsoft Visual Studio\2022\Community\MSBuild\Current\Bin\MSBuild.exe" GLibpp.sln -p:Configuration=Debug -p:Platform=x64 -v:minimal -m
```

Pro Release zaměň `Debug` za `Release`. Diagnostika chodí česky (českolokalizovaný MSVC). Pokud build selže, neopravuj přepnutím platformy — jen x64 je funkční.

## 2. Runtime gate

> **Před spuštěním se zeptej uživatele.** Skript spouští `Auto.exe` (okno na ploše uživatele, klávesový vstup). Pokaždé se nejdřív zeptej a počkej na souhlas; dřívější souhlas neplatí pro další spuštění. Platí i pro delegované agenty (viz `CLAUDE.md`, oddíl *Rules that always apply*). **Výjimka:** na stolním počítači s CUDA (`DESKTOP-9700X`, STOLAK) se nikdo neptá – vlastník tam spouštění povolil trvale (2026-12-23).

Spusť přibalený skript (samostatný, nese si vlastní Add-Type — stav shellu mezi voláními nepersistuje):

```powershell
& ".claude\skills\verifier-gui\verify.ps1" -Config Debug -Samples 5
```

Parametry:
- `-Config Debug|Release` — který build spustit (default Debug)
- `-App <jméno>` — který okenní program řešení spustit a měřit (default `Auto` = demo); pro příklad `-App Krychle`. `-Drive` má smysl jen u dema, ostatní přepínače fungují u všech
- `-Drive` — před měřením podrží šipku nahoru 2 s + doleva 1 s (ověří fyziku/vstup; okno dostane focus)
- `-Screenshot <cesta.png>` — uloží screenshot okna; patří do podsložky podle dne, `work/<RRRRMMDD>/<co>.png` (vlastník, 2026-12-30), složku vytvoř předem (pak ho přečti nástrojem Read a zkontroluj vizuál: vlnící se grid, auto, 4 kola, wireframe koule, barevné osy)
- `-TestEsc` — na konci pošle ESC a ověří, že proces korektně skončil (hostitel počká na render vlákno)
- `-TestClose` — místo ESC pošle oknu `WM_CLOSE` (jako křížek) a ověří, že proces skončil; nepotřebuje popředí. S `-TestEsc` se nekombinuje (má přednost)
- `-TestDrag` — „chytne“ okno jako při tažení myší (`WM_SYSCOMMAND SC_MOVE`; kurzor myši přitom skočí na titulek okna), ověří, že okno do smyčky přesunu opravdu vstoupilo, během ní pořídí dva snímky do `work/<RRRRMMDD>/verify-drag/` a ověří, že se obraz mění, tedy že simulace na zprávách okna nezávisí (`Stabilita-7`). Pak okno pustí (`WM_CANCELMODE`) a kurzor vrátí. Potřebuje okno v popředí; když ho nedostane nebo okno do smyčky nevstoupí, vypíše `NEOVERENO` a nic netvrdí. Má smysl jen u programu, který se sám hýbe (`-App Krychle`)
- `-TestMouseDrag` — stiskne levé tlačítko uprostřed okna, táhne doprava a pustí; posílá to zprávami přímo oknu, takže skutečný kurzor se nehýbe. Snímky jdou do `work/<RRRRMMDD>/verify-mouse/`. Selže, když tah obraz nezmění; k tomu vypíše, jestli se obraz hýbal před kliknutím, jestli stojí při drženém tlačítku bez pohybu a jestli stojí po puštění — co z toho má platit, záleží na programu (u `Krychle`: hýbe se, stojí, stojí). Potřebuje okno v popředí
- `-Backend auto|dib|cuda|opengl|d3d12` — předá aplikaci `--backend` (přebije `[render] backend` z `glibpp.ini`) a u `dib`/`cuda` ověří, že titulek začíná tím backendem; jiný backend = `FAIL`. Používej vždy, když na backendu záleží (měření, srovnání). Bez parametru platí, co říká `glibpp.ini`
- `-AppArgs <args>` — další argumenty programu, např. `-App Tatry -AppArgs "--data","E:/terrainviews-data/export/glibpp_tatry/r5_e1_m3_o4"` (u Tatry dej i `-WarmupSeconds 50`, načítání v Debugu trvá)
- `-MinLow <n>` — práh pro 1% Low (default 52)
- `-Samples <n>` — počet vzorků titulku po 1 s (default 5)

### Omezení `-Drive` a `-Screenshot`

Snímek počítá s měřítkem obrazovky: na panelu se 125 % má okno 800×600 fyzicky 1000×750 pixelů a snímek má tuto fyzickou velikost (dřív se bral logický rozměr a snímek byl oříznutý).

Injektáž kláves (`keybd_event`) a screenshot (`CopyFromScreen`) fungují jen když okno GLibpp reálně získá popředí. Aplikace od 2026-12-08 přijímá klávesy **jen v popředí** (raw input bez `RIDEV_INPUTSINK`; dřív je dostávala i na pozadí, takže jízda „fungovala“ i bez fokusu). Skript proto před každou klávesou ověřuje, že je okno aplikace opravdu aktivní, a jinak klávesu nepošle: u `-Drive` vypíše `NEOVERENO: ...` a pokračuje měřením, u `-TestEsc` skončí `FAIL: ESC test neproveden`. Do cizího okna tak nespadne nic kromě krátkého stisku Alt, kterým si skript popředí vyžádá. Popředí si skript vyžádá i před samotným screenshotem bez `-Drive`; když ho nedostane, vypíše `NEOVERENO: ... screenshot muze ukazovat cizi okno` a snímek je potřeba brát s rezervou. **Pokud uživatel u stroje aktivně pracuje**, může Windows popředí odmítnout a screenshot vyfotí cizí obsah (snímá se oblast obrazovky, ne okno). V takovém případě se spolehni jen na titulkové vzorky a stdout (ty jdou přímo z procesu) a vizuální ověření odlož, nebo požádej uživatele. Výpis aplikace lze zachytit přes `Start-Process -RedirectStandardOutput` a `-RedirectStandardError`. Hlášení enginu jdou od `Stabilita-2` přes `Core::Log`: chyby a varování (předpona `chyba:`, `varovani:`, mezi nimi `Zaskub`) na stderr, info a ladění (`ladeni: okno: nova velikost ...`, handly targetů) na stdout.

## 3. Interpretace

Zdravé hodnoty závisí na stroji — DwmFlush pacuje framy na refresh rate monitoru. Před/po měření srovnávej vždy na tomtéž stroji, proti odpovídající baseline:

| Stroj | Zdravé | Regrese pacingu | Práh |
|---|---|---|---|
| **Laptop** — Ryzen 7 5825U, 60Hz displej | FPS 60, 1% Low ≥ 52 | 1% Low ~31 = vynechané vblanky (33ms framy) | default `-MinLow 52` |
| **Desktop** — Ryzen 7 9700X, 64GB DDR5, RTX 5070 Ti 16GB, 2560×1080 @ 199 Hz | FPS ~190–200, 1% Low ~95–105 (Debug, změřeno 2026-08-08) | 1% Low výrazně pod ~90 = vynechané kompozice | předávej `-MinLow 90` |

- Default `-MinLow 52` ve skriptu je kalibrovaný na laptop — na desktopu by prošla i reálná regrese, proto tam práh explicitně zvyš.
- Když start programu selže, `main` ukáže modální okno se zprávou a proces skončí až po jeho zavření (`Stabilita-1`). Skript pak nedostane konec procesu, ale vypršení času — při nečekaném „proces neskončil“ nejdřív hledej takové okno.
- V konzoli aplikace (chybový výstup) hlídej řádky `varovani: Zaskub: t = ...` — skutečné zaseknutí logiky (interpolační alfa přeteklo).
- Skript končí exit 0 / `PASS` při splnění prahu.
