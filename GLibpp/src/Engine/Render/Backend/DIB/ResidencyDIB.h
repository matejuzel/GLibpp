#pragma once

#include "RenderTargetDIB.h"
#include "GeometryInputDIB.h"
#include "HandleMap.h"
#include "MeshResidency.h"
#include "PreparedTexture.h"
#include "ResourceHandles.h"
#include "RipMap.h"
#include "StableRegistry.h"
#include "TargetHandle.h"
#include "TextureData.h"

#include <algorithm>
#include <cstdint>
#include <utility>

namespace GLibpp::Render
{

    // Co ma backend DIB ve sve pameti: targety, geometrie meshu a textury.
    // Kreslit ani zobrazovat neumi - vydava jen pohledy (MeshView, TextureView)
    // a targety. Po nahrani je sobestacny, na kanonicka data v ResourceManageru
    // uz nesaha.
    //
    // Hledani a uvolneni snesou jakykoli handle: neznamy, zastaraly i neplatny
    // = nullptr / prazdny pohled / nic se nestane. Vkladani (meshAdd, textureAdd,
    // textureStream, textureReserve) ceka platny handle z ResourceManageru. Funkce
    // bez noexcept mohou hodit (dosla pamet); co uz
    // bylo ulozene, zustane platne. Jen render vlakno.
    class ResidencyDIB
    {
    public:

        // ---- targety ----

        TargetHandle targetCreate(const RenderTargetDescriptor& descriptor)
        {
            return targets.add(descriptor);
        }

        // Zmeni rozmer targetu na miste, handle zustava; kdyz to nejde
        // (vyjimka), target zustane, jaky byl (Chyba-4).
        TargetHandle targetResize(TargetHandle h, uint32_t width, uint32_t height)
        {
            if (width == 0 || height == 0)
            {
                return TARGET_INVALID;
            }
            RenderTargetDIB* current = target(h);
            if (!current)
            {
                return TARGET_INVALID;
            }

            current->resize(width, height);   // pri vyjimce zustane, jaky byl
            return h;
        }

        [[nodiscard]] RenderTargetDIB* target(TargetHandle h) noexcept
        {
            return targets.isValid(h) ? &targets.get(h) : nullptr;
        }

        [[nodiscard]] const RenderTargetDIB* target(TargetHandle h) const noexcept
        {
            return targets.isValid(h) ? &targets.get(h) : nullptr;
        }

        // ---- meshe ----

        void meshAdd(Assets::MeshHandle h, const Geometry::MeshData& mesh)
        {
            meshes.add(h, mesh);
        }

        // prepise vrcholy; pocty se menit nesmi (MeshResidency::update)
        void meshUpdate(Assets::MeshHandle h, const Geometry::MeshData& mesh) noexcept
        {
            meshes.update(h, mesh);
        }

        // vyplni out; false = mesh tu neni
        [[nodiscard]] bool meshView(Assets::MeshHandle h, MeshView& out) const noexcept
        {
            const MeshRange* range = meshes.find(h);
            if (!range)
            {
                return false;
            }
            out.positions = meshes.positions().data() + range->vertexOffset;
            out.vertexCount = range->vertexCount;
            out.uvs = meshes.uvs().data() + size_t(range->vertexOffset) * 2;
            out.normals = range->normalOffset == MeshRange::kNoNormals
                ? nullptr : meshes.normals().data() + size_t(range->normalOffset) * 3;
            out.colors = range->colorOffset == MeshRange::kNoColors
                ? nullptr : meshes.colors().data() + range->colorOffset;
            out.custom = range->customCount == 0 ? nullptr : meshes.custom().data() + range->customOffset;
            out.customCount = range->customCount;
            out.indices = meshes.indices().data() + range->indexOffset;
            out.indexCount = range->indexCount;
            return true;
        }

        // ---- textury ----

        // Textura registrovana pri startu: target s kopii pixelu (jde do nej
        // i kreslit), staticka navic filtracni urovne.
        void textureAdd(Assets::TextureHandle h, const Assets::TextureData& texture)
        {
            if (!texture.isValid())
            {
                return;
            }

            textures.reserve(h);

            const TargetHandle t = targetCreate(RenderTargetDescriptor::Texture(texture.width, texture.height));
            std::copy(texture.pixels.begin(), texture.pixels.end(), targets.get(t).framebuffer);

            Texture& entry = textures.put(h);
            entry.target = t;
            entry.streamed = false;   // put() hodnotu nenuluje (HandleMap)
            entry.width = entry.height = 0;

            // filtracni urovne pro staticke assety; dynamicke textury (capture,
            // render-to-texture) je nemaji - po prvnim framu by lhaly.
            // Pamet: cela tabulka je ~4x zdrojovy obrazek (viz RipMap.h)
            if (!texture.dynamic)
            {
                entry.rip = buildRipMap(texture.pixels.data(), texture.width, texture.height);
            }
        }

        // Obsah streamovaneho mista (GuardedBackend::textureStream, Streaming-12):
        // jen uz postavene urovne z PreparedTexture, prevzate presunem (uroven 0
        // je obraz sam) - zadny target, kopie ani alokace; stary obsah jde do
        // retired (bez nej se uvolni). Bez noexcept: misto neohlasene
        // textureReserve zvetsi tabulku a to muze hodit.
        bool textureStream(Assets::TextureHandle h, PreparedTexture&& texture, PreparedTexture* retired)
        {
            if (!texture.data.isValid() || texture.levels.empty())
            {
                return false;
            }

            textures.reserve(h);

            textureEvict(h, retired);   // stary obsah do retired (nebo se uvolni)

            Texture& entry = textures.put(h);
            entry.target = TARGET_INVALID;
            entry.streamed = true;
            entry.width = texture.data.width;
            entry.height = texture.data.height;
            entry.rip = std::move(texture.levels);
            return true;
        }

        // pripravi radek mista, aby textureStream uz nealokoval
        void textureReserve(Assets::TextureHandle h)
        {
            textures.reserve(h);
        }

        void textureEvict(Assets::TextureHandle h, PreparedTexture* retired) noexcept
        {
            if (!textureResident(h))
            {
                return;
            }
            Texture& entry = *textures.find(h);
            if (entry.streamed)
            {
                if (retired)
                {
                    retired->levels = std::move(entry.rip);   // uvolni volajici jinde
                }
                else
                {
                    entry.rip = RipLevels{};
                }
            }
            else
            {
                targets.remove(entry.target);
                entry.rip = RipLevels{};
            }
            // po polozkach, ne `entry = {}`: docasna Texture by v Debugu
            // alokovala pomocne objekty svych vektoru (Chyba-23)
            entry.target = TARGET_INVALID;
            entry.streamed = false;
            entry.width = entry.height = 0;
            entry.rip.levelsU = entry.rip.levelsV = 0;
            textures.erase(h);
        }

        [[nodiscard]] bool textureResident(Assets::TextureHandle h) const noexcept
        {
            const Texture* entry = textures.find(h);
            return entry && (entry->streamed || targets.isValid(entry->target));
        }

        // Target textury (render-to-texture): co se do nej nakresli, vzorkuje
        // dalsi pruchod bez kopirovani. Streamovane misto target nema.
        [[nodiscard]] TargetHandle textureTarget(Assets::TextureHandle h) const noexcept
        {
            const Texture* entry = textures.find(h);
            return entry ? entry->target : TARGET_INVALID;
        }

        // Pohled pro vzorkovani; prazdny (pixels == nullptr), kdyz textura
        // neni nebo ztratila target.
        [[nodiscard]] TextureView textureView(Assets::TextureHandle h) const noexcept
        {
            static constexpr uint32_t kSingleLevelOffset[1] = { 0u };

            TextureView view;
            const Texture* entry = textures.find(h);
            if (!entry)
            {
                return view;
            }

            if (entry->streamed)
            {
                view.width = entry->width;
                view.height = entry->height;
            }
            else
            {
                const RenderTargetDIB* image = target(entry->target);
                if (!image)
                {
                    return view;
                }
                view.width = image->descriptor.width;
                view.height = image->descriptor.height;

                if (entry->rip.empty())
                {
                    // dynamicka textura: vzorkuje se primo target (zadna kopie)
                    view.pixels = image->framebuffer;
                    view.levelOffsets = kSingleLevelOffset;
                    return view;
                }
            }

            // souvisla tabulka urovni (uroven 0 je jeji zacatek)
            view.pixels = entry->rip.texels.data();
            view.levelOffsets = entry->rip.offsets.data();
            view.levelsU = entry->rip.levelsU;
            view.levelsV = entry->rip.levelsV;
            return view;
        }

    private:

        struct Texture
        {
            TargetHandle target = TARGET_INVALID;

            // filtracni urovne (RIP-map) - prazdne u dynamickych textur,
            // ktere plni kresleni; sampler pak jede jen na urovni 0
            RipLevels rip;

            // streamovane misto: jen RIP prevzaty z PreparedTexture, zadny
            // target - zapojeni nic nealokuje ani nekopiruje (Chyba-23);
            // rozmer je tady
            bool streamed = false;
            uint32_t width = 0, height = 0;
        };

        Core::StableRegistry<RenderTargetDIB, RenderTargetTag> targets;
        MeshResidency meshes;
        Core::HandleMap<Texture, Assets::TextureData> textures;
    };

}
