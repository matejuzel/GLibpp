#pragma once

#include <cstddef>
#include <cstdint>
#include <iterator>

#include "DrawCommand.h"
#include "DeviceContext.h"
#include "TargetHandle.h"
#include "TextureFormat.h"
#include "MeshDrawItem.h"
#include "MeshInstance.h"
#include "ResourceManager.h"
#include "Contract.h"
#include "Log.h"

namespace GLibpp::Render {

    // Submit faze: prehraje linearni seznam draw commandu do zarizeni.
    //
    // Co slibuje:
    //  - Commandy se provadeji v poradi, v jakem jsou v seznamu. Stavove
    //    commandy (SetView, SetProjection, SetViewport, SetFramebuffer,
    //    SetDepthbuffer, SetShader, SetTexture, SetLight) meni ctx; kazde kresleni a
    //    kazdy Clear vidi presne ten stav, ktery byl nastaven pred nim.
    //  - Kazdy DrawMesh s platnou instanci se vykresli prave jednou, s
    //    transformaci world * localTransform a s barvou sve instance - krome
    //    instance, jejiz obalka meshe (ResourceManager::meshBounds) lezi po
    //    teto transformaci CELA mimo pohledove teleso aktualni projekce a
    //    pohledu (Geometry::boundsOutsideClip, backlog Funkce-16): ta se
    //    preskoci, zarizeni ji vubec nedostane. Plati pro plnene i dratene
    //    modely; mesh bez obalky (prazdny, dynamicky) se neodrezava nikdy.
    //    Cena: 8 rohu obalky na instanci (nasobeni maticemi), zadna alokace.
    //    DrawMesh s handlem MESH_INSTANCE_HANDLE_INVALID se tise preskoci
    //    (prvni snimky kresli vychozi stav hry).
    //  - Slucovani do davek: souvisly usek DrawMesh commandu se STEJNYM meshem
    //    se preda zarizeni jednim volanim (drawMeshBatch), pokud jde o plnenou
    //    geometrii a je nastaveny depth buffer - o viditelnosti pak rozhoduje
    //    hloubka, takze poradi uvnitr davky je nepodstatne. Klicem davky je
    //    jen mesh; barva je udaj instance.
    //  - Davka nikdy neprekroci jiny command nez DrawMesh, takze vsechny jeji
    //    instance sdili tentyz stav a poradi pruchodu se nemeni.
    //  - Drateny model (instance.wireframe) se neslucuje nikdy a kresli se
    //    presne na svem miste v poradi: hloubku ignoruje, plati "posledni emit
    //    vyhrava". Bez nastaveneho depth bufferu se neslucuje nic.
    //
    //  - Streamovana textura (ResourceManager::textureRegisterStreamed,
    //    backlog Streaming-12): SetTexture s mistem, ktere v zarizeni nema
    //    obsah (device.textureResident), navaze nahradni texturu mista; je-li
    //    i ta streamovana bez obsahu, jeji nahradni atd. (retez kvalit konci
    //    beznou texturou) - hra se na pripravenost neptá a nic nebliká.
    //  - Zachyceni obrazu: CopyColor zkopiruje barvu PRAVE NASTAVENEHO
    //    framebufferu do textury, CopyDepthGray prevede prave nastaveny depth
    //    buffer do textury jako odstiny sedi. Provedou se na svem miste v
    //    poradi, takze textura dostane obraz se vsim, co se nakreslilo pred
    //    commandem, a s nicim, co prijde po nem. Stav (ctx) nemeni.
    //  - Obraz textury v zarizeni ma po zachyceni rozmer zdroje: kdyz se lisi
    //    (typicky po zmene velikosti okna), pred kopii se na nej zmeni
    //    (captureTargetResize - selhani hlasi zarizeni ve vlastni rade, ktera
    //    nezakryje selhani okna). Kdyz se zmena nepovede, zachyceni se
    //    preskoci a pri tomze rozmeru zdroje se uz znovu nezkousi - dalsi
    //    pokus az po zmene rozmeru zdroje (SubmitState; Chyba-20). I
    //    prechodne selhani (napr. chvilkovy nedostatek pameti po zmene
    //    velikosti okna) tak zachyceni zablokuje az do zmeny rozmeru zdroje;
    //    obraz textury mezitim zustane posledni povedeny.
    //    Kanonicka TextureData v ulozisti zustava, jak byla.
    //  - Zachytava se jen do DYNAMICKE textury (TextureData::dynamic). Staticka
    //    ma v zarizeni filtracni urovne postavene z puvodniho obrazu a sampler
    //    cte je; zachyceny obraz by nikdo nevidel a zmena rozmeru by vedla ke
    //    cteni mimo ne. Do staticke textury se proto nezachyti nic.
    //  - Zachyceni se tise preskoci, kdyz neni odkud nebo kam kopirovat:
    //    zdroj neni nastaveny (TARGET_INVALID), textura je
    //    TEXTURE_HANDLE_INVALID, nema v zarizeni obraz (backend zachyceni
    //    neumi) nebo zmena rozmeru selhala (tu hlasi zarizeni).
    //
    //  - Chyba hry v seznamu (chyba programatora, Core/Contract.h; backlog
    //    Stabilita-6): handle instance, targetu nebo textury, ktery neni
    //    *_INVALID a presto nicemu nepatri; hloubkovy target v
    //    SetFramebuffer nebo barevny v SetDepthbuffer; SetShader s id mimo
    //    FragmentShaderId; zachyceni do staticke textury nebo do sebe sama.
    //    V Debug zastavi assert. V Release se command preskoci - neplatny
    //    target ani textura se nenavazou (kresleni do dalsiho Set* jde do
    //    niceho a preskoci se, textura se nepouzije), shader zustane
    //    predchozi - a kazdy druh se nahlasi jen poprve za beh (Core::Log; co
    //    uz bylo nahlaseno, drzi volajici v SubmitState).
    //    Cena: SetFramebuffer, SetDepthbuffer a SetTexture s platnym
    //    handlem jedno az dve vyhledani v registru, SetShader jedno porovnani;
    //    na DrawMesh nic navic (platnost instance se overovala i drive).
    //    Hlaseni a assert jen pri chybe.
    //
    // Co neslibuje: poradi instanci uvnitr jedne davky; zda se osamoceny draw
    // preda pres drawMesh, nebo jako davka o jedne polozce; ze neplatny handle
    // uprostred useku davku nerozdeli (dnes ji rozdeli); ze se neopakuje
    // nepovedena zmena rozmeru textury, kterou seznam zachytava ze dvou
    // zdroju ruzneho rozmeru (pamatuje se jen posledni rozmer), nebo kdyz
    // selhava vic textur nez SubmitState::kCaptureFailures.
    //
    // batchArena je pracovni pole volajiciho (zadna alokace za behu). Usek
    // delsi nez arena se rozdeli do vice davek; s prazdnou arenou se
    // neslucuje.
    //
    // Od zarizeni potrebuje metody drawMesh, drawMeshBatch, drawAxis, clear a
    // targetIsValid a targetGet s descriptor.format (kontext je DeviceContext,
    // handly targetu Render::TargetHandle);
    // pro zachyceni navic textureTargetGet (a u targetu
    // descriptor.width a descriptor.height), captureTargetResize, targetCopyColor
    // a targetCopyDepthGray.
    // Vola se z render vlakna; resources musi byt po freeze(). ctx musi
    // prijit s targety, ktere zarizeni zna, nebo s TARGET_INVALID (jako z
    // createContext): prehrani overuje jen targety nastavene commandem.
    struct SubmitState;
    template <typename Device>
    void submitDrawList(Device& device, DeviceContext& ctx,
                        const DrawCommand* first, const DrawCommand* last,
                        const Assets::ResourceManager& resources,
                        MeshDrawItem* batchArena, size_t batchArenaCapacity,
                        SubmitState& state);

    // Druhy chyb hry, ktere prehrani hlasi (kazdy jednou za beh).
    enum class SubmitMisuse : uint32_t {
        UnknownInstance,       // DrawMesh: handle instance nicemu nepatri
        UnknownFramebuffer,    // SetFramebuffer: target zarizeni nezna
        UnknownDepthbuffer,    // SetDepthbuffer: target zarizeni nezna
        UnknownTexture,        // SetTexture: textura neni v ulozisti
        UnknownCaptureTexture, // CopyColor/CopyDepthGray: textura neni v ulozisti
        StaticCaptureTexture,  // zachyceni do staticke textury
        CaptureIntoItself,     // zachyceni do textury navazane jako zdroj
        UnknownShader,         // SetShader: id mimo FragmentShaderId
        DepthAsFramebuffer,    // SetFramebuffer: hloubkovy target (nema barvu)
        ColorAsDepthbuffer,    // SetDepthbuffer: barevny target (nema hloubku)
        Count
    };

    // Co si prehrani pamatuje mezi snimky: co uz nahlasilo (chyba hry
    // opakovana kazdy snimek se nahlasi jen jednou) a ktera zachyceni se
    // nepovedla (nezkousi se znovu, dokud se nezmeni rozmer zdroje). Drzi ho
    // volajici - FramePipeline po cely beh. Pevna velikost, zadna alokace.
    struct SubmitState {
        uint32_t reported = 0;   // bit = SubmitMisuse
        bool wasReported(SubmitMisuse m) const noexcept { return (reported >> static_cast<uint32_t>(m)) & 1u; }

        // Textura, jejiz obraz se nepodarilo zmenit na rozmer zdroje (jeden
        // zaznam na texturu). Novy zaznam jde do prazdneho mista; kdyz zadne
        // neni, prepise se jiny zaznam (dokola) a jeho textura se zkusi
        // znovu - pri vic selhavajicich texturach nez kCaptureFailures se
        // tak muze kazda zkouset kazdy snimek.
        struct CaptureFailure {
            Assets::TextureHandle texture = Assets::TEXTURE_HANDLE_INVALID;
            uint32_t width = 0;
            uint32_t height = 0;
        };
        static constexpr size_t kCaptureFailures = 4;
        CaptureFailure captureFailures[kCaptureFailures];
        uint32_t nextCaptureFailure = 0;

        CaptureFailure* findCaptureFailure(Assets::TextureHandle texture) noexcept
        {
            for (CaptureFailure& f : captureFailures)
                if (f.texture == texture) return &f;
            return nullptr;
        }

        // misto pro novy zaznam: prazdne, jinak dalsi na rade
        CaptureFailure& newCaptureFailure() noexcept
        {
            if (CaptureFailure* empty = findCaptureFailure(Assets::TEXTURE_HANDLE_INVALID)) return *empty;
            CaptureFailure& victim = captureFailures[nextCaptureFailure];
            nextCaptureFailure = (nextCaptureFailure + 1) % kCaptureFailures;
            return victim;
        }
    };

    namespace detail {

        // Stav jednoho prehrani + executory jednotlivych commandu.
        template <typename Device>
        struct DrawListReplay {

            using Cmd = DrawCommand;
            using Ctx = DeviceContext;

            Device& device;
            Ctx& ctx;
            const Assets::ResourceManager& resources;
            MeshDrawItem* batchArena;
            size_t batchArenaCapacity;
            SubmitState& state;

            // Chyba hry v seznamu: poprve nahlasit, v Debug zastavit (assert
            // az po hlaseni). Jen cesta selhani - na bezne ceste se nevola.
            template <typename Handle>
            void misuse(SubmitMisuse kind, Handle h) noexcept
            {
                misuse(kind, static_cast<uint32_t>(h.index), static_cast<uint32_t>(h.generation));
            }

            // totez pro hodnotu, ktera neni handle (id shaderu: generace 0)
            void misuse(SubmitMisuse kind, uint32_t index, uint32_t generation) noexcept
            {
                static constexpr const char* kWhat[] = {
                    "DrawMesh s handlem instance, ktery nicemu nepatri",
                    "SetFramebuffer s targetem, ktery zarizeni nezna",
                    "SetDepthbuffer s targetem, ktery zarizeni nezna",
                    "SetTexture s texturou, ktera neni v ulozisti",
                    "zachyceni do textury, ktera neni v ulozisti",
                    "zachyceni do staticke textury (jen dynamic)",
                    "zachyceni do textury, ktera je zaroven zdrojem",
                    "SetShader s id, ktere neni ve FragmentShaderId",
                    "SetFramebuffer s hloubkovym targetem",
                    "SetDepthbuffer s barevnym targetem",
                };
                static_assert(std::size(kWhat) == static_cast<size_t>(SubmitMisuse::Count));

                const uint32_t bit = 1u << static_cast<uint32_t>(kind);
                if ((state.reported & bit) == 0) {
                    state.reported |= bit;
                    Core::Log::error("draw list: %s (handle %u/%u) - command se preskoci; dalsi takove se nehlasi",
                                     kWhat[static_cast<uint32_t>(kind)],
                                     static_cast<unsigned>(index), static_cast<unsigned>(generation));
                }
                GLIBPP_CONTRACT_ASSERT(false, "chyba hry v draw listu - viz hlaseni (Core::Log)");
            }

            void run(const Cmd* it, const Cmd* last)
            {
                while (it != last)
                {
                    if (it->kind == Cmd::Kind::DrawMesh) { it = submitMeshRun(it, last); continue; }

                    kDispatch[static_cast<size_t>(it->kind)](*this, *it);
                    ++it;
                }
            }

            // Slouci co nejdelsi usek DrawMesh commandu se shodnym klicem davky do
            // jednoho volani backendu; vraci prvni command ZA zpracovanym usekem.
            //
            // Klic je {mesh, wireframe} - barva se zamerne NEUCASTNI: kazda instance
            // scenerie ma vlastni odstin, takze s barvou v klici by se neslouclo nic.
            // Shader/textura/targety v klici byt nemusi, usek je nikdy neprekroci.
            const Cmd* submitMeshRun(const Cmd* first, const Cmd* last)
            {
                // INVALID se tise preskoci (prvni framy drzi default-konstruovany stav);
                // jiny neplatny handle je chyba hry
                if (!resources.meshInstanceIsValid(first->drawMesh.instance)) [[unlikely]] {
                    if (!(first->drawMesh.instance == Assets::MESH_INSTANCE_HANDLE_INVALID))
                        misuse(SubmitMisuse::UnknownInstance, first->drawMesh.instance);
                    return first + 1;
                }

                // reference do StableRegistry je stabilni - instance jsou po freeze() zamrzle
                const Geometry::MeshInstance& head = resources.meshInstanceGet(first->drawMesh.instance);
                const Geometry::MeshBounds& bounds = resources.meshBounds(head.mesh);
                const Mtx4 viewProjection = ctx.getViewProjection();

                // Davkuje se jen tam, kde je poradi uvnitr davky nepodstatne: vyplnene
                // trojuhelniky s bindnutou hloubkou (o viditelnosti rozhoduje depth
                // buffer). Drateny model hloubku ignoruje - debug overlay, kde plati
                // "posledni emit vyhrava" - takovy draw proto jde sam.
                if (head.wireframe || ctx.depthbufferHandle == TARGET_INVALID || batchArenaCapacity == 0)
                {
                    execDrawMesh(*this, *first);
                    return first + 1;
                }

                size_t count = 0;
                const Cmd* it = first;
                for (; it != last && it->kind == Cmd::Kind::DrawMesh && count < batchArenaCapacity; ++it)
                {
                    if (!resources.meshInstanceIsValid(it->drawMesh.instance)) break;

                    const Geometry::MeshInstance& inst = resources.meshInstanceGet(it->drawMesh.instance);
                    if (!(inst.mesh == head.mesh) || inst.wireframe) break;

                    const Mtx4 model = it->drawMesh.world * inst.localTransform;
                    if (Geometry::boundsOutsideClip(viewProjection * model, bounds)) continue;   // mimo pohled
                    batchArena[count++] = { model, inst.color };
                }

                if (count == 0) return it;
                if (count == 1)
                    device.drawMesh(ctx, head.mesh, batchArena[0].transform, batchArena[0].color, false);
                else
                    device.drawMeshBatch(ctx, head.mesh, batchArena, static_cast<uint32_t>(count), false);

                return it;
            }

            // ---- executory draw commandu ----
            // jednotna signatura (DrawListReplay&, command) kvuli dispatch tabulce

            static void execDrawMesh(DrawListReplay& r, const Cmd& c)
            {
                // vola ho jen submitMeshRun, ktery handle uz overil (a chybu
                // hry nahlasil); kontrola zustava jako pojistka
                if (!r.resources.meshInstanceIsValid(c.drawMesh.instance)) return;
                const Geometry::MeshInstance& inst = r.resources.meshInstanceGet(c.drawMesh.instance);
                const Mtx4 model = c.drawMesh.world * inst.localTransform;
                if (Geometry::boundsOutsideClip(r.ctx.getViewProjection() * model, r.resources.meshBounds(inst.mesh))) return;   // mimo pohled
                r.device.drawMesh(r.ctx, inst.mesh, model, inst.color, inst.wireframe);
            }

            static void execDrawAxis(DrawListReplay& r, const Cmd& c)
            {
                r.device.drawAxis(r.ctx, c.drawAxis.world);
            }

            static void execSetView(DrawListReplay& r, const Cmd& c)
            {
                r.ctx.setView(c.matrix.matrix);
            }

            static void execSetProjection(DrawListReplay& r, const Cmd& c)
            {
                r.ctx.setProjection(c.matrix.matrix);
            }

            static void execSetViewport(DrawListReplay& r, const Cmd& c)
            {
                r.ctx.setViewport(c.viewport.viewport);
            }

            // Target od hry: TARGET_INVALID = nic nenavazat; neznamy handle je
            // chyba hry a nenavaze se taky (kresleni do nej se pak preskoci).
            // Totez target druheho druhu - hloubkovy na miste barevneho a naopak.
            TargetHandle checkedTarget(TargetHandle h, SubmitMisuse kind)
            {
                if (h == TARGET_INVALID) return h;
                if (device.targetIsValid(h)) [[likely]] {
                    const bool wantsDepth = kind == SubmitMisuse::UnknownDepthbuffer;
                    if (isDepthFormat(device.targetGet(h).descriptor.format) == wantsDepth) [[likely]] return h;
                    misuse(wantsDepth ? SubmitMisuse::ColorAsDepthbuffer : SubmitMisuse::DepthAsFramebuffer, h);
                    return TARGET_INVALID;
                }
                misuse(kind, h);
                return TARGET_INVALID;
            }

            static void execSetFramebuffer(DrawListReplay& r, const Cmd& c)
            {
                r.ctx.framebufferHandle = r.checkedTarget(c.target.target, SubmitMisuse::UnknownFramebuffer);
            }

            static void execSetDepthbuffer(DrawListReplay& r, const Cmd& c)
            {
                r.ctx.depthbufferHandle = r.checkedTarget(c.target.target, SubmitMisuse::UnknownDepthbuffer);
            }

            static void execClear(DrawListReplay& r, const Cmd& c)
            {
                r.ctx.clearColor = c.clear.color;
                r.device.clear(r.ctx);
            }

            static void execSetShader(DrawListReplay& r, const Cmd& c)
            {
                // id mimo tabulku by backend precetl za jejim koncem
                const FragmentShaderId id = c.shader.shader;
                if (static_cast<uint32_t>(id) >= static_cast<uint32_t>(FragmentShaderId::Count)) [[unlikely]] {
                    r.misuse(SubmitMisuse::UnknownShader, static_cast<uint32_t>(id), 0u);
                    return;
                }
                r.ctx.fragmentShader = id;
            }

            static void execSetTexture(DrawListReplay& r, const Cmd& c)
            {
                Assets::TextureHandle t = c.texture.texture;
                if (!(t == Assets::TEXTURE_HANDLE_INVALID) && !r.resources.textureIsValid(t)) [[unlikely]] {
                    r.misuse(SubmitMisuse::UnknownTexture, t);
                    r.ctx.texture = Assets::TEXTURE_HANDLE_INVALID;
                    r.ctx.textureTint = 0xFFFFFFFFu;
                    return;
                }
                // streamovane misto, ktere v zarizeni jeste (nebo uz) nema
                // obsah, kresli svou nahradni texturu - po retezu az k
                // texture s obsahem (Streaming-12; retez konci beznou texturou)
                while (r.resources.textureIsStreamed(t) && !r.device.textureResident(t)) [[unlikely]]
                    t = r.resources.textureFallback(t);
                r.ctx.texture = t;
                r.ctx.textureTint = c.texture.debugTint ? r.resources.textureDebugTint(t) : 0xFFFFFFFFu;
            }

            // Kam zachyceni kopiruje: obraz textury v zarizeni, dorovnany na
            // rozmer zdroje. TARGET_INVALID = neni odkud nebo kam kopirovat.
            TargetHandle captureDestination(TargetHandle source,
                                                             Assets::TextureHandle texture)
            {
                if (source == TARGET_INVALID) return TARGET_INVALID;

                if (texture == Assets::TEXTURE_HANDLE_INVALID) return TARGET_INVALID;
                if (!resources.textureIsValid(texture)) [[unlikely]] {
                    misuse(SubmitMisuse::UnknownCaptureTexture, texture);
                    return TARGET_INVALID;
                }

                // jen dynamicke textury - staticka se sampluje z filtracnich
                // urovni, ne z obrazu, do ktereho by se kopirovalo (viz kontrakt)
                if (!resources.textureGet(texture).dynamic) [[unlikely]] {
                    misuse(SubmitMisuse::StaticCaptureTexture, texture);
                    return TARGET_INVALID;
                }

                // backend zachyceni neumi (zadny obraz textury) - neni chyba hry
                const TargetHandle destination = device.textureTargetGet(texture);
                if (destination == TARGET_INVALID) return TARGET_INVALID;

                // textura navazana jako framebuffer a zachytavana sama do sebe
                if (destination == source) [[unlikely]] {
                    misuse(SubmitMisuse::CaptureIntoItself, texture);
                    return TARGET_INVALID;
                }

                // zdroj je platny: Set* neznamy target nenavaze

                // rozmery zdroje bokem - zmena velikosti cile prestavi jeho objekt
                const uint32_t width = device.targetGet(source).descriptor.width;
                const uint32_t height = device.targetGet(source).descriptor.height;

                const auto& current = device.targetGet(destination).descriptor;
                if (current.width == width && current.height == height) return destination;

                // pri tomto rozmeru zdroje uz se to nepovedlo: znovu az po jeho zmene
                SubmitState::CaptureFailure* failed = state.findCaptureFailure(texture);
                if (failed && failed->width == width && failed->height == height) return TARGET_INVALID;

                // pri neuspechu vraci TARGET_INVALID (zarizeni ho nahlasi) a zachyceni se preskoci
                const TargetHandle resized = device.captureTargetResize(destination, width, height);
                if (resized == TARGET_INVALID) {
                    if (!failed) failed = &state.newCaptureFailure();
                    *failed = { texture, width, height };
                }
                else if (failed) {
                    *failed = {};
                }
                return resized;
            }

            static void execCopyColor(DrawListReplay& r, const Cmd& c)
            {
                const TargetHandle source = r.ctx.framebufferHandle;
                const TargetHandle destination = r.captureDestination(source, c.texture.texture);
                if (destination != TARGET_INVALID) r.device.targetCopyColor(source, destination);
            }

            static void execCopyDepthGray(DrawListReplay& r, const Cmd& c)
            {
                const TargetHandle source = r.ctx.depthbufferHandle;
                const TargetHandle destination = r.captureDestination(source, c.texture.texture);
                if (destination != TARGET_INVALID) r.device.targetCopyDepthGray(source, destination);
            }

            static void execSetLight(DrawListReplay& r, const Cmd& c)
            {
                r.ctx.lightX = c.light.x;
                r.ctx.lightY = c.light.y;
                r.ctx.lightZ = c.light.z;
                const float a = c.light.ambient;
                r.ctx.lightAmbient = a >= 0.0f ? (a <= 1.0f ? a : 1.0f) : 0.0f;   // orez 0..1, NaN -> 0
            }

            using ExecuteFn = void (*)(DrawListReplay&, const Cmd&);

            // dispatch tabulka: index = Cmd::Kind, poradi radku musi sedet s enumem
            static constexpr ExecuteFn kDispatch[] = {
                &DrawListReplay::execDrawMesh,
                &DrawListReplay::execDrawAxis,
                &DrawListReplay::execSetView,
                &DrawListReplay::execSetProjection,
                &DrawListReplay::execSetViewport,
                &DrawListReplay::execSetFramebuffer,
                &DrawListReplay::execSetDepthbuffer,
                &DrawListReplay::execClear,
                &DrawListReplay::execSetShader,
                &DrawListReplay::execSetTexture,
                &DrawListReplay::execCopyColor,
                &DrawListReplay::execCopyDepthGray,
                &DrawListReplay::execSetLight,
            };
            static_assert(std::size(kDispatch) == static_cast<size_t>(Cmd::Kind::Count),
                "dispatch tabulka musi pokryvat vsechny druhy commandu");
        };
    }

    template <typename Device>
    void submitDrawList(Device& device, DeviceContext& ctx,
                        const DrawCommand* first, const DrawCommand* last,
                        const Assets::ResourceManager& resources,
                        MeshDrawItem* batchArena, size_t batchArenaCapacity,
                        SubmitState& state)
    {
        detail::DrawListReplay<Device> replay{ device, ctx, resources, batchArena, batchArenaCapacity, state };
        replay.run(first, last);
    }

}
