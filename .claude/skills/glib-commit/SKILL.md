---
name: glib-commit
description: Commit ritual for GLibpp - what must be true before a commit (tests, mutations, review, runtime check, backlog, schema), encoding check, build gate, Czech commit message in the "vyvoj - <co>" style, two commits per backlog item, push. Use whenever committing changes in this repo.
---

# Commit rituál (GLibpp)

Commituje a pushuje se **jen na výslovný pokyn vlastníka** („commitni" znamená commit i push). Pořadí kroků je závazné — v historii repa už jednou mojibake i rozbitý stav commitnuté byly.

## 0. Je změna hotová?

Pracuje se v dávkách po 3–4 položkách (`CLAUDE.md`, „Checks run in batches“). `glib-cuda-check`, `over.ps1` a kontrola kódování se spouštějí jednou za dávku, těsně před jejími commity. Build, běh testů, revize, dokumentace a `mutace.ps1 -Check` (platnost vzorů, sekundy) se dělají u každé položky. Úmyslné chyby se píšou vždy, ale spouštějí jen před velkou přestavbou dané části a po velkém updatu (`CLAUDE.md`, „Mutations are written always, run rarely“); commit na ně nečeká a nespuštěné eviduje backlog v položce Test-15.

Než začneš commitovat, projdi seznam „Kdy je změna hotová" v `CLAUDE.md`. Co z něj neplatí, buď dodělej, nebo to **napiš do zprávy commitu a do backlogu jako neověřené** — nikdy to nezamlč.

- Nové chování má test psaný z kontraktu a úmyslnou chybu v `GLibppTests\mutace.ps1`.
- Vzory všech úmyslných chyb platí:
  ```powershell
  powershell -NoProfile -ExecutionPolicy Bypass -File GLibppTests\mutace.ps1 -Check
  ```
- Změnu enginu prošel nezávislý revizor (agent `glib-reviewer`) a jeho nálezy jsou zapracované nebo zapsané v backlogu.
- Změna, která se projeví v okně, byla spuštěna (skill `verifier-gui`, **vždy až po dotazu**), nebo je v commitu napsáno, že spuštěna nebyla.
- Na stroji bez CUDA toolkitu po změně `Renderer`, `FramePipeline`, `Host::run`, `DemoGame` nebo rozhraní backendu: skill `glib-cuda-check`.
- Backlog, schéma (`docs/schema/over.ps1` ověří, že se vykreslí) a `CLAUDE.md` odpovídají kódu.

## 1. Kontrola kódování

```powershell
& ".claude\skills\glib-check-encoding\check-encoding.ps1"
```

Při nálezu **necommituj** — oprav podle instrukcí skillu `glib-check-encoding`.

## 2. Build gate

Celé řešení v Debug|x64 musí projít bez varování (Release si vlastník překládá sám, když ho chce — nepřekládej ho, pokud o to neřekne):

```powershell
& "C:\Program Files\Microsoft Visual Studio\2022\Community\MSBuild\Current\Bin\MSBuild.exe" GLibpp.sln -p:Configuration=Debug -p:Platform=x64 -v:minimal -m
```

## 3. Testy

Solution staví i projekt `GLibppTests`. Před commitem spusť jen skupiny, jejichž testy se změnou vznikly nebo se upravovaly (`--only`). **Všechny testy běží až na závěr práce** (typicky na konci dne), a když se přeskočí, před dalším vývojem; vždy se svolením vlastníka (2027-01-01, `CLAUDE.md`). Kvůli commitu se na ně neptej; když ještě neproběhly, napiš do zprávy commitu „neověřeno: celé testy“. Změna jen v aplikaci, datech nebo dokumentaci testy enginu nepotřebuje. Exit 0 = prošly.

```powershell
& ".\x64\Debug\GLibppTests.exe" --only shadow,staticset   # jen právě psané nebo upravené testy
& ".\x64\Debug\GLibppTests.exe"                          # všechny, na závěr práce a se svolením
```

Při selhání **necommituj**. Testy sahají na skutečné hlavičky enginu, takže selhání znamená regresi, ne rozbitý test.

## 4. Commit

- **Nejdřív `git fetch`** a porovnej `main` s `origin/main` (`git status -sb`). Když na `origin/main` přibylo něco z druhého stroje, necommituj nad starým stavem: s čistou pracovní kopií `git pull --ff-only`, jinak to řekni vlastníkovi a změny přenes až po jeho rozhodnutí – a po přenosu znovu build, testy a `mutace.ps1 -Check` (vlastník, 2026-12-14; jednou se to sešlo až při pushi).
- Zkontroluj `git status` + `git diff` — nikdy nestageuj `GLibpp/_old/` ani soubory, které do změny nepatří. Složka `work/` je v `.gitignore`.
- Zpráva **česky**, subjekt ve stylu `vyvoj - <stručně co>` (viz `git log --oneline`), s ID položky backlogu, pokud nějaká je.
- Tělo zprávy říká: co se změnilo, **co je ověřeno** (konfigurace, počet kontrol, co bylo spuštěno) a **co ověřeno není**.
- Commituje se přímo do `main` (pracovní konvence tohoto repa).
- `Co-Authored-By` uveď podle modelu, který na změně skutečně pracoval.

**Položka backlogu = dva commity.** Nejdřív kód a testy. Potom dokumentace (`docs/backlog.md`, `docs/schema/aplikace.html`, `CLAUDE.md`), která nese hash prvního commitu: stav položky („hotovo RRRR-MM-DD, commit `hash`"), řádek „Stav k" v úvodu backlogu, řádek v oddílu *Změny* a commit v úvodu schématu.

Víceřádkovou zprávu předávej **souborem**, ne here-stringem — `git add ...; git commit -m @'...'@` na jednom řádku se v PowerShellu už jednou rozsypal na argumenty a do historie šla zkomolená zpráva:

```powershell
git add <soubory>
git commit -F work\commit-msg.txt
git log -1 --format=%B   # over, ze zprava dosla cela
```

## 5. Push

```sh
GIT_SSH_COMMAND="ssh -o BatchMode=yes" git push origin main
```

Potom `git status -sb`: `main` má být shodný s `origin/main` a pracovní strom čistý.
