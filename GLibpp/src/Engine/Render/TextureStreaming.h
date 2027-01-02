#pragma once

#include "PreparedTexture.h"
#include "TextureUpload.h"
#include "ResourceManager.h"
#include "ResourceHandles.h"
#include "SpscQueue.h"
#include "Contract.h"
#include "Log.h"

#include <algorithm>
#include <cassert>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <exception>
#include <functional>
#include <optional>
#include <semaphore>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace GLibpp::Render
{

    // Streamovani textur (backlog Streaming-12, Streaming-13): obsah mist,
    // ktera hra zaregistrovala v setup (ResourceManager::textureRegisterStreamed),
    // se za behu nahrava a uvolnuje. Dve tridy: TextureStreaming je strana
    // logiky (nezavisla na backendu - hra ji dostava v LogicStep), a
    // TextureStreamer<Backend> (nize) pracovni a render vlakno. Cesta vede pres
    // tri vlakna jednim smerem:
    //
    //   vlakno logiky   beginStep, load, release, isReady (hra, Host::LogicStep::textures)
    //        |  fronta pozadavku
    //   pracovni vlakno TextureStreamer::workOne   (cteni a dekodovani souboru,
    //        |  fronta vysledku                     filtracni urovne, nahrani do
    //        |                                      backendu - TextureUpload.h)
    //   render vlakno   TextureStreamer::applyResults(backend)
    //        |  fronta selhani a zapojeni          (zapojeni nahraneho / uvolneni
    //        |                                      mezi snimky, bez cekani)
    //   vlakno logiky   beginStep                  (selhani -> misto znovu nacitatelne)
    //
    // Ctvrta fronta vede zpet: render vlakno posila zpracovane vysledky (cesta,
    // zbytky nahrani, obsah vyndany z backendu) pracovnimu vlaknu, ktere je
    // uvolni - render strana tak na halde nic nealokuje ani neuvolnuje (Chyba-23).
    //
    // Pozadavky tehoz mista dorazi do backendu v poradi, v jakem je hra
    // rekla. Zadne vlakno na jine neceka - logika ani vykreslovani nikdy
    // (plna fronta = "zkus pristi krok"), pracovni vlakno jen samo na sebe
    // (spi, kdyz neni prace).
    //
    // Hra rika, co chce: load opakovane se stejnou cestou je zadarmo (nic se
    // neposle), takze ho smi volat kazdy krok. Dokud misto obsah nema, kresli
    // se jeho nahradni textura (vaze ji prehravani draw listu, DrawListSubmit.h)
    // - na pripravenost se hra nepta. Kolik mist ma obsah naraz (pamet),
    // urcuje hra tim, co nacita.
    //
    // Chyby: soubor, ktery nejde nacist, nebo backend, ktery texturu
    // nenahraje, je chyba prostredi za behu - nahlasi se (Core::Log), misto
    // zustane BEZ obsahu (kresli se nahradni, i kdyz predtim melo jiny obsah)
    // a logika ho po kRetryDelaySeconds znovu prijme k nacteni (dalsi
    // prilezitost; do te doby load vraci false). Volani load / release s
    // handlem, ktery neni streamovane misto, je chyba programatora
    // (Core/Contract.h): nahlasi se jednou, Debug assert, Release se preskoci.
    //
    // Neslibuje: pozadavek, ktery uz pracovni vlakno zacalo zpracovavat, se
    // dokonci, i kdyz ho hra mezitim zrusila (nacte se a vzapeti uvolni);
    // zastaveni programu pocka na rozdelane nacteni (backlog Streaming-13).
    class TextureStreaming
    {
        template <typename Backend> friend class TextureStreamer;
    public:

        // nacte soubor do kanonickych dat; selhani = vyjimka (std::exception)
        using Loader = std::function<Assets::TextureData(const std::string& path)>;

        // kapacita front pozadavku, vysledku a selhani (fronta k uvolneni ma dvojnasobek)
        static constexpr size_t kQueueCapacity = 256;

        // po selhani se misto nepujde nacist tolik sekund casu logiky;
        // kazde dalsi selhani v rade odstup zdvojnasobi, nejvys
        // kRetryMaxDoublings-krat (~1 min) - trvale selhani
        // (rozbity backend, chybejici soubor) tak nezahlti disk ani hlaseni.
        // Rada konci, kdyz hra misto pusti (release).
        static constexpr double kRetryDelaySeconds = 2.0;
        static constexpr uint32_t kRetryMaxDoublings = 5;

        // resources musi prezit streaming; cist se z nich smi jen
        // streamovana mista a jejich nahradni textury (po setup se nemeni)
        TextureStreaming(const Assets::ResourceManager& resources, Loader loader)
            : resources(resources), loader(std::move(loader)),
              requests(kQueueCapacity), failures(kQueueCapacity), attached(2 * kQueueCapacity)   // i kdyz logika zrovna stoji, vejdou se zpravy o vsem, co je na ceste
        {
        }

        TextureStreaming(const TextureStreaming&) = delete;
        TextureStreaming& operator=(const TextureStreaming&) = delete;

        // ---- vlakno logiky ----

        // Na zacatku kazdeho kroku logiky (vola LogicPipeline pred Game::update):
        // prevezme hlaseni o selhani a odpocita odstup pred dalsim pokusem.
        // dt = delka kroku v sekundach, pro kazdy krok stejna.
        void beginStep(double dt)
        {
            // nejdriv odstup (nove selhani se v kroku, kdy prislo, neodecita)
            for (Wanted& w : wantedSlots)
            {
                if (w.retryIn > 0)
                {
                    --w.retryIn;
                }
            }

            if (repeatRequests) [[unlikely]]
            {
                repeatWanted();
            }

            Attached done;
            while (attached.tryPop(done))
            {
                Wanted& w = wanted(done.slot);
                w.ready = w.loaded && w.seq == done.seq;
            }

            Failure f;
            while (failures.tryPop(f))
            {
                Wanted& w = wanted(f.slot);
                // selhani starsiho pozadavku nerusi novejsi (hra mezitim rekla jinak)
                if (w.loaded && w.seq == f.seq)
                {
                    w.loaded = false;
                    w.path.clear();
                    const uint32_t doublings = std::min(w.failStreak, kRetryMaxDoublings);
                    w.retryIn = stepsFor(kRetryDelaySeconds * double(1u << doublings), dt);
                    ++w.failStreak;
                }
            }
        }

        // Vykreslovani zacina znovu s jinym backendem, ktery ma vsechna mista
        // prazdna: obsah, ktery hra chce, se v pristich krocich vyzada znovu.
        // Vola se, jen kdyz stary TextureStreamer uz zanikl a novy jeste neni.
        void restart()
        {
            Request request;
            while (requests.tryPop(request))
            {
            }
            Failure failure;
            while (failures.tryPop(failure))
            {
            }
            Attached done;
            while (attached.tryPop(done))
            {
            }
            for (Wanted& w : wantedSlots)
            {
                w.ready = false;
                w.retryIn = 0;   // selhani patrila predchozimu backendu
                w.failStreak = 0;
                w.repeat = w.loaded;
                repeatRequests = repeatRequests || w.loaded;
            }
        }

        // Misto ma dostat obsah ze souboru `path`. Stejne volani znovu (dokud
        // misto nebylo pusteno a nacteni neselhalo) nic neposle a vrati true;
        // jina cesta obsah vymeni. false = nic se nezmenilo - fronta je plna,
        // nebo misto ceka na dalsi pokus po selhani; hra to zkusi v pristim
        // kroku (stejne volani). Alokuje jen pri prijeti pozadavku (kopie
        // cesty) a pri prvnim volani pro misto; odmitnute a opakovane ne.
        bool load(Assets::TextureHandle slot, const std::string& path)
        {
            if (!checkSlot(slot, "load"))
            {
                return false;
            }
            Wanted& w = wanted(slot);
            if (w.loaded && w.path == path)
            {
                return true;
            }
            if (w.retryIn > 0)
            {
                return false;
            }
            if (requests.full())
            {
                return false;   // driv nez kopie cesty: hra to zkousi kazdy krok
            }

            [[maybe_unused]] const bool pushed = requests.tryPush(Request{ slot, true, w.seq + 1, path });
            assert(pushed && "jediny producent: misto ve fronte jen pribyva");
            w.seq += 1;
            w.loaded = true;
            w.ready = false;
            w.repeat = false;
            w.path = path;
            workAvailable.release();
            return true;
        }

        // Misto ma obsah pustit (kresli se zase nahradni textura). Misto bez
        // obsahu se nemeni a vrati true. false = fronta je plna, nic se
        // nezmenilo - zkusit v pristim kroku.
        bool release(Assets::TextureHandle slot)
        {
            if (!checkSlot(slot, "release"))
            {
                return false;
            }
            Wanted& w = wanted(slot);
            w.failStreak = 0;   // hra misto pustila - rada selhani konci
            if (!w.loaded)
            {
                return true;
            }

            if (requests.full())
            {
                return false;
            }
            [[maybe_unused]] const bool pushed = requests.tryPush(Request{ slot, false, w.seq + 1, {} });
            assert(pushed && "jediny producent: misto ve fronte jen pribyva");
            w.seq += 1;
            w.loaded = false;
            w.ready = false;
            w.repeat = false;
            w.path.clear();
            workAvailable.release();
            return true;
        }

        // ma misto podle posledniho load / release obsah mit? (pohled logiky -
        // neznamena, ze uz je v backendu; po hlaseni o selhani false)
        bool isLoadRequested(Assets::TextureHandle slot) const
        {
            return slot.index < wantedSlots.size() && wantedSlots[slot.index].loaded;
        }

        // Je obsah, ktery hra naposledy chtela, v backendu? Ke kresleni to hra vedet nemusi
        // (kresli se nahradni textura), jen kdyz na nem zavisi, co se vubec kresli. Kdo na to
        // spoleha, at misto pusti az krok po tom, co ho prestal kreslit (MeshStreaming.h).
        bool isReady(Assets::TextureHandle slot) const
        {
            return slot.index < wantedSlots.size() && wantedSlots[slot.index].ready;
        }

        // ---- pracovni vlakno (pres TextureStreamer) ----

        // Pracovni vlakno spi, dokud logika neposle pozadavek (nebo nevyprsi
        // timeout - kvuli zastaveni a odlozenemu vysledku).
        void waitForWork(std::chrono::milliseconds timeout) noexcept
        {
            (void)workAvailable.try_acquire_for(timeout);
        }

        // Probudi pracovni vlakno (napr. pri zastavovani).
        void wake() noexcept
        {
            workAvailable.release();
        }

    private:

        struct Request
        {
            Assets::TextureHandle slot = Assets::TEXTURE_HANDLE_INVALID;
            bool load = false;
            uint32_t seq = 0;   // poradove cislo pozadavku mista
            std::string path;
        };

        struct Failure
        {
            Assets::TextureHandle slot = Assets::TEXTURE_HANDLE_INVALID;
            uint32_t seq = 0;
        };

        // obsah pozadavku seq je zapojeny
        struct Attached
        {
            Assets::TextureHandle slot = Assets::TEXTURE_HANDLE_INVALID;
            uint32_t seq = 0;
        };

        // co logika naposledy rekla o miste (jen vlakno logiky); handly mist
        // se nikdy nepouziji znovu (textury se neodebiraji)
        struct Wanted
        {
            Assets::TextureHandle slot = Assets::TEXTURE_HANDLE_INVALID;
            uint32_t seq = 0;         // poradove cislo posledniho poslaneho pozadavku
            bool loaded = false;
            bool ready = false;       // a obsah je v backendu
            bool repeat = false;      // po restart() pozadavek poslat znovu
            uint32_t retryIn = 0;     // kroku do dalsiho pokusu po selhani
            uint32_t failStreak = 0;  // selhani v rade (odstup roste), release ji ukonci
            std::string path;
        };

        // Posle znovu pozadavky, o ktere prisel restart(); co se do fronty
        // nevejde, pocka na dalsi krok.
        void repeatWanted()
        {
            for (uint32_t i = 0; i < wantedSlots.size(); ++i)
            {
                Wanted& w = wantedSlots[i];
                if (!w.repeat)
                {
                    continue;
                }
                if (requests.full())
                {
                    return;
                }
                [[maybe_unused]] const bool pushed = requests.tryPush(Request{ w.slot, true, w.seq, w.path });
                assert(pushed && "jediny producent: misto ve fronte jen pribyva");
                w.repeat = false;
                workAvailable.release();
            }
            repeatRequests = false;
        }

        // kolik kroku delky dt trva tolik sekund, nejmene jeden
        static uint32_t stepsFor(double seconds, double dt) noexcept
        {
            constexpr double kMostSteps = 4.0e9;
            const double steps = dt > 0.0 ? std::round(seconds / dt) : 1.0;
            return static_cast<uint32_t>(std::clamp(steps, 1.0, kMostSteps));
        }

        bool checkSlot(Assets::TextureHandle slot, const char* call) noexcept
        {
            if (resources.textureIsStreamed(slot)) [[likely]]
            {
                return true;
            }
            if (!misuseReported)
            {
                misuseReported = true;
                Core::Log::error("streaming textur: %s s handlem, ktery neni streamovane misto - volani se preskoci; dalsi takove se nehlasi", call);
            }
            GLIBPP_CONTRACT_ASSERT(false, "TextureStreaming: handle neni streamovane misto (textureRegisterStreamed)");
            return false;
        }

        Wanted& wanted(Assets::TextureHandle slot)
        {
            if (wantedSlots.size() <= slot.index)
            {
                wantedSlots.resize(size_t(slot.index) + 1);
            }
            wantedSlots[slot.index].slot = slot;
            return wantedSlots[slot.index];
        }

        const Assets::ResourceManager& resources;
        Loader loader;

        Core::SpscQueue<Request> requests;   // logika -> pracovni vlakno
        Core::SpscQueue<Failure> failures;   // render -> logika
        Core::SpscQueue<Attached> attached;  // render -> logika

        // jen vlakno logiky
        std::vector<Wanted> wantedSlots;
        bool repeatRequests = false;   // nektere misto ma repeat
        bool misuseReported = false;

        std::counting_semaphore<> workAvailable{ 0 };
    };

    // Pracovni a render vlakno streamovani pro dany backend. Vlastni ho
    // hostitel; TextureStreaming i backend (render vlakno) musi byt k
    // dispozici po celou dobu volani. workOne vola jedine pracovni vlakno,
    // applyResults jedine render vlakno. Nahravac vznika pri prvnim nahrani
    // na pracovnim vlakne a zanika s timto objektem - na vlakne hostitele,
    // az pracovni vlakno skoncilo (kontrakt TextureUpload.h).
    template <typename Backend>
    class TextureStreamer
    {
        using Uploader = typename TextureUploaderOf<Backend>::type;
        using Staged = decltype(std::declval<Uploader&>().stage(std::declval<PreparedTexture&&>()));

    public:

        explicit TextureStreamer(TextureStreaming& streaming)
            : streaming(streaming), results(TextureStreaming::kQueueCapacity)
            , retired(kRetiredCapacity)
        {
        }

        TextureStreamer(const TextureStreamer&) = delete;
        TextureStreamer& operator=(const TextureStreamer&) = delete;

        // ---- pracovni vlakno ----

        // Zpracuje jeden pozadavek: nacte a pripravi texturu, nahraje ji
        // nahravacem backendu (nebo preda pusteni) a vysledek posle render
        // vlaknu. Nejdriv uvolni vysledky, ktere render vlakno vratilo (i
        // kdyz pak neni co delat). false = nebylo co delat nebo je fronta
        // vysledku plna (vysledek se drzi a posle pristim volanim). Nikdy nevyhodi.
        bool workOne() noexcept
        {
            // vysledky, ktere render vlakno zpracovalo: uvolni se tady, ne tam
            // (retezce, zbytky textury, obsah vyndany z backendu - Chyba-23)
            {
                Result done;
                while (retired.tryPop(done))
                {
                    done = Result{};
                }
            }

            if (pendingFull)
            {
                if (!results.tryPush(pending))
                {
                    return false;
                }
                pendingFull = false;
                pending = Result{};
                return true;   // prace byla odvedena; dalsi pozadavek pristim volanim
            }

            TextureStreaming::Request rq;
            if (!streaming.requests.tryPop(rq))
            {
                return false;
            }

            Result r;
            r.slot = rq.slot;
            r.seq = rq.seq;
            r.path = std::move(rq.path);
            if (!rq.load)
            {
                r.kind = Result::Kind::Released;
            }
            else
            {
                try
                {
                    Assets::TextureData data = streaming.loader ? streaming.loader(r.path) : Assets::TextureData{};
                    if (!data.isValid())
                    {
                        throw std::runtime_error("soubor nedal platnou texturu");
                    }
                    PreparedTexture prepared = prepareTexture(std::move(data));
                    // nahravac vznika az tady, na pracovnim vlakne (kontrakt TextureUpload.h)
                    if (!uploader)
                    {
                        uploader.emplace();
                    }
                    r.staged = uploader->stage(std::move(prepared));
                    r.kind = Result::Kind::Loaded;
                }
                catch (const std::exception& e)
                {
                    r.kind = Result::Kind::Failed;
                    r.error = e.what();
                }
                catch (...)
                {
                    r.kind = Result::Kind::Failed;
                    r.error = "neznama vyjimka";
                }
            }

            if (!results.tryPush(r))
            {
                pending = std::move(r);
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

        // ---- render vlakno ----

        // Provede hotove vysledky v backendu v poradi, v jakem prisly: zapoji
        // nejvys `maxUploads` nahranych textur (rozpocet snimku), pusteni a
        // selhani se do rozpoctu nepocitaji. Textura, jejiz nahrani jeste
        // bezi (status Pending), zastavi zpracovani do pristiho volani - na nic
        // se neceka. Selhani (nenacteny soubor, nepovedene nahrani nebo
        // zapojeni) misto vyprazdni a ohlasi logice. Vola se JEN mezi snimky
        // (na zacatku iterace smycky) - kontrakt GuardedBackend::textureStream /
        // textureAttach. Zpracovane vysledky i obsah, ktery backend z mist
        // vyndal, posle zpet pracovnimu vlaknu (a vzbudi ho) - samo na halde
        // nic nealokuje ani neuvolni (Chyba-23). Vrati pocet zapojenych.
        uint32_t applyResults(Backend& backend, uint32_t maxUploads) noexcept
        {
            uint32_t uploads = 0;
            while (uploads < maxUploads && !streaming.attached.full())
            {
                if (!heldValid)
                {
                    if (!results.tryPop(held))
                    {
                        break;
                    }
                    heldValid = true;
                }
                Result& r = held;
                if (r.kind == Result::Kind::Loaded)
                {
                    const StagedStatus status = r.staged.status();
                    if (status == StagedStatus::Pending)
                    {
                        break;   // nahrava se, pristi snimek
                    }
                    if (status == StagedStatus::Failed)
                    {
                        Core::Log::warning("streaming textur: %s se nenahral do backendu (%s) - kresli se nahradni textura, zkusi se znovu",
                                           r.path.c_str(), r.staged.error());
                        reportFailure(backend, r);
                    }
                    else
                    {
                        // zapojeni stoji render vlakno - hlaseni uvadi dobu
                        const auto t0 = std::chrono::steady_clock::now();
                        const bool ok = attachStaged(backend, r.slot, std::move(r.staged), &r.retiredContent);
                        const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
                        if (ok)
                        {
                            ++uploads;
                            TextureStreaming::Attached done{ r.slot, r.seq };
                            (void)streaming.attached.tryPush(done);   // misto overila podminka smycky
                            Core::Log::debug("streaming textur: zapojeno %s (misto %u) za %.1f ms", r.path.c_str(), unsigned(r.slot.index), ms);
                        }
                        else
                        {
                            // backend selhani nahlasil sam (GuardedBackend)
                            reportFailure(backend, r);
                        }
                    }
                }
                else if (r.kind == Result::Kind::Released)
                {
                    const auto t0 = std::chrono::steady_clock::now();
                    backend.textureEvict(r.slot, &r.retiredContent);
                    const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
                    Core::Log::debug("streaming textur: uvolneno misto %u za %.1f ms", unsigned(r.slot.index), ms);
                }
                else
                {
                    Core::Log::warning("streaming textur: %s se nenacetl (%s) - kresli se nahradni textura, zkusi se znovu",
                                       r.path.c_str(), r.error.c_str());
                    reportFailure(backend, r);
                }
                retire(held);
                heldValid = false;
            }
            if (retiredAny)
            {
                retiredAny = false;
                streaming.wake();   // pracovni vlakno je uvolni, i kdyz nema pozadavek
            }
            return uploads;
        }

    private:

        struct Result
        {
            enum class Kind : uint8_t { Loaded, Released, Failed };
            Kind kind = Kind::Released;
            Assets::TextureHandle slot = Assets::TEXTURE_HANDLE_INVALID;
            uint32_t seq = 0;
            std::string path;
            std::string error;
            Staged staged;
            PreparedTexture retiredContent;   // co backend z mista vyndal
        };

        // zpracovany vysledek (i co nese) pujde k uvolneni pracovnimu vlaknu;
        // plna fronta (pracovni vlakno dlouho dekoduje) = uvolni se tady
        void retire(Result& r) noexcept
        {
            if (retired.tryPush(r))
            {
                retiredAny = true;
                return;
            }
            if (!retiredFullReported)
            {
                retiredFullReported = true;
                Core::Log::debug("streaming textur: fronta k uvolneni je plna - vysledek se uvolni na render vlakne; dalsi se nehlasi");
            }
            r = Result{};
        }

        // render muze zpracovat celou frontu vysledku (a drzeny i podrzeny
        // vysledek), zatimco pracovni vlakno dlouho dekoduje jeden soubor
        static constexpr size_t kRetiredCapacity = 2 * TextureStreaming::kQueueCapacity;

        // selhani: misto bez obsahu (i kdyby melo stary) a zprava logice
        void reportFailure(Backend& backend, Result& r) noexcept
        {
            backend.textureEvict(r.slot, &r.retiredContent);
            // plna fronta selhani (logika nestiha): misto pak zustane bez
            // obsahu, dokud ho hra nepusti a znovu nenacte - nahlasi se
            if (!streaming.failures.tryPush(TextureStreaming::Failure{ r.slot, r.seq }) && !failureDropReported)
            {
                failureDropReported = true;
                Core::Log::error("streaming textur: fronta selhani je plna - misto %u zustane bez obsahu, dokud ho hra nepusti; dalsi se nehlasi",
                                 unsigned(r.slot.index));
            }
        }

        TextureStreaming& streaming;
        // Jen pracovni vlakno. Pred frontami: zanika az po nahranych texturach v
        // nich, aby mohl vratit karte i jejich pamet.
        std::optional<Uploader> uploader;

        Core::SpscQueue<Result> results;   // pracovni vlakno -> render
        Core::SpscQueue<Result> retired;   // render -> pracovni vlakno (k uvolneni)

        // jen pracovni vlakno
        Result pending;          // vysledek, ktery se nevesel do plne fronty
        bool pendingFull = false;

        // jen render vlakno: vysledek, jehoz nahrani jeste bezi
        Result held;
        bool heldValid = false;
        bool failureDropReported = false;
        bool retiredAny = false;
        bool retiredFullReported = false;
    };

}
