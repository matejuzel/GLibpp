# Svět z hry Risen pro `Svet.exe`

Skripty čtou archivy vlastní kopie hry Risen (2009) a připraví z nich složku se scénou pro `Examples/Svet`.
**Výstupy jsou data hry: jen pro soukromé zkoušení rendereru, nikdy do gitu ani jinam.** Patří do
`data/risen/`, kterou git ignoruje. Archivy hry se jen čtou.

Potřebuje Python 3 s `numpy` a `Pillow` (na stolním počítači `data/gothic/_venv/Scripts/python.exe`).

## Postup (z kořene repozitáře, dohromady asi 4 minuty; krok 5 pár sekund)

```sh
P=data/gothic/_venv/Scripts/python.exe; HRA=E:/SteamLibrary/steamapps/common/Risen/data; T=Examples/Svet/tools; O=data/risen

# 1. terén, stavby, voda, tráva a textury -> OBJ + MTL + PNG
$P -B $T/risen/export_risen.py $HRA $O/risen_obj
# 2. OBJ -> kusy .glmesh a scena.json; --start = kde kamera začne: x y z natočení ve stupních (jde změnit i v souboru)
$P -B $T/priprav_svet.py $O/risen_teren $O/risen_obj/svet.obj --meritko 0.01 --z-ven --start 240 80 -60 -132
# 3. stromy, objekty, dveře, truhly, ohně a jejich světla, normálové mapy a lesk -> nová scéna, která na kusy z kroku 2 jen ukazuje
$P -B $T/risen/export_objekty.py $HRA $O/risen_teren $O/risen_svet --textury $O/risen_obj/textures
# 4. počasí, denní doba, obloha a zóny s vlastní mlhou -> pocasi.json a obrázky mraků a měsíce
$P -B $T/risen/risenpocasi.py $HRA $O/risen_svet
# 5. vítr ve stromech, keřích a trávě -> nová scéna (asi 430 MB), ostatní kusy čte z předchozích složek
$P -B $T/risen/risenvitr.py $HRA $O/risen_svet $O/risen_svet_vitr
# 6. místní mlha, prach, tříšť, kouř, listí -> castice.json a obrázky castice_*.png do hotové scény
$P -B $T/risen/risencastice.py $HRA $O/risen_svet_vitr
# 7. kolizní model hry -> kolize.json a sítě kolize_*.glmesh do hotové scény (asi půl minuty)
$P -B $T/risen/risenkolize.py $HRA $O/risen_svet_vitr
# 8. skutečně členitý terén a skály (teselace, jen Direct3D 12) -> druhá scéna v téže složce, pouští se s --scene scena_teselace (asi 80 MB)
$P -B $T/risen/posunuti.py $O/risen_svet_vitr scena.json scena_teselace.json
```

```bat
x64\Debug\Svet.exe --data data\risen\risen_svet_vitr --backend d3d12
rem noc, pochodeň v ruce, začátek na daném místě (x,y,z,natočení)
x64\Debug\Svet.exe --data data\risen\risen_svet_vitr --backend d3d12 --hour 22 --torch --camera 80,122,-309,0
```

Normálové mapy a lesk kreslí jen backendy OpenGL a Direct3D 12.

Kroky 2, 3 a 5 píšou jen do složky, která ještě neexistuje; krok 3 navíc doplní do složky textur
z kroku 1 převedené normálové mapy (`*__n.png`, hotové nepřepisuje) a plameny. Složky z kroků 1 až 3 se nesmí smazat, scéna z nich čte
textury a kusy. Po úpravě objektů, stromů nebo ohňů stačí zopakovat krok 3 s jiným jménem (asi minuta).

Užitečné přepínače: `export_risen.py --bez-vegetace`, `--dosah-vegetace 80`, `--bez-michani`;
`export_objekty.py --dosah-stromu 160` (do kolika metrů je strom celý), `--dosah-stinu-stromu 80` (totéž pro jeho stín, ještě krát `--shadow-detail` Světa, tedy 40 m), `--dosah-kere 40`,
`--dosah-min 40`, `--dosah-max 400`, `--dosah-nasobek 60` (dosah objektu = úhlopříčka × násobek),
`--bez-slozek` (co vynechat). Úplný seznam dá `-h`.

## Soubory

| Soubor | Co dělá |
|---|---|
| `export_risen.py` | krok 1; tabulka `WATER` určuje krytí a rychlost toku každého druhu vody |
| `export_objekty.py` | krok 3 |
| `posunuti.py` | krok 8; `DEPTH` = rozdíl nejnižšího a nejvyššího místa v metrech |
| `risenpak.py` | archivy `.pak` (G3V0, verze 1): seznam a rozbalení souborů |
| `risenmesh.py` | statické modely `._xmsh` |
| `risenxac.py` | pohyblivé objekty `._xmac` (EMotionFX XAC): truhly, páky, sarkofágy v klidové poloze |
| `risenlrent.py` | rozmístění věcí ve světě (`World/**.lrent`) |
| `risenveg.py` | rozmístění trávy a keřů |
| `risenspt.py` | předpisy stromů SpeedTree `._xspt` |
| `risentrees.py` | vypěstuje strom z předpisu; `billboard` = dva obdélníky pro dálku |
| `risenfire.py` | textura plamene a svíčky a tabulka `FLAMES`: který model hoří a kde |
| `risenmaterial.py` | normálové mapy hry, tabulka lesku `GLOSS`, stín listí |
| `risenpocasi.py` | krok 4; tabulka `TRACKS` = význam křivek hry, `WEATHERS` = co přepíná klávesa P |
| `risenvitr.py` | krok 5; ohyb každého vrcholu stromů, keřů a trávy pro `VertexWind.h` |
| `risencastice.py` | krok 6; zdroje částic hry (kde jsou, jak létají, jak vypadají) pro `Particles.h` |
| `risenkolize.py` | krok 7; kolizní sítě, kvádry, kapsle a koule hry pro `SolidWorld.h` |
| `nahled_stromu.py` | obrázek všech stromů vedle siluet ze hry, bez okna |

## Jak to funguje

- **Souřadnice:** hra má centimetry a levotočivou soustavu, engine metry a pravotočivou – násobí se 0,01 a zrcadlí Z.
- **Stromy:** hra má jen předpis (kolik větví, jak dlouhých, jak ohnutých) a strom z něj dělala placená knihovna.
  `risentrees.py` je vlastní generátor podle stejných čísel. Stromy druhem a tvarem odpovídají, větev po větvi ne.
- **Vítr:** jak moc se vrchol hýbe, nesou vlastní hodnoty vrcholu v `.glmesh`. U trávy a keřů rozhoduje výška nad
  nejbližší rostlinou hry, u stromu výška a vzdálenost od kmene. Kameny, větvičky a břečťan stojí.
- **Částice:** hra má u každého zdroje jen místo a jméno šablony (`VFX_EMT_*.tple`); z ní je počet, délka života, rychlost,
  velikost a barva. Co hra k obrazu přičítá (`DrawStyle` 6: pyl, záře krystalů), má černé pozadí a jeho jas se převede na
  krytí. Celý pohyb počítá `VertexParticles` z času.
- **Voda:** hra míchá několik pohyblivých vrstev, odraz a lom. Tady je jedna poloprůhledná textura, která teče rychlostí
  z materiálu hry, a na hladinách navíc vrstva vlnek. Pěnu hra k obrazu přičítá (černá = nic), engine přičítat
  neumí, proto dostane průhlednost podle jasu.
- **Oheň:** hra ho skládá z částic. Tady se smyčka 16 snímků spočítá předem z obrázků hry a engine je střídá.
- **Světlo ohňů:** každá pochodeň a ohniště svítí z místa plamene, odstín má z nejbližšího světla hry; svíčky svítí slabě
  a blízké se sloučí. Svět kreslí jen `--point-lights` nejbližších. Ostatní světla hry (barevné přisvětlení jeskyní, krystaly)
  se nepřenášejí.
- **Normálové mapy** má hra v alfě (X) a zelené (Y); převádějí se do běžného RGB. Část map má osu Y opačně, pozná se to
  z obsahu (`convert_normal`). Lesk je odhad podle druhu povrchu. Hladké stínování bere normály vrcholů ze hry.
- **Počasí:** hra má pro každé počasí křivky hodnot během dne (barva a síla slunce a okolí, mlha, obloha, mraky). Svět je
  čte beze změny a na rozsah obrazu je převede křivkou. Bažina, tábory a jeskyně jsou zóny s vlastním počasím.
- **Jeskyně:** hra je osvětluje jen pochodněmi. Tady mají slabé světlo v barvě své mlhy a předpočítané stínění
  se zesvětlí (`MIN_SHADE` v `export_risen.py`), jinak by byly černé.
- **Kolize:** hra naráží do vlastních zjednodušených sítí a tvarů, kterých je po umístění asi 1 milion trojúhelníků (v kresleném
  světě 17,9 milionu). Převezme se, co stojí pevně: terén, stavby, objekty a kmeny. Dveře, předměty, postavy a spouštěče ne, takže se
  dveřmi projde; neviditelné zábrany z kvádrů a kapslí také ne (zábrana uložená jako síť se převezme). Kapsle mají jen 12 druhů poměru stran, výška i poloměr ale sedí. Bez kroku 7
  (nebo bez `kolize.json` v `include`) se naráží do kresleného světa. Ukáže je `set display collision`.
- **Dosah a úrovně detailu** jsou v `scena.json` u každého dílu modelu; formát popisuje `GLibpp/src/Engine/Assets/SceneDescription.h`.
- **Starší scény** (`scena.txt`, `pocasi.txt`, `castice.txt`) převede `python Examples/Svet/tools/preved_scenu.py <složka>`;
  sítě a obrázky zůstanou, jak jsou.

## Známá omezení

- Tři malé banyány a mořské rostliny zůstávají jako siluety i zblízka.
- Dveře stojí tak, jak je hra má na začátku. Tajné dveře ve skříních a rozbitné dveře chrámů nejsou ověřené.
- Truhly, dveře a páky se nehýbou (animace objektů je backlog `Funkce-38`).
- Voda neodráží. Kouř a ostatní částice chybí.
- Chybí HDR a záře hry; déšť padá i pod střechou.
- Uhlí kovárny v klášteře a oheň v kamnech nehoří – místo plamene v modelu není určené.
