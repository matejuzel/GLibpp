#pragma once

#include "Mesh.h"
#include "MeshInstance.h"
#include "ResourceHandles.h"
#include "StableRegistry.h"
#include "TextureData.h"
#include "Mtx4.h"
#include "Color.h"
#include "Contract.h"
#include "Log.h"

#include <atomic>
#include <cstdint>
#include <utility>

namespace GLibpp::Assets {

    // Kanonicke uloziste assetu (meshe, instance) + jejich identita (handly).
    // Netemplatovana trida bez znalosti backendu - residency (kopie geometrie,
    // offsety, VBO, ...) je privatni vec konkretniho Device, klicovana handlem.
    //
    // Vytvari ho hostitel (Host::run) a plni hra v Game::setup (assety = obsah aplikace);
    // vykreslovani dostava referenci a orchestruje: na zacatku Renderer::runLoop
    // (FramePipeline::uploadResources) zavola freeze() a upload walk
    // (meshForEach -> device.meshRegister).
    //
    // Vlaknovy kontrakt: registrace POUZE pred startem render vlakna (registry neni
    // thread-safe); po freeze() na data saha vyhradne render vlakno (vc. meshGetDynamic).
    // Budouci runtime tvorba z logickeho vlakna pujde pres SPSC upload frontu
    // konzumovanou na render vlakne - verejne API se tim nezmeni.
    //
    // Porusene volani je chyba programatora (Core/Contract.h, backlog
    // Stabilita-6): registrace nebo odebrani po freeze(), instance neplatneho
    // meshe, neplatna data textury. V Debug ji zastavi assert; v Release se
    // volani preskoci (registrace vrati neplatny handle, uloziste se nezmeni)
    // a kazdy druh se jednou nahlasi (Core::Log). Priznak freeze je atomicky:
    // registrace, ktera uz freeze vidi, se odmitne bez souberu (registr se
    // pri tom necte). Registraci SOUBEZNOU s freeze to nechrani (zjisti
    // "nezmrazeno" a zapise, zatimco render vlakno uz nahrava) - registrace
    // proto patri jen do Game::setup, ktery skonci pred startem render vlakna.
    //
    // meshRemove nekontroluje, zda na mesh neukazuje instance; takova
    // instance pak kresli nic a tise (backlog Stabilita-9).
    //
    // Gettery (meshGet, meshInstanceGet, textureGet) predpokladaji platny
    // handle (Debug assert); kdo si neni jisty, zepta se *IsValid.
    struct ResourceManager {

        // vraci handle okamzite; volajici nesmi predpokladat synchronni rezidenci dat v backendu
        MeshHandle meshRegister(Geometry::Mesh mesh)
        {
            if (rejected(isFrozen(), Misuse::AfterFreeze, "meshRegister")) return MESH_HANDLE_INVALID;
            return meshes.add(std::move(mesh));
        }

        const Geometry::Mesh& meshGet(MeshHandle h) const
        {
            return meshes.get(h);
        }

        // mutable pristup pro dynamicke meshe (napr. GridWave) - jen render vlakno,
        // in-place mutace dat bez alokaci; po zmene je nutne notifikovat backend (device.meshUpdate)
        Geometry::Mesh& meshGetDynamic(MeshHandle h)
        {
            return meshes.get(h);
        }

        bool meshIsValid(MeshHandle h) const
        {
            return meshes.isValid(h);
        }

        // jen pred freeze - backend mesh jeste nevidel (upload probiha az pri freeze v runLoop)
        void meshRemove(MeshHandle h)
        {
            if (rejected(isFrozen(), Misuse::AfterFreeze, "meshRemove")) return;
            meshes.remove(h);
        }

        // iterace pres vsechny meshe (handle + data) - upload walk na zacatku runLoop
        template<typename F>
        void meshForEach(F&& f) const
        {
            meshes.forEach(std::forward<F>(f));
        }

        // instance musi ukazovat na platny mesh
        MeshInstanceHandle meshInstanceRegister(MeshHandle mesh,
                                                const Mtx4& localTransform = Mtx4::Identity(),
                                                Render::Color color = Render::Color::Grayscale(0.3f),
                                                bool wireframe = false)
        {
            if (rejected(isFrozen(), Misuse::AfterFreeze, "meshInstanceRegister")) return MESH_INSTANCE_HANDLE_INVALID;
            if (rejected(!meshes.isValid(mesh), Misuse::InstanceOfInvalidMesh, "meshInstanceRegister")) return MESH_INSTANCE_HANDLE_INVALID;
            return instances.add(Geometry::MeshInstance{ mesh, localTransform, color, wireframe });
        }

        const Geometry::MeshInstance& meshInstanceGet(MeshInstanceHandle h) const
        {
            return instances.get(h);
        }

        bool meshInstanceIsValid(MeshInstanceHandle h) const
        {
            return instances.isValid(h);
        }

        // textury - stejny kontrakt jako meshe: registrace jen pred freeze,
        // upload walk na zacatku runLoop (textureForEach -> device.textureRegister);
        // data musi byt platna (TextureData::isValid)
        TextureHandle textureRegister(TextureData texture)
        {
            if (rejected(isFrozen(), Misuse::AfterFreeze, "textureRegister")) return TEXTURE_HANDLE_INVALID;
            if (rejected(!texture.isValid(), Misuse::InvalidTextureData, "textureRegister")) return TEXTURE_HANDLE_INVALID;
            return textures.add(std::move(texture));
        }

        const TextureData& textureGet(TextureHandle h) const
        {
            return textures.get(h);
        }

        bool textureIsValid(TextureHandle h) const
        {
            return textures.isValid(h);
        }

        template<typename F>
        void textureForEach(F&& f) const
        {
            textures.forEach(std::forward<F>(f));
        }

        // vola render vlakno na zacatku runLoop - od te chvile je registrace zakazana
        void freeze() noexcept
        {
            frozen.store(true, std::memory_order_release);
        }

    private:

        enum class Misuse : uint32_t { AfterFreeze, InstanceOfInvalidMesh, InvalidTextureData };

        bool isFrozen() const noexcept
        {
            return frozen.load(std::memory_order_acquire);
        }

        // true = kontrakt je poruseny a volajici volani preskoci. Kazdy druh
        // se nahlasi jen poprve; hlaseni vznikne driv nez Debug assert.
        bool rejected(bool violated, Misuse kind, const char* call) noexcept
        {
            if (!violated) [[likely]] return false;

            static constexpr const char* kWhat[] = {
                "registrace nebo odebrani assetu po startu vykreslovani (freeze)",
                "instance neplatneho meshe",
                "neplatna data textury",
            };
            const uint32_t bit = 1u << static_cast<uint32_t>(kind);
            if ((reported.fetch_or(bit, std::memory_order_relaxed) & bit) == 0) {
                Core::Log::error("assety: %s: %s - volani se preskoci; dalsi takove se nehlasi",
                                 call, kWhat[static_cast<uint32_t>(kind)]);
            }
            GLIBPP_CONTRACT_ASSERT(false, "porusen kontrakt ResourceManager - viz hlaseni (Core::Log)");
            return true;
        }

        Core::StableRegistry<Geometry::Mesh> meshes;
        Core::StableRegistry<Geometry::MeshInstance> instances;
        Core::StableRegistry<TextureData> textures;
        std::atomic<bool> frozen{ false };
        std::atomic<uint32_t> reported{ 0 };   // bit = Misuse, ktery uz byl nahlasen
    };

}
