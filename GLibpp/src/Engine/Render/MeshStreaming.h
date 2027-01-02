#pragma once

#include "Contract.h"
#include "Log.h"
#include "MeshData.h"
#include "ResourceHandles.h"
#include "ResourceManager.h"
#include "SpscQueue.h"

#include <algorithm>
#include <cassert>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <exception>
#include <optional>
#include <semaphore>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace GLibpp::Render
{

    // Streamovani siti (backlog Streaming-20): obsah mist, ktera hra zaregistrovala v
    // setup (ResourceManager::meshRegisterStreamed), se za behu nahrava a uvolnuje. Cesta
    // je stejna jako u textur (TextureStreaming.h), ma ale vlastni pracovni vlakno, aby
    // sit necekala na dekodovani velkych obrazku:
    //
    //   vlakno logiky   beginStep, load, release, isReady   (hra, Host::LogicStep::meshes)
    //        |  fronta pozadavku
    //   pracovni vlakno MeshStreamer::workOne               (zdroj mista, nahrani na kartu)
    //        |  fronta vysledku
    //   render vlakno   MeshStreamer::applyResults          (zapojeni a uvolneni mezi snimky)
    //        |  fronta zprav (pripraveno / selhalo)
    //   vlakno logiky   beginStep
    //
    // Sit nema nahradni obsah, prazdne misto se nekresli. Hra proto sama rozhoduje, co
    // kreslit, dokud isReady vraci false. Pusteni ma jedno pravidlo: kresleny mesh se
    // nejdriv prestane kreslit a release se zavola az po RenderSettings::interpolationDelay + 1
    // krocich (nejvys 9). Obraz je o tolik pozadu, drive by v nem mesh na chvili chybel.
    //
    // Streamovana sit nesmi mit vlastni hodnoty vrcholu (MeshData::custom), takze s ni nejde
    // posouvat povrch (Material::displacement).
    //
    // Nahravat site umi jen backend s nahravacem (Backend::MeshUploader, dnes Direct3D 12).
    // S jinym zustanou mista prazdna a jednou se to ohlasi.
    //
    // Selhani (zdroj vyhodi vyjimku nebo da neplatna data, dosla pamet) se ohlasi, misto
    // zustane prazdne a znovu se k nacteni prijme po kRetryDelaySeconds, s kazdym dalsim
    // selhanim v rade dvakrat pozdeji. Cizi handle je chyba programatora (Core/Contract.h).
    class MeshStreaming
    {

        template <typename Backend> friend class MeshStreamer;

    public:

        // kapacita front pozadavku, vysledku a zprav
        static constexpr size_t kQueueCapacity = 256;

        static constexpr double kRetryDelaySeconds = 2.0;
        static constexpr uint32_t kRetryMaxDoublings = 5;

        // resources musi streaming prezit
        explicit MeshStreaming(const Assets::ResourceManager& resources)
            : resources(resources), requests(kQueueCapacity), outcomes(kQueueCapacity)
        {
        }

        MeshStreaming(const MeshStreaming&) = delete;
        MeshStreaming& operator=(const MeshStreaming&) = delete;

        // ---- vlakno logiky ----

        // Na zacatku kazdeho kroku (vola LogicPipeline): prevezme zpravy z vykreslovani a
        // odpocita odstup po selhani. dt = delka kroku v sekundach.
        void beginStep(double dt)
        {
            for (Wanted& slot : wantedSlots)
            {
                if (slot.retryIn > 0)
                {
                    --slot.retryIn;
                }
            }
            if (repeatRequests) [[unlikely]]
            {
                repeatWanted();
            }
            Outcome outcome;
            while (outcomes.tryPop(outcome))
            {
                Wanted& slot = wanted(outcome.slot);
                if (!slot.loaded || slot.seq != outcome.seq)
                {
                    continue;   // hra mezitim rekla jinak
                }
                if (outcome.ready)
                {
                    slot.ready = true;
                    slot.failStreak = 0;
                    continue;
                }
                slot.loaded = false;
                const uint32_t doublings = std::min(slot.failStreak, kRetryMaxDoublings);
                slot.retryIn = stepsFor(kRetryDelaySeconds * double(1u << doublings), dt);
                ++slot.failStreak;
            }
        }

        // Vykreslovani zacina znovu s prazdnymi misty: nic neni pripravene a co hra chce,
        // se v pristich krocich vyzada znovu. Jen kdyz zadny MeshStreamer neexistuje.
        void restart()
        {
            Request request;
            while (requests.tryPop(request))
            {
            }
            Outcome outcome;
            while (outcomes.tryPop(outcome))
            {
            }
            for (Wanted& slot : wantedSlots)
            {
                slot.ready = false;
                slot.retryIn = 0;   // selhani patrila predchozimu backendu
                slot.failStreak = 0;
                slot.repeat = slot.loaded;
                repeatRequests = repeatRequests || slot.loaded;
            }
        }

        // Misto ma dostat obsah ze sveho zdroje. Opakovane volani nic neposle a vrati true.
        // false = nic se nezmenilo (plna fronta, odstup po selhani), zkusit v dalsim kroku.
        bool load(Assets::MeshHandle slot)
        {
            if (!checkSlot(slot, "load"))
            {
                return false;
            }
            Wanted& state = wanted(slot);
            if (state.loaded)
            {
                return true;
            }
            if (state.retryIn > 0 || !send(state, true))
            {
                return false;
            }
            state.loaded = true;
            return true;
        }

        // Misto ma obsah pustit; kdy ho volat, rika uvod tridy. false = plna fronta, nic se
        // nezmenilo.
        bool release(Assets::MeshHandle slot)
        {
            if (!checkSlot(slot, "release"))
            {
                return false;
            }
            Wanted& state = wanted(slot);
            state.failStreak = 0;
            if (!state.loaded)
            {
                return true;
            }
            if (!send(state, false))
            {
                return false;
            }
            state.loaded = false;
            state.ready = false;
            return true;
        }

        // Ma misto podle posledniho load / release obsah mit?
        bool isLoadRequested(Assets::MeshHandle slot) const
        {
            return slot.index < wantedSlots.size() && wantedSlots[slot.index].loaded;
        }

        // Je obsah v backendu a da se kreslit? Po release hned false.
        bool isReady(Assets::MeshHandle slot) const
        {
            return slot.index < wantedSlots.size() && wantedSlots[slot.index].ready;
        }

        // ---- pracovni vlakno (pres MeshStreamer) ----

        void waitForWork(std::chrono::milliseconds timeout) noexcept
        {
            (void)workAvailable.try_acquire_for(timeout);
        }

        void wake() noexcept
        {
            workAvailable.release();
        }

    private:

        struct Request
        {
            Assets::MeshHandle slot = Assets::MESH_HANDLE_INVALID;
            bool load = false;
            uint32_t seq = 0;   // poradove cislo pozadavku mista
        };

        struct Outcome
        {
            Assets::MeshHandle slot = Assets::MESH_HANDLE_INVALID;
            uint32_t seq = 0;
            bool ready = false;   // false = selhalo
        };

        struct Wanted
        {
            Assets::MeshHandle slot = Assets::MESH_HANDLE_INVALID;
            uint32_t seq = 0;
            bool loaded = false;
            bool ready = false;
            bool repeat = false;       // po restart() pozadavek poslat znovu
            uint32_t retryIn = 0;      // kroku do dalsiho pokusu po selhani
            uint32_t failStreak = 0;   // selhani v rade
        };

        bool send(Wanted& state, bool load)
        {
            Request request{ state.slot, load, state.seq + 1 };
            if (!requests.tryPush(request))
            {
                return false;
            }
            state.seq += 1;
            state.repeat = false;
            workAvailable.release();
            return true;
        }

        void repeatWanted()
        {
            for (Wanted& slot : wantedSlots)
            {
                if (slot.repeat && !send(slot, true))
                {
                    return;   // zbytek v dalsim kroku
                }
            }
            repeatRequests = false;
        }

        static uint32_t stepsFor(double seconds, double dt) noexcept
        {
            constexpr double kMostSteps = 4.0e9;
            const double steps = dt > 0.0 ? std::round(seconds / dt) : 1.0;
            return static_cast<uint32_t>(std::clamp(steps, 1.0, kMostSteps));
        }

        bool checkSlot(Assets::MeshHandle slot, const char* call) noexcept
        {
            if (resources.meshIsStreamed(slot)) [[likely]]
            {
                return true;
            }
            if (!misuseReported)
            {
                misuseReported = true;
                Core::Log::error("streaming siti: %s s handlem, ktery neni streamovane misto - volani se preskoci; dalsi takove se nehlasi", call);
            }
            GLIBPP_CONTRACT_ASSERT(false, "MeshStreaming: handle neni streamovane misto (meshRegisterStreamed)");
            return false;
        }

        Wanted& wanted(Assets::MeshHandle slot)
        {
            if (wantedSlots.size() <= slot.index)
            {
                wantedSlots.resize(size_t(slot.index) + 1);
            }
            wantedSlots[slot.index].slot = slot;
            return wantedSlots[slot.index];
        }

        const Assets::ResourceManager& resources;
        Core::SpscQueue<Request> requests;    // logika -> pracovni vlakno
        Core::SpscQueue<Outcome> outcomes;    // render -> logika

        // jen vlakno logiky
        std::vector<Wanted> wantedSlots;
        bool repeatRequests = false;
        bool misuseReported = false;

        std::counting_semaphore<> workAvailable{ 0 };
    };

    // Nahravac siti backendu (Backend::MeshUploader):
    //   Uploader() noexcept                                vznika na pracovnim vlakne
    //   Staged Uploader::stage(const MeshData&)            pracovni vlakno, vrati se, az je
    //                                                      sit na karte cela; selhani hazi
    //   Staged je presouvatelny a ma vychozi konstruktor; co nezapojeny drzi, uvolni sam
    //   bool Backend::meshAttach(h, Staged&&)              render vlakno, mezi snimky
    template <typename Backend>
    concept StreamsMeshes = requires { typename Backend::MeshUploader; };

    // Backend, ktery site za behu nahravat neumi.
    struct NoMeshUploader
    {
        struct Staged
        {
        };

        Staged stage(const Geometry::MeshData&)
        {
            throw std::runtime_error("backend neumi site nahravat za behu");
        }
    };

    template <typename Backend>
    struct MeshUploaderOf
    {
        using type = NoMeshUploader;
    };

    template <StreamsMeshes Backend>
    struct MeshUploaderOf<Backend>
    {
        using type = typename Backend::MeshUploader;
    };

    // Pracovni a render vlakno streamovani siti pro dany backend; vlastni ho hostitel.
    // workOne vola jedine pracovni vlakno, applyResults jedine render vlakno.
    template <typename Backend>
    class MeshStreamer
    {

        using Uploader = typename MeshUploaderOf<Backend>::type;
        using Staged = decltype(std::declval<Uploader&>().stage(std::declval<const Geometry::MeshData&>()));

    public:

        explicit MeshStreamer(MeshStreaming& streaming)
            : streaming(streaming), results(MeshStreaming::kQueueCapacity)
        {
        }

        MeshStreamer(const MeshStreamer&) = delete;
        MeshStreamer& operator=(const MeshStreamer&) = delete;

        // Zpracuje jeden pozadavek. false = nebylo co delat nebo je fronta vysledku plna
        // (vysledek se drzi a posle pristim volanim). Nikdy nevyhodi.
        bool workOne() noexcept
        {
            if (pendingFull)
            {
                if (!results.tryPush(pending))
                {
                    return false;
                }
                pendingFull = false;
                return true;
            }
            MeshStreaming::Request request;
            if (!streaming.requests.tryPop(request))
            {
                return false;
            }
            Result result;
            result.slot = request.slot;
            result.seq = request.seq;
            result.kind = request.load ? prepare(request.slot, result.staged) : Kind::Released;
            if (!results.tryPush(result))
            {
                pending = std::move(result);
                pendingFull = true;
            }
            return true;
        }

        void waitForWork(std::chrono::milliseconds timeout) noexcept
        {
            streaming.waitForWork(timeout);
        }

        void wake() noexcept
        {
            streaming.wake();
        }

        // Mezi snimky: zapoji nejvys maxUploads siti a provede pusteni v poradi, v jakem
        // prisly. Vrati pocet zapojenych.
        uint32_t applyResults(Backend& backend, uint32_t maxUploads) noexcept
        {
            uint32_t uploads = 0;
            Result result;
            while (uploads < maxUploads && !streaming.outcomes.full() && results.tryPop(result))
            {
                bool ready = false;
                if constexpr (StreamsMeshes<Backend>)
                {
                    if (result.kind == Kind::Loaded)
                    {
                        ready = backend.meshAttach(result.slot, std::move(result.staged));
                        ++uploads;
                    }
                    if (!ready)
                    {
                        backend.meshEvict(result.slot);
                    }
                }
                if (result.kind != Kind::Released)
                {
                    MeshStreaming::Outcome outcome{ result.slot, result.seq, ready };
                    (void)streaming.outcomes.tryPush(outcome);   // misto overila podminka smycky
                }
            }
            return uploads;
        }

    private:

        enum class Kind : uint8_t
        {
            Released,
            Loaded,
            Failed,
        };

        struct Result
        {
            Kind kind = Kind::Released;
            Assets::MeshHandle slot = Assets::MESH_HANDLE_INVALID;
            uint32_t seq = 0;
            Staged staged;
        };

        Kind prepare(Assets::MeshHandle slot, Staged& staged) noexcept
        {
            try
            {
                if constexpr (StreamsMeshes<Backend>)
                {
                    const Geometry::MeshData mesh = streaming.resources.meshSource(slot)();
                    if (!mesh.isValid())
                    {
                        throw std::runtime_error("zdroj dal neplatna data");
                    }
                    if (!uploader)
                    {
                        uploader.emplace();
                    }
                    staged = uploader->stage(mesh);
                    return Kind::Loaded;
                }
                else if (!std::exchange(unsupportedReported, true))
                {
                    Core::Log::warning("streaming siti: backend je neumi nahravat za behu, zustanou prazdne");
                }
            }
            catch (const std::exception& error)
            {
                Core::Log::warning("streaming siti: misto %u se nenahralo (%s), zkusi se znovu", unsigned(slot.index), error.what());
            }
            catch (...)
            {
                Core::Log::warning("streaming siti: misto %u se nenahralo (neznama vyjimka), zkusi se znovu", unsigned(slot.index));
            }
            return Kind::Failed;
        }

        MeshStreaming& streaming;
        std::optional<Uploader> uploader;   // jen pracovni vlakno; zanika az po vysledcich
        Core::SpscQueue<Result> results;    // pracovni vlakno -> render

        // jen pracovni vlakno
        Result pending;
        bool pendingFull = false;
        bool unsupportedReported = false;
    };

}
