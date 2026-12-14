#pragma once

#include "RenderTargetDescriptor.h"
#include "Viewport.h"
#include "Color.h"
#include "DrawCommand.h"
#include "DrawListSource.h"
#include "DrawListSubmit.h"
// Krok snimku na okno nesaha; WindowWin32.h tu je jen proto, ze ho
// potrebuje DeviceBase.h a sam ho nevklada (backlog Build-3).
#include <format>         // WindowWin32.h pouziva std::format a neincluduje ho
#include "WindowWin32.h"
#include <cassert>
#include <cstddef>
#include <cstdint>
#include <iterator>
#include <memory>
#include <new>
#include <stdexcept>
#include <string>
// Backend Common
#include "DeviceContext.h"
#include "DeviceBase.h"
#include "DeviceTargetBase.h"

#include "ResourceManager.h"
#include "Log.h"
#include "LogicSnapshot.h"
#include "ZeroAllocStateHistory.h"
#include "SnapshotInterpolation.h"

namespace GLibpp::Render {

    // Co krok snimku zjistil. Sam nic nevypisuje ani nepocita - diagnostiku
    // z toho dela ten, kdo krok vola (smycka v Rendereru).
    struct FrameStepInfo {
        // poradi kroku od vytvoreni FramePipeline; prvni krok ma 1
        uint32_t frameIndex = 0;

        // Neorezana alfa interpolace (Core::SnapshotPair::alphaRaw): > 1
        // znamena, ze dalsi stav od logiky neprisel vcas a snimek se opakuje,
        // < 0, ze vizualni cas lezi pred nejstarsim stavem v historii.
        // Dokud od logiky nic neprislo (kresli se vychozi stav hry) a s
        // jedinym stavem je 1.
        double alphaRaw = 1.0;
    };

    // Jeden snimek jako krok: prijme od logiky novy stav, vybere a slozi stav
    // pro zadany cas, necha hru postavit draw list a prehraje ho do zarizeni.
    // Vysledkem je obraz v barevnem targetu (frameInfo().framebuffer).
    //
    // Krok nema vlastni hodiny, na nic neceka a nesaha na okno: cas dostava
    // parametrem a obraz na obrazovku posila az volajici (device.present).
    // Proto jde volat i z testu bez okna a s vymyslenym casem. Hodiny, cekani
    // na obrazovku, titulek okna a vypisy patri smycce (Renderer::runLoop).
    //
    // Vlakna: cely objekt patri vlaknu vykreslovani - konstruktor (vytvari
    // targety v zarizeni), uploadResources, resize, step i frameInfo. Za behu
    // ho tak vytvari Renderer na render vlakne; v testu je vsechno na jednom.
    // Zarizeni, uloziste assetu, hra i buffer stavu musi FramePipeline prezit.
    template <typename Device, typename Game>
        requires DrawListSource<Game>
    class FramePipeline {

    public:

        using State = typename Game::State;
        using Snapshot = Core::LogicSnapshot<State>;
        using SnapshotBuffer = Core::LogicSnapshotBuffer<State>;

        // ---- ladeni snapshot interpolace ----
        // rezerva: o kolik logickych tiku se vizualni cas drzi za simulaci.
        // Vetsi hodnota = odolnost proti pozde prichozimu publishi (t > 1 ->
        // opakovany snimek = mikrozaskub); cena = (k - 1) x 16,7 ms latence navic.
        static constexpr double kInterpDelayTicks = 2.0;

        // hloubka okna historie stavu: (N - 1) tiku musi pokryt rezervu, aby vzdy
        // existoval par stavu obklopujici visualTime -> strop(rezervy) + 1.
        // Odvozuje se automaticky - pri zmene kInterpDelayTicks se prizpusobi.
        static constexpr size_t kInterpHistoryDepth =
            static_cast<size_t>(kInterpDelayTicks)
            + ((kInterpDelayTicks > static_cast<double>(static_cast<size_t>(kInterpDelayTicks))) ? 1u : 0u) // strop
            + 1u;
        static_assert(static_cast<double>(kInterpHistoryDepth - 1) >= kInterpDelayTicks,
            "okno historie musi pokryvat interpolacni rezervu");

    private:

        // Alokace pri startu: nepovedena alokace je selhani prostredi, ktere
        // ma rict, co a kde selhalo (CLAUDE.md) - holy std::bad_alloc by do
        // hlaseni aplikace prinesl jen "bad allocation". DrawList se vraci
        // jako prvalue (bez kopie i presunu - DrawList nejde kopirovat).
        static DrawList allocateDrawList(size_t capacity)
        {
            try { return DrawList(capacity); }
            catch (const std::bad_alloc&) {
                throw std::runtime_error("vykreslovani: draw list pro " + std::to_string(capacity)
                                         + " commandu se nepodarilo alokovat (drawListCapacity hry)");
            }
        }

        static std::unique_ptr<MeshDrawItem[]> allocateArena(size_t capacity)
        {
            try { return std::make_unique<MeshDrawItem[]>(capacity); }
            catch (const std::bad_alloc&) {
                throw std::runtime_error("vykreslovani: arenu davek pro " + std::to_string(capacity)
                                         + " instanci se nepodarilo alokovat");
            }
        }

        using LogicStateHistory = Core::ZeroAllocStateHistory<Snapshot, kInterpHistoryDepth>;

        Device& device;

        // kanonicke uloziste assetu - vlastni ho hostitel, plni hra; tady se z nej cte
        // a uploadResources ho zmrazi
        Assets::ResourceManager& resources;

        // hra: stavi draw list kazdeho snimku; po startu vykreslovani se nemeni
        const Game& game;

        SnapshotBuffer& logicStates;

        // delka jednoho kroku logiky v sekundach
        double fixedDelta;

        // targety okna vlastni FramePipeline - jsou to stavy vykreslovani, ne assety
        TargetHandle framebufferHandle;
        TargetHandle depthbufferHandle;
        Viewport viewport;

        // poslednich par stavu od logiky (nejnovejsi ma stari 0)
        LogicStateHistory history;

        // stav, ktery se kresli; dokud od logiky nic neprislo, vychozi stav hry
        State stateInterpolated{};

        uint32_t frameIndex = 0;

        // uploadResources uz probehlo (hlida poradi volani)
        bool uploaded = false;

        // preteceni draw listu uz bylo nahlaseno (hlasi se jen prvni)
        bool overflowReported = false;
        // co si prehrani drzi mezi snimky: chyby hry, ktere uz nahlasilo
        // (jednou za beh), a nepovedene zmeny rozmeru obrazu zachyceni
        SubmitState submitState;

        // POZOR na poradi: batchArena se v konstruktoru alokuje podle
        // drawList.capacity(), proto musi byt drawList deklarovany pred ni.
        //
        // command list - plni ho hra (buildDrawList), prehrava se do zarizeni.
        // Kapacitu urcuje hra (drawListCapacity, nejhorsi pripad jejiho
        // snimku) jednou v konstruktoru; za behu se nealokuje. Pri preteceni
        // v Debug zastavi assert, v Release se commandy navic zahodi a step
        // to jednou nahlasi.
        DrawList drawList;

        // arena davky: souvisly run DrawMesh commandu se rozbali do instanci
        // pro jedno volani backendu. Kapacita = kapacita command listu, takze
        // se kazdy run vejde cely (delsi by submitDrawList rozdelil do vice
        // davek). Alokuje se jednou s draw listem, za behu uz ne.
        std::unique_ptr<MeshDrawItem[]> batchArena;

    public:

        // Vytvori barevny a hloubkovy target o rozmeru width x height. Kdyz
        // target vzniknout nemuze (nulovy rozmer, dosla pamet, Windows
        // odmitne DIB sekci), vyhodi vyjimku - je to selhani pri startu.
        // logicHz je frekvence kroku logiky; casy stavu (LogicSnapshot::tickTime)
        // a cas predavany do step() musi mit spolecny pocatek.
        // Jednou se tu zepta hry na kapacitu draw listu (drawListCapacity)
        // a alokuje draw list i arenu davek; pozdeji uz nealokuje nic.
        // Kdyz se alokace nepovede, vyhodi std::runtime_error s kapacitou
        // (selhani prostredi pri startu, viz CLAUDE.md).
        FramePipeline(Device& device, Assets::ResourceManager& resources, const Game& game,
                      SnapshotBuffer& logicStates, double logicHz, uint32_t width, uint32_t height)
            : device(device)
            , resources(resources)
            , game(game)
            , logicStates(logicStates)
            , fixedDelta(1.0 / logicHz)
            , viewport{ 0, 0, width, height }
            , drawList(allocateDrawList(game.drawListCapacity()))
            , batchArena(allocateArena(drawList.capacity()))
        {
            assert(drawList.capacity() > 0 && "hra musi mit drawListCapacity() aspon 1");

            framebufferHandle = device.targetCreate(RenderTargetDescriptor::FramebufferRGBA32bit(width, height));
            depthbufferHandle = device.targetCreate(RenderTargetDescriptor::Depthbuffer32F(width, height));
        }

        // drzi odkazy a velka pole - kopie nedava smysl
        FramePipeline(const FramePipeline&) = delete;
        FramePipeline& operator=(const FramePipeline&) = delete;

        // Zmrazi uloziste assetu (dalsi registrace uz neni dovolena) a nahraje
        // vsechny meshe a textury do zarizeni. Vola se prave jednou, pred
        // prvnim step(), na vlakne vykreslovani (u GL backendu tu bude aktivni
        // context); backend si z kanonickych dat postavi vlastni residency.
        // Druhe volani by assety nahralo podruhe - v Debug assert.
        // Kdyz zarizeni asset nahrat nemuze, vyhodi vyjimku (selhani pri startu).
        void uploadResources()
        {
            assert(!uploaded && "uploadResources se vola prave jednou");
            uploaded = true;

            resources.freeze();
            resources.meshForEach([&](Assets::MeshHandle h, const Geometry::Mesh& m) { device.meshRegister(h, m); });
            resources.textureForEach([&](Assets::TextureHandle h, const Assets::TextureData& t) { device.textureRegister(h, t); });
        }

        // Zmeni rozmer obou targetu i viewportu; handly zustavaji stejne.
        // Vrati true, kdyz maji oba targety novy rozmer.
        // Nulovy rozmer (minimalizovane okno) se ignoruje a vrati false.
        // Kdyz zarizeni nektery target zmenit nedokaze (selhani nahlasi samo),
        // zustane ten target s puvodnim rozmerem a handly se nemeni. Povedeny
        // target se pak vrati na rozmer nepovedeneho: zarizeni hloubku
        // nesouhlasneho rozmeru nepripoji, takze by se kreslilo bez depth
        // testu. Oba targety i viewport tak zustanou ve stare velikosti a
        // znovu se to zkusi az pri dalsi zmene velikosti okna. Kdyby selhalo
        // i to vraceni, viewport se zmensi na cast spolecnou obema targetum
        // (kresli se pak bez hloubky, dokud se velikost znovu nezmeni).
        bool resize(uint32_t width, uint32_t height)
        {
            if (width == 0 || height == 0) return false;
            const bool colorOk = device.targetResize(framebufferHandle, width, height) != TARGET_INVALID;
            const bool depthOk = device.targetResize(depthbufferHandle, width, height) != TARGET_INVALID;
            if (colorOk && depthOk)
            {
                viewport.resize(width, height);
                return true;
            }

            if (colorOk != depthOk)
            {
                // rozmer bokem - zmena rozmeru prestavi objekt targetu
                const auto& failed = device.targetGet(colorOk ? depthbufferHandle : framebufferHandle).descriptor;
                const uint32_t oldWidth = failed.width;
                const uint32_t oldHeight = failed.height;
                device.targetResize(colorOk ? framebufferHandle : depthbufferHandle, oldWidth, oldHeight);
            }

            const auto& color = device.targetGet(framebufferHandle).descriptor;
            const auto& depth = device.targetGet(depthbufferHandle).descriptor;
            viewport.resize(color.width < depth.width ? color.width : depth.width,
                            color.height < depth.height ? color.height : depth.height);
            return false;
        }

        // Kam se kresli a jak velky je obraz - totez, co dostava hra pri
        // stavbe snimku. Volajici podle toho posila obraz na obrazovku.
        FrameInfo frameInfo() const
        {
            return FrameInfo{ framebufferHandle, depthbufferHandle, viewport };
        }

        // Jeden snimek pro okamzik now (sekundy od spolecneho pocatku hodin,
        // stejne jako LogicSnapshot::tickTime):
        //
        //  1. Kdyz logika od minuleho kroku publikovala, zaradi do historie
        //     jeji NEJNOVEJSI stav; publikace mezi tim se preskoci (tak
        //     funguje triple buffer). Bez noveho stavu se historie nemeni.
        //  2. Vizualni cas = now - kInterpDelayTicks kroku logiky. Z historie
        //     vybere dva sousedni stavy kolem nej a slozi je pres Slerp
        //     (Core::selectSnapshotPair, kontrakt je u ni): uvnitr okna
        //     historie stav odpovidajici vizualnimu casu, za nejnovejsim
        //     stavem presne nejnovejsi, pred nejstarsim presne nejstarsi.
        //     Michaji se jen stavy, ktere skutecne prisly; jediny stav se
        //     pouzije tak, jak je, a bez stavu se kresli vychozi stav hry.
        //  3. Hra ze stavu postavi draw list (dostane prazdny seznam a
        //     frameInfo()) a ten se prehraje do zarizeni. Commandy nad
        //     kapacitu (drawListCapacity hry) jsou chyba hry: v Debug
        //     assert, v Release se zahodi, prehraje se, co se veslo, a prvni
        //     takovy snimek se nahlasi (Core::Log).
        //
        // Na obrazovku nic neposila a neceka. Vraci, co zjistil.
        // Predpoklad: uploadResources uz probehlo (v Debug assert) - bez nej
        // zarizeni assety nezna a kresleni se tise preskoci.
        FrameStepInfo step(double now)
        {
            assert(uploaded && "step az po uploadResources");

            FrameStepInfo info;
            info.frameIndex = ++frameIndex;

            if (logicStates.update_reader())
            {
                // z triple bufferu posledni neprecteny stav; nejstarsi z historie vypadne
                history.advance_and_load_current(logicStates.get_read_buffer());
            }

            const double visualTime = now - fixedDelta * kInterpDelayTicks;

            if (history.size() > 0)
            {
                const Core::SnapshotPair pick = Core::selectSnapshotPair(
                    history,
                    [](const Snapshot& s) { return s.tickTime; },
                    visualTime);

                info.alphaRaw = pick.alphaRaw;

                const Snapshot& older = history.get(pick.olderAge);
                const Snapshot& newer = history.get(pick.newerAge);

                if (pick.olderAge == pick.newerAge)
                {
                    // jediny stav v historii - neni co interpolovat
                    stateInterpolated = newer.state;
                }
                else
                {
                    // interpolaci dodava typ stavu (skryty friend, ADL)
                    stateInterpolated = Slerp(older.state, newer.state, static_cast<float>(pick.alpha));
                }
            }

            auto ctx = device.createContext();
            ctx.frameIndex = info.frameIndex;

            drawList.reset();
            game.buildDrawList(drawList, stateInterpolated, frameInfo());

            // hra emitovala vic, nez se vejde: v Debug uz to zastavil assert,
            // v Release se prehraje, co se veslo, a nahlasi se to jednou za beh
            if (drawList.dropped() > 0 && !overflowReported)
            {
                overflowReported = true;
                Core::Log::error("snimek %u: hra vytvorila vic commandu, nez se vejde do draw listu "
                                 "(kapacita %zu, zahozeno %zu) - zvys drawListCapacity hry; "
                                 "dalsi preteceni se nehlasi",
                                 static_cast<unsigned>(info.frameIndex), drawList.capacity(), drawList.dropped());
            }

            // prehrani vcetne slucovani souvislych useku DrawMesh do davek
            // (DrawListSubmit.h, kontrakt je u deklarace)
            Render::submitDrawList(device, ctx, drawList.begin(), drawList.end(),
                                   resources, batchArena.get(), drawList.capacity(), submitState);

            return info;
        }
    };

}
