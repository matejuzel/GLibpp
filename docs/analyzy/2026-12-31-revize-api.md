# Revize API enginu z pohledu klienta

Nezávislá revize z 2026-12-31 (agent `glib-reviewer`, jen čtení kódu, commit `9493dba`), uložená v původním znění.
Úkoly z ní jsou v [backlogu](../backlog.md): Engine-34 až Engine-43, Funkce-91 až Funkce-93 a dříve zapsané Funkce-38, 79, 80, 81, 83, 84, 88.

## Revize veřejného API enginu GLibpp z pohledu klienta

Kód jsem jen četl. Nic jsem nespouštěl, nepřekládal ani neměnil, podle zadání. Každé tvrzení níže jsem ověřil v kódu na uvedeném místě. Konzoli a její příkazy jsem vynechal.

---

## A) Co je dobré a nesmí se rozbít

- **Hra je jeden typ a jedno volání.** Stačí `Host::runWithBackend(game, settings, backend)` a o vlákna, pevný krok, interpolaci ani pořadí ukončení se klient nestará. Šablona má 180 řádků i s komentáři.
- **Koncepty hlídají vlákna už při překladu.** `update` je `const`, stav se předává jako `State&`, `DrawList` nejde kopírovat. Chyby souběhu, které by jinde vyšly najevo až za běhu, se tu nepřeloží (`GameLogic.h:185-204`).
- **Assety jsou data, ne objekty.** `MeshInstance` je obyčejná hodnota, `Material` je registrovaný popis a `StaticSet` se zapeče jednou. Klient nikde neřeší, jaký backend běží.
- **Přechody mezi vlákny jsou průhledné.** `Simulation` + `publishState` (Kulicky), rostoucí stav se `SlerpInto` (Fontana, Svet) a streaming přes `step.textures.load(slot, path)`, který jde opakovat bez ceny, takže hra prostě každý krok řekne, co chce.
- **Chyby mají jasné třídy.** Chyba programátora, chyba prostředí a výjimka hry se ošetřují každá jedním způsobem a klient ví, co čekat.
- **Klient nemusí obcházet engine.** Seznamy „CO KLIENT MUSEL OBEJÍT“ jsou až na Svet prázdné.

---

## B) Problémy a nedůslednosti, seřazené podle přínosu

**B1. Každý snímek začíná stejnými pěti řádky. Když jeden chybí, obraz je potichu černý.** Náročnost: malá. V backlogu: nová.
- Kde: `DrawCommand.h:251-256`. Seznam začíná bez targetu a s viewportem 800 × 600, ne s velikostí okna. Bez `setFramebuffer` se kreslení potichu přeskočí (`DrawCommand.h:381-383`).
- Totéž opakuje všech sedm klientů, například `Krychle/src/main.cpp:197-201`, `Svet/src/main.cpp:1272-1275`, `Tatry/src/main.cpp:960-963`, `Sablona/src/main.cpp:121-126`.
- `Camera` projekci jen nese a matici si musí složit každý sám (`Camera.h:33-35`).
- Návrh: ať `FramePipeline` začíná seznam rovnou ve stavu podle `FrameInfo` (okno, hloubka, viewport). Kamera ať umí vrátit projekci:
  ```cpp
  out.setCamera(camera, frame.viewport);   // = setView + setProjection(camera.projection(aspect))
  out.clear(sky);
  ```
  Kreslení do textury nastavuje targety výslovně i dnes, tam se nic nezmění.

**B2. Odstín instance textury neobarví a `TexturedLit` zahodí alfu.** Náročnost: střední (shader je ve třech jazycích a ve čtyřech backendech). V backlogu: nová, zatím jen na seznamu obcházení ve Světě.
- Texturované shadery berou `tri.color` jen tehdy, když textura chybí (`ShaderTextured.h:28`, `ShaderTexturedLit.h:49`, `Mesh.frag:465-485`).
- `TexturedLit` vrací alfu 255 (`ShaderTexturedLit.h:84` „terén je nepruhledný“, `Mesh.frag:485`). Materiál s `blend = true` a `TexturedLit` se proto potichu kreslí nepruhledně.
- Komentář u `Material::blend` (`Material.h:52-53`) přitom slibuje mísení podle alfy textury. `MeshInstance::color` (`MeshInstance.h:32`) neříká, že u textury nic nedělá.
- Důsledek: texturovaný objekt nejde zprůhlednit, bliknout při zásahu ani obarvit. Svět proto má hotovou síť mraků pro každý stupeň oblačnosti (`Svet/src/main.cpp:161-163`).
- Návrh: odstín násobit i u textur, alfu včetně. Pozor, výchozí `color` je `Grayscale(0.3)`, takže výchozí hodnotu je třeba změnit na bílou, jinak všechno texturované ztmavne. Komentář u `blend` opravit hned.

**B3. Hra se nedozví, co běžící backend umí.** Náročnost: malá. V backlogu: nová. Je to i odpověď na vlastníkovu otázku, jestli metoda backendu, který něco neumí, na zařízení „nic nezavolá“.
- Ano: stíny, bodová světla, normálové mapy, zkreslení a na CUDA 2D i konzole se potichu nekreslí (komentáře `DrawCommand.h:299-302`, `328`, `564`).
- Schopnosti znají jen backendy (`kDraws*` je jen v `Render/Backend/**`). S výměnou backendu za běhu (`Engine-33`) se mohou měnit uprostřed hry.
- Návrh: přidat do `FrameInfo` strukturu `features` s položkami `shadows`, `pointLights`, `overlay`, `normalMaps`, `msaa`. Do `LogicStep` stačí název backendu, aby hra mohla napsat „stíny tu nejsou“:
  ```cpp
  if (!frame.features.overlay) { /* HUD do titulku nebo jinou cestou */ }
  ```

**B4. Kapacitu draw listu musí hra spočítat ručně a chyba v součtu znamená assert.** Náročnost: malá. Vazba na `Engine-1` (varianta B, růst seznamu tam zůstal otevřený).
- Svět sčítá konstanty z pěti modulů (`Svet/src/main.cpp:400-410`). Šablona píše „dnes 7“ ručně (`Sablona/src/main.cpp:79-84`).
- Každý nový `drawMesh` v modulu je past, kterou Debug pozná až za běhu.
- Návrh: ať je `drawListCapacity` nepovinná. Výchozí hodnota by přišla z `RenderSettings::drawCommands`, například 4096 (příkaz má asi 100 B, to je kolem 400 kB). Engine by jednou za běh zalogoval nejvyšší dosažený počet, aby šlo vidět, kolik rezervy zbývá. Metoda zůstane pro hry s obrovským stavem.

**B5. Volná kamera je zkopírovaná ve dvou klientech a `Camera` má jinou konvenci úhlů.** Náročnost: malá až střední. V backlogu: nová.
- `lookAround`, `wantedDirection`, `move`, `forwardOf` a `rightOf` jsou téměř shodné v `Tatry/src/main.cpp:229-240, 881-955` a `Svet/src/main.cpp:308-317, 886-930`. Liší se jen sklonem, který Svět předává zvlášť.
- Klienti mají yaw 0 = pohled do −Z. `Camera` počítá yaw od +X (`Camera.h:51-53`), takže úhly kamery nikdo nepoužívá a každý si skládá cíl sám.
- Demo má třetí variantu (`Auto/src/OrbitLook.h`).
- Návrh: vytáhnout `Geometry::FreeLook` bez vazby na klávesy:
  ```cpp
  look.turn(mouse.motionX(), mouse.motionY());
  look.move(direction, speed, dt);
  const Geometry::Camera camera = look.camera(fov, nearZ, farZ);
  ```
  Kamera k tomu dostane konstruktor z yaw a pitch se stejnou konvencí jako klienti. Mapování WASD si nechá hra.

**B6. Funkce `main()` je u všech sedmi klientů stejná a přepínače hostitele jsou nedůsledné.** Náročnost: malá. Souvisí s hotovou `Chyba-32`, jinak nová.
- Stejná smyčka přes argumenty, stejné hlášení „neznámý přepínač“ a stejný `try/catch` s `reportFatalError`.
- Krychle, Tatry, Svět a demo zbytečně vkládají `<windows.h>` (`Krychle/src/main.cpp:50`, `Tatry/src/main.cpp:91`, `Svet/src/main.cpp:170`, `Auto/src/main.cpp:4`).
- Diagnostické přepínače (`--stats`, `--telemetrie`, `--bez-vsync`, `--pohledy`) mají Tatry i Svět každý po svém (`Tatry/src/main.cpp:1059-1080`, `Svet/src/main.cpp` u `--bez-vsync`).
- Backend se předává zvláštním parametrem (`HostBackends.h:258`), prezentér je přitom uvnitř `Settings` (`HostSettings.h:98`).
- Návrh: přesunout `backend` do `Settings` a rozšířit `applyHostOption(name, next, settings)` o diagnostické přepínače. Volitelně přidat obal:
  ```cpp
  return Host::runMain("Svet", [&](Host::Arguments& args) { ...; Host::runWithBackend(game, settings); });
  ```

**B7. Logika nezná aktuální velikost okna.** Náročnost: malá. V backlogu: nová.
- `SetupContext` má jen velikost při startu (`GameLogic.h:23-25`). `InputState` velikost nemá a `Mouse` dává pixely klienta.
- Po změně velikosti proto v `update` nejde převést klik na paprsek do světa ani zasáhnout tlačítko 2D nabídky. Svět kurzor obchází tím, že míří středem obrazu (`WorldCursor.h:128`).
- Návrh: přidat do `Input::Mouse` (nebo do `InputState`) `viewportWidth()` a `viewportHeight()`. Okno je zapíše atomicky, stejně jako polohu.

**B8. Koncept vynucuje jméno `Slerp` i tam, kde nic sférického není.** Náročnost: malá. V backlogu: nová.
- `DrawListSource.h:40-42, 95` vyžaduje `Slerp(a, b, t)`. Pravidlo projektu přitom říká „`Slerp` jen tam, kde se skutečně interpoluje sféricky“ (`zdrojove-soubory.md`).
- Šablona proto učí psát `Slerp`, který jen vrací `b` (`Sablona/src/main.cpp:64`).
- Návrh: koncept ať přijme i `Lerp`. Nejdřív obojí, potom jen `Lerp` a `SlerpInto` přejmenovat na `LerpInto`.

**B9. Rozsahy viditelnosti a dosah materiálu platí jen pro zapečenou sadu.** Náročnost: malá až střední. V backlogu: nová (je jen na seznamu obcházení ve Světě), vazba na `Streaming-7`.
- `MeshInstance::visibleFrom` a `visibleTo` (`MeshInstance.h:38-45`) i `Material::maxDistance` (`Material.h:163-166`) `drawMesh` potichu ignoruje.
- Svět si proto úrovně detailu u vložených objektů vybírá sám (`Svet/src/main.cpp:164-165`).
- Návrh: vyhodnocovat je i při přehrávání `DrawMesh`. Poloha kamery je známá z pohledu a cena je jedna vzdálenost na kreslení, jen když je rozsah nastavený.

**B10. Hostitel přepisuje pole, která klient vidí v `RenderSettings`.** Náročnost: malá. V backlogu: nová.
- `backendAutomatic` a `appName` (`Renderer.h:172-175, 196-199`) jsou veřejná a hostitel je přepíše. Klient je vidí a nemá na ně sahat.
- Návrh: přesunout je do vnitřní struktury, kterou hostitel předává smyčce.

**B11. Nefunkční kombinace v materiálu projdou bez varování a seznam shaderů je seznam kombinací.** Náročnost: varování malá, rozdělení shaderů velká. V backlogu: `Funkce-23` je příznakem, rozdělení je nové.
- `materialRegister` kontroluje jen čísla a handly (`ResourceManager.h:154-169`). Projde `blend` s `TexturedLit` (nepruhledné, viz B2), `distortion` bez normálové mapy (povrch se podle `Material.h:139-140` vůbec nenakreslí) i `normalMap` se shaderem bez světla.
- Návrh: při registraci jednou zalogovat varování „tato vlastnost se neuplatní, protože…“.
- Delší výhled: `FragmentShaderId` násobí filtr × osvětlení × barvu vrcholu (`FragmentShaderId.h:19-31`). Hladce osvětlený texturovaný terén (`Funkce-23`) proto znamená další položku výčtu. Lepší by byly samostatné `lighting` (žádné, ploché, hladké), `filter` a příznak `vertexColors`.

**B12 (drobnost). Položka `Engine-13` (text hry v titulku) je nejspíš zastaralá.** Od `Funkce-76` umí hra HUD přes `drawText`. Navrhuji ji zavřít nebo přeformulovat na „HUD i na CUDA“, tedy `Funkce-78`.

---

## C) Chybějící schopnosti, seřazené podle poměru přínosu a náročnosti

1. **Stíny pohyblivých objektů.** Dnes vrhá stín jen jedna zapečená sada v `castShadows`, takže auto, kuličky, kostky ani vložené objekty stín nemají. Hned by je použilo demo, Kulicky, Fontana a Svět. Stojí na existujícím průchodu stínů: stačí seznam vrhačů za snímek, třeba příznak u `drawMesh` nebo druhý příkaz. Backlog: `Funkce-88` (zatím jen pro vložené objekty, chce rozšířit na všechny `drawMesh`).
2. **Paprsek z obrazovky a ladicí kreslení** (čáry, kvádr, koule, kapsle). Hodí se pro výběr objektu myší, ladění kolizí a kurzor. Použil by je Svět (kurzor, kolize), demo (paprsek ICR dnes kreslí vlastní sítí) a Krychle. Fyzika má `sweepSphere` s poloměrem 0 už dnes. Nejdřív je potřeba B7. Backlog: nová.
3. **Zvuk** (XAudio2, poloha zdroje v prostoru). Demo (motor), Svět (oheň, déšť, blesky), Kulicky (nárazy). Vyžaduje vlákno pro zvuk a frontu SPSC z logiky, stejný vzor jako streaming. Backlog: `Funkce-79` (P1).
4. **Gamepad (XInput).** Tatry, Svět i demo, kde volant má jen málokdo. Vzor `ControllerState` a `RacingWheel` už je hotový a XInput je jednoduchý. Backlog: `Funkce-81`.
5. **Assety za běhu.** Svět: `add object` libovolného modelu a výměna světa bez restartu. Místo pro frontu je ve smyčce vykreslování už připravené. Backlog: `Funkce-80` (P1), `Streaming-2`, `Streaming-3`.
6. **Obloha v enginu** (gradient nebo kopule, disk slunce, mraky). Svět ji skládá z průhledných vrstev (`Weather::Sky`), Tatry jen barvou `clear`, demo nijak. Je to i podklad pro odrazy okolí (`Funkce-86`). Lépe po B2. Backlog: nová.
7. **Částice v enginu.** Svět (`Particles.h`, kouř, prach, vodopád) a demo (prach za koly). Stojí na vertex shaderech a mekkém okraji, obojí už je. Backlog: `Funkce-83`.
8. **glTF 2.0 a po něm animace.** Skutečné modely s materiály (auto v demu, objekty ve Světě) a pak dveře a postavy. Backlog: `Funkce-84`, `Funkce-38`.

---

## D) Doporučené pořadí prvních pěti kroků

1. **B1: výchozí začátek snímku a `camera.projection(aspect)`.** Malá změna, která zjednoduší všech sedm klientů a odstraní past s tiše černým obrazem.
2. **B3 a varování z B11: schopnosti backendu ve `FrameInfo`.** Levné a přímo odpovídá na otázku, co se stane, když backend něco neumí: hra se to dozví a log řekne proč.
3. **B2: odstín a alfa i u textur.** Otevře mizení objektů, bliknutí při zásahu a týmové barvy a zjednoduší oblohu ve Světě. Je to oprava smlouvy, ne nová funkce.
4. **B7 a C2: velikost okna v logice, paprsek z obrazovky a ladicí kreslení.** S tím jde psát hra, ve které se na něco kliká, a ladit kolize.
5. **C3: zvuk (`Funkce-79`).** Zatím největší skok v zážitku. Vlastník ho má jako P1 hned po konzoli, která je hotová.

---

Relevantní soubory: `GLibpp\src\Engine\Render\DrawCommand.h`, `GLibpp\src\Engine\Render\DrawListSource.h`, `GLibpp\src\Engine\Render\Renderer.h`, `GLibpp\src\Engine\Assets\Material.h`, `GLibpp\src\Engine\Assets\MeshInstance.h`, `GLibpp\src\Engine\Assets\ResourceManager.h`, `GLibpp\src\Engine\Geometry\Camera.h`, `GLibpp\src\Engine\Host\GameLogic.h`, `GLibpp\src\Engine\Host\HostSettings.h`, `GLibpp\src\Engine\Host\HostBackends.h`, `GLibpp\src\Engine\Render\Backend\Common\Shaders\ShaderTexturedLit.h`, `GLibpp\src\Engine\Render\Backend\OpenGL\Shaders\Mesh.frag`, `Examples\Svet\src\main.cpp`, `Examples\Tatry\src\main.cpp`, `Examples\Sablona\src\main.cpp`.
