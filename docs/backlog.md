# Backlog GLibpp

Evidence toho, co je potřeba udělat, aby se projekt posouval ke kvalitnímu enginu.
Položky vycházejí z [analýzy z 8. 12. 2026](analyzy/2026-12-08-kvalita-a-architektura.md); sloupec *Zdroj* odkazuje na její nález nebo řádek tabulky chyb, kde je zdůvodnění.

**Stav k:** 2026-12-09, commit `ac20e97`. Hotovo: Chyba-1, Chyba-4, Chyba-5, Chyba-8, Chyba-15, Build-1, Build-6, Engine-2, Engine-3, Engine-4, Engine-9, Test-1, Test-2, Test-3, Test-6, Test-10. Rozpracováno: Build-7, Engine-5 (krok 1 ze 3 hotov), Test-9.

## Jak backlog číst

- **ID** je trvalé. Položka se nepřečíslovává ani po dokončení; nové dostávají další číslo ve své skupině.
- **Priorita** říká, jak moc na položce záleží, ne kdy přijde na řadu:
  - **P1** – skutečná chyba s viditelným dopadem, nebo položka, na které stojí další práce.
  - **P2** – důležité, ale nic na tom hned nečeká.
  - **P3** – drobnost, nebo věc, která má smysl až po něčem jiném.
- **Závisí na** jsou položky, které musí být hotové dřív. „Spolu s“ znamená, že se dvě položky řeší najednou.
- **Stav:** `otevřeno` → `rozpracováno` → `hotovo` (s datem a commitem). Zrušená položka se nemaže, dostane stav `zrušeno` a důvod.
- **(Nvidia)** = jde ověřit jen na stroji s CUDA toolkitem.

Pořadí práce plyne z obojího: bere se položka s nejvyšší prioritou, která nemá otevřenou závislost.

## Čím začít

Položky P1 bez závislostí – dají se dělat hned a nezávisle na sobě:

| ID | Úkol |
|---|---|
| Dokumentace-1 | Struktura a pravidla dokumentace |
| Stabilita-1 | Rozhodnout a zapsat, jak se zachází s chybami a hlášením |

Testové položky jsou podmínkou pro skoro všechno ve skupinách Engine a Registr; Test-1, Test-2, Test-3 a Test-6 už hotové jsou.
`Engine-9` (rotující krychle), `Engine-2` (zachycení snímku jako příkazy) a `Engine-3` (draw list staví hra) jsou hotové: engine už o scéně dema neví nic a krychle kreslí stejným `Renderer`em jako demo. Hotový je i `Engine-4` s `Test-10`: jeden snímek je krok s časem na vstupu (`FramePipeline`) a má test bez okna. Rozpracovaný je hostitel (`Engine-5`): krok 1 ze 3 je hotový – hostitel je v enginu a demo i krychle na něm běží; zbývá přestěhovat zařízení na render vlákno a zprávy okna na vlastní vlákno.
Z položek P2, které uvolnil `Test-1`, zbývají `Engine-1` a `Registr-1`. `Engine-4` uvolnil `Streaming-1` (měření snímku po částech).

## Rozhodnutí, na která se čeká

| ID | Otázka | Blokuje | Doporučení |
|---|---|---|---|
| Volba-1 | Má se hra do enginu dosazovat jako typ při překladu, nebo přes rozhraní s virtuálními funkcemi? | – | **rozhodnuto 2026-12-09:** typ při překladu, stejně jako zařízení. Hostitel je `Host::run<Device, Game>`; co hra musí mít, říkají koncepty `Host::GameLogic` a `Render::DrawListSource`. Virtuální rozhraní by dávalo smysl, jen kdyby šlo hru vyměnit za běhu, a nejdřív by vyžadovalo Engine-1 |
| Volba-2 | Rozdělit obsah scény na asset / materiál / renderable? | Registr-2, Registr-3 | ano; odstín zůstává u instance, ne v materiálu |
| Volba-3 | Jaký GPU backend pro integrovanou Radeon | – | **rozhodnuto 2026-12-08:** OpenGL 4.6 s hardwarovou rasterizací. Direct3D až výhledově (Funkce-5). Compute rasterizér v OpenCL se nedělá. Ověřeno měřením na notebooku: ovladač dodává OpenGL 4.6 i v core profilu, GLSL 4.60, textury do 16384 px, anizotropie 16×. Podklady: [rozvaha z 2026-08-31](analyzy/2026-08-31-amd-backend.md) |
| Volba-4 | Forma dokumentace enginu, backendů a API | – | **rozhodnuto 2026-12-08:** ručně psané HTML stránky v repu, stejného stylu jako schéma aplikace; referenční popis rozhraní navíc v komentářích u deklarací. Generátor (Doxygen) ne |

## Build – hygiena buildu

| ID | Úkol | Priorita | Závisí na | Zdroj | Stav |
|---|---|---|---|---|---|
| Build-1 | `Directory.Build.props`: jeden seznam include cest a společná nastavení pro všechny projekty (dnes na třech místech; s příklady by přibyla další) | P1 | – | nález 9 | hotovo 2026-12-09, commit `bb3bebe`: `Directory.Build.props` v kořeni repa drží seznam složek s hlavičkami enginu, společné volby překladače a linkeru pro x64 a toolset; projekty si nechávají jen seznam souborů, vlastní složky (aplikace `src/App`, testy svůj `src`) a část pro CUDA. Složka aplikace je schválně mimo společný seznam. Ověřeno porovnáním příkazů překladače a linkeru před změnou a po ní (Debug i Release, oba projekty): stejné až na pořadí voleb. CUDA build na tomto stroji ověřit nejde – po přenesení na stroj s Nvidií jednou přeložit |
| Build-2 | Zapnout `/W4`, vyčistit 27 varování, potom `/WX` | P2 | Build-1 | metoda | otevřeno |
| Build-3 | Kontrolní překlad: každá hlavička enginu samostatně a bez `src/App` v cestách. Výjimka kvůli `src/App` už není žádná: `Renderer.h` od Engine-3 nic z dema nevkládá a příklad Krychle se s ním překládá bez složky `App`. Z Engine-9 je známo, že se samy nepřeloží ani `DeviceDIB.h`, `DeviceBase.h`, `DeviceTargetBase.h`, `Viewport.h` a `TimeManager.h` (chybí jim vložení toho, co používají) | P2 | Build-1 | nález 1, Engine-9 | otevřeno |
| Build-4 | CI na GitHubu: DIB build Debug i Release + testy. CUDA část CI nepřeloží, ověřuje se jen na stroji s Nvidií | P2 | Build-2 | – | otevřeno |
| Build-5 | Smazat mrtvý kód (seznam v analýze, oddíl *Mrtvý kód*) | P3 | – | mrtvý kód | otevřeno |
| Build-6 | Opravit `CLAUDE.md` (sloupcová konvence matic, výchozí měřítko, popis „resize zničí handle“) a zastaralé komentáře (`App.h:337`, `App.h:451`, `Renderer.h:383`) | P2 | – | nález 9, chyba 11 | hotovo 2026-12-08, commit `bee0b4a` |
| Build-7 | Sjednotit velikost písmen v cestách: `#include "Win32Dc.h"`, `src/math` v gitu proti `Math` na disku | P3 | – | chyba 14 | rozpracováno – `#include` opraven 2026-12-08; zbývá `src/math` v gitu |
| Build-8 | Odstranit duplikace v Math a Geometry: násobení 4×4, triangulace mřížky, hodnotový šum, zápisy π | P3 | – | mrtvý kód | otevřeno |
| Build-9 | Volit backend konfigurací buildu místo úpravy makra v `App.h`. Patří sem i část buildu pro CUDA, kterou má jen `GLibpp.vcxproj`: příklad z Engine-9 je proto napevno na DIB | P3 | Build-1 | nález 9, Engine-9 | otevřeno |
| Build-10 | Přechod na Visual Studio 2026 (toolset v145). Nejdřív na stroji s Nvidií ověřit, že CUDA toolkit má pro VS 2026 integraci a že `nvcc` přijme nový kompilátor; bez toho by CUDA backend z buildu potichu vypadl. Potom změnit toolset na jednom místě a opravit cesty k MSBuildu v `CLAUDE.md` a ve skillech. Do té doby zůstává základem VS 2022 a v143 | P3 | Build-1 | dotaz autora 2026-12-08 | otevřeno |
| Build-11 | Seznam překládaných jednotek enginu (`Mtx4.cpp`, `Vec4.cpp`, `Mesh.cpp`, `MeshFactory.cpp`, `WindowWin32.cpp`, …) na jednom místě. Dnes ho každý projekt, který engine používá (demo, testy, příklad), vypisuje sám a musí vědět, které soubory potřebuje | P3 | Build-1 | Engine-9 | otevřeno |

## Chyba – chyby v kódu

| ID | Úkol | Priorita | Závisí na | Zdroj | Stav |
|---|---|---|---|---|---|
| Chyba-1 | Raw input s `RIDEV_INPUTSINK`: klávesy přicházejí i bez fokusu (ESC jinde ukončí aplikaci). Filtrovat podle fokusu a při jeho ztrátě vynulovat stav kláves | P1 | – | chyba 1 | hotovo 2026-12-08, commit `bee0b4a`; ověřeno na běžící aplikaci pěti kontrolami |
| Chyba-2 | Kontrolovat návratové hodnoty Win32 (`CreateWindowEx`, `GetDC`, `RegisterRawInputDevices`) a mez pole `KEYMAP[vk]` | P2 | – | analýza 08-07, bod 14 | otevřeno |
| Chyba-3 | `noexcept` kolem konstruktorů, které házejí (`targetCreate`, `targetResize` v DIB, CUDA i `DeviceBase`) | P2 | Chyba-4, Stabilita-1 | chyba 2 | otevřeno |
| Chyba-4 | `StableRegistry::reset`: nový objekt vytvořit dřív, než se starý zničí. Dnes neškodné, po Chyba-3 by to byla živá chyba | P2 | Test-2 | chyba 11 | hotovo 2026-12-08, commit `27ddf1a`; stejná chyba opravena i v `add()`; objekt a generace jsou teď v jednom poli slotů |
| Chyba-5 | Chybová cesta v `DeviceTargetDIB`: neinicializovaný `buf`, `GetLastError` až po `ReleaseDC` | P2 | – | chyba 3 | hotovo 2026-12-08, commit `bee0b4a` |
| Chyba-6 | Matice ICR paprsku je při nulovém rejdu celá NaN a posílá se každý snímek | P2 | – | chyba 4 | otevřeno |
| Chyba-7 | Mrtvá zóna rychlosti: nad 300 Hz logiky se auto nerozjede vpřed, nad 200 Hz vzad | P3 | – | chyba 6 | otevřeno |
| Chyba-8 | Definovat konvenci vinutí, srovnat podle ní primitiva `MeshFactory` (krychle a icosan jsou opačně než válec a koule), přidat test vinutí a odstranit `flipFaces()` z míst volání | P1 | – | chyba 7, nález 8 | hotovo 2026-12-08, commit `0e47c09`. Konvence: líc je na straně normály `(B−A)×(C−A)`, u těles ven (jako OpenGL a `.obj`). Kořen chyby byl jinde, než analýza uváděla: Lambertův shader svítil na odvrácené plochy (směr letu světla místo směru ke světlu), a demo to obcházelo obráceným vinutím. Opraven shader, koule a válec; krychle a icosan byly správně. Z dema zmizela všechna čtyři volání `flipFaces()`. Terén je položený lícem nahoru, čímž se obrátil i reliéf (kopce jsou teď kopce, dřív prohlubně) – viz Chyba-16. Panel s fotkou byl otočený zády ke kameře (fotka zrcadlově); opraveno. Na běžícím demu ověřeno rozdílovým snímkem při měřítku 1: tělesa beze změny, liší se jen terén a rám zrcadla. 16 nových kontrol (15 orientace primitiv, 1 směr světla) a 11 úmyslných chyb |
| Chyba-9 | `clipTriangle`: přežít NaN a hlídat mez pole při přidávání vrcholů | P3 | – | chyba 5 | otevřeno |
| Chyba-10 | `Slerp(Car)` vychází ze staršího stavu, takže rejd pro ICR paprsek se neinterpoluje | P3 | – | chyba 12 | otevřeno |
| Chyba-11 | `ObjLoader`: řádek s BOM, nekontrolovaný zbytek tokenu, kódování cesty | P3 | Test-4 | chyba 13 | otevřeno |
| Chyba-12 | (Nvidia) `-0.0f` v atomickém minimu hloubky | P3 | – | chyba 8 | otevřeno |
| Chyba-13 | (Nvidia) Kontrolovat chyby spuštění kernelů; opravit komentář a růst scratch bufferu pod čekajícími kernely | P3 | Stabilita-1 | chyby 9, 10 | otevřeno |
| Chyba-14 | (Nvidia) `DeviceTargetCUDA` při selhání alokace na GPU nevyhodí výjimku, jen se označí `broken`. `StableRegistry::reset` proto při změně velikosti okna nahradí funkční target rozbitým; silná záruka z Chyba-4 se na CUDA nevztahuje. Buď má konstruktor házet, nebo má `targetResizeImpl` nový target zkontrolovat a starý ponechat. Týká se i zachycení snímku (Engine-2): rozbitý target už má nový rozměr, takže se změna rozměru znovu nezkusí a zachycení zůstane vypnuté | P3 | Stabilita-1 | review 2026-12-08, review Engine-2 | otevřeno |
| Chyba-15 | Při startu se do interpolace dostávaly sloty historie, do kterých žádný stav nepřišel (výchozí `Scene`, čas 0). Když render vlákno začne dřív než zhruba 3 ticky po startu hodin, první snímky byly prázdné nebo smíchané z výchozí a skutečné kamery. U dema to zakrývalo dlouhé načítání assetů; klient bez načítání (Engine-9) by to viděl. Oprava: historie ví, kolik stavů přijala (`size()`), a výběr bere jen ty; jediný stav se použije přímo | P2 | Test-3 | nalezeno při Test-3 | hotovo 2026-12-08, commit `0d01fec`; hlídá test „start“ a mutace „bere celou kapacitu historie“ |
| Chyba-16 | Kostel a rozesetá scenérie stojí na rovině y = 0, ne na terénu. Mimo rovný pruh vozovky se proto boří do kopců nebo visí nad prohlubněmi; při měřítku 8 je pod kostelem terén o 0,6 až 2,3 výš než jeho pata (s amplitudou 20 o 2 až 8). Před Chyba-8 tam byla prohlubeň a kostel se vznášel. Spočítáno z generátoru (`work/overeni/teren-pod-kostelem.py`), na obrazu neověřeno. Řešení: demo si výšku terénu pod objektem zjistí a objekt na ni posadí | P3 | – | review Chyba-8, 2026-12-08 | otevřeno |
| Chyba-17 | Podezření: `DeviceDIB::rasterizeMesh` kontroluje jen platnost handlu navázaného framebufferu, ne to, že jde o barevný target. S hloubkovým targetem navázaným jako framebuffer proces nejspíš spadne (zápis přes nulový ukazatel). Pozorováno nepřímo: úmyslná chyba „SetDepthbuffer přepíše framebuffer“ končí v `mutace.ps1` pádem testů, ne selháním kontroly. Ověřit, doplnit kontrolu (kreslení tiše přeskočit, jako u neplatného handlu) a test v `test_device.cpp` | P3 | – | nalezeno při Engine-2 | otevřeno |
| Chyba-18 | Údaj o výkonu dema na notebooku neodpovídá dnešnímu měření: `CLAUDE.md` uvádí pro DIB s vyplněným terénem asi 40 FPS (Debug, měřítko 1), 2026-12-09 vyšlo 20 FPS. Regrese v kódu to není: stejných 20 FPS dávají i commity `073f147` (2026-08-31), `b5b8f94` (2026-09-09), `04b2383` a `0e47c09`, přeložené bokem a měřené se stejným výchozím configem (800×600, napájení ze sítě, plán Vysoký výkon). Rozdíl je tedy ve stroji nebo v podmínkách měření (podezřelé: měřítko obrazovky 125 %, připojený druhý monitor, jiné okno v popředí). Zjistit příčinu, nebo údaj v `CLAUDE.md` opravit | P3 | – | měření při Engine-2 | otevřeno |

## Test – testy stávajícího chování

Musí existovat dřív, než začnou refaktory ve skupinách Engine a Registr.

| ID | Úkol | Priorita | Závisí na | Zdroj | Stav |
|---|---|---|---|---|---|
| Test-1 | Referenční obrázky: malá scéna vykreslená přes `DeviceDIB` bez okna (zařízení jde vytvořit už dnes) a porovnaná s uloženým obrazem. Pokryje vertex stage, ořezávání, hloubku a shadery dohromady. Musí obsáhnout i řetěz, který dnes žádný test neprochází celý: pořadí vrcholů → plochá normála v backendu → osvětlený pixel (stěna krychle čelem ke kameře plně osvětlená, Lambert i `TexturedLit`) | P1 | Chyba-8 | nález 5 | hotovo 2026-12-09, commit `c387ad9`: `test_device.cpp`, 62 kontrol (z toho 3 ověřují jen model promítání v testu a 1 ukládání PNG). Zařízení běží bez okna (okno se jen předá, nikdy se nestaví). Každá scéna má kontroly spočítané z kontraktu (poloha a barva plochy, viditelnost, texel pod pixelem, řez near rovinou na obrazovce, souvislost terénu) a k tomu referenční obrázek jako hlídač změny; pět obrázků leží v `GLibppTests/reference/`, pomocný kód v `ReferenceImage.h`, změna se přijímá přepínačem `--update-references`. Obrazy vycházejí na bit stejně v Debug i Release, protože scény nepoužívají `sin`/`cos`/`tan`; na druhém stroji ověřeno není. 18 úmyslných chyb v `mutace.ps1`; jedna z nich odhalila slepé místo scény (near rovina ve vzdálenosti 1 skryla chybějící perspektivní korekci), scéna je upravená. Po nezávislém review doplněn svislý posun viewportu, osy ve viewportu, view matice ve vypočtených kontrolách a scéna, kde je řez near rovinou vidět. Chyba v enginu se nenašla. Nepokryto: viz Test-7 |
| Test-2 | Testy datových struktur: `ZeroAllocTripleBuffer`, `ZeroAllocStateHistory`, `AtomicMailbox`, `StableRegistry`, `RunState` | P1 | – | mezery v testech | hotovo 2026-12-08, commit `27ddf1a`: 73 kontrol v `test_datastruct.cpp`; průkaznost hlídá `GLibppTests/mutace.ps1` (14 úmyslných chyb, všechny zachyceny) |
| Test-3 | Výběr dvojice stavů a výpočet alfy vytáhnout z `Renderer::runLoop` do čisté funkce a otestovat (start, zpoždění, duplicitní značky) | P1 | – | nález 9 | hotovo 2026-12-08, commit `0d01fec`: `Core::selectSnapshotPair` v `SnapshotInterpolation.h`, 30 kontrol v `test_interpolation.cpp`, 8 úmyslných chyb v `mutace.ps1` (další 2 pro `size()` historie). Při tom nalezena a opravena Chyba-15 |
| Test-4 | Přidat `ObjLoader` do testovacího projektu: záporné indexy, tvary `v/vt/vn`, vějíř, CRLF, chybné vstupy | P2 | – | mezery v testech | otevřeno |
| Test-5 | Testy `BicycleModel`, `Car` a `Camera`: brzda bez přestřelení, interpolace přes hranici úhlu, konečná ICR matice | P2 | – | mezery v testech | otevřeno |
| Test-6 | Přehrání draw listu a slučování do dávek vytáhnout jako samostatnou funkci a otestovat proti falešnému zařízení | P1 | – | nález 9 | hotovo 2026-12-08, commit `8b79b38`: `Render::submitDrawList` v `DrawListSubmit.h`, 31 kontrol v `test_drawlist.cpp` (včetně 300 náhodných scénářů), 15 úmyslných chyb v `mutace.ps1`. `MeshDrawItem` má vlastní hlavičku. Nově: úsek delší než pracovní pole dávky se rozdělí, místo aby se spoléhalo na velikost pole u volajícího |
| Test-7 | Doplňky: `M·M⁻¹ ≈ I`, shadery `TexturedLit` a `TexturedBilinear`, ořez sousedních trojúhelníků přes near rovinu až do rasterizace. Scény z Test-1 tohle nehlídají: řez podlahy i terénu leží mimo obraz a scéna se stěnou má jen dva trojúhelníky, takže prasklina mezi oříznutými sousedy (kanonické pořadí v `clipIntersect`) by v obraze vidět nebyla; bitovou shodu řezu hlídá jen `test_clipping.cpp`. Co dál Test-1 na cestě přes zařízení nepokryl: kreslení do textury (`textureTargetGet` + `SetFramebuffer`), drátěný model a osy vyčnívající z obrazu, far rovina, filtry `TexturedBilinear` a `TexturedAniso`, shader `UvDebug` (uniformy z viewportu), zastaralý handle textury, obsah kopie hloubky po pixelech | P3 | Test-1 | mezery v testech | otevřeno |
| Test-8 | (Nvidia) Sestavení trojúhelníku a pořadí atomického minima jako sdílený kód testovatelný na hostiteli; srovnání CUDA proti DIB s tolerancí | P3 | Test-1 | mezery v testech | otevřeno |
| Test-9 | `AppConfig`: chybějící soubor se vytvoří s výchozími hodnotami a zapsaný soubor se načte zpět se stejnými hodnotami (`save` → `parse`). Výběr obrazovky (`smallest`, `primary`, `secondary`, index, jméno) vytáhnout z `App` jako čistou funkci nad seznamem monitorů a otestovat | P2 | – | dotaz autora 2026-12-08 | rozpracováno – výběr obrazovky je od Engine-5 čistá funkce `Host::selectMonitor` s testem (`test_host.cpp`, 15 kontrol, 6 úmyslných chyb); zbývá vytvoření a zpětné načtení konfigurace |
| Test-10 | Test celé cesty bez okna: publikované stavy → krok snímku → pixely. Pokryje napojení ve smyčce rendereru (příjem stavu, historie, výběr dvojice, `Slerp`, kreslení), které dnes žádný test nespouští a ověřuje se jen ručně na běžící aplikaci | P2 | Engine-4, Test-1 | mezera zjištěná při Test-3 | hotovo 2026-12-09, commit `ffb7298`: `test_framepipeline.cpp`, 81 kontrol se skutečným zařízením DIB bez okna. Hra v testu je čtverec, jehož poloha je celý stav světa; test publikuje stavy s časy, volá `FramePipeline::step` se zvoleným časem a kontroluje, kde čtverec na obrazu leží (bez stavu výchozí stav hry, jediný stav beze změny, mezi dvěma stavy podle času, za nejnovějším a před nejstarším krajní stav, kroky bez nového stavu historii nemění, hra dostává prázdný seznam a platné targety, změna velikosti, nahrání meshů i textur). Polohy počítá test vlastním modelem promítání a obraz porovnává přesně. 16 úmyslných chyb v `mutace.ps1`, všechny zachyceny. Nepokrývá: smyčku kolem kroku (`Renderer::runLoop`), zmrazení úložiště assetů (úložiště se na to nedá zeptat) a to, že krok nic neposílá na obrazovku |
| Test-11 | Úmyslné chyby (`mutace.ps1`) pro starší sady testů, které vznikly před pravidlem o průkaznosti a žádnou mutaci nemají: rasterizér (pravidlo top-left, mřížka 1/256 px, hloubkový test), ořezávání, shadery, textury a RIP-mapy, matematika, konfigurace. Co mutace nezachytí, je díra v testech a doplní se kontrola | P2 | – | zjištěno při Test-1 | otevřeno |
| Test-12 | Test hostitele se skutečným oknem: `Host::run` s malou hrou nastartuje, odkrokuje a na žádost hry skončí (pořadí startu, ukončení na `requestQuit`, čekání na render vlákno). Dnes to žádný test nespouští – kdyby někdo smazal předání žádosti o ukončení ze smyčky, testy projdou a program nepůjde ukončit přes ESC. Vyžaduje okno, takže buď skryté okno v testovacím programu, nebo samostatný krok ověření | P2 | Engine-5 | review Engine-5, 2026-12-09 | otevřeno |

## Stabilita – vlákna, chyby, hlášení

| ID | Úkol | Priorita | Závisí na | Zdroj | Stav |
|---|---|---|---|---|---|
| Stabilita-1 | Rozhodnout a zapsat do `CLAUDE.md`, jak se zachází s chybami: kde výjimky, kde asserty, co se kontroluje i v Release, kam jde hlášení | P1 | – | nález 7 | otevřeno |
| Stabilita-2 | Jedno místo pro hlášení místo `std::cout` a `printf` rozesetých po enginu | P2 | Stabilita-1 | nález 7 | otevřeno |
| Stabilita-3 | Zařízení celé na render vlákně: vznik, resize i zánik. Dnes vzniká a zaniká na hlavním vlákně | P2 | Test-1; spolu se Engine-5 | nález 6 | otevřeno |
| Stabilita-4 | Pořadí ukončení: okno se nesmí zničit dřív, než render vlákno doběhne; destruktor okna nemá ničit neplatný handle | P2 | Stabilita-3 | nález 6 | otevřeno |
| Stabilita-5 | Zachytit výjimku na render vlákně; plný `DrawList` v Release hlásit místo tichého zahození | P2 | Stabilita-1 | nález 7 | otevřeno – výjimka z logiky po startu vykreslování už program neukončí bez úklidu (`Host::run` vykreslování zastaví a na vlákno počká, Engine-5); zbývá výjimka na render vlákně a plný `DrawList` |
| Stabilita-6 | Ochrana v Release: validace handlu místo assertu, `freeze` bezpečný mezi vlákny | P3 | Stabilita-1 | nález 3, 7 | otevřeno |
| Stabilita-7 | Simulace stojí, když se okno přetahuje nebo se mění jeho velikost. Smyčka zpráv a simulace běží na jednom vlákně; při přetahování Windows drží vlákno ve vlastní smyčce uvnitř `DefWindowProc`, takže `App::run` netiká a nepublikuje (render vlákno pak hlásí „Zaskub“ a opakuje poslední stav). Pozorováno 2026-12-08: série 19 hlášení, asi 0,6 s; podle autora projektu v té chvíli přetahoval okno mezi monitory. Zachytávání okna, přepínání fokusu, start ani zavření to nevyvolají (ověřeno druhým během). **Rozhodnuto 2026-12-08:** smyčku zpráv okna oddělit od simulace na vlastní vlákno, a to až v rámci hostitele enginu (Engine-5), ne dřív. Krokování simulace časovačem během přetahování se nedělá (byla by to záplata) | P2 | spolu s Engine-5 | pozorování 2026-12-08; příčina podle autora, cíleně nezopakováno | otevřeno |

## Engine – oddělení enginu od dema

Pro tuto skupinu platí čtyři odsouhlasená pravidla z `CLAUDE.md` (oddíl *Separating the engine from the demo*): druhý klient jako kontrola obecnosti, rozhraní vytahovat a nenavrhovat dopředu, testy napřed, vlákna řešit zároveň.

Další použití enginu (Engine-9, Engine-10) vznikají záměrně dřív než samotné oddělení: rozhraní se pak vytahuje podle tří klientů, ne podle jednoho. Příklady nic z dema nepřesouvají, takže pravidlo „testy napřed“ neporušují. Jsou to okenní aplikace – pro jejich spouštění platí stejné pravidlo jako pro `GLibpp.exe` (nejdřív se zeptat).

| ID | Úkol | Priorita | Závisí na | Zdroj | Stav |
|---|---|---|---|---|---|
| Engine-1 | Samostatný typ `Handle<Tag>`; `DrawCommand`, `DrawList` a `DeviceContext` přestanou být šablony | P2 | Test-1, Test-6 | nález 2 | otevřeno |
| Engine-2 | Capture jako příkazy draw listu (`CopyColor`, `CopyDepthGray`) místo `Renderer::captureFrame` | P2 | Test-1 | nález 1 | hotovo 2026-12-09, commit `12faea4`: `DrawList::copyColor(textura)` a `copyDepthGray(textura)` kopírují právě navázaný framebuffer, resp. depth buffer, do textury na svém místě v pořadí; které textury se plní, rozhoduje ten, kdo staví draw list. Rozměr obrazu textury si přehrání dorovná samo. `Renderer::captureFrame`, `syncCaptureSize` a uložené handly zmizely, demo vydává oba příkazy na konci `buildDrawList`. Backendy se neměnily. Kontrakt je u `submitDrawList`; Zachytává se jen do dynamických textur: nezávislé review našlo, že zachycení do statické textury by vedlo ke čtení mimo její filtrační úrovně, přehrání ji proto odmítá. 29 nových kontrol (falešné zařízení i skutečné `DeviceDIB` bez okna) a 12 úmyslných chyb. Na běžícím demu ověřeno na notebooku (Debug, DIB): oba panely se plní; plynulost je při měřítku 1 stejná jako před změnou (20 FPS, 1% Low 15–20, dvě měření před a dvě po). Neověřeno: překlad s CUDA a změna velikosti okna za běhu (tu pokrývá jen test bez okna) |
| Engine-3 | Draw list staví hra. `Renderer` bez `Scene.h`, bez demo polí v `RenderSettings`, kapacita draw listu nezávislá na demu | P1 | Test-1, Test-6, Engine-2, Engine-9 | nález 1 | hotovo 2026-12-09, commit `d4e3b8d`: `Renderer<Device, Game>` je šablona i nad typem hry. Co hra musí mít, říká koncept `DrawListSource` (stav, interpolace přes `Slerp`, kapacita draw listu, `buildDrawList`); Renderer jí předává jen targety okna a viewport (`FrameInfo`). Stavba scény dema je beze změny přesunutá do `src/App/DemoGame.h` spolu s nastavením vzhledu z `RenderSettings`; obálka publikovaného stavu je v enginu (`Core::LogicSnapshot`). Žádná hlavička enginu už nevkládá nic ze `src/App`. Krychle místo vlastní kopie vykreslovací smyčky používá `Renderer` z enginu (535 → 332 řádků). Kontrola překladu s CUDA je rozdělená: `InstantiateCUDA.cpp` v enginu instancuje `Renderer` s vlastní prázdnou hrou, `src/App/DemoGameCUDA.cpp` hlídá stavbu scény dema. Nezávislé review našlo díry v konceptu (stavba, která si draw list vezme hodnotou, by plnila kopii; stav bez přiřazení a nulová kapacita by prošly konceptem a selhaly až uvnitř `Renderer`u) – `DrawList` proto nejde kopírovat a koncept je přísnější. 40 nových kontrol (`test_demogame.cpp`) a 20 úmyslných chyb. Samotný `Renderer` test nemá, potřebuje okno (Engine-4, Test-10). Za běhu ověřeno v Debugu demo (měřítko 1) i krychle: obraz dema je shodný se stavem před změnou, plynulost beze změny (demo 20 FPS, krychle 60 FPS), ukončení přes ESC. Neověřeno: překlad s CUDA, Release za běhu, změna velikosti okna |
| Engine-4 | Časování, vsync, statistiky a interpolace ven z `Renderer::runLoop`. Kritérium: jeden snímek jde vykonat jako krok s časem na vstupu (bez skutečných hodin, bez čekání na vsync a bez titulku okna), aby ho šlo volat z testu | P2 | Test-3, Test-1, Test-6 | nález 9 | hotovo 2026-12-09, commit `ffb7298`: jeden snímek je samostatná třída `Render::FramePipeline<Device, Game>` (`FramePipeline.h`). `step(čas)` přijme nový stav od logiky, složí stav pro vizuální čas, nechá hru postavit draw list a přehraje ho do zařízení; vrátí `FrameStepInfo` (pořadí snímku a neořezaná alfa). Nemá hodiny, na nic nečeká, nic nevypisuje a nesahá na okno. Patří k ní i targety okna, jejich změna velikosti a nahrání assetů do zařízení. V `Renderer`u zůstala smyčka: zařízení, hodiny, převzetí požadavku na změnu velikosti z vlákna okna, `present`, čekání na obrazovku, titulek a výpisy. Proti názvu položky tedy ze smyčky odešla jen interpolace a samotný snímek; hodiny, vsync, titulek a statistiky v ní zůstaly vědomě, protože potřebují skutečný čas a okno, a převezme je hostitel (Engine-5). Kritérium (snímek jako krok s časem na vstupu, volatelný z testu) je splněné. Demo ani krychle se neupravovaly; z `Renderer`u zmizela veřejná metoda `renderFrame`, kterou nikdo nevolal. Smyčka sama test nemá (potřebuje okno). Nezávislé review chybu v enginu nenašlo; podle něj zpřesněny komentáře s kontraktem, doplněny kontroly toho, co hra při stavbě snímku dostává, a dvě úmyslné chyby. Za běhu ověřeno v Debugu demo (měřítko 1) i krychle: obraz, plynulost beze změny (demo 20 FPS, krychle 60 FPS), ukončení přes ESC. Neověřeno: překlad s CUDA, Release za běhu, změna velikosti okna |
| Engine-5 | Hostitel enginu: okno, vlákna, smyčka pevného kroku, publikování a pořadí ukončení z `App` do enginu (`Engine::run<Hra>`). Podle Engine-9 sem patří i výběr monitoru (`App::resolveMonitorName`). Obálka stavu s časem kroku už v enginu je (`Core::LogicSnapshot`, Engine-3); hostitel převezme její publikování | P1 | Volba-1, Test-2, Test-3, Engine-3, Engine-4; spolu se Stabilita-3, Stabilita-7 | nález 1 | rozpracováno – **krok 1 ze 3** hotov 2026-12-09, commit `ac20e97`: hostitel je v enginu (`Engine/Host`, namespace `GLibpp::Host`). `Host::run<Device, Game>(hra, nastavení)` dělá okno a jeho události, výběr obrazovky, obě vlákna, smyčku pevného kroku, publikování stavu a pořadí ukončení; hra dodá `setup` (assety a počáteční stav) a konstantní `update` (krok logiky) podle konceptu `Host::GameLogic`. Logika je krok bez hodin (`Host::LogicPipeline`), takže má test; výběr obrazovky je čistá funkce `Host::selectMonitor`. Demo: logika, kamera a příprava assetů se beze změny přesunuly z `App` do `DemoGame`, `App.h` jen převádí konfiguraci (690 → 120 řádků). Krychle běží na stejném hostiteli a kopii hostitele už nemá (335 → 202 řádků). Vlákna jsou v tomto kroku záměrně stejná jako dřív. Změny chování: ESC zpracuje hra v nejbližším kroku logiky (dřív okno hned); klávesnice si pamatuje stisk do příštího kroku, takže krátké ťuknutí se neztratí; výjimka z logiky po startu vykreslování už neukončí program bez úklidu. 77 nových kontrol (`test_host.cpp`, části `test_framepipeline.cpp` a `test_demogame.cpp`) a 30 úmyslných chyb. Nezávislé review chybu nenašlo; podle něj je `update` konstantní metoda, koncept a komentáře zpřesněny, doplněn test kroku logiky dema a kontrola překladu hostitele pro CUDA. `Host::run` sám (okno, vlákna, hodiny) test nemá – Test-12. Za běhu ověřeno v Debugu demo (měřítko 1: obraz, jízda šipkami, ukončení přes ESC) i krychle (obraz, 60 FPS, ESC). Neověřeno: skutečný překlad s CUDA (tři soubory pro jeho kontrolu se přeložily s DIB zařízením jako náhradou), Release za běhu, změna velikosti okna. **Zbývá:** krok 2 – zařízení celé na render vlákně (Stabilita-3, Stabilita-4; schránka s požadavkem na změnu velikosti se přitom přesune do hostitele, vznik zařízení potřebuje potvrzení zpět hlavnímu vláknu, hodiny logiky vytvořit až po přípravě assetů); krok 3 – zprávy okna na vlastním vlákně (Stabilita-7; `Core::Keyboard` k tomu potřebuje skutečné předání mezi vlákny) |
| Engine-6 | Příklady z Engine-9 a Engine-10 převést na veřejné rozhraní enginu, stejné, jaké používá demo; žádný už neobchází `Renderer`. Bez toho oddělení není hotové | P1 | Engine-5, Engine-9, Engine-10 | nález 1 | otevřeno – krychle od Engine-5 běží celá na `Host::run` jako demo; zbývá třetí klient (Engine-10) a vyprázdnit seznam toho, co příklad musí obejít (hlavička `Examples/Krychle/src/main.cpp`: Engine-7, Build-3, Build-9, Engine-1, Build-11) |
| Engine-7 | Demo-specifické kusy z enginu do dema: `Camera::Demo`, koridor v generátoru terénu, text titulku okna (včetně výchozího „Moje WinAPI okno“ a pevného formátu řádku se statistikami, do kterého aplikace nedostane své jméno) | P3 | Engine-5 | nález 1 | otevřeno |
| Engine-8 | Rozmotat závislosti uvnitř enginu: `Color` pryč z Render, cyklus Assets ⇄ Geometry, sdílené shadery a RIP-mapa mimo adresář `DIB/`, Platform ⇄ Core | P2 | Build-3, Engine-1 | nález 1 | otevřeno |
| Engine-9 | Druhé použití enginu, hned: **rotující krychle** jako samostatný spustitelný projekt (`Examples/Krychle`). Staví se na dnešním rozhraní; kde to jinak nejde, smí obejít `Renderer` a `App`. Všechno, co musela obejít nebo zkopírovat z dema, se sepíše v jejím zdrojáku – to je zadání pro Engine-3 a Engine-5 | P1 | Build-1 | nález 1 | hotovo 2026-12-09, commit `b44bca8`: projekt `Krychle` v solution, bez vlastního nastavení překladu a bez složky `App` v cestách. Engine používá stejně jako demo (dvě vlákna, pevný krok logiky, interpolace). Beze změny použila okno, zařízení, úložiště assetů, draw list a jeho přehrání, hodiny a struktury pro předávání stavu. `Renderer` ani `App` použít nemohla, vykreslovací smyčku a hostitele si opsala; je to víc než polovina jejího zdrojáku. Seznam devíti bodů, co obešla nebo opsala, je v hlavičce `Examples/Krychle/src/main.cpp`. Ověřeno spuštěním v Debug i Release na notebooku: 60 FPS, 1% Low 53–57, obraz zkontrolován na snímku okna, ukončení klávesou ESC. Za běhu neověřeno: změna velikosti okna a zavření křížkem |
| Engine-10 | Třetí použití enginu: **prohlížeč modelu** (`Examples/Prohlizec`) – načte `.obj` z příkazové řádky, případně texturu, a klávesami otáčí kameru kolem něj. Prověří načítání, registr a vstup, které krychle nepotřebuje | P2 | Engine-9 | nález 1, 8 | otevřeno |
| Engine-11 | Kontrakt backendu jako koncept místo CRTP: koncept `RenderDevice` vyjmenuje, co zařízení musí umět (stejně jako `DrawListSource` u hry); backendy budou obyčejné třídy s veřejnými metodami, bez přípony `Impl`, bez `friend` a bez `static_cast` v `DeviceBase`. Výchozí chování (prázdná registrace, dávka jako smyčka) půjde do malé společné základní třídy nebo do volných funkcí. Dělat na stroji s Nvidií, zasáhne i CUDA backend | P3 | Engine-3; vhodné spolu s Engine-8 | dotaz autora 2026-12-09 | otevřeno |

## Registr – registr geometrie a assety

| ID | Úkol | Priorita | Závisí na | Zdroj | Stav |
|---|---|---|---|---|---|
| Registr-1 | `MeshData` s proudy atributů (navržené i pro normály) a validací jednou při registraci; kontrola indexů zmizí z vykreslovací smyčky | P2 | Test-1 | nález 3 | otevřeno |
| Registr-2 | Materiál = shader, textura, příznaky. Odstín zůstává u instance, jinak by se neslučovaly dávky | P2 | Volba-2, Engine-3 | nález 3 | otevřeno |
| Registr-3 | Renderable mimo úložiště assetů, aby šel vytvořit i za běhu | P2 | Volba-2, Registr-2 | nález 3 | otevřeno |
| Registr-4 | Společný `HandleMap` pro residency v backendech; sdílet `MeshRange` a registraci meshů a textur mezi DIB a CUDA | P2 | Engine-1, Test-1 | nález 4 | otevřeno |
| Registr-5 | Fasáda načítání: kořen assetů, cache cesta → handle, volby importu, jeden vstup pro modely i textury | P2 | Chyba-8, Test-4 | nález 8 | otevřeno |
| Registr-6 | Rozdělit `DeviceDIB` (residency, geometrická pipeline, prezentér) a `DeviceTargetDIB` (barva, hloubka, textura) podle zodpovědností | P3 | Test-1, Registr-4 | nález 5 | otevřeno |
| Registr-7 | Sdílet kód zkopírovaný mezi DIB a CUDA: kreslení os, ořez úsečky, vertex stage, plochá normála | P3 | Test-1, Test-8 | nález 4 | otevřeno |
| Registr-8 | `StableRegistry`: husté úložiště místo alokace každé položky zvlášť, bez `<iostream>` | P3 | Test-2 | nález 2 | otevřeno |

## Dokumentace – popis enginu, backendů a API

Dokumentace vzniká zároveň s kódem, ne po něm (pravidlo v `CLAUDE.md`, oddíl *Documentation is part of the work*). Má podobu HTML stránek v `docs/` stejného stylu jako [schéma aplikace](schema/aplikace.html). Položky níže dohánějí to, co už existuje a popsané není, a rezervují místo pro to, co teprve vznikne.

| ID | Úkol | Priorita | Závisí na | Zdroj | Stav |
|---|---|---|---|---|---|
| Dokumentace-1 | Založit strukturu HTML dokumentace v `docs/` (`engine/`, `backendy/`, `api/`): společný styl sdílený se schématem, rozcestník, šablona stránky, pravidla, co má stránka obsahovat a jak se komentuje veřejné rozhraní v hlavičkách | P1 | – | požadavek autora 2026-12-08 | otevřeno |
| Dokumentace-2 | Jak engine funguje: vrstvy, dvě vlákna a triple buffer, interpolace, cesta jednoho snímku (smyčka `Renderer` a krok `FramePipeline`, Engine-4), draw list a dávkování, životní cyklus assetů. Textový protějšek schématu; souvislý výklad dnes existuje jen anglicky v `CLAUDE.md` | P2 | Dokumentace-1 | požadavek autora 2026-12-08 | otevřeno |
| Dokumentace-3 | Backend DIB: residency, vertex stage, ořezávání, rasterizace na mřížce 1/256 px, hloubka, kontrakt shaderů, textury a RIP-mapy, present | P2 | Dokumentace-1 | požadavek autora 2026-12-08 | otevřeno |
| Dokumentace-4 | (Nvidia) Backend CUDA: kernely, dvouprůchodová hloubka, instancování a aréna instancí, present, vědomé odchylky proti DIB | P2 | Dokumentace-1 | požadavek autora 2026-12-08 | otevřeno |
| Dokumentace-5 | API enginu (hlavní část dokumentace): popis veřejného rozhraní a návod „jak postavit aplikaci nad enginem“ s příklady z Engine-9 a Engine-10. Píše se zároveň s kódem, ne po něm. Od Engine-3 sem patří typ hry (`DrawListSource`, `FrameInfo`, `Core::LogicSnapshot`): kontrakt je zatím jen v komentářích u deklarací a v `CLAUDE.md` | P1 | Dokumentace-1; spolu s Engine-3, Engine-5 | požadavek autora 2026-12-08 | otevřeno |
| Dokumentace-6 | Kontrakt backendu: co musí nový backend splnit (`DeviceBase`, targety, registrace, kreslení, present) – návod pro třetí backend | P2 | Dokumentace-1 | požadavek autora 2026-12-08 | otevřeno |

## Funkce – nové funkce

Přicházejí na řadu až po skupinách výše.

| ID | Úkol | Priorita | Závisí na | Zdroj | Stav |
|---|---|---|---|---|---|
| Funkce-1 | Per-vertex normály a shader `SmoothLambert` | P3 | Registr-1 | nález 3 | otevřeno |
| Funkce-2 | `ObjLoader`: `vt` a `vn` s deduplikací trojic | P3 | Registr-1, Test-4 | nález 8 | otevřeno |
| Funkce-3 | Zobrazení capture panelů se zachováním poměru stran (fit/letterbox) | P3 | – | CLAUDE.md | otevřeno |
| Funkce-4 | OpenGL 4.6 backend s hardwarovou rasterizací (akcelerace integrovanou Radeon; poběží i na stroji s Nvidií). Po etapách: kontext + clear + present, geometrie s plochým Lambertem, textury a instancování, capture panely; ověření proti DIB referenčními obrázky s tolerancí | P3 | Stabilita-3, Engine-5, Registr-4, Test-1, Dokumentace-6 | nález 6, Volba-3 | otevřeno |
| Funkce-5 | Direct3D backend (výhledově). Smysl má až po OpenGL: druhý hardwarový backend ukáže, co je v kontraktu zařízení obecné a co je šité na OpenGL | P3 | Funkce-4 | zájem autora 2026-12-08 | otevřeno |

## Streaming – rozlehlé scény, úrovně detailu a načítání za běhu

Výhledový cíl autora projektu (2026-12-08): rozlehlý svět, kde se okolí kamery kreslí v nejvyšší úrovni detailu a vzdálenější části ve více nižších úrovních; při pohybu backend na pozadí zahazuje úrovně, které už nepotřebuje, a načítá nové, bez znatelného škubání.

Skupiny výše k tomu připraví půdu, ale samy tam nedovedou: dnes se všechno registruje před startem render vlákna, residency v backendech jen roste, načítání je synchronní a celá scéna se každý tik publikuje jako jeden kopírovatelný stav. Položky níže jsou hrubý plán, ne hotový návrh; zpřesní se, až na ně přijde řada. Do té doby platí pravidlo „vytahovat, nenavrhovat dopředu“ – nic z této skupiny se nestaví předem.

**Co z toho plyne už pro dřívější položky** (nestojí to nic navíc, jen se nesmí zavřít dveře):

- `Registr-4` – společná mapa residency se navrhne i s odebráním položky, ne jen s přidáváním.
- `Registr-3` – renderable odkazuje na asset handlem; nepočítat s tím, že handle znamená právě jeden mesh v jedné kvalitě.
- `Registr-5` – fasáda načítání vrací handle hned; nesmí slibovat, že data jsou po návratu připravená.
- `Engine-3` – kapacita draw listu a obsah publikovaného stavu nesmějí růst s velikostí světa.
- `Engine-5` – hostitel počítá s tím, že vedle logiky a renderu přibudou pracovní vlákna.
- `Stabilita-1` – pravidla pro chyby musí pokrýt asset, který se za běhu nepodařilo načíst (chyba prostředí, ne programátora).

| ID | Úkol | Priorita | Závisí na | Zdroj | Stav |
|---|---|---|---|---|---|
| Streaming-1 | Měření snímku po částech (upload, stavba draw listu, backend) a brána na nejhorší snímek, ne jen na průměr a 1% Low. Bez toho nejde tvrdit „bez škubání“ | P3 | Engine-4 | cíl autora 2026-12-08 | otevřeno |
| Streaming-2 | Vznik a zánik assetů za běhu: požadavky z logiky jdou frontou na render vlákno; handle se vydá hned a nese stav (načítá se / připraven / selhal); nepřipravený asset se při kreslení přeskočí nebo nahradí nižší úrovní. Konec pravidla „registrace jen před startem“ | P3 | Engine-1, Registr-3, Registr-4, Stabilita-1, Stabilita-3 | odloženo 2026-12-08 | otevřeno |
| Streaming-3 | Residency s uvolňováním: backend umí geometrii a texturu zahodit a místo znovu použít. Dnes velká pole v DIB i CUDA jen rostou | P3 | Registr-4 | cíl autora 2026-12-08 | otevřeno |
| Streaming-4 | Nahrávání do backendu po částech s rozpočtem na snímek (čas nebo bajty), aby velký asset nezabral celý snímek | P3 | Streaming-1, Streaming-2 | cíl autora 2026-12-08 | otevřeno |
| Streaming-5 | Načítání na pozadí: čtení z disku a dekódování na pracovním vlákně, hotová data se předávají frontou. Logické ani render vlákno na disk nečeká | P3 | Streaming-2, Engine-5, Registr-5 | cíl autora 2026-12-08 | otevřeno |
| Streaming-6 | Předpřipravený formát assetů: binární soubor, který se jen přečte a nahraje (žádné parsování `.obj` za běhu), s úrovněmi detailu spočítanými předem samostatným nástrojem | P3 | Registr-1, Registr-5 | cíl autora 2026-12-08 | otevřeno |
| Streaming-7 | Úrovně detailu: asset jako řada úrovní, výběr podle velikosti na obrazovce s hysterezí proti přeskakování; u textur načítání nejjemnějších úrovní až na vyžádání | P3 | Registr-3, Streaming-6 | cíl autora 2026-12-08 | otevřeno |
| Streaming-8 | Terén po dlaždicích s úrovněmi detailu a bez spár mezi sousedními úrovněmi. Přirozený první uživatel streamingu – demo už terén má | P3 | Registr-1, Streaming-3 | cíl autora 2026-12-08 | otevřeno |
| Streaming-9 | Statický svět mimo publikovaný stav: svět rozdělený na buňky, logika publikuje jen to, co se hýbe. Ořez pohledem po buňkách a instancích dřív, než cokoli dojde do zařízení (dnes se zahazuje až po transformaci vrcholů) | P3 | Engine-3, Registr-3 | cíl autora 2026-12-08 | otevřeno |
| Streaming-10 | Řízení streamingu: podle polohy a směru pohybu určit, které buňky a úrovně načíst a které zahodit; poloměr zahazování větší než poloměr načítání; strop paměti | P3 | Streaming-2, Streaming-3, Streaming-5, Streaming-7, Streaming-9 | cíl autora 2026-12-08 | otevřeno |
| Streaming-11 | Přesnost ve velkém světě: souřadnice relativně ke kameře, rozsah hloubky při velkém dohledu | P3 | Funkce-4 | cíl autora 2026-12-08 | otevřeno |

Rozlehlý svět předpokládá hardwarový backend (`Funkce-4`); DIB je už na dnešní scéně vázaný výkonem procesoru.

## Odloženo

Věci, které se zvažovaly a zatím se dělat nemají. Vrátit se k nim má smysl, až nastane uvedená podmínka.

| Co | Proč ne teď | Kdy se vrátit |
|---|---|---|
| Engine jako statická knihovna | Engine je skoro celý v hlavičkách, knihovna by hranici nevynutila; totéž levněji dělá Build-3 | až bude podstatná část enginu v `.cpp` |
| Řazení příkazů draw listu v enginu | Bezpečné jen uvnitř úseků bez změny stavu a bez drátěných modelů; dnes nic nepřináší | až dávkování přestane stačit pořadí, v jakém hra instance vydává |
| Fronta životního cyklu assetů (vznik a zánik za běhu) | Nemá uživatele; vyžaduje bezpečné vydávání handlů mezi vlákny a alokaci s uvolňováním | má výhledového uživatele – vedeno jako Streaming-2 a Streaming-3 |
| Publikování póz místo herního stavu | Ztratila by se interpolace v prostoru parametrů a hierarchie auto → kola; stačí Engine-3 | pravděpodobně nikdy |

## Změny

| Datum | Co se změnilo | Proč |
|---|---|---|
| 2026-12-08 | Přidány Engine-9 (rotující krychle) a Engine-10 (prohlížeč modelu); Engine-6 přeformulován na převod příkladů na veřejné rozhraní; Engine-3 nově závisí na Engine-9; Build-1 zvýšen z P2 na P1 | Autor projektu chce další použití enginu co nejdřív. Krychle má existovat dřív, než se začne vytahovat rozhraní, a Build-1 ji odemyká |
| 2026-12-08 | Přidána Volba-3 (druh GPU backendu pro integrovanou Radeon); Funkce-4 zpřesněna a nově závisí na Volba-3 a Test-1 | Autor projektu chce backend akcelerovaný integrovanou GPU; ověření proti DIB potřebuje referenční obrázky |
| 2026-12-08 | Přidána skupina Dokumentace (6 položek) a Volba-4 (forma dokumentace API); Funkce-4 nově závisí na Dokumentace-6 | Autor projektu chce engine, jeho backendy a hlavně API kvalitně dokumentovat souběžně s kódem |
| 2026-12-08 | Volba-4 rozhodnuta: dokumentace jako ručně psané HTML v repu; skupina Dokumentace tomu přizpůsobena | Rozhodnutí autora projektu |
| 2026-12-08 | Chyba-5 a Build-6 hotovo; Chyba-1 opravena v kódu a čeká na ověření spuštěním; z Build-7 opraven `#include` | První várka malých oprav, které nepotřebují testy |
| 2026-12-08 | Volba-3 rozhodnuta: OpenGL 4.6 s hardwarovou rasterizací; přidána Funkce-5 (Direct3D, výhledově) | Rozhodnutí autora projektu; verze OpenGL 4.6 na notebooku ověřena sondou |
| 2026-12-08 | Chyba-1 hotovo (ověřeno spuštěním); přidána Stabilita-7 | Při ověřování se jednou objevil výpadek simulace neznámé příčiny |
| 2026-12-08 | Přidán Test-9 (vytvoření a zpětné načtení konfigurace, výběr obrazovky); Stabilita-7 zpřesněna po druhém běhu | Výchozí hodnoty configu se změnily (`monitor = smallest`, `scale = 1`) a tvorba souboru nemá test; výpadek simulace se nepodařilo zopakovat |
| 2026-12-08 | Stabilita-7: určena pravděpodobná příčina (přetahování okna blokuje vlákno simulace), priorita z P3 na P2, řešit spolu s Engine-5 | Autor projektu v okamžiku výpadku přetahoval okno mezi monitory; odpovídá to známému chování Windows |
| 2026-12-08 | Stabilita-7: zvoleno řešení – smyčka zpráv na vlastním vlákně, spolu s Engine-5 | Rozhodnutí autora projektu podle doporučení |
| 2026-12-08 | Přidán Build-10 (přechod na Visual Studio 2026) | Autor projektu se ptal, zda přejít; zatím ne, podmínkou je ověření CUDA |
| 2026-12-08 | Nezávislé review dnešních úprav: opraveny jeho nálezy (commit `bee0b4a`); Funkce-4 už na Volba-3 nezávisí, protože volba je rozhodnutá | Review nad necommitnutými změnami |
| 2026-12-08 | Test-2 a Chyba-4 hotovo | Testy datových struktur odhalily dvě chyby v `StableRegistry` (`reset()` ničil starý objekt před vytvořením nového; `add()` při výjimce ztratil volný slot); obě opraveny |
| 2026-12-08 | Přidán `GLibppTests/mutace.ps1` (úmyslné chyby proti testům) a pravidlo o průkaznosti testů v `CLAUDE.md` | Autor projektu chce mít kontrolu průkaznosti testů trvale v repu |
| 2026-12-08 | Druhé nezávislé review (testy datových struktur, registr, `mutace.ps1`): opraveny nálezy, přidána Chyba-14 | Review ukázalo, že silná záruka `reset()` neplatí pro CUDA target, který při selhání alokace nehází |
| 2026-12-08 | Přidána skupina Streaming (11 položek, vše P3) a poznámky k Registr-3, Registr-4, Registr-5, Engine-3, Engine-5 a Stabilita-1; fronta životního cyklu assetů přešla z oddílu *Odloženo* do Streaming-2 a Streaming-3 | Autor projektu chce výhledově rozlehlé scény s úrovněmi detailu a načítáním za běhu; dosavadní položky k tomu připraví půdu, ale samy nestačí |
| 2026-12-08 | Test-3 hotovo; přidána a rovnou opravena Chyba-15 (sloty historie bez stavu v interpolaci při startu). Tím je odblokovaný Engine-4 | Při psaní testů z kontraktu se ukázalo, že start nemá definované chování; oprava je součástí vytažené funkce |
| 2026-12-08 | Přidán Test-10 (celá cesta bez okna); Engine-4 dostal kritérium „snímek jako krok s časem na vstupu“ a nově závisí i na Test-1 a Test-6 | Po Test-3 zůstalo netestované napojení v `Renderer::runLoop`. Otestovat ho jde až po rozdělení smyčky, a to se má dít pod ochranou referenčních obrázků a testu dávkování |
| 2026-12-08 | Test-6 hotovo | Přehrání draw listu a dávkování je samostatná funkce testovaná proti falešnému zařízení |
| 2026-12-08 | Test-1 nově závisí na Chyba-8; Chyba-8 zvýšena z P2 na P1 | Referenční obrázky pořízené s nejednotným vinutím primitiv by tu chybu zafixovaly a po její opravě by se musely pořizovat znovu |
| 2026-12-08 | Chyba-8 hotovo; Test-1 je odblokovaný (Registr-5 na ní závisel také, dál čeká na Test-4). Přidána Chyba-16; do Test-1 doplněn řetěz orientace → normála → osvětlení | Sjednocena orientace trojúhelníků a opraven směr světla v Lambertově shaderu |
| 2026-12-09 | Test-1 hotovo. Tím jsou odblokované Engine-1, Engine-2, Engine-4, Registr-1, Test-7 a Test-8; Engine-3, Registr-4, Registr-6, Registr-7, Stabilita-3, Funkce-4 a Test-10 čekají už jen na své další závislosti. Přidán Test-11 (úmyslné chyby pro starší sady testů); Test-7 rozšířen o to, co Test-1 nepokryl. Nezávislé review: bez chyby v enginu, zpřesněny kontroly a tvrzení v komentářích | Celou cestu mesh → pixely hlídá test bez okna s referenčními obrázky |
| 2026-12-09 | Build-1 hotovo. Tím jsou odblokované Engine-9, Build-2, Build-3, Build-9 a Build-10 | Nastavení překladu je na jednom místě, nový projekt ho dostane sám |
| 2026-12-09 | Engine-9 hotovo; přidán Build-11 (seznam překládaných jednotek enginu); Engine-5, Engine-7, Build-3 a Build-9 doplněny o to, co krychle musela obejít | Krychle ukázala, co engine klientovi nenabízí: vykreslovací smyčku bez scény dema a hostitele. Tím je odblokovaný Engine-10 |
| 2026-12-09 | Engine-2 hotovo; přidána Chyba-17 (podezření na pád DIB při hloubkovém targetu navázaném jako framebuffer) | Zachycení snímku je příkaz draw listu, takže `Renderer` už neurčuje, které textury se plní. `Engine-3` tím nemá žádnou otevřenou závislost |
| 2026-12-09 | Engine-3 hotovo; Volba-1 doplněna (pro vykreslování je hra typ při překladu), Build-3 a Dokumentace-5 upraveny; přidán Engine-11 (kontrakt backendu jako koncept místo CRTP) | Engine už nezná scénu dema a druhý klient (krychle) běží na stejném `Renderer`u. Z oddělení zbývá hostitel |
| 2026-12-09 | Engine-4 a Test-10 hotovo. Tím je odblokovaný Streaming-1; Engine-5 čeká už jen na Volba-1 | Snímek je krok s časem na vstupu a jeho napojení (příjem stavu, historie, interpolace, kreslení) má test bez okna. Hostitel se tak dá stěhovat z `App` pod ochranou testů |
| 2026-12-09 | Volba-1 rozhodnuta (hra je typ při překladu). Engine-5 rozpracován po třech krocích, krok 1 hotov; přidán Test-12 (hostitel se skutečným oknem); Engine-6, Test-9 a Stabilita-5 upraveny podle toho, co krok 1 vyřešil | Rozhodnutí autora projektu: typ při překladu, práce po krocích, hostitel v `Engine/Host`. Krok 1 nemění vlákna, aby šlo poznat, co který krok rozbil |

## Jak backlog udržovat

- Po dokončení položky změň její stav na `hotovo`, doplň datum a commit a zkontroluj, co se tím odblokovalo.
- Nový nález zapiš jako novou položku do odpovídající skupiny, s prioritou, závislostmi a zdrojem.
- Když se změní priorita nebo závislost, uprav ji v tabulce a přidej řádek do oddílu *Změny* s důvodem.
- Datum a commit v úvodu aktualizuj při každé změně stavu.
