# Revize konzole a jejích příkazů

Nezávislá revize z 2026-12-31 (agent `glib-reviewer`, jen čtení kódu, commit `9493dba`), uložená v původním znění.
Úkoly z ní jsou v [backlogu](../backlog.md): Funkce-90 (vkládané objekty Funkce-88 a 89, CUDA Funkce-78).

Posouzení konzole ve hře (Funkce-77) a příkazů Světa. Vážná chyba, která by shodila program nebo poškodila data, tam není. Je tam ale několik skutečných chyb v ovládání a v práci se souborem příkazů a dost nedůsledností mezi přepínači, klávesami a příkazy.

Postup: jen jsem četl kód, nic jsem nespouštěl, nepřekládal ani neměnil. Prošel jsem Commands.h, Console.h, GameConsole.h, CommandFile.h, HostSettings.h, napojení v Host.h a LogicPipeline.h, výměnu backendu v HostBackends.h, ConsoleView.h, ConsolePanel.h, TextInput.h, Keyboard.h, WindowWin32.cpp (WM_CHAR a Esc), ScreenshotSaver.h, Renderer.h (žádost o snímek), dále Examples/Svet/src/main.cpp (příkazy, klávesy, přepínače) a řádky Funkce-77 až 89 a Engine-33 v backlogu. Všechny cesty níže jsou pod .

## A) Co je dobré a nemá se rozbít

- **Konzole patří celá vláknu logiky.** Mezi vlákny je jen fronta znaků (TextInput), trojitý buffer pohledu (ConsoleViewBuffer, posílá se jen při změně) a fronta řádků ze souboru. Panel konzole za běhu nealokuje.
- **Otevřená konzole schová hře vstup** (`hide()`), a to i v kroku, kdy se zavírá. Držená klávesa zůstane schovaná, dokud ji uživatel opravdu nepustí, takže Esc ani Enter z konzole nepropadnou do hry.
- **Jeden zápis nastavení dává tři věci.** `addSetting` / `addVariable` vytvoří `set X` i `show X` a do živé nápovědy dá „teď <hodnota>“. `show X 5` poradí `set X 5`. Neúplné `set hour` vypíše „čekám: číslo 0 až 24“.
- **Nejdelší shoda jména** (`entryFor`) umožňuje vedle sebe `set cursor` a `set cursor position`. Tab doplní jen tak daleko, jak je to jednoznačné, a nerozdělí znak UTF-8.
- **Čtení čísel je přísné.** Číslo musí být celé slovo a konečné, bere desetinnou čárku i tečku a celé číslo neprojde jako „1.5“.
- **Soubor s příkazy:** běží ve vlastním vlákně, poradí si s BOM a CRLF, pozná přepsání souboru, a když logika nestíhá, řádek se nezahodí. Nejvýš 16 řádků za krok, `wait` a `save screenshot` další řádky pozdrží. Odpovědi jdou i do Core::Log.
- **Engine nabízí jen to, co platforma umí.** `save screenshot` jen se složkou pro snímky, `wait` jen se souborem, `set backend` jen v `runWithBackend`.
- **Diakritika a česká klávesnice.** Znaky chodí z WM_CHAR, takže fungují mrtvé klávesy i AltGr. Klávesa konzole se pozná podle místa na klávesnici (scan code), ne podle znaku.

## B) Chyby a nedůslednosti

1. **Výpis nejde posunout až na začátek, když se řádky zalamují.** Střední.
   - Console.h:334–335 omezuje posun počtem znaků `\n` (logické řádky). ConsolePanel.h:235–238 ale počítá řádky po zalomení.
   - Scénář: `show help` v okně 1280×720. Výpis má jen 58 % šířky, dlouhé popisy (`set cursor` má tři věty) se zalomí na 2–3 řádky. Na začátek výpisu se pak PageUp ani kolečkem nedostaneš.
   - Oprava: posun omezit až v panelu (ten má `mostScrolled`). V Console buď nechat velkou horní mez, nebo panel vrátí logice počet řádků po zalomení. PageUp by mohl posouvat o výšku panelu místo pevných 10 řádků.

2. **`set cursor` mění stav, i když příkaz odmítne.** Střední.
   - main.cpp:655 nastaví `state.cursor.follows = true` ještě před kontrolou parametrů.
   - Scénář: překlep `set cursor positio 1 2 3` se vyhodnotí jako `set cursor` se 4 parametry. Kurzor, který jsi předtím přesně umístil, se utrhne a jede za pohledem. K tomu přijde zavádějící odpověď „čekám: on | off“.
   - Oprava: nejdřív zkontrolovat parametry, teprve pak měnit stav.

3. **`set camera` nebere zápis z `--start`, přestože to popis slibuje.** Střední, protože vlastník kopíruje polohy mezi příkazovou řádkou a konzolí.
   - Popis na main.cpp:582 říká „jako přepínač --start“. `--start` ale chce `240,80,-60,-2.3` s čárkami (main.cpp:1444–1455), `set camera` chce mezery.
   - `set camera 240,80,-60,-2.3` je jedno slovo. `number()` z čárek udělá tečky a odmítne ho.
   - Chybí sklon pohledu (pitch): `show camera` ho nevypíše, `set camera` ho nenastaví, takže přesný pohled nejde zopakovat.
   - Oprava: `set camera` přijme i jedno slovo s čárkami a volitelný 5. parametr pitch. `show camera` vypíše tvar, který jde rovnou vložit zpět.

4. **Řádek ze souboru, který neskončil koncem řádku, se nikdy neprovede.** Střední pro testování.
   - LineSplitter (CommandFile.h:43–63) čeká na `\n`.
   - Scénář: nástroj připíše poslední `quit` bez konce řádku a program běží dál.
   - Soubor v UTF-16 (`>` ve Windows PowerShell 5.1) nebo v ANSI (`Add-Content`) se tiše rozpadne na „takový příkaz není“, protože se nic nehlásí.
   - Oprava: při nalezení bajtu NUL nebo BOM UTF-16 jednou ohlásit varování přes Log. Do kontraktu `ConsoleSettings::commandFile` napsat, že řádek musí končit `\n`.

5. **Chyba v souboru s příkazy je k nerozeznání od úspěchu.** Střední.
   - GameConsole.h:212–219 hlásí odpověď i chybu stejně, `Log::info "konzole: …"`.
   - Handler nemá jak říct „selhalo“: `CommandOutput` má jen `print`.
   - Komentáře `# …` se provedou jako neznámý příkaz.
   - Oprava: viz D1.

6. **Odpověď na řádek po `set backend` ve stejném kroku popisuje starý stav.** Nízká až střední.
   - Výměna proběhne až mezi kroky, ale `runOutsideLines` provede ve stejném kroku dalších až 15 řádků.
   - Scénář: soubor obsahuje `set backend dib` a `show backend`. Odpověď ukáže starý backend.
   - Oprava: po žádosti o výměnu přestat číst řádky do konce kroku, stejně jako to dělá `wait`.

7. **Nápověda neporadí při překlepu uvnitř jména.** Nízká, ale je to nejčastější situace.
   - Commands.h:445–450 hledá pokračování podle všech slov řádku, parametry včetně.
   - `set hou 22` vypíše jen „takový příkaz není“, ačkoliv `set` existuje.
   - Oprava: hledat podle nejdelšího platného začátku a nabídnout jeho pokračování („pokračuj: hour, walk, …“). K tomu přidat nejbližší jméno podle editační vzdálenosti.

8. **`show help <slovo>` hledá jen od začátku jména.** Nízká.
   - Commands.h:411–428: `show help cursor` ani `show help stín` nic nenajde. Funguje jen `show help set cursor`.
   - Oprava: hledat slovo kdekoliv ve jméně i v popisu.

9. **Nesourodé meze stejné hodnoty.** Nízká.
   - Měkkost: `--mekkost` bere 0–10 (main.cpp:1515), `set shadows` 0–8 (main.cpp:561). Po startu s `--mekkost 10` vypíše `show shadows` hodnotu 10, kterou `set shadows` odmítne.
   - Hodina: `--hodina` bere 0 až méně než 24, `set hour` včetně 24.
   - Oprava: jedna konstanta pro obojí.

10. **`0` znamená u `set shadows` něco jiného než jinde.** Nízká, ale je to past.
    - U `set shadows` je `0` „ostré stíny“ (main.cpp:563, číslo se zkouší dřív než on/off). U `set ghost 0` a u všech ostatních přepínačů je `0` vypnuto.
    - `set shadows on` funguje, ale nápověda „off | měkkost 0 až 8“ to nezmiňuje.
    - Nabídka Tabu „0 1 2 4“ nesedí s krokem klávesy K (0; 0,5; 1; 2; 4).
    - S `--stiny 0` ukazuje `show shadows` hodnotu „1“, i když slunce mapu stínů nemá (main.cpp:609 proti 1352).
    - Oprava: v nápovědě výslovně „0 = ostré“. Při `shadowDistance == 0` vypsat „off (spuštěno s --stiny 0)“.

11. **Settery nekontrolují počet parametrů.** Nízká.
    - `setWalking` (main.cpp:801), `setHour` (816), `setWeather` (829) a `setShadows` přijmou i `set walk on blabla`. `cursor` a `addVariable` počet kontrolují.
    - Oprava: v každém setteru vyžadovat přesný počet parametrů (`count() == 1`) a k tomu pomocná funkce, aby to nebylo psané pořád dokola.

12. **Neplatné kontrakty a texty.** Nízká.
    - Commands.h:27–28 tvrdí, že jednoslovné příkazy jsou jen „clear“ a „quit“. Je tam i `wait`.
    - GameConsole.h:39–42 ve výčtu vlastních příkazů nemá `set backend` / `show backend`.
    - `CommandInfo::description` slibuje „jedna věta“, `set cursor` má tři (main.cpp:647–649).
    - GameConsole.h:141: engine v obecné nápovědě píše „třeba set speed 5 a show speed“. `speed` zná jen Svět, takže je to znalost dema v enginu.

13. **`set backend` se chová jinak než ostatní nastavení.** Nízká.
    - Nemá `current`, takže živá nápověda neukáže „teď opengl“.
    - `show backend` je v `show help` vidět, ostatní `show X` ne.
    - Výpis „backend = opengl, obraz ukazuje D3D11“ nejde vložit zpět do `set backend`.
    - Oprava: postavit ho na `addSetting`.

14. **Historie zahodí rozepsaný řádek.** Nízká.
    - Console.h:106–111, 307–314: rozepíšeš řádek, šipkou nahoru se podíváš do historie, šipkou dolů se vrátíš a řádek je prázdný.
    - Oprava: rozepsaný řádek si pamatovat zvlášť.
    - Další drobnost: Console.h:156 při každém výpisu vynuluje posun, takže řádky ze souboru ti při čtení starého výpisu skáčou na konec.

15. **Česká klávesnice: číslice.** Střední pro pohodlí.
    - Na horní řadě bez Shiftu napíšeš `set hour čč` místo `22` a dostaneš „čekám: číslo“. Pravidla už to u Tater připouštějí („+ na hlavní řadě je 1“).
    - Oprava: v `CommandArguments::number` přeložit slovo složené jen z „+ěščřžýáíé“ na číslice. Pozor na „+“ jako znaménko: překládat jen slovo, které celé sestává z těchto znaků.

16. **Esc při zamčeném kurzoru (Svět).** Nízká.
    - WindowWin32.cpp:270: první Esc jen pustí kurzor a do konzole nedojde, takže konzole se zavře až druhým Esc.
    - Oprava: buď to říct v úvodní větě konzole, nebo kurzor pustit už při otevření konzole.

17. **Úzké okno.** Kosmetické.
    - Šedé doplnění za kurzorem (ConsolePanel.h:225) se nijak neořízne a může přetéct přes okraj.
    - Sloupec nápovědy má pevných 42 % šířky i v úzkém okně. Lepší by bylo pod určitou šířkou dát nápovědu pod výpis.

**Co jde přepínačem nebo klávesou, ale ne příkazem:**
- `--stiny` (dosah), `--detail-stinu`, `--obnova-stinu`, `--drobne-stiny`, `--vitr`, `--castice`, `--vlneni` jsou členy `ViewerGame` (main.cpp:351–368). Handler ale dostává jen `ViewerState`, takže je za běhu změnit nejde.
- `--svetel`, `--stinicich`, `--msaa`, `--stats`, `--telemetrie`, `--bez-vsync` jsou `RenderSettings` pro celé sezení vykreslování.
- F8 (rozdělený pohled), klávesa T (další část dne).

**Opačně** jsou jen ve konzoli `set speed` přesně (jinak kolečko), `set cursor position` / `rotation` a `add` / `remove object`; to je v pořádku.

**Názvy:** `normalmaps` a `specular` proti `shadows` (jak spojovat slova), `pause` proti klávese C.

Pozor na kolizi významu: `--stiny` je dosah v metrech, `set shadows` je zapnutí a měkkost. Až přibude dosah, navrhuji `set shadows range 200`, ne nový význam `set shadows`.

## C) Zlepšení pohodlí a příkazů (přínos / náročnost)

**Malá náročnost, velký přínos:**
- Opravy B1–B3, B11 a B12.
- `show settings`: všechna `set` a jejich současné hodnoty. CommandTable už u každého nastavení má funkci, která současnou hodnotu vrátí (`current`). Nové.
  - Výstup třeba `camera = 240.00 80.00 -60.00 -2.300 -0.35`, `hour = 22.00`, `shadows = 1`…
- Komentáře `# …` a prázdné řádky v souboru příkazů se přeskočí. Nové.
- „Pokračuj“ podle nejdelšího platného začátku a návrh nejbližšího jména (B7). Nové.
- `show help stín` hledá kdekoliv ve jméně i popisu (B8). Nové.
- Česká horní řada jako číslice (B15). Nové.
- Přepínač `toggle`: `set ghost toggle`, nebo kategorie `toggle ghost`. Hodí se pro D5. Nové.

**Střední náročnost:**
- Editační klávesy s opakováním: Home, End, Delete, Ctrl+←/→, Ctrl+Backspace, držené šipky. KeyMap dnes nemá ani Home, End a Delete.
  - Nejčistší řešení: okno pošle editační klávesy z WM_KEYDOWN (s jejich opakováním) do TextInput jako řídicí znaky. Konzole je pak čte z jedné fronty ve správném pořadí. Dnes čte znaky a šipky odděleně a šipky jen jako stisk (`wasPressed`), takže se neopakují.
  - Držené šipky jsou zapsané ve Funkce-77, ostatní je nové.
- Vložení ze schránky Ctrl+V a zkopírování odpovědi `copy camera` / Ctrl+C posledního výstupu. Vlákno okna přečte schránku a vloží znaky do TextInput, víceřádkový text se rozdělí na příkazy. Nové.
- Více příkazů na řádku: `set hour 22 && save screenshot noc`. Ne `;`, protože na české klávesnici je `;` právě na klávese konzole a napsat ho nejde. Nové.
- Historie uložená do souboru vedle exe, takže přežije restart. Vlastník spouští často znovu. Nové.
- `reset <nastavení>` vrátí hodnotu, se kterou svět startoval: `reset hour`, `reset all`. Nové.

**Velká náročnost:**
- Přesunout přepínače Světa do stavu (D2).
- Nastavení vykreslování za běhu přes restart sezení (D2).

## D) Nové schopnosti, které by konzoli výrazně posunuly

1. **Zpětný kanál pro soubor s příkazy (uzavřená smyčka testování).** Nové.
   - Každý řádek dostane odpověď s číslem a stavem do souboru odpovědí (`<prikazy>.odpovedi`): `12 ok hour = 22.00`, `13 chyba takový příkaz není`.
   - K tomu `exec <soubor>` (skript), `#` komentáře a volitelně „při chybě zastav“.
   - Stojí na: `CommandOutput` dostane `fail()`, ConsoleLinks dostane zapisovatele odpovědí, CommandFile už má vlastní vlákno a SpscQueue.
   - Nástroj zvenku pak nemusí číst stdout procesu a pozná, že `save screenshot` doběhl (stav `Writing` → `None` už v GameConsole je).

2. **Každý přepínač jako příkaz.** Nové; navazuje na Engine-33.
   - Hodnoty `windScale`, `particles`, `heatStrength`, `smallestCaster`, `shadowDetail`, `shadowInterval`, `shadowDistance` přesunout z `ViewerGame` do `ViewerState`. Jsou malé a interpolovat se nemusí.
   - Pro nastavení vykreslování (`set msaa 8`, `set lights 12`, `set shadowmap 4096`) využít mechanismus výměny backendu: `changeRendering` už umí ukončit sezení a spustit nové, chybí jen spustit ho s jinými `RenderSettings`.
   - Ladění světa pak nepotřebuje restart, což je hlavní důvod, proč konzole existuje.

3. **Diagnostika enginu v konzoli.** Nové.
   - `show fps` (snímky, 1% Low, čas kroku), `set telemetry on [soubor]`, `set splitview on` (dnes jen F8), `set stats on`.
   - Stojí na: Core::Telemetry a FrameRateWindow existují. Chybí cesta z vykreslování do logiky (stejný trojitý buffer jako u titulku). `splitView` je už atomic v RenderLinks.
   - Patří do enginu (GameConsole), každá hra je dostane zadarmo. Umožní měřit ze souboru příkazů bez verifier-gui.

4. **Uložení a obnovení stavu ladění.** Částečně je to Funkce-89 (objekty), zbytek nové.
   - `save view <jméno>` / `load view <jméno>`: kamera, hodina, počasí a nastavení jako soubor příkazů, který jde pustit přes `exec` nebo `--prikazy`.
   - K tomu `save objects`, tedy řádky `place` z Funkce-89.
   - Stojí na: `show settings` (C) a D1. Dá srovnatelné snímky mezi backendy a stroji jedním příkazem.

5. **Klávesové zkratky a aliasy z konzole.** Nové.
   - `bind F5 "set hour 22 && save screenshot noc"`, `alias noc "set hour 23 && set weather Bourka"`.
   - Stojí na: Keyboard (hostitel vidí stisk dřív než hra), CommandTable a víceřádkovém příkazu z C. Uložit do stejného souboru jako historii.
   - Mimochodem by to vyřešilo „klávesy Světa zná jen komentář v main.cpp“: `show keys` by vypsal i vestavěné zkratky.

6. **Vkládání ze schránky a kopírování výsledků.** Nové.
   - Ctrl+V, Ctrl+C a `copy <nastavení>`.
   - Stojí na platformě (vlákno okna, `GetClipboardData` → TextInput).
   - Vlastník přenáší polohy kamery a kurzoru mezi konzolí, příkazovou řádkou a `scena.txt` (řádky `place`, `start`). Dnes to musí přepisovat ručně.

Mimo konzoli, ale souvisí: konzole na CUDA (Funkce-78); objekty vložené za běhu ve stínech a kolizích (Funkce-88); modely za běhu (Funkce-80) by z `add object` udělaly vkládání libovolného souboru.

## E) Doporučené pořadí prvních pěti kroků

1. **Opravit B1, B2 a B3** (posun výpisu, utržený kurzor, `set camera` s čárkami a pitchem): jsou to skutečné chyby, každá na pár řádků.
2. **D1 a B4–B6:** stav úspěch/chyba u odpovědí, soubor odpovědí, `#` komentáře, varování při UTF-16 a přerušení čtení po `set backend`. Soubor příkazů je hlavní nástroj testování a dnes neumí říct, co selhalo.
3. **`show settings`, hledání v `show help` a „pokračuj“ při překlepu (B7, B8):** nejlevnější výrazné zlepšení každodenního ladění, celé v CommandTable.
4. **Česká horní řada jako číslice a editační klávesy s opakováním, Home/End/Delete (B15, C):** odstraní nejčastější tření při psaní na vlastníkově klávesnici.
5. **D2, přepínače Světa jako příkazy (nejdřív ty, co jsou ve stavu hry, pak `RenderSettings` přes restart sezení):** z konzole se stane plnohodnotné ladění bez restartu, a na tom pak stojí D4 i D5.

**Ověření:** nic z toho jsem nespouštěl. B1 jsem odvodil z kódu Console.h a ConsolePanel.h. B2, B3 a B9–B11 jsem vyčetl přímo z handlerů v main.cpp. B4 a B5 vycházejí z LineSplitter a z `runOutsideLines`. Chování ve skutečném okně (Esc při zamčeném kurzoru, česká klávesnice) jsem jen vyčetl z WindowWin32.cpp, nevyzkoušel.
