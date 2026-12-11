#pragma once

#include <cstddef>
#include <cstdint>
#include <iterator>

#include "DrawCommand.h"
#include "MeshDrawItem.h"
#include "MeshInstance.h"
#include "ResourceManager.h"

namespace GLibpp::Render {

    // Submit faze: prehraje linearni seznam draw commandu do zarizeni.
    //
    // Co slibuje:
    //  - Commandy se provadeji v poradi, v jakem jsou v seznamu. Stavove
    //    commandy (SetView, SetProjection, SetViewport, SetFramebuffer,
    //    SetDepthbuffer, SetShader, SetTexture) meni ctx; kazde kresleni a
    //    kazdy Clear vidi presne ten stav, ktery byl nastaven pred nim.
    //  - Kazdy DrawMesh s platnou instanci se vykresli prave jednou, s
    //    transformaci world * localTransform a s barvou sve instance.
    //    DrawMesh s neplatnym handlem instance se tise preskoci.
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
    //  - Zachyceni obrazu: CopyColor zkopiruje barvu PRAVE NASTAVENEHO
    //    framebufferu do textury, CopyDepthGray prevede prave nastaveny depth
    //    buffer do textury jako odstiny sedi. Provedou se na svem miste v
    //    poradi, takze textura dostane obraz se vsim, co se nakreslilo pred
    //    commandem, a s nicim, co prijde po nem. Stav (ctx) nemeni.
    //  - Obraz textury v zarizeni ma po zachyceni rozmer zdroje: kdyz se lisi
    //    (typicky po zmene velikosti okna), pred kopii se na nej zmeni.
    //    Kanonicka TextureData v ulozisti zustava, jak byla.
    //  - Zachytava se jen do DYNAMICKE textury (TextureData::dynamic). Staticka
    //    ma v zarizeni filtracni urovne postavene z puvodniho obrazu a sampler
    //    cte je; zachyceny obraz by nikdo nevidel a zmena rozmeru by vedla ke
    //    cteni mimo ne. Do staticke textury se proto nezachyti nic.
    //  - Zachyceni se tise preskoci, kdyz neni odkud nebo kam kopirovat:
    //    zdroj neni nastaveny (TARGET_INVALID), textura neni v ulozisti nebo
    //    neni dynamicka, nema v zarizeni obraz (nenahrany handle), zmena
    //    rozmeru selhala, nebo je zdrojem obraz teze textury (kopie do sebe).
    //
    // Co neslibuje: poradi instanci uvnitr jedne davky; zda se osamoceny draw
    // preda pres drawMesh, nebo jako davka o jedne polozce; ze neplatny handle
    // uprostred useku davku nerozdeli (dnes ji rozdeli); co se stane pri
    // zachyceni, kdyz nastaveny framebuffer nebo depth buffer v zarizeni
    // neexistuje (handle neni TARGET_INVALID, ale zadnemu targetu nepatri).
    // To je chyba volajiciho: zarizeni dnes vyhodi vyjimku (targetGet),
    // hostitel vykreslovani ukonci a vyjimku vyhodi na volajicim vlakne.
    // Podle pravidel pro chyby to ma byt assert a v Release preskoceni
    // s hlasenim (backlog Stabilita-6).
    //
    // batchArena je pracovni pole volajiciho (zadna alokace za behu). Usek
    // delsi nez arena se rozdeli do vice davek; s prazdnou arenou se
    // neslucuje.
    //
    // Od zarizeni potrebuje: typy Context a TargetHandle, konstantu
    // TARGET_INVALID a metody drawMesh, drawMeshBatch, drawAxis a clear;
    // pro zachyceni navic textureTargetGet, targetGet (a u targetu
    // descriptor.width a descriptor.height), targetResize, targetCopyColor
    // a targetCopyDepthGray.
    // Vola se z render vlakna; resources musi byt po freeze().
    template <typename Device>
    void submitDrawList(Device& device, typename Device::Context& ctx,
                        const DrawCommand<Device>* first, const DrawCommand<Device>* last,
                        const Assets::ResourceManager& resources,
                        MeshDrawItem* batchArena, size_t batchArenaCapacity);

    namespace detail {

        // Stav jednoho prehrani + executory jednotlivych commandu.
        template <typename Device>
        struct DrawListReplay {

            using Cmd = DrawCommand<Device>;
            using Ctx = typename Device::Context;

            Device& device;
            Ctx& ctx;
            const Assets::ResourceManager& resources;
            MeshDrawItem* batchArena;
            size_t batchArenaCapacity;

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
                // INVALID se tise preskoci (prvni framy drzi default-konstruovany stav)
                if (!resources.meshInstanceIsValid(first->drawMesh.instance)) return first + 1;

                // reference do StableRegistry je stabilni - instance jsou po freeze() zamrzle
                const Geometry::MeshInstance& head = resources.meshInstanceGet(first->drawMesh.instance);

                // Davkuje se jen tam, kde je poradi uvnitr davky nepodstatne: vyplnene
                // trojuhelniky s bindnutou hloubkou (o viditelnosti rozhoduje depth
                // buffer). Drateny model hloubku ignoruje - debug overlay, kde plati
                // "posledni emit vyhrava" - takovy draw proto jde sam.
                if (head.wireframe || ctx.depthbufferHandle == Device::TARGET_INVALID || batchArenaCapacity == 0)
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

                    batchArena[count++] = { it->drawMesh.world * inst.localTransform, inst.color };
                }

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
                // INVALID se tise preskoci
                // (napr. prvni framy, kdy triple buffer jeste drzi default-konstruovany stav)
                if (!r.resources.meshInstanceIsValid(c.drawMesh.instance)) return;
                const Geometry::MeshInstance& inst = r.resources.meshInstanceGet(c.drawMesh.instance);
                r.device.drawMesh(r.ctx, inst.mesh, c.drawMesh.world * inst.localTransform, inst.color, inst.wireframe);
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

            static void execSetFramebuffer(DrawListReplay& r, const Cmd& c)
            {
                r.ctx.framebufferHandle = c.target.target;
            }

            static void execSetDepthbuffer(DrawListReplay& r, const Cmd& c)
            {
                r.ctx.depthbufferHandle = c.target.target;
            }

            static void execClear(DrawListReplay& r, const Cmd& c)
            {
                r.ctx.clearColor = c.clear.color;
                r.device.clear(r.ctx);
            }

            static void execSetShader(DrawListReplay& r, const Cmd& c)
            {
                r.ctx.fragmentShader = c.shader.shader;
            }

            static void execSetTexture(DrawListReplay& r, const Cmd& c)
            {
                r.ctx.texture = c.texture.texture;
            }

            // Kam zachyceni kopiruje: obraz textury v zarizeni, dorovnany na
            // rozmer zdroje. TARGET_INVALID = neni odkud nebo kam kopirovat.
            typename Device::TargetHandle captureDestination(typename Device::TargetHandle source,
                                                             Assets::TextureHandle texture)
            {
                if (source == Device::TARGET_INVALID) return Device::TARGET_INVALID;

                // jen dynamicke textury - staticka se sampluje z filtracnich
                // urovni, ne z obrazu, do ktereho by se kopirovalo (viz kontrakt)
                if (!resources.textureIsValid(texture) || !resources.textureGet(texture).dynamic)
                    return Device::TARGET_INVALID;

                const typename Device::TargetHandle destination = device.textureTargetGet(texture);
                if (destination == Device::TARGET_INVALID) return Device::TARGET_INVALID;

                // textura navazana jako framebuffer a zachytavana sama do sebe
                if (destination == source) return Device::TARGET_INVALID;

                // rozmery zdroje bokem - zmena velikosti cile prestavi jeho objekt
                const uint32_t width = device.targetGet(source).descriptor.width;
                const uint32_t height = device.targetGet(source).descriptor.height;

                const auto& current = device.targetGet(destination).descriptor;
                if (current.width == width && current.height == height) return destination;

                // pri neuspechu vraci TARGET_INVALID a zachyceni se preskoci
                return device.targetResize(destination, width, height);
            }

            static void execCopyColor(DrawListReplay& r, const Cmd& c)
            {
                const typename Device::TargetHandle source = r.ctx.framebufferHandle;
                const typename Device::TargetHandle destination = r.captureDestination(source, c.texture.texture);
                if (destination != Device::TARGET_INVALID) r.device.targetCopyColor(source, destination);
            }

            static void execCopyDepthGray(DrawListReplay& r, const Cmd& c)
            {
                const typename Device::TargetHandle source = r.ctx.depthbufferHandle;
                const typename Device::TargetHandle destination = r.captureDestination(source, c.texture.texture);
                if (destination != Device::TARGET_INVALID) r.device.targetCopyDepthGray(source, destination);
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
            };
            static_assert(std::size(kDispatch) == static_cast<size_t>(Cmd::Kind::Count),
                "dispatch tabulka musi pokryvat vsechny druhy commandu");
        };
    }

    template <typename Device>
    void submitDrawList(Device& device, typename Device::Context& ctx,
                        const DrawCommand<Device>* first, const DrawCommand<Device>* last,
                        const Assets::ResourceManager& resources,
                        MeshDrawItem* batchArena, size_t batchArenaCapacity)
    {
        detail::DrawListReplay<Device> replay{ device, ctx, resources, batchArena, batchArenaCapacity };
        replay.run(first, last);
    }

}
