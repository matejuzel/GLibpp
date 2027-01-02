#pragma once

#include "HostPlatform.h"
#include "HostSettings.h"
#include "LogicSnapshot.h"
#include "OwnedThread.h"
#include "Renderer.h"
#include "ResourceManager.h"
#include "TextureStreaming.h"
#include "MeshStreaming.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <functional>
#include <memory>
#include <string>
#include <thread>
#include <utility>
#include <vector>

namespace GLibpp::Host
{

    namespace detail
    {

        // Pracovni vlakno streamovani textur nebo siti (workOne u Render::TextureStreamer
        // a Render::MeshStreamer):
        // cte a dekoduje soubory a stavi filtracni urovne, takze logika ani
        // vykreslovani na disk necekaji. Nizka priorita. Vlakno vznikne s
        // objektem a v destruktoru se zastavi a pripoji - i kdyz Host::run
        // opousti vyjimka. Spi, kdyz neni prace; workOne nikdy nevyhodi.
        template <typename Streamer, typename OS>
        class StreamingWorker
        {
        public:
            explicit StreamingWorker(Streamer& streaming)
                : streaming(streaming)
                , thread([this]()
                  {
                      OS::setThreadPriority(ThreadPriority::BelowNormal);
                      while (!stopRequested.load(std::memory_order_acquire))
                      {
                          if (!this->streaming.workOne())
                          {
                              this->streaming.waitForWork(std::chrono::milliseconds(50));
                          }
                      }
                  })
            {
            }

            ~StreamingWorker()
            {
                stopRequested.store(true, std::memory_order_release);
                streaming.wake();
                thread.join();
            }

            StreamingWorker(const StreamingWorker&) = delete;
            StreamingWorker& operator=(const StreamingWorker&) = delete;

        private:
            Streamer& streaming;
            std::atomic<bool> stopRequested{ false };
            std::thread thread;   // posledni clen: vznika az po ostatnich
        };
    }

    // S cim vykreslovani pracuje a co mu nepatri: vlastni to Host::run a prezije
    // to kazdou vymenu backendu.
    template <typename Game, typename OS>
    struct RenderSurroundings
    {
        OS& platform;
        Assets::ResourceManager& resources;
        const Game& game;
        Render::LogicSnapshotBuffer<typename Game::State>& states;
        Render::TextureStreaming& textures;
        Render::MeshStreaming& meshes;
        Render::RenderLinks& links;
        const Settings& settings;
        float logicHz;
    };

    // Bezici vykreslovani s jednim backendem a prezenterem: vlakno vykreslovani a
    // pracovni vlakno streamovani textur. Zacne se vznikem objektu.
    // Virtualni je jen rizeni (nejvys jedno volani za krok logiky), kresleni pod
    // nim je sablonove. Patri vlaknu logiky.
    class RenderSession
    {
    public:
        RenderSession() = default;
        virtual ~RenderSession() = default;   // zastavi vykreslovani a pocka na nej
        RenderSession(const RenderSession&) = delete;
        RenderSession& operator=(const RenderSession&) = delete;

        // Pocka, az je backend pripraveny a ma nahrane assety; co selhalo, vyhodi. Jednou.
        virtual void waitUntilReady() = 0;

        // Cim se kresli a co z efektu je videt; az po waitUntilReady.
        virtual Render::RenderingInfo rendering() const = 0;

        // Skoncilo vykreslovani vyjimkou?
        virtual bool failed() const noexcept = 0;

        // Skoncilo vykreslovani samo, protoze karta prestala odpovidat?
        virtual bool deviceLost() const noexcept = 0;

        // Zastavi vykreslovani; po navratu backend ani prezenter neexistuji. I opakovane.
        virtual void stopAndJoin() noexcept = 0;

        // Vyjimku z vykreslovani vyhodi znovu; az po stopAndJoin.
        virtual void rethrowIfFailed() = 0;
    };

    template <typename Backend, typename Presenter, typename Game, typename OS>
    class BackendSession final : public RenderSession
    {
        using RendererT = Render::Renderer<Backend, Game, Presenter, typename OS::Sleeper>;

        // poradi clenu = poradi vzniku; vlakna zaniknou driv nez to, na co sahaji
        Render::TextureStreamer<Backend> streamer;
        detail::StreamingWorker<Render::TextureStreamer<Backend>, OS> streamingWorker;
        Render::MeshStreamer<Backend> meshStreamer;
        detail::StreamingWorker<Render::MeshStreamer<Backend>, OS> meshWorker;
        Render::RenderLoopControl<Backend> control;
        Render::RenderingInfo info;   // pise vlakno vykreslovani, nez ohlasi "pripraveno"
        OwnedThread thread;

    public:

        // backendAutomatic viz Render::RunNames. createPresenter se zavola na vlakne vykreslovani. Co je v surroundings
        // odkazem, musi objekt prezit.
        BackendSession(const RenderSurroundings<Game, OS>& surroundings, bool backendAutomatic,
                       std::function<Presenter()> createPresenter)
            : streamer(surroundings.textures)
            , streamingWorker(streamer)
            , meshStreamer(surroundings.meshes)
            , meshWorker(meshStreamer)
            , control(surroundings.links)
            , thread(
                [this, surroundings, renderSettings = surroundings.settings.render, backendAutomatic,
                 createPresenter = std::move(createPresenter)]() mutable
                {
                    OS::setThreadPriority(ThreadPriority::AboveNormal);
                    control.textureStreamer = &streamer;
                    control.meshStreamer = &meshStreamer;
                    Render::RunNames names{
                        .appName = surroundings.settings.title,
                        .backendAutomatic = backendAutomatic,
                    };

                    // Renderer nese historii stavu hry (jejich velikost
                    // urcuje hra) - na haldu, ne na zasobnik vlakna
                    // Zmensene okno ma rozmer nula; skutecny prijde, az se obnovi (resizeRequest).
                    const uint32_t width = std::max(surroundings.platform.clientWidth(), 1u);
                    const uint32_t height = std::max(surroundings.platform.clientHeight(), 1u);
                    auto renderer = std::make_unique<RendererT>(createPresenter(), width, height,
                                                                surroundings.resources, surroundings.game,
                                                                surroundings.states, surroundings.logicHz,
                                                                renderSettings, control, std::move(names));
                    renderer->uploadResources();
                    info = renderer->renderingInfo();
                    return renderer;
                },
                [](RendererT& renderer) { renderer.runLoop(); },
                [this]() { control.running.stop(); })
        {
        }

        void waitUntilReady() override
        {
            thread.waitUntilReady();
        }

        Render::RenderingInfo rendering() const override
        {
            return info;
        }

        bool failed() const noexcept override
        {
            return thread.failed();
        }

        bool deviceLost() const noexcept override
        {
            return control.deviceLost;
        }

        void stopAndJoin() noexcept override
        {
            thread.stopAndJoin();
        }

        void rethrowIfFailed() override
        {
            thread.rethrowIfFailed();
        }
    };

    // Cim hostitel kresli a jestli to jde za behu vymenit. Patri vlaknu logiky.
    template <typename Game, typename OS>
    class RenderBackends
    {
    public:
        virtual ~RenderBackends() = default;

        // Spusti vykreslovani s vybranym backendem.
        virtual std::unique_ptr<RenderSession> start(const RenderSurroundings<Game, OS>& surroundings) = 0;

        // Jmena, ktera prijme choose; prazdne = vymenit nejde nic.
        virtual std::vector<std::string> names() const
        {
            return {};
        }

        // Jmeno vybraneho backendu, jake prijme choose.
        virtual std::string currentName() const
        {
            return {};
        }

        // Co naposledy spustil start, pro cloveka.
        virtual std::string current() const
        {
            return {};
        }

        // Vybere jiny backend; prazdny text = povedlo se a changeRequested je
        // true, jinak proc ne. Vyber toho, ktery uz bezi, zrusi cekajici vymenu a
        // changeRequested je pak false.
        virtual std::string choose(const std::string& /*name*/)
        {
            return "backend nejde za běhu vyměnit";
        }

        // Je vybrany jiny backend, nez ktery naposledy spustil start?
        virtual bool changeRequested() const noexcept
        {
            return false;
        }

        // Vybrany backend nejde spustit: vrati se k tomu, ktery bezel pred nim.
        virtual void takeBack() noexcept {}
    };

    // Jediny backend s prezenterem platformy.
    template <typename Backend, typename Game, typename OS>
    class FixedBackend final : public RenderBackends<Game, OS>
    {
    public:
        std::unique_ptr<RenderSession> start(const RenderSurroundings<Game, OS>& surroundings) override
        {
            using Presenter = typename OS::Presenter;
            OS& platform = surroundings.platform;
            return std::make_unique<BackendSession<Backend, Presenter, Game, OS>>(
                surroundings, false, [&platform]() { return platform.presenter(); });
        }
    };

}
