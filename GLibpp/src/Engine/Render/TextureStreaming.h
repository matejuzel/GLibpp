#pragma once

#include "PreparedTexture.h"
#include "ResourceManager.h"
#include "ResourceHandles.h"
#include "SpscQueue.h"
#include "Contract.h"
#include "Log.h"

#include <atomic>
#include <chrono>
#include <cstdint>
#include <exception>
#include <functional>
#include <semaphore>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace GLibpp::Render {

    // Streamovani textur (backlog Streaming-12): obsah mist, ktera hra
    // zaregistrovala v setup (ResourceManager::textureRegisterStreamed), se
    // za behu nahrava a uvolnuje. Cela cesta je jeden smer pres tri vlakna:
    //
    //   vlakno logiky   load / release        (hra, Host::LogicStep::textures)
    //        |  fronta pozadavku
    //   pracovni vlakno workOne               (cteni a dekodovani souboru,
    //        |  fronta vysledku                stavba filtracnich urovni)
    //   render vlakno   applyResults(device)  (nahrani / uvolneni v zarizeni
    //                                          mezi snimky, s rozpoctem)
    //
    // Jedna cesta v jednom smeru drzi poradi: "nacti" a "pust" tehoz mista
    // dorazi do zarizeni v poradi, v jakem je hra rekla. Zadne vlakno na
    // jine neceka - logika ani vykreslovani nikdy (plna fronta = "zkus
    // pristi krok"), pracovni vlakno jen samo na sebe (spi, kdyz neni prace).
    //
    // Dokud misto obsah nema, kresli se jeho nahradni textura (vaze ji
    // prehravani draw listu, DrawListSubmit.h) - hra se na pripravenost
    // nepta. Kolik mist ma obsah naraz (pamet), urcuje hra tim, co nacita.
    //
    // Chyby: soubor, ktery nejde nacist, je chyba prostredi za behu - nahlasi
    // se (Core::Log, varovani) a misto zustane bez obsahu. Volani load /
    // release s handlem, ktery neni streamovane misto, je chyba programatora
    // (Core/Contract.h): nahlasi se jednou, Debug assert, Release ho preskoci.
    class TextureStreaming {
    public:

        // nacte soubor do kanonickych dat; selhani = vyjimka (std::exception)
        using Loader = std::function<Assets::TextureData(const std::string& path)>;

        // kapacita obou front (pozadavky, vysledky)
        static constexpr size_t kQueueCapacity = 256;

        // resources musi prezit streaming; cist se z nich smi jen
        // streamovana mista a jejich nahradni textury (po setup se nemeni)
        TextureStreaming(const Assets::ResourceManager& resources, Loader loader)
            : resources(resources), loader(std::move(loader)),
              requests(kQueueCapacity), results(kQueueCapacity)
        {
        }

        TextureStreaming(const TextureStreaming&) = delete;
        TextureStreaming& operator=(const TextureStreaming&) = delete;

        // ---- vlakno logiky (hra) ----

        // Misto ma dostat obsah ze souboru `path`. Opakovane volani se stejnou
        // cestou, dokud misto nebylo pusteno, nedela nic; jina cesta obsah
        // vymeni. false = fronta je plna a nic se nezmenilo - hra to zkusi
        // v pristim kroku (stejne volani).
        bool load(Assets::TextureHandle slot, const std::string& path)
        {
            if (!checkSlot(slot, "load")) return false;
            Wanted& w = wanted(slot);
            if (w.loaded && w.path == path) return true;

            Request rq{ slot, true, path };
            if (!requests.tryPush(rq)) return false;
            w.loaded = true;
            w.path = path;
            workAvailable.release();
            return true;
        }

        // Misto ma obsah pustit (kresli se zase nahradni textura). Misto bez
        // obsahu se nemeni. false = fronta je plna, zkusit v pristim kroku.
        bool release(Assets::TextureHandle slot)
        {
            if (!checkSlot(slot, "release")) return false;
            Wanted& w = wanted(slot);
            if (!w.loaded) return true;

            Request rq{ slot, false, {} };
            if (!requests.tryPush(rq)) return false;
            w.loaded = false;
            w.path.clear();
            workAvailable.release();
            return true;
        }

        // ma misto podle posledniho load / release obsah dostat? (pohled
        // logiky - neznamena, ze uz je v zarizeni)
        bool isLoadRequested(Assets::TextureHandle slot) const
        {
            if (slot.index >= wantedSlots.size()) return false;
            const Wanted& w = wantedSlots[slot.index];
            return w.generation == slot.generation && w.loaded;
        }

        // ---- pracovni vlakno ----

        // Zpracuje jeden pozadavek: nacte a pripravi texturu (nebo preda
        // pusteni) a vysledek posle render vlaknu. false = nebylo co delat
        // nebo je fronta vysledku plna (vysledek se drzi a posle pristim
        // volanim). Nikdy nevyhodi.
        bool workOne() noexcept
        {
            if (pendingFull) {
                if (!results.tryPush(pending)) return false;
                pendingFull = false;
            }

            Request rq;
            if (!requests.tryPop(rq)) return false;

            Result r;
            r.slot = rq.slot;
            r.path = std::move(rq.path);
            if (!rq.load) {
                r.kind = Result::Kind::Released;
            }
            else {
                try {
                    Assets::TextureData data = loader ? loader(r.path) : Assets::TextureData{};
                    if (!data.isValid()) throw std::runtime_error("soubor nedal platnou texturu");
                    r.texture = prepareTexture(std::move(data));
                    r.kind = Result::Kind::Loaded;
                }
                catch (const std::exception& e) { r.kind = Result::Kind::Failed; r.error = e.what(); }
                catch (...) { r.kind = Result::Kind::Failed; r.error = "neznama vyjimka"; }
            }

            if (!results.tryPush(r)) {
                pending = std::move(r);
                pendingFull = true;
            }
            return true;
        }

        // Pracovni vlakno spi, dokud logika neposle pozadavek (nebo nevyprsi
        // timeout - kvuli zastaveni a odlozenemu vysledku). Vola se mezi
        // workOne, kdyz workOne vratilo false.
        void waitForWork(std::chrono::milliseconds timeout) noexcept
        {
            (void)workAvailable.try_acquire_for(timeout);
        }

        // Probudi pracovni vlakno (napr. pri zastavovani).
        void wake() noexcept { workAvailable.release(); }

        // ---- render vlakno ----

        // Prevezme hotove vysledky a provede je v zarizeni: nahraje nejvys
        // `maxUploads` textur (rozpocet snimku), pusteni a chyby nepocita.
        // Vola se JEN mezi snimky (na zacatku iterace smycky) - kontrakt
        // DeviceBase::textureStream. Vrati pocet nahranych.
        template <typename Device>
        uint32_t applyResults(Device& device, uint32_t maxUploads) noexcept
        {
            uint32_t uploads = 0;
            Result r;
            while (uploads < maxUploads && results.tryPop(r)) {
                switch (r.kind) {
                case Result::Kind::Loaded:
                    if (device.textureStream(r.slot, std::move(r.texture))) {
                        ++uploads;
                        Core::Log::debug("streaming textur: nahrano %s (misto %u)", r.path.c_str(), unsigned(r.slot.index));
                    }
                    break;
                case Result::Kind::Released:
                    device.textureEvict(r.slot);
                    Core::Log::debug("streaming textur: uvolneno misto %u", unsigned(r.slot.index));
                    break;
                case Result::Kind::Failed:
                    Core::Log::warning("streaming textur: %s se nenacetl (%s) - kresli se nahradni textura",
                                       r.path.c_str(), r.error.c_str());
                    break;
                }
                r = Result{};
            }
            return uploads;
        }

    private:

        struct Request {
            Assets::TextureHandle slot = Assets::TEXTURE_HANDLE_INVALID;
            bool load = false;
            std::string path;
        };

        struct Result {
            enum class Kind : uint8_t { Loaded, Released, Failed };
            Kind kind = Kind::Released;
            Assets::TextureHandle slot = Assets::TEXTURE_HANDLE_INVALID;
            std::string path;
            std::string error;
            PreparedTexture texture;
        };

        // co logika naposledy rekla o miste (jen vlakno logiky)
        struct Wanted {
            uint32_t generation = 0;
            bool loaded = false;
            std::string path;
        };

        bool checkSlot(Assets::TextureHandle slot, const char* call) noexcept
        {
            if (resources.textureIsStreamed(slot)) [[likely]] return true;
            if (!misuseReported) {
                misuseReported = true;
                Core::Log::error("streaming textur: %s s handlem, ktery neni streamovane misto - volani se preskoci; dalsi takove se nehlasi", call);
            }
            GLIBPP_CONTRACT_ASSERT(false, "TextureStreaming: handle neni streamovane misto (textureRegisterStreamed)");
            return false;
        }

        Wanted& wanted(Assets::TextureHandle slot)
        {
            if (wantedSlots.size() <= slot.index) wantedSlots.resize(size_t(slot.index) + 1);
            Wanted& w = wantedSlots[slot.index];
            if (w.generation != slot.generation) w = Wanted{ slot.generation, false, {} };
            return w;
        }

        const Assets::ResourceManager& resources;
        Loader loader;

        Core::SpscQueue<Request> requests;   // logika -> pracovni vlakno
        Core::SpscQueue<Result> results;     // pracovni vlakno -> render

        // jen vlakno logiky
        std::vector<Wanted> wantedSlots;
        bool misuseReported = false;

        // jen pracovni vlakno: vysledek, ktery se nevesel do plne fronty
        Result pending;
        bool pendingFull = false;

        std::counting_semaphore<> workAvailable{ 0 };
    };

}
