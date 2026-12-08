# Analýza: kvalita a architektura

> **Stav k commitu:** `b5b8f94` — *vyvoj - kostel jako dominanta demo sceny*, větev `main`
> **Datum analýzy:** 2026-12-08
> **Zadání:** posouvat projekt postupně ke kvalitnímu enginu; kvalita má přednost před novými funkcemi. Důraz na oddělení zodpovědností a na návrh registru geometrie (v backendech i při načítání). Neobvyklá řešení je lepší předělat teď, dokud je kód malý.
> **Předchozí analýza:** [2026-08-07-codebase.md](2026-08-07-codebase.md) — většina jejích chyb je opravená; otevřené body přebírá tento dokument.
> **Schéma současného stavu:** [../schema/aplikace.html](../schema/aplikace.html)

## Jak analýza vznikla a co je ověřeno

- **Čtení kódu:** celé `GLibpp/src` mimo `_old/`. Core, Platform, App, Renderer, DIB backend a registry četl hlavní průchod; matematiku s geometrií a assety a zvlášť CUDA se shadery a clippingem dva samostatné audity.
- **Nezávislé přezkoumání:** dvě další čtení, která původní závěry neznala jinak než jako tvrzení k vyvrácení. Jedno ověřovalo 18 dílčích tvrzení o chybách, druhé strukturální nálezy a doporučení. Výsledek je zapracovaný níže; kde se původní závěr změnil, je to uvedeno.
- **Build a testy:** Debug i Release x64 se staví, `GLibppTests` hlásí 206 kontrol bez selhání v obou konfiguracích. Release s `/W4` dává 27 varování (14× nepoužitý parametr, 8× zastínění členu, 3× zarovnání, po jednom nepoužitá proměnná a nepoužitá funkce).
- **Neověřeno během:** aplikace spuštěna nebyla, takže všechna tvrzení o chování vycházejí ze čtení kódu. CUDA část se na stroji, kde analýza vznikla, nepřekládá (chybí toolkit); nálezy k ní jsou jen ze čtení.
- **Graf závislostí** mezi moduly je spočítaný z direktiv `#include` skriptem `docs/schema/zavislosti.ps1` (40 závislostí mezi moduly, další 2 vedou z `main.cpp`).

## Závěr

Základ je dobrý a nic se nemusí zahazovat. Projekt nebrzdí chyby v algoritmech, ale stavba:

1. engine a demo nejsou oddělené ani jedním směrem: engine zná demo scénu a demo zároveň supluje běhové prostředí, které engine nemá,
2. registr geometrie míchá assety s obsahem scény a chybí v něm materiál,
3. jádro návrhu (interpolace, dávkování, celá cesta mesh → pixely) nemá testy,
4. zařízení žije na dvou vláknech a chyby nemají jednotnou cestu, což blokuje plánovaný OpenGL backend.

Všechno z toho je teď levné opravit. Pořadí je důležité: nejdřív testy stávajícího chování, potom refaktory.

## Co je v pořádku

- **Vláknový model.** `ZeroAllocTripleBuffer`, `AtomicMailbox` a `RunState` prošly znovu bez nálezu.
- **Rasterizér.** Hranové funkce na mřížce 1/256 pixelu, pravidlo top-left, analytické derivace pro RIP-mapy. Ručně přepočítané `inverse`, `inverseAffine`, `determinant`, `LookAt`, `Perspective` a operace kvaternionu jsou bez chyby.
- **Sdílený kód CPU/GPU.** Clipper a všech sedm shaderů přes `GLIB_HD`.
- **Rozdělení kanonická data / residency backendu.** Myšlenka je správná; problém je v tom, co se do ní dnes vešlo navíc.
- **Přetečení fixed-point na GPU** bylo prověřeno a vyvráceno: s ořezovými rovinami zůstávají hodnoty hluboko v rozsahu `int64`.

## Strukturální nálezy

### 1. Engine a aplikace nejsou oddělené

`Renderer.h:25` includuje `Scene.h` z `App/`. `buildDrawList` zná auto, kola, sloupy i kostel, `captureFrame` čte `scene.renderables.fbTexture` a kapacita draw listu se počítá ze `SceneRenderables`. Je to jediná hrana z enginu do aplikace, ale stojí na ní celý Renderer.

Uvnitř enginu jsou další závislosti proti směru:

| Hrana | Kde | Poznámka |
|---|---|---|
| Geometry ⇄ Assets | `MeshInstance.h` → `ResourceHandles.h`; `ResourceHandles.h` → `Mesh.h` | cyklus; include `Mesh.h` v `ResourceHandles.h` je navíc zbytečný |
| Geometry, Assets → Render | `MeshInstance.h`, `ResourceManager.h` → `Color.h` | kvůli jedinému typu |
| Backend/CUDA → Backend/DIB | 9 include řádků | sdílené shadery a `RipMapDIB.h` leží v adresáři jednoho backendu |
| Render, backendy → Platform | `DeviceBase` drží `WindowWin32&`; `Renderer.h` volá `DwmFlush` | okno potřebuje jen `present` |
| Platform ⇄ Core | `WindowWin32.h` → `TimeManager.h`; `TimeManager.h`, `Keymap.h` → `<windows.h>` | okno skládá text titulku s FPS |

Hlavičky nejsou soběstačné: `DeviceBase.h` a `DeviceTargetBase.h` používají typy, které neincludují, a fungují jen díky pořadí includů.

#### Širší problém: engine a demo nejsou oddělené ani jedním směrem

*Doplněno 2026-12-08 na návrh autora projektu. Vychází ze čtení kódu; nezávislé přezkoumání tuto část neposuzovalo.*

Hrana `Renderer.h` → `Scene.h` je jen nejviditelnější příznak. Dnešní scéna včetně ovládání a pohybu je s enginem provázaná oběma směry, takže engine nejde použít jinak než pro toto demo.

**Engine ví o demu:**

| Kde | Co tam z dema je |
|---|---|
| `Renderer::buildDrawList` | celá demo scéna: terén, panely, sloupy, kostel, auto, kola, osy |
| `Renderer::captureFrame` | které textury scény se plní obrazem a hloubkou |
| `Renderer::kDrawListCapacity` | kapacita odvozená ze `SceneRenderables` |
| `RenderSettings` | `panelShader`, `capturePanelShader` – nastavení konkrétních objektů dema |
| `Renderer` (konstruktor, `runLoop`) | typy `LogicState` a `BufferedLogicState` definované v `App/Scene.h` |
| `Camera::Demo` | výchozí kamera dema |
| `MeshFactory::CreateGridHeightmap` | rovný koridor pod vozovkou jako parametr generátoru |
| `WindowWin32` | titulek okna a skládání textu s FPS |

**Demo dělá práci enginu.** `App` není jen hra, ale zároveň běhové prostředí, které engine nemá:

| Co `App` dělá samo | Kde |
|---|---|
| vytváří okno a propojuje jeho události s rendererem (resize, zavření) | `App::initialize` |
| zakládá render vlákno a nastavuje priority obou vláken | `App::run` |
| řídí smyčku pevného kroku a přesné čekání (`TimeManager`) | `App::run` |
| plní zápisový buffer, přidává časovou značku a publikuje | `App::scenePublish` |
| drží oba `RunState` a pořadí ukončení | `App::run` |
| vlastní `ResourceManager` a hlídá, že registrace proběhne před startem vlákna | `App::setupDemoResources` |
| volí backend makrem | `App.h` |

Aplikace tak sahá přímo na zhruba dvanáct vnitřních součástí enginu. `Physics/BicycleModel` je naopak v enginu, i když ho používá jen `Car`; jako samostatný modul závislý jen na Math tam zůstat může.

**Cíl:** engine je obecný a má rozhraní, přes které jde postavit to, co dnes dělá demo. Hra dodá čtyři věci a o oknech, vláknech a triple bufferu neví nic:

```cpp
struct DemoGame {
    using State = Scene;                                    // trivially copyable; Lerp/Slerp přes ADL jako dnes
    void setup(Engine::Assets& assets, State& initial);     // dnešní setupDemoResources
    void update(State& s, const Engine::Input& in, float dt); // dnešní updateLogic + kamera
    void buildFrame(Engine::FrameBuilder& out, const State& s) const; // dnešní buildDrawList + capture
};

int main() { return Engine::run<DemoGame>(config); }
```

Ovládání a pohyb (mapování kláves, auto, sledovací kamera) do hry patří a zůstanou v ní. Do enginu se přesune hostitel: okno, vlákna, smyčka, publikování a interpolace, pořadí startu a ukončení.

**Zásady pro tuto práci** (odsouhlasené autorem projektu 2026-12-08; závazně jsou zapsané v `CLAUDE.md`, oddíl *Separating the engine from the demo*):

1. **Druhý klient.** Rozhraní navržené podle jediného dema se mu snadno přizpůsobí. Kontrolou obecnosti je druhý, triviální klient (rotující krychle nebo testovací scéna bez okna), ne úvaha. Bez něj oddělení není hotové.
2. **Vytahovat, nenavrhovat dopředu.** Rozhraní obsahuje jen to, co demo skutečně potřebuje.
3. **Nejdřív testy.** Testy stávajícího chování musí existovat dřív, než se hostitel začne přesouvat; jinak se nepozná, co se rozbilo.
4. **Vlákna zároveň.** Hostitel je místo, kde se rozhoduje, na kterém vlákně žije zařízení (nález 6). Řeší se společně s krokem 3.

### 2. Handle je odvozený od úložiště

`MeshHandle` je `StableRegistry<Mesh>::Handle`. `TargetHandle` tak závisí na typu backendu, a to je jediný důvod, proč jsou `DrawCommand`, `DrawList` a `DeviceContext` šablony na `Device`. Samostatný `Handle<Tag>` (kde `Tag` je dopředně deklarovaný typ) nic neztrácí a tyto tři typy přestanou být šablonami. `Renderer` šablonou zůstane.

### 3. Registr míchá assety a obsah scény

- **`MeshInstance` je uložená jako asset.** Leží v `ResourceManageru` se zapečenou transformací, barvou a příznakem wireframe. Po `freeze()` proto nejde vytvořit ani nová instance existujícího meshe, přestože k tomu backend nic nahrávat nemusí. V Release navíc assert zmizí a registrace z logického vlákna by byla neřízený souběh.
- **Materiál neexistuje.** Barva a wireframe jsou v instanci, shader a texturu průchodu nastavuje ručně `buildDrawList`.
- **Mesh se při registraci nevaliduje.** Platnost indexů se kontroluje v backendu u každého trojúhelníku v každém snímku (`DeviceDIB.h:393`, stejně CUDA).
- **Formát vrcholu jsou pojmenované skaláry** (`u0, v0, invW0…`). Per-vertex normály by znamenaly zásah zhruba do 25 míst ve 12 souborech.

Se stavem scény cestuje přes triple buffer i 464 handlů statické scenérie (asi 3,7 kB ze 4 kB). To je vědomý, zdokumentovaný kompromis; skutečná cena je, že kapacita draw listu v enginu závisí na velikosti demo scény.

### 4. Residency v backendech

- `MeshRangeDIB` a `MeshRangeCUDA` jsou totožné; validace indexu a generace je ručně napsaná čtyřikrát (meshe a textury, DIB a CUDA).
- Zkopírované jsou i `drawAxisImpl` a `clipSegmentWithPlane`, vertex stage, sestavení trojúhelníku, plochá normála (třikrát) a převod hloubky na šeď.
- Pole jen přirůstají, odregistrace neexistuje. To je problém alokace v polích, ne mapy.
- Statická textura se vzorkuje z kopie v RIP-mapě, takže kreslení do ní by nebylo vidět.

### 5. `DeviceDIB` a testovatelnost

`DeviceDIB.h` (869 řádků) spojuje správu targetů, residency meshů a textur, vertex pipeline s ořezáváním, kreslení os, SIMD clear, detekci CPU, present a capture. `DeviceTargetDIB` jsou tři různé věci v jedné třídě rozlišené příznaky.

**Oprava původního závěru:** tvrzení, že `rasterizeMesh` kvůli oknu testovat nejde, bylo přehnané. Okno se jen uloží a použije ho až `present`; `WindowWin32` má triviální konstruktor. Test celé cesty mesh → pixely lze napsat už dnes přes veřejné rozhraní `DeviceBase`. Skutečně netestovatelný je `Renderer`.

### 6. Zařízení žije na dvou vláknech

Zařízení a targety vytvoří konstruktor Rendereru na hlavním vlákně, při resize se znovu vytvářejí na render vlákně a ruší se na hlavním. U DIB a CUDA to projde (kontext CUDA je na proces). Kontext OpenGL je vázaný na vlákno, takže plánovaný backend se do tohoto tvaru nevejde. Dnešní příznaky: `WM_CLOSE` ničí okno hned, zatímco render vlákno do něj ještě kreslí, a destruktor okna pak ničí už neplatný handle.

### 7. Chyby a hlášení nemají jednotnou cestu

- Funkce označené `noexcept` volají konstruktory, které házejí → `std::terminate`.
- Výjimka na render vlákně nemá kde skončit (vlákno nemá `try/catch`).
- Asserty v Release mizí (`StableRegistry::get`, `freeze`).
- Plný `DrawList` v Release příkazy tiše zahodí.
- CUDA má vlastní mechanismus (příznak `deviceBroken` + `printf`), ostatní kód `std::cout`, i z render vlákna.
- Assets vrací při chybě čtyřmi způsoby: výjimka, assert, prázdný objekt, a sentinel `INVALID`, který žádná registrace nikdy nevrátí.

### 8. Načítání

Modely jdou přes `ModelImporter`, textury přes statickou platformní funkci volanou z `App`. Hledání cesty s `../` je v `App.h` čtyřikrát a jednou v `AppConfig.h`. `flipFaces()` se volá u každého importu i u vlastní icosféry, protože směr vinutí není nikde definovaný. `MeshAccess::Create` neumí předat UV, `ObjLoader` zahazuje `vt` i `vn`. Chybí cache cesta → handle.

### 9. Menší věci

- Seznam 19 include adresářů je na třech místech; z `#include` není vidět, do které vrstvy sahá.
- Backend se volí úpravou makra v `App.h`.
- `Renderer::runLoop` drží v jedné smyčce nahrání assetů, resize, historii, výběr dvojice stavů, diagnostiku, titulek i vsync.
- Dávkování závisí na pořadí, v jakém demo instance vytvořilo. Je to zdokumentované a dnes to stačí.
- `CLAUDE.md` uvádí řádkovou konvenci matic; kód je sloupcový (`mvp * vertex`, `projection * view`, posun ve čtvrtém sloupci).

## Chyby

| # | Kde | Co | Stav po přezkoumání |
|---|---|---|---|
| 1 | `WindowWin32.cpp:277` | Raw input s `RIDEV_INPUTSINK` a žádný filtr podle fokusu: klávesy přicházejí i do okna na pozadí, takže ESC jinde aplikaci ukončí a šipky řídí auto. | potvrzeno |
| 2 | `DeviceDIB.h:163,168`, `DeviceBase.h:69,74`, `DeviceCUDA.h:167` | `noexcept` kolem konstruktoru, který hází. Nulová klientská plocha při startu znamená `std::terminate` místo `catch` v `main`. | potvrzeno; u CUDA hází jen nulový rozměr, selhání alokace nastaví `broken` |
| 3 | `DeviceTargetDIB.h:174` | Neinicializovaný `buf` při selhání `FormatMessageA`; `GetLastError` se navíc volá až po `ReleaseDC`. | potvrzeno |
| 4 | `Car.h:115`, `BicycleModel.h:40` | Při nulovém rejdu je `getIcr()` nekonečno a matice ICR paprsku je celá NaN. Odesílá se každý snímek. | potvrzeno; neškodné, protože outcode NaN vyřadí dřív, než dojde na přetypování |
| 5 | `ClipTriangle.h:214` | `clipTriangle` NaN nepřežije a nehlídá mez pole při přidávání. | potvrzeno; dosažitelné jen z NaN přímo v datech meshe, ne z NaN matice |
| 6 | `BicycleModel.h:109` | Mrtvá zóna 0,01: nad 300 Hz logiky se auto nerozjede vpřed, nad 200 Hz vzad. Config dovolí 1000 Hz. | potvrzeno |
| 7 | `MeshFactory.cpp` | Krychle a icosan mají vinutí opačné než válec a koule. Stěny krychlí otočené ke kameře dostanou jen ambient. | potvrzeno výpočtem; osvětlení je obrácené, ne úplně chybějící |
| 8 | `RasterizerCUDA.cu:55` | `-0.0f` jde v atomickém minimu celočíselnou cestou jako nejmenší hodnota. | potvrzeno; vyžaduje hloubku přesně −0 |
| 9 | `RasterizerCUDA.cu` | Návratové hodnoty spuštění kernelů se nekontrolují, přestože to komentář v `DeviceCUDA.h:13` slibuje. | upřesněno: asynchronní chyby zachytí synchronizace v `present`, nezachycené zůstávají jen okamžité chyby spuštění |
| 10 | `DeviceCUDA.h:281` | Růst scratch bufferu uvolní paměť, na kterou mohou čekat kernely ve frontě. | **přehnané**: v dodávané scéně nenastane (terén je první a největší); komentář u toho je špatně, plete floaty s vrcholy |
| 11 | `StableRegistry.h:96` | `reset()` nejdřív ničí, pak tvoří. | **příčinná souvislost vyvrácena**: není to důvod „resize zničí handle“. Ani jedna z těch cest dnes není dosažitelná; ožije, až se odstraní `noexcept` |
| 12 | `Car.h:172` | `Slerp(Car)` vychází ze staršího stavu, takže rejd pro ICR paprsek se neinterpoluje. | malý vizuální dopad |
| 13 | `ObjLoader.cpp:42,55,120` | Řádek s BOM se tiše zahodí; `from_chars` nekontroluje zbytek tokenu (`1.0abc`). | nízké riziko |
| 14 | `DeviceDIB.h:9` | `#include "Win32Dc.h"`, soubor je `Win32DC.h`. Git navíc sleduje `src/math/` malými písmeny, disk a projekty mají `Math`. | potvrzeno |

Z předchozí analýzy zůstávají otevřené body 11 (zde č. 2), 12 (zde č. 3), 14 (nekontrolované návratové hodnoty Win32, `KEYMAP[vk]` bez meze) a 15 (Release bez ochrany).

## Mrtvý kód

- **`Mtx4.cpp`:** asi 460 z 660 řádků nemá produkčního volajícího. Jen z testů: `inverse`, `inverseAffine`, `Orthographic`, `Slerp`. Jen z vypnutých bloků v `App.h`: `toStringDetail`, `determinant`, `operator<<`. Bez volajícího: `operator+ − *= += −=`, `transpose`, `setIdentity`, `rotateZ`, `multiply/add/subtract`, `toString`, konstruktor z ukazatele, souborová `multiply`.
- **Ostatní Math:** `Vec4::Slerp`, `Vec4::toString`, osm metod `Quaternion`, `reciprocal*` (s `cout` v hlavičce), `Math::abs`, `rad2deg`.
- **Geometry a Assets:** `CreateTriangle`; jen z testů `CreateGrid`, `CreateSphere`, `CreateGridWave`, `UpdateGridWave`; `Camera::rotate/move`; `meshGet`, `meshGetDynamic`, `meshIsValid`, `meshRemove`, `registerLoader`.
- **Render a Platform:** aliasy z `DeviceTraits`, celý `Win32DC.h`.
- **Duplikace:** násobení 4×4 třikrát, triangulace mřížky třikrát, hodnotový šum dvakrát, π ve čtyřech zápisech.

## Mezery v testech

- **Bez jediného testu:** `ZeroAllocTripleBuffer`, `ZeroAllocStateHistory`, `AtomicMailbox`, `StableRegistry`, výběr dvojice stavů a alfy, `DrawList`, dávkování v `submitMeshRun`, `DeviceDIB::rasterizeMesh`, `ObjLoader` (není v testovacím projektu), `BicycleModel` a `Car`, `Camera`.
- **Levné doplňky:** vinutí každého uzavřeného primitiva směrem ven (odhalí chybu č. 7), `M·M⁻¹ ≈ I`, `clipTriangle` s NaN, ořez sousedních trojúhelníků přes near rovinu následovaný skutečnou rasterizací, `ShaderTexturedLit` a `ShaderTexturedBilinear`.
- **GPU:** pokrytí a pořadí hloubky nemají žádný test. Pomohlo by udělat sestavení trojúhelníku a pořadí atomického minima sdíleným kódem.

## Doporučené pořadí

Pořadí je po nezávislém přezkoumání; proti prvnímu návrhu se posunuly testy před refaktory a několik bodů se odložilo. Jednotlivé úkoly s prioritou, závislostmi a stavem vede [backlog](../backlog.md); tento oddíl zůstává jako zdůvodnění pořadí.

1. **Hygiena buildu.** Jeden seznam include cest (`Directory.Build.props`), `/W4`, kontrolní překlad každé hlavičky enginu samostatně a bez `src/App` v cestách, CI pro DIB build a testy (CUDA část CI nepřeloží, ta se ověří jen na stroji s Nvidií). Opravy chyb z tabulky, smazání mrtvého kódu, oprava `CLAUDE.md`.
2. **Testy stávajícího chování.** Referenční obrázky z `DeviceDIB` bez okna; triple buffer, historie a výběr alfy; dávkování proti falešnému zařízení.
3. **Vlákna a chyby.** Zařízení celé na render vlákně, pořadí při zavírání okna, úklid `noexcept`, jedno místo pro hlášení.
4. **Oddělení enginu od dema.** `Handle<Tag>`; draw list staví hra nad interpolovaným stavem; capture jako příkazy draw listu; časování a interpolace ven z `Renderer`; hostitel (okno, vlákna, smyčka, publikování) z `App` do enginu; demo-specifické kusy z enginu do dema. Hotovo je, když demo používá jen veřejné rozhraní enginu a existuje druhý, triviální klient. Hostitel řeší i to, na kterém vlákně žije zařízení, takže se s krokem 3 překrývá.
5. **Registr.** `MeshData` s proudy atributů navrženými i pro normály a s validací při registraci; materiál = shader, textura a příznaky, odstín zůstává u instance; renderable mimo úložiště assetů; společný `HandleMap`; fasáda načítání a definovaná konvence vinutí.
6. **Funkce a OpenGL.** Per-vertex normály, `vt` v loaderu, pak nový backend.

### Co se proti prvnímu návrhu nedoporučuje

- **Statická knihovna enginu.** Engine je skoro celý v hlavičkách, které se překládají v jednotce a s cestami toho, kdo je includuje; knihovna by hranici nevynutila. Stejný účinek má levněji kontrolní překlad hlaviček z bodu 1.
- **Barva v materiálu jako součást klíče dávky.** Každý objekt scenérie má vlastní odstín, takže by se neslučovalo nic. To už jednou bylo změřeno.
- **Publikování póz místo herního stavu.** Ztratila by se interpolace v prostoru parametrů (odvalení kol a natočení kamery přes hranici úhlu) a hierarchie auto → kola. Stačí, aby draw list stavěla aplikace.
- **Řazení příkazů v enginu.** Je bezpečné jen uvnitř úseků bez změny stavu, bez drátěných modelů a s navázanou hloubkou, a dnes nic nepřináší. Odložit.
- **Fronta životního cyklu assetů.** Nemá zatím uživatele a vyžadovala by bezpečné vydávání handlů mezi vlákny a alokaci s uvolňováním. Návrh ji nemá znemožnit, ale stavět ji teď nemá smysl.

## Otevřené rozhodnutí

1. **Tvar rozhraní enginu (krok 4).** Návrh výše počítá s hrou jako typem dosazeným při překladu (stejný styl jako CRTP u backendů). Alternativou je rozhraní s virtuálními funkcemi; volání je jen několik za snímek, takže výkon nerozhoduje, jde o styl a o to, jestli má jít hru vyměnit za běhu.
2. **Model scény (krok 5).** Rozdělení asset / materiál / renderable si autor projektu dříve nechal na rozmyšlenou. Kroky 1 až 4 na něm nezávisí.
