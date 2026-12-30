// Datove struktury jadra (backlog Test-2): ZeroAllocTripleBuffer,
// ZeroAllocStateHistory, AtomicMailbox, RunState, StableRegistry.
//
// Testuje se KONTRAKT popsany u kazde struktury (co slibuje svym uzivatelum),
// ne nahodne chovani soucasne implementace. Kde by test jen zafixoval
// nezamyslenou vlastnost (napr. co vrati historie pro vek mimo rozsah),
// zamerne zadny neni.
//
// Dvouvlaknove testy nedokazou spravnost (to zadny test neumi), ale chytaji
// tri konkretni selhani, ktera by se v aplikaci projevila: roztrzena data,
// stav doruceny pozpatku a ztraceny posledni stav.

#include "TestRunner.h"

#include "ZeroAllocTripleBuffer.h"
#include "ZeroAllocStateHistory.h"
#include "AtomicMailbox.h"
#include "RunState.h"
#include "StableRegistry.h"
#include "Handle.h"
#include "HandleMap.h"

#include <atomic>
#include <concepts>
#include <cstdint>
#include <stdexcept>
#include <string>
#include <thread>
#include <type_traits>
#include <vector>

using GLibpp::Core::AtomicMailbox;
using GLibpp::Core::Handle;
using GLibpp::Core::HandleMap;
using GLibpp::Core::RunState;
using GLibpp::Core::StableRegistry;
using GLibpp::Core::ZeroAllocStateHistory;
using GLibpp::Core::ZeroAllocTripleBuffer;

namespace
{

    // ---- pomocne typy ----

    // Vetsi nez cache line a vsechna pole nesou tutez hodnotu: kdyby ctenar
    // nekdy videl buffer, do ktereho zapisovatel prave pise, pole se rozejdou.
    struct Payload
    {
        static constexpr int kWords = 64;
        uint64_t v[kWords] = {};

        void fill(uint64_t seq)
        {
            for (uint64_t& x : v)
            {
                x = seq;
            }
        }

        bool consistent() const
        {
            for (const uint64_t x : v)
            {
                if (x != v[0])
                {
                    return false;
                }
            }
            return true;
        }

        uint64_t seq() const
        {
            return v[0];
        }
    };

    // presne 64 bitu - pozadavek AtomicMailboxu
    struct Size
    {
        uint32_t w = 0;
        uint32_t h = 0;
    };

    // Pocita zive instance a umi na povel vyhodit z konstruktoru -
    // pro kontroly, ze registr objekty neztraci ani nenici dvakrat.
    struct Tracked
    {
        static int live;
        static bool throwOnNextConstruct;

        int value;

        explicit Tracked(int v) : value(v)
        {
            if (throwOnNextConstruct)
            {
                throwOnNextConstruct = false;
                throw std::runtime_error("Tracked: vyzadana vyjimka z konstruktoru");
            }
            ++live;
        }

        ~Tracked()
        {
            --live;
        }

        Tracked(const Tracked&) = delete;
        Tracked& operator=(const Tracked&) = delete;
    };
    int Tracked::live = 0;
    bool Tracked::throwOnNextConstruct = false;

    // deterministicky generator - stejna posloupnost operaci pri kazdem behu
    struct Lcg
    {
        uint32_t state;

        uint32_t next()
        {
            state = state * 1664525u + 1013904223u;
            return state >> 8;
        }
    };

    // ---- ZeroAllocTripleBuffer ----

    void testTripleBufferProtocol()
    {
        using GLibppTests::check;

        {
            ZeroAllocTripleBuffer<int> tb;
            check(tb.update_reader() == false, "triple buffer: bez publish neni co vyzvednout");
        }
        {
            ZeroAllocTripleBuffer<int> tb;
            tb.get_write_buffer() = 11;
            tb.publish();
            check(tb.update_reader() == true, "triple buffer: po publish je co vyzvednout");
            check(tb.get_read_buffer() == 11, "triple buffer: ctenar dostane publikovanou hodnotu");
            check(tb.update_reader() == false, "triple buffer: tentyz stav se nehlasi podruhe");
            check(tb.get_read_buffer() == 11, "triple buffer: bez noveho publish zustava ctenari posledni stav");
        }
        {
            ZeroAllocTripleBuffer<int> tb;
            tb.get_write_buffer() = 1;
            tb.publish();
            tb.get_write_buffer() = 2;
            tb.publish();
            tb.get_write_buffer() = 3;
            tb.publish();
            check(tb.update_reader() == true && tb.get_read_buffer() == 3,
                "triple buffer: po vice publish dostane ctenar NEJNOVEJSI stav (starsi se zahodi)");
            check(tb.update_reader() == false, "triple buffer: zahozene mezistavy se dodatecne nevynori");
        }
        {
            // rozepsany, nepublikovany stav nesmi byt ctenari videt
            ZeroAllocTripleBuffer<int> tb;
            tb.get_write_buffer() = 5;
            tb.publish();
            (void)tb.update_reader();
            tb.get_write_buffer() = 99;
            check(tb.get_read_buffer() == 5, "triple buffer: rozepsany buffer ctenar nevidi");
            check(tb.update_reader() == false, "triple buffer: zapis bez publish neni novy stav");
        }
    }

    // Nahodna (ale deterministicka) posloupnost operaci proti jednoduchemu
    // modelu. Hlavni invariant: zapisovatel a ctenar NIKDY nedrzi tentyz buffer.
    void testTripleBufferAgainstModel()
    {
        ZeroAllocTripleBuffer<Payload> tb;
        Lcg rng{ 20261208u };

        uint64_t seq = 0;
        uint64_t lastPublished = 0;
        bool fresh = false;

        int aliasing = 0, wrongFlag = 0, wrongValue = 0;

        for (int step = 0; step < 20000; ++step)
        {
            const uint32_t op = rng.next() % 3;
            if (op != 0)
            {
                tb.get_write_buffer().fill(++seq);
                tb.publish();
                lastPublished = seq;
                fresh = true;
            }
            else
            {
                const bool got = tb.update_reader();
                if (got != fresh)
                {
                    ++wrongFlag;
                }
                if (got && tb.get_read_buffer().seq() != lastPublished)
                {
                    ++wrongValue;
                }
                fresh = false;
            }

            if (static_cast<const void*>(&tb.get_write_buffer()) == static_cast<const void*>(&tb.get_read_buffer()))
            {
                ++aliasing;
            }
        }

        GLibppTests::check(aliasing == 0,
            "triple buffer (model, 20000 kroku): zapisovatel a ctenar nikdy nesdili buffer (kolize: "
            + std::to_string(aliasing) + ")");
        GLibppTests::check(wrongFlag == 0,
            "triple buffer (model): update_reader hlasi novy stav prave tehdy, kdyz nejaky je (chyb: "
            + std::to_string(wrongFlag) + ")");
        GLibppTests::check(wrongValue == 0,
            "triple buffer (model): vyzvednuty stav je vzdy ten naposledy publikovany (chyb: "
            + std::to_string(wrongValue) + ")");
    }

    // Dve vlakna, kola s predavkou: v kazdem kole zapisovatel publikuje kratkou
    // davku a skonci; ctenar cte soubezne a po skonceni kola MUSI drzet posledni
    // publikovany stav. Prave konec davky je misto, kde se drive mohla ztratit
    // notifikace (oddeleny priznak cerstvosti) - proto tisice kratkych kol
    // misto jednoho dlouheho behu.
    void testTripleBufferTwoThreads()
    {
        constexpr uint32_t kRounds = 20000;

        ZeroAllocTripleBuffer<Payload> tb;
        std::atomic<uint32_t> roundStart{ 0 };
        std::atomic<uint32_t> roundDone{ 0 };
        std::atomic<uint64_t> lastOfRound{ 0 };

        std::thread producer([&]()
        {
            uint64_t seq = 0;
            for (uint32_t r = 1; r <= kRounds; ++r)
            {
                while (roundStart.load(std::memory_order_acquire) != r)
                {
                    std::this_thread::yield();
                }

                const uint32_t burst = (r % 4u) + 1u;
                for (uint32_t k = 0; k < burst; ++k)
                {
                    tb.get_write_buffer().fill(++seq);
                    tb.publish();
                }
                lastOfRound.store(seq, std::memory_order_release);
                roundDone.store(r, std::memory_order_release);
            }
        });

        int torn = 0, backwards = 0, lostFinal = 0, stuck = 0;
        uint64_t prev = 0;

        // pojistka: rozbita implementace, ktera hlasi novy stav porad dokola,
        // nesmi test zaseknout - ma ho shodit
        constexpr int kMaxDrain = 1000000;

        auto inspect = [&]()
        {
            const Payload& p = tb.get_read_buffer();
            if (!p.consistent())
            {
                ++torn;
            }
            if (p.seq() < prev)
            {
                ++backwards;
            }
            prev = p.seq();
        };

        for (uint32_t r = 1; r <= kRounds; ++r)
        {
            roundStart.store(r, std::memory_order_release);

            // ctenar toci naprazdno, aby se s zapisovatelem potkaval co nejtesneji;
            // po delsi rade neuspechu ale pusti procesor - na jednom jadre by
            // jinak kazde kolo cekalo na konec casoveho kvanta
            int misses = 0;
            while (roundDone.load(std::memory_order_acquire) != r)
            {
                if (tb.update_reader())
                {
                    inspect();
                    misses = 0;
                }
                else if (++misses >= 256)
                {
                    std::this_thread::yield();
                    misses = 0;
                }
            }
            // zapisovatel v tomhle kole uz nic neposle - dobrat, co zbylo
            int drained = 0;
            while (tb.update_reader())
            {
                inspect();
                if (++drained >= kMaxDrain)
                {
                    ++stuck;
                    break;
                }
            }
            if (stuck)
            {
                break;
            }

            if (tb.get_read_buffer().seq() != lastOfRound.load(std::memory_order_acquire))
            {
                ++lostFinal;
            }
        }

        // po predcasnem konci (pojistka) nechat zapisovatele dobehnout
        for (uint32_t r = roundStart.load() + 1; r <= kRounds; ++r)
        {
            roundStart.store(r, std::memory_order_release);
            while (roundDone.load(std::memory_order_acquire) != r)
            {
                std::this_thread::yield();
            }
        }
        producer.join();

        GLibppTests::check(stuck == 0,
            "triple buffer (2 vlakna): po dobrani uz neni co vyzvednout (update_reader se nezacykli)");
        GLibppTests::check(torn == 0,
            "triple buffer (2 vlakna, " + std::to_string(kRounds) + " kol): ctenar nikdy nevidi rozepsany stav (roztrzenych: "
            + std::to_string(torn) + ")");
        GLibppTests::check(backwards == 0,
            "triple buffer (2 vlakna): stavy prichazeji jen dopredu (navratu zpet: " + std::to_string(backwards) + ")");
        GLibppTests::check(lostFinal == 0,
            "triple buffer (2 vlakna): posledni publikovany stav se nikdy neztrati (ztraceno: "
            + std::to_string(lostFinal) + ")");
    }

    // ---- ZeroAllocStateHistory ----

    void testStateHistory()
    {
        using GLibppTests::check;

        {
            ZeroAllocStateHistory<int, 3> h;
            check(h.capacity() == 3, "historie: capacity() odpovida parametru sablony");
            check(h.get(0) == 0 && h.get(1) == 0 && h.get(2) == 0,
                "historie: default-konstruovana drzi default hodnoty ve vsech slotech");
        }
        {
            ZeroAllocStateHistory<int, 3> h(7);
            check(h.get(0) == 7 && h.get(1) == 7 && h.get(2) == 7,
                "historie: konstruktor s hodnotou ji rozkopiruje do vsech slotu");
        }
        {
            ZeroAllocStateHistory<int, 3> h;
            for (int i = 1; i <= 5; ++i)
            {
                h.advance_and_load_current(i);
            }
            check(h.get(0) == 5, "historie: vek 0 je naposledy vlozeny stav");
            check(h.get(1) == 4 && h.get(2) == 3, "historie: vek roste smerem do minulosti (4, 3)");
            check(h.get_current() == 5 && h.get_previous() == 4,
                "historie: get_current/get_previous jsou vek 0 a vek 1");
        }
        {
            // nejstarsi stav vypadne presne po N vlozenich, ne driv a ne pozdeji
            ZeroAllocStateHistory<int, 3> h(-1);
            h.advance_and_load_current(10);
            h.advance_and_load_current(20);
            check(h.get(2) == -1, "historie: po N-1 vlozenich je nejstarsi slot jeste puvodni");
            h.advance_and_load_current(30);
            check(h.get(2) == 10 && h.get(1) == 20 && h.get(0) == 30,
                "historie: po N vlozenich puvodni hodnota vypadla a poradi sedi");
        }
        {
            ZeroAllocStateHistory<int, 2> h;
            h.advance_and_load_current(1);
            h.advance_and_load_current(2);
            h.advance_and_load_current(3);
            check(h.get(0) == 3 && h.get(1) == 2, "historie N=2: klasicky par predchozi/aktualni");
        }
        {
            // zapis pres vracenou referenci miri do noveho aktualniho slotu
            ZeroAllocStateHistory<int, 3> h;
            h.advance_and_load_current(1);
            h.advance_and_get_current() = 42;
            check(h.get(0) == 42 && h.get(1) == 1,
                "historie: advance_and_get_current vraci novy aktualni slot a starsi stavy nenici");
        }
        {
            // size() = kolik stavu do historie skutecne prislo; pocatecni vypln
            // slotu (vychozi i z konstruktoru) se nepocita
            ZeroAllocStateHistory<int, 3> h;
            ZeroAllocStateHistory<int, 3> filled(7);
            check(h.size() == 0 && filled.size() == 0,
                "historie: nova historie ma size() 0, at uz je vyplnena cimkoli");

            h.advance_and_load_current(1);
            check(h.size() == 1, "historie: po jednom vlozeni je size() 1");
            h.advance_and_get_current() = 2;
            check(h.size() == 2, "historie: vlozeni pres advance_and_get_current se pocita take");

            for (int i = 3; i <= 8; ++i)
            {
                h.advance_and_load_current(i);
            }
            check(h.size() == 3, "historie: size() se zastavi na kapacite");
        }
    }

    // ---- AtomicMailbox ----

    void testMailbox()
    {
        using GLibppTests::check;

        {
            AtomicMailbox<Size> box;
            Size out{ 123, 456 };
            check(box.consume(out) == false, "mailbox: prazdna schranka nic nevyda");
            check(out.w == 123 && out.h == 456, "mailbox: pri prazdne schrance zustava vystup nedotceny");
        }
        {
            AtomicMailbox<Size> box;
            box.set({ 800, 600 });
            Size out{};
            check(box.consume(out) && out.w == 800 && out.h == 600, "mailbox: vyda vlozenou dvojici");
            check(box.consume(out) == false, "mailbox: vybranim se schranka vyprazdni");
        }
        {
            AtomicMailbox<Size> box;
            box.set({ 640, 480 });
            box.set({ 1920, 1080 });
            Size out{};
            check(box.consume(out) && out.w == 1920 && out.h == 1080, "mailbox: posledni zapis vyhrava");
            check(box.consume(out) == false, "mailbox: prepsana hodnota se uz nevynori");
        }
        // Pozn.: celonulovy payload je dnes nerozlisitelny od prazdne schranky
        // (omezeni popsane v hlavicce). Zamerne se NETESTUJE - neni to slib,
        // a kdyby ho nekdo odstranil, test by branil oprave.
    }

    // Zapisovatel posila rostouci dvojice s vazbou h = 3w + 1. Konzument nesmi
    // nikdy videt dvojici slozenou ze dvou ruznych zapisu, hodnoty musi jit jen
    // dopredu a posledni zapis se musi dorucit.
    void testMailboxTwoThreads()
    {
        constexpr uint32_t kCount = 200000;

        AtomicMailbox<Size> box;
        std::atomic<bool> done{ false };

        std::thread producer([&]()
        {
            for (uint32_t i = 1; i <= kCount; ++i)
            {
                box.set({ i, i * 3u + 1u });
            }
            done.store(true, std::memory_order_release);
        });

        int torn = 0, backwards = 0;
        uint32_t last = 0;

        bool stuck = false;
        auto drain = [&]()
        {
            Size s{};
            int n = 0;
            while (box.consume(s))
            {
                if (s.h != s.w * 3u + 1u)
                {
                    ++torn;
                }
                if (s.w <= last)
                {
                    ++backwards;
                }
                last = s.w;
                // pojistka proti implementaci, ktera schranku nevyprazdni
                if (++n >= 1000000)
                {
                    stuck = true;
                    break;
                }
            }
        };

        while (!done.load(std::memory_order_acquire) && !stuck)
        {
            drain();
        }
        if (!stuck)
        {
            drain();
        }
        producer.join();

        GLibppTests::check(!stuck, "mailbox (2 vlakna): vybrana hodnota se nevydava znovu (consume se nezacykli)");

        GLibppTests::check(torn == 0,
            "mailbox (2 vlakna): dvojice se nikdy neroztrhne (roztrzenych: " + std::to_string(torn) + ")");
        GLibppTests::check(backwards == 0,
            "mailbox (2 vlakna): zadna hodnota neprijde dvakrat ani pozpatku (chyb: " + std::to_string(backwards) + ")");
        GLibppTests::check(last == kCount,
            "mailbox (2 vlakna): posledni zapsana hodnota se doruci (dorucena " + std::to_string(last)
            + " z " + std::to_string(kCount) + ")");
    }

    // ---- RunState ----

    void testRunState()
    {
        using GLibppTests::check;

        {
            RunState s;
            check(s.isRunning() == false, "RunState: pred start() nebezi");
            s.start();
            check(s.isRunning() == true && static_cast<bool>(s) == true, "RunState: po start() bezi");
            s.stop();
            check(s.isRunning() == false, "RunState: po stop() nebezi");
            s.start();
            check(s.isRunning() == false, "RunState: start() po stop() uz stav neozivi (stop je konecny)");
        }
        {
            // presne ten zavod, kvuli kteremu latch vznikl: ESC drive, nez smycka nastartuje
            RunState s;
            s.stop();
            s.start();
            check(s.isRunning() == false, "RunState: stop() pred start() - smycka se uz nerozbehne");
        }
        {
            RunState s;
            s.start();
            s.start();
            check(s.isRunning() == true, "RunState: opakovany start() nevadi");
        }
    }

    // ---- Handle ----

    struct TagA;
    struct TagB;

    void testHandle()
    {
        using GLibppTests::check;
        using HA = Handle<TagA>;
        using HB = Handle<TagB>;

        // vychozi handle je neplatny: registr ho nepovazuje za platny ani
        // potom, co obsadi slot 0, a prvni pridany objekt (slot 0) ma jiny
        // handle nez vychozi
        StableRegistry<int, TagA> reg;
        const HA first = reg.add(1);
        check(!reg.isValid(HA{}), "handle: vychozi handle je neplatny i s obsazenym slotem 0");
        check(first.index == 0 && !(first == HA{}), "handle: vychozi handle nemiri na slot 0");

        // rovnost = stejny index i generace
        check(HA{ 3, 7 } == HA{ 3, 7 }, "handle: stejny index i generace se rovnaji");
        check(!(HA{ 3, 7 } == HA{ 3, 8 }), "handle: stejny index s jinou generaci se nerovna");
        check(!(HA{ 3, 7 } == HA{ 4, 7 }), "handle: jiny index se stejnou generaci se nerovna");

        // znacka oddeluje druhy handlu: nejdou zamenit ani porovnat
        check(!std::is_convertible_v<HA, HB> && !std::is_convertible_v<HB, HA>,
            "handle: handly s ruznou znackou nejdou prevest jeden na druhy");
        check(!std::equality_comparable_with<HA, HB>, "handle: handly s ruznou znackou nejdou porovnat");

        // typ handlu urcuje znacka, ne ulozeny typ - na tom stoji spolecny
        // Render::TargetHandle vsech backendu (Engine-1)
        check(std::is_same_v<StableRegistry<int, TagA>::Handle, StableRegistry<double, TagA>::Handle>,
            "handle: registry ruznych typu se stejnou znackou vydavaji tentyz typ handlu");
        check(!std::is_same_v<StableRegistry<int>::Handle, StableRegistry<double>::Handle>,
            "handle: bez znacky ma kazdy ulozeny typ svuj vlastni handle");

        check(std::is_trivially_copyable_v<HA>, "handle: je trivialne kopirovatelny");
    }

    // ---- StableRegistry ----

    void testRegistryBasics()
    {
        using GLibppTests::check;
        using Registry = StableRegistry<Tracked>;

        Tracked::live = 0;
        {
            Registry reg;

            const Registry::Handle none;
            check(none == Registry::INVALID, "registr: default-konstruovany handle je INVALID (nemiri na slot 0)");
            check(reg.isValid(Registry::INVALID) == false, "registr: INVALID neni platny handle");
            check(reg.isValid(Registry::Handle{ 5, 0 }) == false, "registr: handle mimo rozsah neni platny");

            const auto a = reg.add(10);
            const auto b = reg.add(20);
            const auto c = reg.add(30);

            check(reg.isValid(a) && reg.isValid(b) && reg.isValid(c), "registr: handly z add() jsou platne");
            check(!(a == b) && !(b == c) && !(a == c), "registr: kazdy objekt ma jiny handle");
            check(reg.get(a).value == 10 && reg.get(b).value == 20 && reg.get(c).value == 30,
                "registr: get() vraci objekt, ktery pod handlem vznikl");
            check(Tracked::live == 3, "registr: drzi prave tolik objektu, kolik bylo pridano");

            // adresa objektu se nesmi zmenit, ani kdyz registr roste (drzi se reference)
            const Tracked* addrA = &reg.get(a);
            std::vector<Registry::Handle> extra;
            for (int i = 0; i < 200; ++i)
            {
                extra.push_back(reg.add(1000 + i));
            }
            check(&reg.get(a) == addrA && reg.get(a).value == 10,
                "registr: adresa objektu je stabilni i po pridani dalsich 200");

            reg.remove(b);
            check(reg.isValid(b) == false, "registr: po remove() je handle neplatny");
            check(reg.isValid(a) && reg.isValid(c) && reg.get(a).value == 10 && reg.get(c).value == 30,
                "registr: remove() se nedotkne ostatnich objektu");
            check(Tracked::live == 202, "registr: remove() objekt opravdu znici");

            reg.remove(b);
            reg.remove(Registry::INVALID);
            check(Tracked::live == 202, "registr: opakovany remove() a remove(INVALID) nic neudela");

            // Uvolneny slot se pouzije znovu, ale stary handle na nej uz nesmi platit.
            // Kontrakt je "indexy zustavaji huste" (index < nejvyssi pocet soucasne
            // zivych objektu), ne "pouzije se prave tenhle slot" - ktery volny slot
            // registr vybere, je jeho vec. Tady je volny jediny, takze musi jit o nej.
            constexpr uint32_t kPeakLive = 203; // 3 + 200, vic jich naraz nezilo
            const auto d = reg.add(40);
            check(d.index < kPeakLive, "registr: add() po remove() nezvetsi rozsah indexu (slot se recykluje)");
            check(reg.isValid(d) && reg.get(d).value == 40, "registr: novy handle na znovupouzity slot plati");
            check(reg.isValid(b) == false && !(b == d),
                "registr: STARY handle na znovupouzity slot zustava neplatny (generace)");

            // forEach: prave zive objekty, kazdy jednou, s handlem, ktery na nej opravdu vede
            int visited = 0, mismatched = 0;
            reg.forEach([&](Registry::Handle h, const Tracked& t)
            {
                ++visited;
                if (!reg.isValid(h) || &reg.get(h) != &t)
                {
                    ++mismatched;
                }
            });
            check(visited == Tracked::live, "registr: forEach navstivi prave zive objekty ("
                + std::to_string(visited) + " z " + std::to_string(Tracked::live) + ")");
            check(mismatched == 0, "registr: forEach predava handle, ktery vede na predany objekt");
        }
        check(Tracked::live == 0, "registr: destruktor uvolni vsechny objekty (zbylo " + std::to_string(Tracked::live) + ")");
    }

    void testRegistryReset()
    {
        using GLibppTests::check;
        using Registry = StableRegistry<Tracked>;

        Tracked::live = 0;
        {
            Registry reg;
            const auto a = reg.add(1);
            const auto b = reg.add(2);

            reg.reset(a, 100);
            check(reg.isValid(a) && reg.get(a).value == 100, "registr: reset() nahradi objekt a handle zustane platny");
            check(reg.get(b).value == 2, "registr: reset() se nedotkne ostatnich objektu");
            check(Tracked::live == 2, "registr: reset() stary objekt znici a zadny nepribude");

            // Selhani konstrukce noveho objektu nesmi znicit ten stary: volajici
            // (resize targetu) pak ma v ruce porad platny handle na puvodni objekt.
            Tracked::throwOnNextConstruct = true;
            bool threw = false;
            try
            {
                reg.reset(a, 200);
            }
            catch (const std::runtime_error&)
            {
                threw = true;
            }
            Tracked::throwOnNextConstruct = false;

            check(threw, "registr: vyjimka z konstruktoru pri reset() dojde k volajicimu");
            check(reg.isValid(a), "registr: po neuspesnem reset() zustava handle platny");
            check(reg.isValid(a) && reg.get(a).value == 100, "registr: po neuspesnem reset() zustava PUVODNI objekt");
            check(Tracked::live == 2, "registr: neuspesny reset() nezmeni pocet zivych objektu (je "
                + std::to_string(Tracked::live) + ")");
        }
        check(Tracked::live == 0, "registr: po reset() testech nezustal zadny objekt");
    }

    void testRegistryAddFailure()
    {
        using GLibppTests::check;
        using Registry = StableRegistry<Tracked>;

        Tracked::live = 0;
        {
            Registry reg;
            const auto a = reg.add(1);
            const auto b = reg.add(2);
            reg.remove(a); // jeden volny slot

            Tracked::throwOnNextConstruct = true;
            bool threw = false;
            try
            {
                (void)reg.add(3);
            }
            catch (const std::runtime_error&)
            {
                threw = true;
            }
            Tracked::throwOnNextConstruct = false;

            check(threw, "registr: vyjimka z konstruktoru pri add() dojde k volajicimu");
            check(reg.isValid(b) && reg.get(b).value == 2, "registr: neuspesny add() se nedotkne existujicich objektu");

            // volny slot se neuspesnym add() nesmi ztratit: dalsi add() se musi
            // vejit do stavajiciho rozsahu indexu (naraz zily nejvys 2 objekty)
            const auto c = reg.add(4);
            check(c.index < 2u, "registr: volny slot po neuspesnem add() porad slouzi dalsimu add()");
            check(reg.isValid(c) && reg.get(c).value == 4 && Tracked::live == 2,
                "registr: po neuspesnem add() funguje pridavani dal");
        }
        check(Tracked::live == 0, "registr: po add() testech nezustal zadny objekt");
    }

    // Kontrakt vedlejsi tabulky k registru (HandleMap.h, Registr-4)
    void testHandleMap()
    {
        using GLibppTests::check;
        struct Tag;
        using H = Handle<Tag>;
        HandleMap<int, Tag> map;

        check(map.find(H{}) == nullptr && map.find(H{ 0, 0 }) == nullptr,
            "tabulka handlu: prazdna nezna zadny handle, ani vychozi");

        map.reserve(H{ 3, 0 });
        check(map.find(H{ 3, 0 }) == nullptr, "tabulka handlu: reserve() radek nepripoji");

        map.put(H{ 3, 1 }) = 30;
        map.put(H{ 1, 0 }) = 10;
        const auto& readOnly = map;
        check(map.find(H{ 3, 1 }) && *map.find(H{ 3, 1 }) == 30
            && readOnly.find(H{ 1, 0 }) && *readOnly.find(H{ 1, 0 }) == 10,
            "tabulka handlu: find() vrati hodnotu pripojenou k handlu");
        check(map.find(H{ 3, 0 }) == nullptr && map.find(H{ 3, 2 }) == nullptr
            && map.find(H{ 2, 0 }) == nullptr && map.find(H{ 4, 0 }) == nullptr,
            "tabulka handlu: jina generace, prazdny radek ani index za koncem se nenajdou");

        map.erase(H{ 3, 0 });
        check(map.find(H{ 3, 1 }) != nullptr, "tabulka handlu: erase() zastaralym handlem nic neodpoji");
        map.erase(H{});
        map.erase(H{ 9, 0 });

        map.put(H{ 3, 2 }) = 32;
        check(map.find(H{ 3, 1 }) == nullptr && map.find(H{ 3, 2 }) && *map.find(H{ 3, 2 }) == 32,
            "tabulka handlu: nova generace nahradi stareho vlastnika radku");

        int sum = 0, count = 0;
        map.forEach([&](int& v)
        {
            sum += v;
            ++count;
        });
        check(count == 2 && sum == 42, "tabulka handlu: forEach() projde prave pripojene hodnoty");

        map.erase(H{ 3, 2 });
        check(map.find(H{ 3, 2 }) == nullptr && map.find(H{ 1, 0 }) != nullptr,
            "tabulka handlu: erase() odpoji jen svuj radek");
        count = 0;
        map.forEach([&](int&) { ++count; });
        check(count == 1, "tabulka handlu: forEach() odpojeny radek preskoci");
    }

}

namespace GLibppTests
{

    void runDataStructTests()
    {
        section("ZeroAllocTripleBuffer");
        testTripleBufferProtocol();
        testTripleBufferAgainstModel();
        testTripleBufferTwoThreads();

        section("ZeroAllocStateHistory");
        testStateHistory();

        section("AtomicMailbox");
        testMailbox();
        testMailboxTwoThreads();

        section("RunState");
        testRunState();

        section("Handle");
        testHandle();

        section("StableRegistry");
        testRegistryBasics();
        testRegistryReset();
        testRegistryAddFailure();

        section("HandleMap");
        testHandleMap();
    }

}
