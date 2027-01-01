# Subsystém úloh a přidělování jader (návrh k Engine-44)

Stav k 2027-01-01. Návrh schválený vlastníkem týž den, nic z toho ještě není napsané.

## Proč

Engine má dnes vlákna podle rolí: okno, logika, vykreslování, volant, výpis hlášení, načítání textur a krátce žijící vlákno pro uložení snímku. Velká práce při startu ale běží celá na vlákně logiky, tedy na jednom jádře. Svět Risenu v Release na stolním počítači (8 jader):

| Část startu | Doba | Jde rozdělit? |
|---|---|---|
| čtení scény, modelů a textur | 5,7 s | ano, soubory na sobě nezávisí; registrace musí zůstat v pořadí |
| stavba kolizí, model hry (1,03 mil. trojúhelníků) | 2,3 s | ano, strom se půlí na nezávislé části |
| stavba kolizí, kreslený svět (17,9 mil.) | asi 17 s | ano, stejně |
| spuštění grafiky a první snímky | asi 6 s | ne; viz krok 0 |

## Návrh

**Jeden fond vláken, `Core::TaskSystem`.** Vlastní ho `Host::run`, vznikne před vláknem logiky a zanikne po něm (krok 1 ho zatím drží jen po dobu `setup`, déle ho nikdo nepotřebuje). Hra ho dostane v `SetupContext`. Vlákna s rolí zůstávají, jak jsou.

```cpp
// rozdělí 0..count na kusy a počká; volající pracuje s ostatními
tasks.parallelFor(count, atLeast, [&](size_t begin, size_t end) { ... });

// skupina úloh; wait() počká a první výjimku vyhodí u volajícího
Core::TaskGroup group(tasks);
group.run([&] { ... });
group.wait();
```

- **Kdo čeká, pomáhá.** `wait()` mezitím provádí úlohy své skupiny. Úloha proto smí zakládat další úlohy a fond se nezasekne ani s jediným jádrem.
- **Výsledek nezávisí na počtu jader.** Dělení na kusy určuje jen velikost práce, ne počet vláken, a výsledky se zapisují na předem daná místa. Modely a textury se přečtou souběžně, ale registrují v původním pořadí, takže handly zůstanou stejné.
- **Chyby podle pravidel enginu.** Výjimka z úlohy doběhne k tomu, kdo na skupinu čeká. Nezačaté úlohy skupiny se zruší, rozběhnuté doběhnou.
- **Konec.** Zánik fondu počká na rozběhnuté úlohy. Dlouhá úloha se může zeptat, jestli má skončit.

**Jednoduchá fronta se zámkem.** Jedna společná fronta, ne fronta pro každé vlákno s přebíráním práce. Pro kusy od desetin milisekundy výš zámek nevadí. Rozhraní se nezmění, kdyby se fronta později vyměnila.

**Jádra.**
- Počet vláken fondu: fyzická jádra − 1 při startu (volající pracuje také), nastavení `Settings::workerThreads` ho přebije, 1 = vše na volajícím.
- Jádra se vláknům nepřidělují natvrdo. Windows pak neumí uhnout jiné aplikaci a výsledkem bývají záseky. Místo toho rozhoduje priorita: fond běží pod prioritou logiky a kreslení.
- Na procesoru s úspornými jádry se práci na pozadí dá říct, že na nich smí běžet. Zapnout, až to bude změřené na notebooku.

**Snímek až později.** První verze slouží startu a práci na pozadí, kde vlákna bez práce spí. Rozdělit i práci uvnitř snímku (rasterizace DIB) znamená rychlé buzení a žádné alokace; to rozhraní dovoluje, ale přidá se až s tím uživatelem a s měřením 1% Low.

## Postup

| Krok | Co | Přínos |
|---|---|---|
| 0 | rozměřit spuštění grafiky (asi 6 s) | ukáže, co z něj jde zkrátit |
| 1 | `TaskSystem` s testy a mutacemi; stavba `CollisionWorld` přes něj | kolize několikrát rychleji |
| 2 | souběžné čtení a dekódování v `AssetLoader` | největší kus startu |
| 3 | načítání textur za běhu na fondu (Streaming-5) | víc textur najednou, o vlákno méně |
| 4 | rasterizace DIB po dlaždicích | samostatné rozhodnutí podle měření |

Testy kroku 1: každý index se provede právě jednou, vnořené úlohy, výjimka, zrušení, jedno vlákno, stejný strom kolizí pro 1 i 8 vláken.

Krok 0 je hotový (Engine-46): na D3D12 se 3,5 s zakládaly buffery jednotlivých sítí. Po převedení do společných bloků trvá spuštění grafiky asi 1 s, první titulek je za 6,6 s a zbývá hlavně čtení světa (asi 3,5 s, pro kroky 1 a 2).

Kroky 1 a 2 jsou hotové týž den: kolize 0,2 s místo 0,8 a čtení asi 0,6 s místo 3,4, první titulek za 3,2 s.

## Co z toho plyne pro Funkce-98

Kolize jednou pro každý model dřív zdůvodňoval hlavně start Risenu. Ten teď má vlastní kolizní model a stavba trvá 2,3 s. Funkce-98 tak zůstává užitečná pro světy bez něj a pro kolize vložených objektů (Funkce-88), ale spěchá méně než kroky 0 až 2.

## K rozhodnutí

1. Fond jen pro start a pozadí, práce ve snímku později? Doporučuji ano.
2. Jádra nepřidělovat natvrdo, jen prioritou? Doporučuji ano.
3. Snížit Funkce-98 z P1 na P2? Doporučuji ano.
