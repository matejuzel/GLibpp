# Volant Logitech G27 / G29 – návrh API (Funkce-6)

Rozvaha k položce `Funkce-6` z 10. 12. 2026, ke commitu `91c0e8a`. Volant není u notebooku připojený, takže nic z rozložení os a tlačítek ani z chování DirectInputu není ověřené na zařízení. Návrh prošel nezávislou revizí (agent `glib-reviewer`, Opus 5.5) a toto je verze po ní; co revize našla a jak se to promítlo, je v oddílu *Revize* na konci.

## Zadání (odpovědi autora projektu 2026-12-10)

| Otázka | Odpověď |
|---|---|
| Čtení, nebo i silová zpětná vazba? | Teď jen čtení, zpětná vazba později – rozhraní Windows má vybrat tak, aby ji později unesla |
| K čemu data? | Řídit auto v demu; klávesnice zůstává záložní cestou |
| Jak obecné rozhraní? | Obecný ovladač, volant první |
| Řazení? | H-kulisa a spojka |
| Převodovka v demu? | S otáčkami motoru (otáčky, křivka výkonu, prokluz spojky, zhasnutí) |
| Který stroj? | Desktop (s CUDA); na notebooku se připraví kód a testy |
| Připojení za běhu? | Ano, připojit i odpojit za běhu |
| Které zařízení? | Autor si není jistý, zda G27, nebo G29; jeho kus má 900° a všechny tři pedály. Engine má umět oba |
| **Oddělení** | *Všechno, co závisí na konkrétním zařízení, má být kvalitně oddělené; aplikační vrstva jen volá to, co poskytne API.* Na kvalitě návrhu záleží, před kódem ho reviduje nezávislý agent |

Poslední řádek mění dřívější volbu „mapování os v kódu dema“: znalost zařízení patří do enginu, demo ji nemá vidět vůbec.

## Vrstvy

```
 aplikace (DemoGame::update)        step.input.wheel.steering(), throttle(), gear(), ...
 ────────────────────────────────── jen sémantické API, žádný index osy ani tlačítka
 Core::RacingWheel                  zmrazený surový stav + profil -> volant, pedály, převod
 Core::WheelProfile                 tabulka známých volantů (G27, G29): JEDINÉ místo se znalostí zařízení
 Core::ControllerState              surový stav jednoho ovladače, zmrazený pro krok (vlákno logiky)
 ────────────────────────────────── jeden celistvý snímek přes trojitý buffer
 Core::ControllerSession<Backend>   životní cyklus zařízení: hledání, otevření, čtení, ztráta, popředí
 Platform::ControllerReaderDirectInput  DirectInput 8: backend sezení + vlastní vlákno ovladače
```

Každá vrstva ví jen to, co nutně potřebuje:

- **Platforma** neví nic o volantech ani o profilech. Přenáší libovolný herní ovladač: identitu (VID, PID), osy převedené na −1..1 a tlačítka. Které zařízení má přednost, jí řekne hostitel predikátem `bool preferred(DeviceId)`. `<dinput.h>` je jen v `.cpp` platformy, takže DirectInput se nedostane do hlavičky, kterou by vkládal `Host.h` (a s ním Krychle a testy).
- **`ControllerSession`** je čistá logika životního cyklu nad šablonovým backendem: co udělat po úspěšném čtení, ztrátě zařízení, změně zařízení v systému nebo změně popředí. Backend je v programu DirectInput, v testech falešné zařízení.
- **`ControllerState`** neví nic o DirectInputu ani o volantech. Je to přepravka mezi vláknem ovladače a vláknem logiky.
- **Profily** jsou čistá data. Všechno, co se při prvním zapojení ukáže jinak, se opraví jen tady.
- **`RacingWheel`** spojí zmrazený surový stav s profilem a dá hře hodnoty, které nezávisí na zařízení.
- **Hra** vidí jen `RacingWheel` přes `const Core::Input&`. Na surový stav ani na zápisovou stranu se nedostane.

## API pro hru: `Core::RacingWheel`

```cpp
namespace GLibpp::Core {

    enum class WheelButton : uint8_t { ShiftUp, ShiftDown, Count };   // pádla pod volantem

    class RacingWheel {
    public:
        // --- ČTENÍ (vlákno logiky, přes LogicStep::input.wheel) ---
        bool  isActive() const;     // hodnoty pocházejí ze známého volantu
        float steering() const;     // -1 plný rejd vlevo, 0 střed, +1 plný rejd vpravo
        float throttle() const;     // 0 puštěný ... 1 sešlápnutý
        float brake() const;        // 0 ... 1
        float clutch() const;       // 0 puštěná (spojeno) ... 1 sešlápnutá (rozpojeno)
        int   gear() const;         // H-kulisa: -1 zpátečka, 0 neutrál, 1..6
        bool  isDown(WheelButton) const;
        bool  wasPressed(WheelButton) const;
        bool  wasReleased(WheelButton) const;

        // --- HOSTITEL ---
        void update(const ControllerSample&);   // ...nebo přes ControllerState, viz níže
    };
}
```

Pravidla, která API slibuje:

1. **`isActive()` a bezpečné hodnoty.** `isActive()` je true, právě když hodnoty pocházejí z volantu, pro který engine má profil. False je ve třech případech: nic není připojené (nebo se volant od připojení ještě neozval), připojené zařízení engine nezná, okno není v popředí. Pak jsou všechny hodnoty klidové: rejd 0, pedály 0, převod 0 (neutrál), žádné tlačítko. Hra nemusí nic ošetřovat; `isActive()` jí řekne, kdy řídit klávesnicí.
2. **Pedály 0..1 s jasným klidem.** Prvních 3 % zdvihu od klidu dává přesně 0, posledních 2 % přesně 1, mezi tím lineárně. Chvění opotřebeného potenciometru v klidu tak neplynuje a plné sešlápnutí dá opravdu 1.
3. **Rejd je poměr, ne úhel**, a znaménko je „vpravo je plus“ jako na ose X volantu. Pozor: `BicycleModel` v demu má kladný rejd vlevo, takže demo znaménko otáčí. Úhel ve stupních API nedává – žádný klient ho dnes nepotřebuje.
4. **Převod je poloha páky, ne událost.** `gear()` je slot kulisy podle posledního hlášení zařízení před krokem. Slot projetý rychleji než jeden krok (16 ms) se neukáže – u převodovky to nevadí, záleží na tom, kde páka zůstala. Hlásí-li zařízení víc slotů naráz, platí neutrál. **Chybějící řadicí páku nejde poznat**: G29 se prodává bez ní a pak je `gear()` trvale 0, stejně jako v neutrálu. Hra, která řadí kulisou, proto potřebuje i náhradní řazení (pádla).
5. **Pádla jsou události.** `wasPressed` / `wasReleased` se vztahují k předchozímu kroku; stisk kratší než krok je vidět jeden krok (stejné pravidlo jako u kláves). Tlačítko, které je drženo v okamžiku, kdy se volant stane aktivním (připojení, návrat okna do popředí), se jako stisk nehlásí – jinak by držené pádlo po přepnutí okna přeřadilo.
6. **Snímek je neměnný a celistvý.** Během kroku se nic nemění. Identita, osy i tlačítka jsou z jednoho hlášení zařízení (viz *Přenos*).

Demo pak vypadá takto (náčrt, Funkce-7):

```cpp
const auto& wheel = step.input.wheel;
if (wheel.isActive()) {
    scene.car.setSteer(-wheel.steering() * maxSteer);    // auto: kladný rejd = vlevo
    scene.car.drive(wheel.throttle(), wheel.brake(), dt);
} else {
    // šipky jako dnes
}
```

### Co API záměrně nemá

- **Surové osy a tlačítka** pro hru – to by do aplikace vrátilo znalost zařízení.
- **Úhel volantu ve stupních, mrtvou zónu volantu, citlivost** – žádný klient je dnes nepotřebuje.
- **Tlačítko startování motoru a ostatní tlačítka** (D-pad, kolečko, tlačítka na kulise). Funkce-8 startuje motor klávesou; kdyby chtěla tlačítko volantu, přibude do `WheelButton` a jeho index do profilů.
- **„Je připojený, ale neznámý“** jako samostatný údaj – diagnostika to vypisuje, hra to nepotřebuje.
- **Víc ovladačů naráz** – jeden slot.
- **Gamepad.** `ControllerState` je obecný, takže gamepad by byl další sémantická třída nad stejným přenosem a vlastními profily. Dnes se nestaví.

## Profily zařízení: `Core::WheelProfile`

```cpp
enum class ControllerAxis : uint8_t { X, Y, Z, RX, RY, RZ, Slider0, Slider1, Count };   // osy HID

struct DeviceId { uint16_t vendor = 0; uint16_t product = 0; };

struct PedalAxis {
    ControllerAxis axis;
    bool restAtMax;        // puštěný pedál hlásí +1 (true) nebo -1 (false)
};

struct WheelProfile {
    const char* name;
    DeviceId id;
    ControllerAxis steering;            // -1 vlevo, +1 vpravo
    PedalAxis throttle, brake, clutch;
    uint8_t gearButtons[7];             // [0] zpátečka, [1..6] převody
    uint8_t shiftUp, shiftDown;         // pádla (pravé = nahoru)
};

const WheelProfile* findWheelProfile(DeviceId id);   // nullptr = neznámé zařízení
```

Tabulka (`WheelProfiles.h`) má dva záznamy. **Žádná hodnota není ověřená na zařízení**; jsou to nejlepší dostupné odhady a opraví je výpis při prvním zapojení:

| | G27 (nativní režim) | G29 (přepínač na PS3) |
|---|---|---|
| ID | 046D:C29B | 046D:C24F |
| volant | X | X |
| plyn / brzda / spojka | Y / RZ / Slider0, v klidu +1 | Y / RZ / Slider0, v klidu +1 |
| převody R, 1–6 (od 0) | 14, 8–13 | 18, 12–17 |
| pádla nahoru / dolů (od 0) | 0 / 1 | 4 / 5 |

Rozložení pedálů závisí na tom, zda je na stroji ovladač Logitechu (G HUB / Logitech Gaming Software), a to při stejném VID:PID: s ním a s vypnutými „kombinovanými pedály“ hlásí plyn Y, brzdu RZ a spojku Slider0; bez něj (surové HID) spojku Y, plyn Z a brzdu RZ. Autorův kus má 900° a tři pedály, což u G27 znamená, že ho do nativního režimu přepíná právě ovladač Logitechu – proto tabulka vychází z varianty s ovladačem. Profil tak platí pro konkrétní nastavení stroje; zapisuje se to do komentáře u tabulky.

**Režimy, pro které profil není:** G29 s přepínačem na PS4 (046D:C260) a G25/G27 v režimu kompatibility bez ovladače (046D:C294 – 200°, spojený plyn s brzdou, bez spojky). Výpis je ukáže jako „bez profilu“; profil nebo přepnutí do nativního režimu by byly samostatné položky, až by je někdo potřeboval.

Proč jako data v kódu, ne v `glibpp.ini`: autor zvolil mapování v kódu; tabulka se opravuje jednou, při prvním zapojení. Konfigurovatelné mapování by bylo stavění dopředu.

## Přenos mezi vlákny: jeden snímek

```cpp
struct ControllerSample {
    uint32_t session = 0;          // roste pokaždé, když se ovladač stane čitelným
    bool readable = false;         // zařízení otevřené, ozvalo se, okno v popředí
    DeviceId id;
    float axes[8] = {};            // -1..1; osa, kterou zařízení nemá, je 0
    uint64_t down[2] = {};         // 128 tlačítek: drženo při posledním čtení
    uint16_t pressCount[128] = {}; // kolikrát bylo tlačítko stisknuto (modulo 2^16)
};
```

**Všechno jde jedním snímkem přes `ZeroAllocTripleBuffer<ControllerSample>`**: vlákno ovladače po každém čtení zařízení zapíše celý snímek a publikuje ho, logika si na začátku kroku vyzvedne nejnovější. Proč jeden snímek a ne osy zvlášť a tlačítka přes `ButtonStates` (první verze návrhu): dva kanály čte logika ve dvou okamžicích a zapisovatel se mezi ně může vklínit. Při připojení i odpojení pak vzniká jeden krok s nesmyslnou kombinací – připojený volant bez zařazeného převodu, falešný stisk drženého pádla – a žádné pořadí zápisu a čtení nevyhoví oběma směrům zároveň.

Co trojitý buffer zahazuje (mezilehlé snímky), se u os nepotřebuje – hra chce poslední polohu. U tlačítek se krátký stisk mezi dvěma kroky pozná z `pressCount`: změnil-li se čítač proti snímku z minulého kroku, tlačítko bylo mezitím stisknuto, i když v posledním snímku už drženo není. Čítače počítá zapisovatel z po sobě jdoucích čtení zařízení.

**`session`** řeší hrany po připojení a po návratu do popředí: když se liší od minulého kroku (nebo minulý krok nebyl čitelný), logika minulý stav zahodí a za minulý krok považuje ten současný. Držené tlačítko se tak neohlásí jako stisk (pravidlo 5).

`ControllerState` je na straně logiky:

```cpp
class ControllerState {
public:
    // --- ZÁPIS (jediný zapisovatel: vlákno ovladače) ---
    void publish(const ControllerSample& sample);   // zkopíruje celý snímek

    // --- ČTENÍ (vlákno logiky) ---
    void update();                                  // zmrazení, jednou za krok
    bool isReadable() const;
    DeviceId deviceId() const;
    float axis(ControllerAxis) const;
    bool isDown(size_t) const; bool wasPressed(size_t) const; bool wasReleased(size_t) const;
};
```

Ani jedna strana nečeká. Platí jeden zapisovatel (vlákno ovladače) a jeden čtenář (vlákno logiky). Celistvost i čítače jdou testovat v jednom vlákně.

## Platforma: DirectInput 8 na vlastním vlákně

### Proč DirectInput 8

| | Raw Input (HID) | DirectInput 8 | Windows.Gaming.Input |
|---|---|---|---|
| čtení | ano, zprávy `WM_INPUT` | ano, dotazování nebo událost | ano, dotazování |
| zpětná vazba | ne (jen vlastní protokol Logitechu přes výstupní reporty) | **ano**, standardní efekty | ano |
| závislost | `hid.lib` (Windows SDK) | `dinput8.lib`, `dxguid.lib` (Windows SDK) | C++/WinRT, WinRT runtime |
| kulisa, spojka | z HID reportu ručně | jako osy a tlačítka | `RacingWheel` jen pro ovladače, které Windows zná; G27 ne |

Zpětnou vazbu chce autor později bez přepisování čtení, takže vypadává Raw Input. `Windows.Gaming.Input` by přineslo WinRT do projektu bez jiných závislostí a starší volanty nepodporuje spolehlivě. DirectInput 8 je součást Windows i Windows SDK; knihovny se linkují `#pragma comment(lib, …)` v `ControllerDirectInput.cpp`. Ten musí překládat každý klient hostitele, protože `Host.h` drží `ControllerControl` (i Krychle, která volant nepoužívá – je to v seznamu na začátku jejího `main.cpp`).

### Proč vlastní vlákno

Vlákno okna nejde: když uživatel táhne nebo zvětšuje okno, Windows ho drží ve vlastní smyčce zpráv a na čekání na události se nedostane – čtení by se zastavilo a pedál by zůstal v poslední poloze (logika přitom záměrně běží dál). K tomu hledání zařízení (`EnumDevices`) umí podle ovladačů USB trvat stovky milisekund až sekundy a zamrazilo by okno. Vlákno logiky nejde ze stejného důvodu (hledání by zastavilo krok).

**Vlákno ovladače** běží jen tehdy, když ho hra chce (`Host::Settings::racingWheel`, výchozí vypnuto – Krychle volant nepotřebuje). Hostitel ho spouští přes `Host::OwnedThread`: objekt čtečky na něm vznikne, běží a zanikne, DirectInput a zařízení tedy mají jediné vlákno od vzniku po zánik. Vlákno spí v `WaitForMultipleObjects` na:

- událost zařízení (`SetEventNotification` – DirectInput ji nastaví při každé změně stavu),
- událost od ostatních vláken (konec, změna zařízení v systému, změna popředí okna),
- časový limit, když sezení čeká na odložené hledání.

S ostatními vlákny mluví jen přes `ControllerControl`, který vlastní hostitel (vzor `RenderLoopControl`): `RunState` pro konec, atomické příznaky „okno je v popředí“ a „zařízení v systému se změnila“ a událost, která vlákno probudí. Zapisuje do něj vlákno okna z callbacků (`WM_DEVICECHANGE`, získání a ztráta fokusu), čte ho vlákno ovladače.

Na výsledek vlákna se nečeká a jeho selhání program neukončí: chyba se vypíše hned, když nastane, a hra jede dál bez volantu – zanikající sezení publikuje nečitelný snímek, takže `isActive()` je false a žádný pedál nezůstane v poslední poloze. Vlákno zanikne před oknem, protože `SetCooperativeLevel` drží jeho handle; hlavní vlákno na jeho konec čeká s pumpováním zpráv, stejně jako na logiku.

### Popředí řeší engine, ne DirectInput

Zařízení se otevírá s `DISCL_BACKGROUND | DISCL_NONEXCLUSIVE`, takže DirectInput ho při přepnutí okna neuvolní a čte dál. Zda je okno v popředí, říká příznak od vlákna okna, a sezení ho promítne do `readable`. Proč ne `DISCL_FOREGROUND`: ztrátu popředí by DirectInput hlásil stejnou chybou jako odpojení (`DIERR_INPUTLOST`) a sezení by muselo rozlišovat podle dalšího `Acquire`; navíc chování popředí, když `Acquire` volá jiné vlákno než vlákno okna, není dokumentované. Pozdější zpětná vazba bude potřebovat `DISCL_EXCLUSIVE | DISCL_FOREGROUND` – to se pak změní a rozliší (`DIERR_OTHERAPPHASPRIO` = pozadí, `DIERR_UNPLUGGED` = odpojeno).

### Sezení: `ControllerSession<Backend>`

Stavy: **bez zařízení** → **otevřeno, čeká na první hlášení** → **čte se**. Pravidla:

1. **Start:** hledá hned.
2. **Výběr:** z nalezených zařízení první, pro které `preferred(id)`; jinak první nalezené (aby ho diagnostika ukázala). Diagnostika vypíše všechna nalezená.
3. **Čitelné až po prvním hlášení.** Po otevření se zařízení nepovažuje za čitelné, dokud DirectInput nenastaví událost (zařízení poslalo report) a následné čtení neuspěje. Hned po `Acquire` mohou osy ukazovat střed rozsahu, dokud nepřijde první report – a střed pedálu je půl plynu. Nevýhoda: volant, kterým nikdo nepohnul, se ozve až při prvním dotyku; do té doby hra jede na klávesnici.
4. **Ztráta zařízení:** čtení selže → zařízení se zavře, publikuje se nečitelný snímek, stav „bez zařízení“ a za chvíli se hledá znovu (volant mohl jen krátce vypadnout).
5. **Změna v systému** (`DBT_DEVNODES_CHANGED`): hledá se, když není zařízení, nebo když otevřené zařízení není preferované – zapojený volant tak vystřídá dřív nalezený gamepad. Hledání se odloží o 300 ms od poslední změny (zprávy chodí v dávkách) a jednou se zopakuje po další sekundě (zařízení se v seznamu někdy objeví se zpožděním). S otevřeným preferovaným zařízením se nehledá a naplánované hledání (i to opakované) se zruší, takže zasunutí flash disku volant nepřeruší a vlákno nečeká na čas, který už prošel.
6. **Zkušební čtení:** při změně v systému se otevřené zařízení, které se od otevření neozvalo, zkusí přečíst – jinak by odpojení volantu, kterým nikdo nepohnul, nebylo jak poznat. Neúspěch je ztráta (pravidlo 4), úspěch zařízení čitelným neudělá (pravidlo 3 platí dál).
7. **Popředí:** čitelné jen v popředí. Každý přechod do čitelného stavu (první hlášení, návrat do popředí) zvýší `session`.
8. **Zánik sezení** zařízení zavře a publikuje nečitelný snímek – i když vlákno skončí výjimkou.

Zařízení musí změny hlásit událostí; zařízení, které jen čeká na dotazování (`DIDC_POLLEDDEVICE`), se nikdy nestane čitelným. Volanty Logitech události hlásí.

Backend (DirectInput nebo falešné zařízení v testech) nabízí jen: najdi zařízení, otevři, přečti, zavři. Sezení vrací, kdy ho probudit příště (odložené hledání) – vždy čas v budoucnosti, nebo „až při další události“.

### Čtení zařízení (DirectInput)

- `EnumDevices(DI8DEVCLASS_GAMECTRL, DIEDFL_ATTACHEDONLY)`; identita z `guidProduct.Data1` (u HID zařízení `MAKELONG(VID, PID)`).
- Formát `c_dfDIJoystick2`. Osy, které zařízení má, zjistí `GetObjectInfo` po offsetech `DIJOFS_*`; jen pro ty se nastaví a zpět přečte `DIPROP_RANGE` (−32768..32767; když ovladač rozsah nepřijme, platí ten přečtený). Normalizace je čistá funkce `normalizeAxis(raw, min, max)` → −1..1.
- `SetEventNotification` se nastaví před `Acquire` (u acquirovaného zařízení selže). Událost sdílejí všechna zařízení, proto se po nastavení i po zavření vynuluje – hlášení předchozího zařízení nesmí platit za první hlášení nového.
- `Poll` vrací u zařízení, která dotazování nepotřebují, `DI_NOEFFECT` – testuje se `SUCCEEDED`, ne `== DI_OK`. `GetDeviceState`.
- Převod `DIJOYSTATE2` → osy a tlačítka je čistá funkce s testem.
- Tlačítka se čtou stavem (`GetDeviceState`), ne bufferem událostí: vlákno se probouzí na každou změnu zařízení, takže stisk se ztratí jen tehdy, kdyby byl kratší než probuzení vlákna (pod milisekundu; pádlo se fyzicky drží desítky ms).

Cena: při pohybu volantu chodí 500–1000 hlášení za sekundu; probuzení, `Poll`, `GetDeviceState` a kopie snímku (~400 B) jsou jednotky mikrosekund – zhruba procento jednoho jádra, na vlastním vlákně.

### Pozdější zpětná vazba (mimo Funkce-6)

Efekty (`CreateEffect` – vracení do středu, tlumení, otřesy) potřebují výhradní přístup a popředí (viz výše). Hra by parametry efektů posílala z logiky vláknu ovladače schránkou (`AtomicMailbox`, stejný vzor jako změna velikosti okna). Čtení se kvůli tomu měnit nemusí.

## Diagnostika pro první zapojení

`Host::Settings::racingWheelLog` (demo z `glibpp.ini`, `[wheel] log = true`, výchozí vypnuto; volant sám zapíná `[wheel] enabled = true` – i to je v demu výchozí vypnuto, dokud ho nepoužije k řízení Funkce-7). Vlákno ovladače vypisuje na standardní výstup (program je konzolová aplikace):

- při každém hledání: všechna nalezená zařízení (název, VID:PID) a které se otevřelo a proč;
- při otevření: počet os, tlačítek a POV, které osy existují a jejich rozsah;
- se zapnutým výpisem průběžně: změnu každého tlačítka (`tlačítko 12: stisk`) a pohyb osy o víc než 0,1 (`osa Z: -0,85`).

Postup pro autora na desktopu: zapnout výpis, postupně otočit volantem, sešlápnout každý pedál, zařadit každý převod, zmáčknout pádla; podle výpisu opravit řádek profilu. Platforma tím zůstává bez znalosti zařízení – vypisuje obecná čísla os a tlačítek.

## Testy (bez zařízení)

| Co | Jak |
|---|---|
| `normalizeAxis`, pedál, převod | čisté funkce: hranice, obrácený a nulový rozsah, NaN; pedál: klidové pásmo, plné pásmo, obě orientace |
| `ControllerState` | celistvý snímek; zmrazení; krátký stisk mezi kroky přes čítač; dva stisky v kroku; nová `session` nedá falešnou hranu; nečitelný snímek nic nehlásí; index mimo rozsah |
| profily | data: unikátní ID, různé osy, tlačítka v rozsahu a různá |
| `RacingWheel` | bez zařízení klidové hodnoty; neznámé zařízení = neaktivní; pro každý profil surové hodnoty → rejd, pedály (klid 0, plné 1), převod (R, N, 1–6, dva sloty naráz), pádla s hranami; držené pádlo při aktivaci není stisk |
| `ControllerSession` | s falešným zařízením: start hledá; výběr preferovaného; čitelné až po prvním hlášení; ztráta zavře a hledá znovu; změna v systému s preferovaným zařízením nehledá, bez něj hledá (odložení, opakování); pozadí = nečitelné, návrat zvýší `session`; nikdy dvě otevřená zařízení |
| `LogicPipeline` | volant se zmrazí před `update` |
| `DIJOYSTATE2` → osy a tlačítka | čistá funkce platformy s ručně vyplněnou strukturou |

Každé invariantě odpovídá úmyslná chyba v `mutace.ps1`, mezi nimi: obrácený `restAtMax`, pedál bez roztažení (plné sešlápnutí 0,95), nečitelný snímek hlásí osy nebo identitu, dva sloty dají první slot místo neutrálu, `LogicPipeline::step` volant nezmrazí, čítač stisků se neporovná, nová `session` nezahodí minulý stav, čitelné hned po otevření, změna v systému otevře druhé zařízení, s preferovaným zařízením zůstane naplánované hledání, neozvané zařízení se při změně nezkusí, zánik sezení nepublikuje nečitelný snímek. (Mutace „nemaskovaná tlačítka neaktivního volantu“ nedává smysl: bez profilu `RacingWheel` nezná číslo tlačítka, maskování je dané strukturou.)

Bez zařízení **nejde ověřit**: skutečné ID a rozložení os a tlačítek obou volantů, rozsahy os, chování DirectInputu na vlastním vlákně (otevření, čtení na pozadí, odpojení, připojení), doba hledání, latence. To zůstane v backlogu jako „neověřeno“, dokud se nespustí na desktopu.

## Rozdělení do položek

| Položka | Obsah | Kde ověřit |
|---|---|---|
| **Funkce-6** | engine: `ControllerSample`/`ControllerState`, profily, `RacingWheel`, zmrazení v kroku, `ControllerSession`; platforma DirectInput na vlastním vlákně, připojení a odpojení za běhu, diagnostika; hostitel | testy na notebooku; zařízení na desktopu |
| **Funkce-7** | demo: řízení volantem a pedály (absolutní rejd, analogový plyn a brzda), klávesnice jako záloha | běh v okně; s volantem na desktopu |
| **Funkce-8** | demo: hnací ústrojí s otáčkami (křivka momentu, převody, spojka s prokluzem, zhasnutí, startování klávesou), řazení H-kulisou a náhradně pádly; otáčky a převod v titulku | testy fyziky; běh v okně |
| **Engine-13** | hra může dodat text do titulku okna (otáčky, převod) | podmínka Funkce-8 |
| **Funkce-9** | silová zpětná vazba (vracení do středu, tlumení podle rychlosti) | jen s volantem |

## Revize

Nezávislý revizor (agent `glib-reviewer`, Opus 5.5) četl první verzi 10. 12. 2026. Nálezy a co se s nimi stalo:

| Nález | Závažnost | Promítnutí |
|---|---|---|
| `connect()` publikoval osy 0 = půl plynu a půl brzdy na jeden krok; hned po `Acquire` mohou být osy ve středu | vážné | čitelné až po prvním hlášení zařízení a úspěšném čtení; snímek se publikuje jen celý |
| osy (snímek) a tlačítka (`ButtonStates`) jako dva kanály nejde sladit pro připojení i odpojení – falešný neutrál, falešné přeřazení | vážné | jeden snímek s tlačítky, čítači stisků a `session` |
| vlákno okna stojí v modální smyčce (tažení okna) → čtení stojí, pedál visí; `EnumDevices` může zamrazit okno | vážné | vlastní vlákno ovladače |
| stavový automat slučoval pozadí a odpojení; zařízení bez profilu by zablokovalo volant; chybové kódy (`DI_NOEFFECT`, `SetEventNotification` jen bez `Acquire`, `EnumObjects`) | střední | `DISCL_BACKGROUND` + popředí z okna; hledá se i při nepreferovaném zařízení; odložené a opakované hledání; chybové kódy v návrhu |
| platforma znala profily; `<dinput.h>` by se dostal do `Host.h` | střední | predikát od hostitele; DirectInput jen v `.cpp` |
| `isConnected()` matoucí | střední | `isActive()` s výčtem případů |
| Funkce-8 potřebuje startování; chybějící řadicí páku G29 nejde poznat | střední | startuje klávesa; kontrakt `gear()` to přiznává, Funkce-8 má náhradní řazení pádly |
| životní cyklus DirectInputu bez testů | střední | `ControllerSession<Backend>` s falešným zařízením a mutacemi |
| nespecifikovaná mrtvá pásma, znaménko rejdu, Krychle by zbytečně hledala ovladače | nízké | 3 % / 2 % v kontraktu; znaménko výslovně; `Settings::racingWheel` výchozí vypnuto |
| G29 v režimu PS4 = C260; pedály s ovladačem Logitechu Y/RZ/Slider0; pádla G27 0/1 | fakta | tabulka a komentář upraveny; vše dál neověřené |

### Revize kódu

Druhý nezávislý revizor (agent `glib-reviewer`, Opus 5.5) četl hotový kód 10. 12. 2026, před commitem. Nálezy a co se s nimi stalo:

| Nález | Závažnost | Promítnutí |
|---|---|---|
| po zapojení volantu za běhu vrací `tick` prošlý čas opakovaného hledání → vlákno se točí naprázdno (ověřeno pomocným programem) | vážné | s preferovaným zařízením se naplánované hledání ruší; test „tick vrací vždy pozdější čas“ a mutace |
| volant, kterým nikdo nepohnul, se po odpojení nikdy nezavře | střední | zkušební čtení při změně v systému (pravidlo 6); test a mutace |
| výjimka z vlákna nechá v bufferu poslední čitelný snímek (zaseknutý plyn) | střední | zánik sezení publikuje nečitelný snímek; test a mutace |
| chyba vlákna se vypíše až při ukončení programu | střední | vypíše se hned v těle vlákna |
| stará událost předchozího zařízení může obejít „čitelné až po prvním hlášení“ | střední | `ResetEvent` po `SetEventNotification` a po zavření; bez zařízení neověřeno |
| hlavní vlákno čeká na vlákno ovladače bez pumpování zpráv | střední | čeká se signálem s pumpováním jako na logiku |
| demo zapínalo volant ve výchozím stavu, ačkoli ho nepoužívá | střední | `[wheel] enabled` výchozí vypnuto do Funkce-7 |
| běh v okně a náhradní překlad CUDA neuvedené v backlogu | střední | doplněno |
| rozpory návrhu s kódem (`[volant] vypis`, `DIPROP_VIDPID`, `EnumObjects`, knihovny v Krychli) | drobné | návrh opraven, Krychle má bod v seznamu |
| chybějící mutace (osy nečitelného snímku, `m_hasReading`, opakované hledání, `order.clear()`) | drobné | doplněny i s testem pro `order.clear()` |
| `WM_DEVICECHANGE` vracel TRUE i pro jiné druhy zprávy | drobné | TRUE jen pro `DBT_DEVNODES_CHANGED`, zbytek do `DefWindowProc` |
| `[wheel]` bez testu konfigurace, varování bez názvu sekce | drobné | test doplněn pro výchozí hodnoty a čtení sekce; varování nese `[wheel]`, ale jeho text žádný test nehlídá |
| zařízení jen s dotazováním se nestane čitelným | drobné | přiznáno v kontraktu sezení a výše |
| pádla G27 0/1 jsou podezřelá (zdroje uvádějí i 4/5) | fakta | ponecháno, ověří se výpisem na desktopu jako první |

Stejný revizor pak 10. 12. 2026 četl jen opravy (ne celou funkci znovu): všechny opravy nálezy řeší a nezavádějí závod, točení, ztracené probuzení ani zaseknutí při ukončení; testy 827/0, mutace sezení a přenosu zachyceny. Zbyly tři drobnosti:

| Nález | Závažnost | Promítnutí |
|---|---|---|
| test „`tick` vrací vždy pozdější čas“ by s vrácenou opravou točení prošel – sekvence nikdy nepřešla termín opakovaného hledání s drženým volantem (chybu chytala jen jiná kontrola) | drobné | sekvence doplněna o krok za tím termínem; mutace teď selže ve dvou kontrolách |
| zavření zařízení v destruktoru sezení nemá mutaci | drobné | mutace doplněna (39 mutací volantu) |
| text varování `[wheel] …` nehlídá žádný test | drobné | jen zapsáno výše, varování je diagnostika |
| DirectInput nastaví událost i při ztrátě acquire, takže `m_heard` může vzniknout bez pohybu osy; když pak čtení po znovuzískání vrátí osy ve středu rozsahu, nedotčený volant by byl čitelný s „půlplynem“ | neověřené riziko | bez zařízení nejde ověřit; zapsáno do Funkce-6 mezi věci k ověření na desktopu |

Po revizi se soubory vstupu rozdělily do podsložek `Engine/Core/Input/Keyboard`, `Mouse` a `Controller` (požadavek autora); jmenný prostor zůstal `GLibpp::Core`.
