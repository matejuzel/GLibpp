// Snapshot interpolace (backlog Test-3): vyber dvojice stavu z historie a
// vypocet alfy - Render::selectSnapshotPair, funkce vytazena z Renderer::runLoop.
//
// Testuje se KONTRAKT popsany u deklarace. Hlavni tvrzeni je jedno a da se
// overit bez znalosti implementace: stav slozeny z vybrane dvojice a alfy
// odpovida presne vizualnimu casu (uvnitr okna historie), nejnovejsimu stavu
// (za oknem) nebo nejstarsimu stavu (pred oknem). Ktera dvojice se vybere
// presne na hranici dvou dvojic, kontrakt nerika - obe davaji tentyz stav -
// a test to proto nefixuje.

#include "TestRunner.h"

#include "SnapshotInterpolation.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <string>
#include <vector>

using GLibpp::Render::SnapshotPair;
using GLibpp::Core::ZeroAllocStateHistory;
using GLibpp::Render::selectSnapshotPair;

namespace
{

    const double kDt = 1.0 / 60.0;
    const double kEps = 1e-9;

    bool nearD(double a, double b, double eps = kEps)
    {
        return std::fabs(a - b) <= eps;
    }

    struct Picked
    {
        SnapshotPair pair;
        bool askedOutOfRange = false; // funkce si rekla o stav mimo predany pocet
    };

    // vyber nad polem znacek (index = stari, 0 = nejnovejsi)
    Picked pick(const std::vector<double>& times, double visualTime)
    {
        Picked r;
        r.pair = selectSnapshotPair(
            times.size(),
            [&](size_t age) -> double
            {
                if (age >= times.size())
                {
                    r.askedOutOfRange = true;
                    return 0.0;
                }
                return times[age];
            },
            visualTime);
        return r;
    }

    // to, co kontrakt slibuje vzdy, bez ohledu na vizualni cas
    bool wellFormed(const std::vector<double>& times, const Picked& p)
    {
        const size_t count = times.size();
        const SnapshotPair& s = p.pair;

        if (p.askedOutOfRange)
        {
            return false;
        }
        if (s.olderAge >= count || s.newerAge >= count)
        {
            return false;
        }
        if (!std::isfinite(s.alpha) || !std::isfinite(s.alphaRaw))
        {
            return false;
        }
        if (s.alpha < 0.0 || s.alpha > 1.0)
        {
            return false;
        }
        if (count >= 2 && s.olderAge != s.newerAge + 1)
        {
            return false;
        }
        if (count == 1 && (s.olderAge != 0 || s.newerAge != 0))
        {
            return false;
        }
        return true;
    }

    // cas, kteremu odpovida stav slozeny z vybrane dvojice (jen pro wellFormed)
    double shownTime(const std::vector<double>& times, const SnapshotPair& s)
    {
        const double older = times[s.olderAge];
        const double newer = times[s.newerAge];
        return older + s.alpha * (newer - older);
    }

    // ---- cista funkce nad polem znacek ----

    void testSingleState()
    {
        using GLibppTests::check;

        const std::vector<double> times = { 5.0 };
        bool ok = true, rawIsOne = true;
        for (const double visual : { -1.0, 5.0, 4.999, 100.0 })
        {
            const Picked p = pick(times, visual);
            ok = ok && wellFormed(times, p) && p.pair.olderAge == 0 && p.pair.newerAge == 0;
            rawIsOne = rawIsOne && p.pair.alpha == 1.0 && p.pair.alphaRaw == 1.0;
        }
        check(ok, "vyber: jediny stav se pouzije primo (olderAge == newerAge == 0), at je vizualni cas jakykoli");
        check(rawIsOne, "vyber: jediny stav se nehlasi jako orez (alpha i alphaRaw jsou 1)");
    }

    void testInsideWindow()
    {
        using GLibppTests::check;

        // tri stavy po jednom tiku - bezny provoz
        const double T = 12.5;
        const std::vector<double> times = { T, T - kDt, T - 2 * kDt };

        bool formed = true, exact = true, rawEqualsAlpha = true;
        for (int i = 0; i <= 8; ++i)
        {
            const double visual = (T - 2 * kDt) + (i * 0.25) * kDt;
            const Picked p = pick(times, visual);
            if (!wellFormed(times, p))
            {
                formed = false;
                continue;
            }
            exact = exact && nearD(shownTime(times, p.pair), visual);
            rawEqualsAlpha = rawEqualsAlpha && nearD(p.pair.alphaRaw, p.pair.alpha);
        }
        check(formed, "vyber (v okne): dvojice je sousedni, v rozsahu historie a alfa je v <0, 1>");
        check(exact, "vyber (v okne): slozeny stav odpovida presne vizualnimu casu");
        check(rawEqualsAlpha, "vyber (v okne): alphaRaw je rovna alpha");

        {
            const Picked p = pick(times, T - 0.5 * kDt);
            check(p.pair.olderAge == 1 && p.pair.newerAge == 0 && nearD(p.pair.alpha, 0.5),
                "vyber (v okne): cas v novejsi polovine okna -> dvojice (1, 0), alfa 0.5");
        }
        {
            const Picked p = pick(times, T - 1.5 * kDt);
            check(p.pair.olderAge == 2 && p.pair.newerAge == 1 && nearD(p.pair.alpha, 0.5),
                "vyber (v okne): cas ve starsi polovine okna -> dvojice (2, 1), alfa 0.5");
        }
    }

    void testUnevenSpacing()
    {
        using GLibppTests::check;

        // render pomalejsi nez logika nektere stavy preskoci, takze rozestupy
        // v historii nejsou stejne - alfa se musi pocitat z rozpeti DVOJICE
        const std::vector<double> times = { 10.0, 9.9, 9.5 };

        const Picked a = pick(times, 9.7);
        check(wellFormed(times, a) && a.pair.olderAge == 2 && a.pair.newerAge == 1 && nearD(a.pair.alpha, 0.5),
            "vyber (nestejne rozestupy): 9.7 lezi v pulce dvojice 9.5..9.9");

        const Picked b = pick(times, 9.6);
        check(wellFormed(times, b) && b.pair.olderAge == 2 && nearD(b.pair.alpha, 0.25),
            "vyber (nestejne rozestupy): 9.6 lezi ve ctvrtine dvojice 9.5..9.9");

        const Picked c = pick(times, 9.95);
        check(wellFormed(times, c) && c.pair.olderAge == 1 && c.pair.newerAge == 0 && nearD(c.pair.alpha, 0.5),
            "vyber (nestejne rozestupy): 9.95 lezi v pulce dvojice 9.9..10.0");
    }

    void testOutsideWindow()
    {
        using GLibppTests::check;

        const double T = 3.0;
        const std::vector<double> times = { T, T - kDt, T - 2 * kDt };

        {
            // dalsi stav neprisel vcas: opakuje se nejnovejsi
            const Picked p = pick(times, T + 0.5 * kDt);
            check(wellFormed(times, p) && p.pair.newerAge == 0 && p.pair.alpha == 1.0,
                "vyber (za oknem): presne nejnovejsi stav (newerAge 0, alfa 1)");
            check(nearD(p.pair.alphaRaw, 1.5),
                "vyber (za oknem): alphaRaw meri zpozdeni v rozpetich dvojice (pul tiku po stavu = 1.5)");
        }
        {
            const Picked p = pick(times, T + 100.0);
            check(wellFormed(times, p) && p.pair.newerAge == 0 && p.pair.alpha == 1.0 && p.pair.alphaRaw > 1.0,
                "vyber (daleko za oknem): porad nejnovejsi stav, alphaRaw > 1");
        }
        {
            const Picked p = pick(times, T - 2.5 * kDt);
            check(wellFormed(times, p) && p.pair.olderAge == 2 && p.pair.alpha == 0.0,
                "vyber (pred oknem): presne nejstarsi stav (olderAge = count - 1, alfa 0)");
            check(p.pair.alphaRaw < 0.0, "vyber (pred oknem): alphaRaw < 0");
        }
        {
            // dva stavy: jedina dvojice, obe meze
            const std::vector<double> two = { T, T - kDt };
            const Picked before = pick(two, T - 5.0);
            const Picked mid = pick(two, T - 0.25 * kDt);
            const Picked after = pick(two, T + 5.0);
            check(wellFormed(two, before) && before.pair.alpha == 0.0
                && wellFormed(two, mid) && nearD(mid.pair.alpha, 0.75)
                && wellFormed(two, after) && after.pair.alpha == 1.0,
                "vyber (dva stavy): pred -> starsi, uvnitr -> podle casu, za -> novejsi");
        }
    }

    void testDeepHistory()
    {
        using GLibppTests::check;

        // sest stavu s ruznymi rozestupy: hledani musi dojit ke kazde dvojici
        const std::vector<double> gaps = { 0.010, 0.030, 0.020, 0.050, 0.016 };
        std::vector<double> times = { 7.0 };
        for (const double g : gaps)
        {
            times.push_back(times.back() - g);
        }

        bool everyPairFound = true;
        for (size_t newer = 0; newer + 1 < times.size(); ++newer)
        {
            const size_t older = newer + 1;
            const double visual = times[older] + 0.3 * (times[newer] - times[older]);
            const Picked p = pick(times, visual);
            everyPairFound = everyPairFound && wellFormed(times, p)
                && p.pair.olderAge == older && p.pair.newerAge == newer && nearD(p.pair.alpha, 0.3);
        }
        check(everyPairFound, "vyber (6 stavu): cas uvnitr kterekoli dvojice najde prave tu dvojici");

        // prubeh vizualniho casu pres cele okno i kus pred nim a za nim
        const double oldest = times.back();
        const double newest = times.front();
        bool formed = true, exact = true, rawSign = true;
        const int steps = 2000;
        for (int i = 0; i <= steps; ++i)
        {
            const double visual = (oldest - 0.02) + (newest - oldest + 0.04) * i / steps;
            const Picked p = pick(times, visual);
            if (!wellFormed(times, p))
            {
                formed = false;
                continue;
            }

            exact = exact && nearD(shownTime(times, p.pair), std::clamp(visual, oldest, newest));

            if (visual > newest + kEps)
            {
                rawSign = rawSign && p.pair.alphaRaw > 1.0;
            }
            else if (visual < oldest - kEps)
            {
                rawSign = rawSign && p.pair.alphaRaw < 0.0;
            }
            else if (visual > oldest + kEps && visual < newest - kEps)
            {
                rawSign = rawSign && nearD(p.pair.alphaRaw, p.pair.alpha);
            }
        }
        check(formed, "vyber (prubeh casu): vysledek je vzdy platna sousedni dvojice");
        check(exact, "vyber (prubeh casu): slozeny stav = vizualni cas orezany na okno historie");
        check(rawSign, "vyber (prubeh casu): alphaRaw > 1 za oknem, < 0 pred oknem, jinak rovna alpha");
    }

    void testEqualTimestamps()
    {
        using GLibppTests::check;

        // Stejne znacky jsou neplatny vstup; slibuje se jen to, ze se nedeli
        // nulou a ze se mezi stavy bez casoveho rozpeti nemicha.
        const double T = 2.0;

        {
            const std::vector<double> times = { T, T, T - kDt };
            const Picked late = pick(times, T + 0.3 * kDt);
            check(wellFormed(times, late) && late.pair.newerAge == 0 && late.pair.alpha == 1.0,
                "vyber (stejne znacky): cas za nimi -> nejnovejsi stav, zadne NaN");

            const Picked inside = pick(times, T - 0.5 * kDt);
            check(wellFormed(times, inside) && inside.pair.olderAge == 2 && inside.pair.newerAge == 1
                && nearD(inside.pair.alpha, 0.5),
                "vyber (stejne znacky): platna starsi dvojice se pouzije normalne");
        }
        {
            bool ok = true;
            for (const std::vector<double>& times : { std::vector<double>{ T, T }, std::vector<double>{ T, T, T } })
            {
                for (const double visual : { T - 1.0, T, T + 1.0 })
                {
                    const Picked p = pick(times, visual);
                    ok = ok && wellFormed(times, p) && (p.pair.alpha == 0.0 || p.pair.alpha == 1.0);
                    if (visual >= T)
                    {
                        ok = ok && p.pair.newerAge == 0 && p.pair.alpha == 1.0;
                    }
                }
            }
            check(ok, "vyber (same stejne znacky): alfa je 0 nebo 1, od casu znacky dal nejnovejsi stav");
        }
    }

    // ---- spolu s historii stavu, tak jak to pouziva Renderer ----

    const double kUnset = -999.0;

    // stav, jehoz hodnota je linearni v case: interpolace ji musi trefit presne
    struct Sample
    {
        double time = 0.0;
        double value = kUnset; // kUnset = slot, do ktereho nikdo nic nevlozil
    };

    double valueAt(double time)
    {
        return 1.0 + 3.0 * time;
    }

    using History = ZeroAllocStateHistory<Sample, 3>;

    SnapshotPair pickFrom(const History& history, double visualTime)
    {
        return selectSnapshotPair(history, [](const Sample& s) { return s.time; }, visualTime);
    }

    void testStartup()
    {
        using GLibppTests::check;

        // Start aplikace: historie je plna vychozich hodnot (cas 0) a stavy
        // teprve prichazeji. Vychozi slot se do vysledku nesmi dostat nikdy -
        // ani kdyz je vizualni cas zaporny nebo tesne po nule.
        History history;

        history.advance_and_load_current(Sample{ 0.0, valueAt(0.0) });
        bool firstOnly = true;
        for (const double visual : { -2 * kDt, 0.0, 0.5 * kDt, 1.0 })
        {
            const SnapshotPair p = pickFrom(history, visual);
            firstOnly = firstOnly && p.olderAge == 0 && p.newerAge == 0;
        }
        check(firstOnly, "start: s jedinym stavem se pouzije jen on, zadny slot s vychozi hodnotou");

        history.advance_and_load_current(Sample{ kDt, valueAt(kDt) });
        bool noUnset = true;
        for (const double visual : { -kDt, 0.0, 0.5 * kDt, kDt, 5.0 })
        {
            const SnapshotPair p = pickFrom(history, visual);
            noUnset = noUnset && p.olderAge < 2 && p.newerAge < 2
                && history.get(p.olderAge).value != kUnset && history.get(p.newerAge).value != kUnset;
        }
        check(noUnset, "start: se dvema stavy se vybira jen z nich (i pro zaporny vizualni cas)");
    }

    // Prubeh v case: logika razitkuje stavy po kDt, render bezi vlastnim tempem,
    // do historie bere vzdy jen nejnovejsi hotovy stav (jako z triple bufferu)
    // a drzi vizualni cas dva tiky za hodinami.
    struct TimelineResult
    {
        int frames = 0;
        int insideWindow = 0;    // snimky, kde vizualni cas lezel v okne historie
        int outsideAfterWarmup = 0;
        int wrongValue = 0;      // interpolovana hodnota neodpovida vizualnimu casu
        int usedUnset = 0;       // do vysledku se dostal slot bez vlozeneho stavu
    };

    TimelineResult runTimeline(double renderStep, double seconds)
    {
        TimelineResult r;
        History history;
        long long lastLoaded = -1; // index posledniho stavu vlozeneho do historie

        for (double now = 0.0; now < seconds; now += renderStep)
        {
            const long long newest = static_cast<long long>(std::floor(now / kDt));
            if (newest > lastLoaded)
            {
                history.advance_and_load_current(Sample{ newest * kDt, valueAt(newest * kDt) });
                lastLoaded = newest;
            }

            const double visual = now - 2.0 * kDt;
            const SnapshotPair p = pickFrom(history, visual);
            ++r.frames;

            if (p.olderAge >= history.size() || p.newerAge >= history.size())
            {
                ++r.usedUnset;
                continue;
            }
            const Sample& older = history.get(p.olderAge);
            const Sample& newer = history.get(p.newerAge);
            if (older.value == kUnset || newer.value == kUnset)
            {
                ++r.usedUnset;
                continue;
            }

            const double oldestTime = history.get(history.size() - 1).time;
            const double newestTime = history.get(0).time;
            if (visual >= oldestTime && visual <= newestTime)
            {
                ++r.insideWindow;
                const double shown = older.value + p.alpha * (newer.value - older.value);
                if (!nearD(shown, valueAt(visual), 1e-7))
                {
                    ++r.wrongValue;
                }
            }
            else if (now > 1.0)
            {
                ++r.outsideAfterWarmup;
            }
        }
        return r;
    }

    void testTimeline()
    {
        using GLibppTests::check;

        {
            // render rychlejsi nez logika (144 Hz proti 60 Hz)
            const TimelineResult r = runTimeline(1.0 / 144.0, 5.0);
            check(r.usedUnset == 0,
                "prubeh 144 Hz: do vysledku se nikdy nedostal slot bez vlozeneho stavu ("
                + std::to_string(r.usedUnset) + "x)");
            check(r.insideWindow > 500 && r.wrongValue == 0,
                "prubeh 144 Hz: interpolovana hodnota odpovida vizualnimu casu (spatne: "
                + std::to_string(r.wrongValue) + " z " + std::to_string(r.insideWindow) + ")");
            check(r.outsideAfterWarmup == 0,
                "prubeh 144 Hz: po rozbehu lezi vizualni cas vzdy v okne tri stavu (mimo: "
                + std::to_string(r.outsideAfterWarmup) + "x)");
        }
        {
            // render pomalejsi nez logika (25 Hz): stavy se preskakuji,
            // rozestupy v historii jsou 2 az 3 tiky
            const TimelineResult r = runTimeline(1.0 / 25.0, 8.0);
            check(r.usedUnset == 0 && r.insideWindow > 100 && r.wrongValue == 0,
                "prubeh 25 Hz: i s preskakovanymi stavy odpovida hodnota vizualnimu casu (spatne: "
                + std::to_string(r.wrongValue) + " z " + std::to_string(r.insideWindow) + ")");
            check(r.outsideAfterWarmup == 0,
                "prubeh 25 Hz: po rozbehu lezi vizualni cas vzdy v okne historie (mimo: "
                + std::to_string(r.outsideAfterWarmup) + "x)");
        }
    }
}

namespace GLibppTests
{

    void runInterpolationTests()
    {
        section("Snapshot interpolace: vyber dvojice stavu a alfy");
        testSingleState();
        testInsideWindow();
        testUnevenSpacing();
        testOutsideWindow();
        testDeepHistory();
        testEqualTimestamps();

        section("Snapshot interpolace: spolu s historii stavu");
        testStartup();
        testTimeline();
    }

}
