#pragma once

#include "MeshData.h"
#include "Material.h"
#include "Font.h"
#include "Bounds.h"
#include "ResourceHandles.h"
#include "StableRegistry.h"
#include "StaticSet.h"
#include "TextureData.h"
#include "Mtx4.h"
#include "Color.h"
#include "Contract.h"
#include "Log.h"

#include <cmath>
#include <algorithm>
#include <atomic>
#include <cstdint>
#include <functional>
#include <memory>
#include <utility>
#include <vector>

namespace GLibpp::Assets
{

    // Kanonicke uloziste assetu (meshe, textury, materialy) + jejich identita (handly).
    // Netemplatovana trida bez znalosti backendu - residency (kopie geometrie,
    // offsety, VBO, ...) je privatni vec konkretniho Backend, klicovana handlem.
    //
    // Vytvari ho hostitel (Host::run) a plni hra v Game::setup (assety = obsah aplikace);
    // vykreslovani dostava referenci a orchestruje: na zacatku Renderer::runLoop
    // (FramePipeline::uploadResources) zavola freeze() a upload walk
    // (meshForEach -> backend.meshRegister).
    //
    // Vlaknovy kontrakt: registrace POUZE pred startem render vlakna (registry neni
    // thread-safe); po freeze() na data saha vyhradne render vlakno (vc. meshGetDynamic).
    // Budouci runtime tvorba z logickeho vlakna pujde pres SPSC upload frontu
    // konzumovanou na render vlakne - verejne API se tim nezmeni.
    //
    // Porusene volani je chyba programatora (Core/Contract.h, backlog
    // Stabilita-6): registrace po freeze(), neplatna data meshe,
    // textury nebo materialu. V Debug ji zastavi assert; v Release se
    // volani preskoci (registrace vrati neplatny handle, uloziste se nezmeni)
    // a kazdy druh se jednou nahlasi (Core::Log). Priznak freeze je atomicky:
    // registrace, ktera uz freeze vidi, se odmitne bez souberu (registr se
    // pri tom necte). Registraci SOUBEZNOU s freeze to nechrani (zjisti
    // "nezmrazeno" a zapise, zatimco render vlakno uz nahrava) - registrace
    // proto patri jen do Game::setup, ktery skonci pred startem render vlakna.
    //
    // Instance (MeshInstance: mesh + material + odstin) tu nejsou: jsou to
    // hodnoty hry (Registr-3). Co je zaregistrovane, zustava az do konce behu;
    // odebirani prijde s uvolnovanim za behu (Streaming-2, Streaming-3).
    //
    // Gettery (meshGet, textureGet) predpokladaji platny
    // handle (Debug assert); kdo si neni jisty, zepta se *IsValid. V Release
    // se handle u getteru NEKONTROLUJE - neplatny handle je nedefinovane
    // chovani (cteni mimo registr nebo pres nullptr). Hranici API tu hlidaji
    // volajici: prehravani draw listu (DrawListSubmit) overi handle od hry
    // pres *IsValid driv, nez getter zavola.
    struct ResourceManager
    {

        // Data musi byt platna (MeshData::isValid) - overi se tady, jednou, a
        // vykreslovani na to spoleha. Neplatna = chyba programatora (viz uvod).
        // vraci handle okamzite; volajici nesmi predpokladat synchronni rezidenci dat v backendu
        // Data si necha, proto &&: volajici preda docasny objekt nebo napise
        // std::move, kopii si musi rict (MeshData(mesh)).
        MeshHandle meshRegister(Geometry::MeshData&& mesh)
        {
            if (rejected(isFrozen(), Misuse::AfterFreeze, "meshRegister"))
            {
                return MESH_HANDLE_INVALID;
            }
            if (rejected(!mesh.isValid(), Misuse::InvalidMeshData, "meshRegister"))
            {
                return MESH_HANDLE_INVALID;
            }
            const Geometry::MeshBounds bounds = Geometry::computeBounds(mesh.positions);
            const MeshHandle added = meshes.add(std::move(mesh));
            if (meshBoundsByIndex.size() <= added.index)
            {
                meshBoundsByIndex.resize(size_t(added.index) + 1);
            }
            meshBoundsByIndex[added.index] = bounds;
            return added;
        }

        // Misto pro STREAMOVANOU sit (backlog Streaming-20): handle, jehoz obsah se za behu
        // nahrava a uvolnuje (Render::MeshStreaming - hra rekne load / release v kroku logiky).
        // Dokud obsah neni v backendu, nekresli se nic. source sit vyrobi, treba ze souboru;
        // vola ho jen pracovni vlakno, i opakovane, a selhani hlasi vyjimkou. bounds je obalka
        // vseho, co source muze dat, v souradnicich meshe: mimo zaber se misto nekresli.
        // Jen pred freeze; kanonicka data mista jsou prazdna (meshGet).
        using MeshSource = std::function<Geometry::MeshData()>;

        MeshHandle meshRegisterStreamed(const Geometry::MeshBounds& bounds, MeshSource source)
        {
            if (rejected(isFrozen(), Misuse::AfterFreeze, "meshRegisterStreamed"))
            {
                return MESH_HANDLE_INVALID;
            }
            if (rejected(!source, Misuse::MissingMeshSource, "meshRegisterStreamed"))
            {
                return MESH_HANDLE_INVALID;
            }
            const MeshHandle slot = meshRegister(Geometry::MeshData{});
            meshBoundsByIndex[slot.index] = bounds;
            if (meshSources.size() <= slot.index)
            {
                meshSources.resize(size_t(slot.index) + 1);
            }
            meshSources[slot.index] = std::move(source);
            return slot;
        }

        // je h platne misto pro streamovanou sit?
        bool meshIsStreamed(MeshHandle h) const noexcept
        {
            return h.index < meshSources.size() && meshSources[h.index] && meshes.isValid(h);
        }

        // Zdroj site mista; h musi byt misto (meshIsStreamed). Po freeze se nemeni, smi ho
        // cist pracovni vlakno streamovani.
        const MeshSource& meshSource(MeshHandle h) const noexcept
        {
            return meshSources[h.index];
        }

        // Obalka meshe v jeho lokalnich souradnicich (spocitana pri registraci)
        // pro odrezani instanci mimo pohled (DrawListSubmit, Funkce-16).
        // Neplatny handle nebo mesh vydany pres meshGetDynamic = neohranicena
        // obalka (nikdy se neodrezava).
        const Geometry::MeshBounds& meshBounds(MeshHandle h) const noexcept
        {
            static const Geometry::MeshBounds kUnbounded{};
            const bool known = h.index < meshBoundsByIndex.size() && meshes.isValid(h);
            return known ? meshBoundsByIndex[h.index] : kUnbounded;
        }

        // Obalka toho, co se z meshe s timhle materialem opravdu kresli: posunuty
        // povrch (Material::displacement) smi z obalky meshe vycnivat.
        Geometry::MeshBounds drawnBounds(MeshHandle h, const Material& material) const noexcept
        {
            Geometry::MeshBounds bounds = meshBounds(h);
            if (material.displacement > 0.0f || material.measured.heightRange > 0.0f) [[unlikely]]
            {
                const float most = 0.5f * (material.displacement * Material::kLargestDisplacementScale + material.measured.heightRange);
                bounds.min = Vec4(bounds.min.x - most, bounds.min.y - most, bounds.min.z - most, 1.0f);
                bounds.max = Vec4(bounds.max.x + most, bounds.max.y + most, bounds.max.z + most, 1.0f);
            }
            return bounds;
        }

        // Kanonicka data meshe; handle musi byt platny (viz uvod tridy).
        // Odkaz plati po celou dobu uloziste.
        const Geometry::MeshData& meshGet(MeshHandle h) const
        {
            return meshes.get(h);
        }

        // mutable pristup pro dynamicke meshe - jen render vlakno,
        // in-place mutace dat bez alokaci; po zmene je nutne notifikovat backend (backend.meshUpdate)
        // Menit se smi jen hodnoty vrcholu (positions, uvs), ne pocty ani indexy:
        // ty se overily pri registraci a backend si je z meshUpdate nebere.
        // Obalka takoveho meshe prestane platit - mesh se od te chvile nikdy
        // neodrezava (meshBounds).
        // Mesh zapeceny ve staticke sade (staticSetRegister) se menit nesmi -
        // obalky jejich bunek by prestaly platit. Je to chyba programatora:
        // Debug assert, v Release se jednou nahlasi.
        Geometry::MeshData& meshGetDynamic(MeshHandle h)
        {
            const bool baked = h.index < meshInStaticSet.size() && meshInStaticSet[h.index] != 0;
            (void)rejected(baked, Misuse::BakedMeshChanged, "meshGetDynamic");
            if (h.index < meshBoundsByIndex.size())
            {
                meshBoundsByIndex[h.index].bounded = false;
            }
            return meshes.get(h);
        }

        // Patri handle zivemu meshi? MESH_HANDLE_INVALID, cizi = false.
        bool meshIsValid(MeshHandle h) const
        {
            return meshes.isValid(h);
        }

        // iterace pres vsechny meshe (handle + data) - nahrani do backendu (FramePipeline::uploadResources)
        template<typename F>
        void meshForEach(F&& f) const
        {
            meshes.forEach(std::forward<F>(f));
        }

        // Material (shadery, textura, priznaky). Fragment shader musi byt z vyctu
        // FragmentShaderId, vertex shader uvedeny a textura platna nebo TEXTURE_HANDLE_INVALID -
        // overi se tady, jednou, a vykreslovani na to spoleha. Neplatny
        // material je chyba programatora (viz uvod): vrati
        // MATERIAL_HANDLE_INVALID, se kterym instance dostane vychozi material.
        // Dva handly se shodnym obsahem jsou dva ruzne materialy a jejich
        // instance se do spolecne davky neslouci - co ma vypadat stejne, ma
        // sdilet handle.
        // Vlastnost, ktera se s ostatnimi nemuze projevit na zadnem backendu
        // (normalova mapa se shaderem bez svetla, zkresleni bez mapy, ...),
        // chyba neni: material vznikne a kazdy druh se jednou ohlasi varovanim.
        MaterialHandle materialRegister(const Material& material)
        {
            if (rejected(isFrozen(), Misuse::AfterFreeze, "materialRegister"))
            {
                return MATERIAL_HANDLE_INVALID;
            }
            const uint32_t shader = static_cast<uint32_t>(material.shader);
            const bool shaderOk = shader < static_cast<uint32_t>(FragmentShaderId::Count)
                && material.vertexShader != nullptr;
            const bool textureOk = isNoneOrValid(material.texture);
            const bool normalMapOk = isNoneOrValid(material.normalMap);
            const bool heightsOk = isNoneOrValid(material.displacementMap)
                && (material.displacementMap == TEXTURE_HANDLE_INVALID || !textures.get(material.displacementMap).dynamic);
            const Material::MeasuredSurface& measured = material.measured;
            const auto positive = [](float size) { return std::isnormal(size) && size > 0.0f; };
            const bool measuredOk = measured == Material::MeasuredSurface{}
                || (textures.isValid(measured.map) && !textures.get(measured.map).dynamic
                    && positive(measured.heightRange) && positive(measured.width) && positive(measured.depth)
                    && std::isfinite(measured.x) && std::isfinite(measured.z));
            const bool displacementOk = heightsOk && measuredOk
                && std::isfinite(material.displacement) && material.displacement >= 0.0f
                && std::isfinite(material.displacementTile) && material.displacementTile >= Material::kSmallestDisplacementTile;
            const bool numbersOk = material.alphaThreshold >= 0.0f && material.alphaThreshold <= 1.0f
                && std::isfinite(material.normalStrength)
                && std::isfinite(material.parallaxDepth) && material.parallaxDepth >= 0.0f
                && std::isfinite(material.specular)
                && std::isfinite(material.shininess)
                && std::isfinite(material.secondNormalScale) && material.secondNormalScale >= 0.0f
                && std::isfinite(material.distortion) && material.distortion >= 0.0f
                && std::isfinite(material.softDistance) && material.softDistance >= 0.0f;
            const bool fadeOff = material.nearFadeStart == 0.0f && material.nearFadeEnd == 0.0f;
            const bool fadeOk = fadeOff || (std::isfinite(material.nearFadeStart) && material.nearFadeEnd >= 0.0f
                && material.nearFadeEnd < material.nearFadeStart);
            const bool materialOk = shaderOk && textureOk && normalMapOk && displacementOk && numbersOk && fadeOk;
            if (rejected(!materialOk, Misuse::InvalidMaterial, "materialRegister"))
            {
                return MATERIAL_HANDLE_INVALID;
            }
            const MaterialHandle handle = materials.add(Material(material));
            warnAboutIdleProperties(material, handle);
            return handle;
        }

        // Material podle handlu; MATERIAL_HANDLE_INVALID = vychozi material
        // (Material{}). Cizi handle je chyba programatora: Debug assert, v
        // Release taky vychozi material. Odkaz plati po celou dobu uloziste.
        const Material& materialGet(MaterialHandle h) const noexcept
        {
            static const Material kDefault{};
            if (materials.isValid(h))
            {
                return materials.get(h);
            }
            GLIBPP_CONTRACT_ASSERT(h == MATERIAL_HANDLE_INVALID, "materialGet: cizi handle materialu");
            return kDefault;
        }

        // Patri handle zivemu materialu? MATERIAL_HANDLE_INVALID i cizi = false.
        bool materialIsValid(MaterialHandle h) const
        {
            return materials.isValid(h);
        }

        // iterace pres vsechny materialy: f(const Material&) - backend si podle
        // nich pripravi vertex shadery (FramePipeline::uploadResources)
        template<typename F>
        void materialForEach(F&& f) const
        {
            materials.forEach([&](MaterialHandle, const Material& material) { f(material); });
        }

        // Zapece nemenne objekty do jedne sady (StaticSet, backlog Engine-21),
        // kterou pak hra kresli jednim commandem DrawList::drawStatic. Vyplati
        // se pro stovky a vic objektu, ktere stoji na miste po cely beh:
        // prehrani je zahazuje mimo zaber po skupinach, ne po jednom.
        // Instance se zkopiruji (misto ve svete = localTransform); menit,
        // pridat ani skryt jednu z nich pak nejde. Vola se jen v setup, po
        // registraci meshu a materialu. Instance bez meshe se vynechaji,
        // prazdna sada je platna a nekresli nic. Instance s cizim meshem nebo
        // materialem je chyba programatora: odmitne se cela sada.
        StaticSetHandle staticSetRegister(const std::vector<MeshInstance>& instances)
        {
            if (rejected(isFrozen(), Misuse::AfterFreeze, "staticSetRegister"))
            {
                return STATIC_SET_HANDLE_INVALID;
            }
            bool valid = true;
            for (const MeshInstance& instance : instances)
            {
                const bool meshOk = instance.mesh == MESH_HANDLE_INVALID || meshes.isValid(instance.mesh);
                const bool materialOk = instance.material == MATERIAL_HANDLE_INVALID
                    || materials.isValid(instance.material);
                valid = valid && meshOk && materialOk;
            }
            if (rejected(!valid, Misuse::InvalidStaticInstance, "staticSetRegister"))
            {
                return STATIC_SET_HANDLE_INVALID;
            }

            const auto boundsOf = [this](const MeshInstance& instance)
            {
                return drawnBounds(instance.mesh, materialGet(instance.material));
            };
            const auto isBlended = [this](MaterialHandle material)
            {
                return materials.isValid(material) && materials.get(material).blend;
            };
            const auto phaseOf = [this](const MeshInstance& instance)
            {
                return materials.isValid(instance.material) ? materials.get(instance.material).usedPhase(instance.motionPhase) : 0.0f;
            };
            StaticSet set = StaticSet::build(instances, boundsOf, isBlended, phaseOf);
            for (const StaticSet::BlendedItem& item : set.blended)
            {
                markMeshBaked(item.mesh);
            }
            for (const StaticSet::Run& run : set.runs)
            {
                markMeshBaked(run.mesh);
                std::vector<const VertexProgram*>& shaders = set.vertexShaders;
                const VertexProgram* const shader = materialGet(run.material).vertexShader;
                if (std::find(shaders.begin(), shaders.end(), shader) == shaders.end())
                {
                    shaders.push_back(shader);
                }
            }
            if (set.largestRun > largestRun)
            {
                largestRun = set.largestRun;
            }
            return staticSets.add(std::move(set));
        }

        // Sada podle handlu; handle musi byt platny (viz uvod tridy).
        const StaticSet& staticSetGet(StaticSetHandle h) const
        {
            return staticSets.get(h);
        }

        // Patri handle zive sade? STATIC_SET_HANDLE_INVALID i cizi = false.
        bool staticSetIsValid(StaticSetHandle h) const
        {
            return staticSets.isValid(h);
        }

        // Nejvic instanci jednoho meshe a materialu ve vsech sadach: tak velka
        // davka muze z drawStatic vzejit (FramePipeline podle toho pripravi pamet).
        size_t staticSetLargestRun() const noexcept
        {
            return largestRun;
        }

        // textury - stejny kontrakt jako meshe: registrace jen pred freeze,
        // nahrani pres FramePipeline::uploadResources (textureForEach -> backend.textureRegister);
        // data musi byt platna (TextureData::isValid) a necha si je (&&) jako meshRegister
        TextureHandle textureRegister(TextureData&& texture)
        {
            if (rejected(isFrozen(), Misuse::AfterFreeze, "textureRegister"))
            {
                return TEXTURE_HANDLE_INVALID;
            }
            if (rejected(!texture.isValid(), Misuse::InvalidTextureData, "textureRegister"))
            {
                return TEXTURE_HANDLE_INVALID;
            }
            return textures.add(std::move(texture));
        }

        // Pismo pro DrawList::drawText. Obrazek znaku se zaregistruje jako
        // bezna textura. Ukazatel plati po celou dobu uloziste. Neplatna data
        // (FontData::isValid) jsou chyba programatora: vrati nullptr, se
        // kterym drawText nic nekresli.
        const Font* fontRegister(FontData&& font)
        {
            if (rejected(isFrozen(), Misuse::AfterFreeze, "fontRegister"))
            {
                return nullptr;
            }
            if (rejected(!font.isValid(), Misuse::InvalidFont, "fontRegister"))
            {
                return nullptr;
            }
            const TextureHandle atlas = textures.add(std::move(font.atlas));
            fonts.push_back(std::make_unique<Font>(atlas, std::move(font.glyphs), font.lineHeight));
            return fonts.back().get();
        }

        // Kanonicka data textury; handle musi byt platny (viz uvod tridy).
        // U streamovaneho mista jsou prazdna (width = height = 0), u dynamicke
        // textury (capture) zamerne zastarala - obsah zna jen backend.
        const TextureData& textureGet(TextureHandle h) const
        {
            return textures.get(h);
        }

        // Patri handle zive texture (bezne i streamovanemu mistu)?
        // TEXTURE_HANDLE_INVALID i cizi = false.
        bool textureIsValid(TextureHandle h) const
        {
            return textures.isValid(h);
        }

        // Misto pro STREAMOVANOU texturu (backlog Streaming-12): handle, jehoz
        // obsah se za behu nahrava a uvolnuje (Host::TextureStreaming - hra
        // rekne load / release v kroku logiky). Registruje se jako ostatni
        // assety jen pred freeze; za behu se meni jen obsah, ne handly.
        // Dokud obsah neni v backendu (jeste se nenacetl, nepovedl se, nebo
        // byl uvolnen), kresli se misto nej `fallback` - textura zaregistrovana
        // drive, ne dynamicka. Muze to byt i jine streamovane misto: vznikne
        // retez kvalit (napr. 0,5 m -> 1 m -> 2 m/px) a prehravani draw listu
        // po nem jde, dokud nenarazi na texturu s obsahem. Retez vzdy konci
        // beznou texturou (fallback musi existovat drive, cyklus nevznikne);
        // hra se na pripravenost neptá.
        // Kanonicka data mista jsou prazdna (textureGet vrati prazdna data) a
        // upload walk ho preskakuje - obsah nikdy nevlastni ResourceManager.
        // Neplatny fallback je chyba programatora: preskoci se (vrati
        // TEXTURE_HANDLE_INVALID) a jednou nahlasi.
        TextureHandle textureRegisterStreamed(TextureHandle fallback)
        {
            if (rejected(isFrozen(), Misuse::AfterFreeze, "textureRegisterStreamed"))
            {
                return TEXTURE_HANDLE_INVALID;
            }
            const bool fallbackOk = textures.isValid(fallback) && !textures.get(fallback).dynamic;
            if (rejected(!fallbackOk, Misuse::InvalidFallback, "textureRegisterStreamed"))
            {
                return TEXTURE_HANDLE_INVALID;
            }

            const TextureHandle slot = textures.add(TextureData{});
            if (streamedSlots.size() <= slot.index)
            {
                streamedSlots.resize(size_t(slot.index) + 1);
            }
            streamedSlots[slot.index] = StreamedSlot{
                .self = slot,
                .fallback = fallback,
            };
            return slot;
        }

        // je h platne misto pro streamovanou texturu?
        bool textureIsStreamed(TextureHandle h) const noexcept
        {
            return h.index < streamedSlots.size() && streamedSlots[h.index].self == h
                && h != TEXTURE_HANDLE_INVALID;
        }

        // Ladici odstin textury (ARGB; 0xFFFFFFFF = zadny): v ladicim rezimu
        // pruchodu (DrawList::setDebugTint(true)) jim shader obarvi, co
        // textura kresli. Jen pred freeze; neplatny handle je chyba programatora.
        void textureSetDebugTint(TextureHandle h, uint32_t argb)
        {
            if (rejected(isFrozen(), Misuse::AfterFreeze, "textureSetDebugTint"))
            {
                return;
            }
            if (rejected(!textures.isValid(h), Misuse::InvalidTexture, "textureSetDebugTint"))
            {
                return;
            }
            if (debugTints.size() <= h.index)
            {
                debugTints.resize(size_t(h.index) + 1, kNoTint);
            }
            debugTints[h.index] = argb;
        }

        uint32_t textureDebugTint(TextureHandle h) const noexcept
        {
            const bool known = h.index < debugTints.size() && textures.isValid(h);
            return known ? debugTints[h.index] : kNoTint;
        }

        // nahradni textura streamovaneho mista; jinak TEXTURE_HANDLE_INVALID
        TextureHandle textureFallback(TextureHandle h) const noexcept
        {
            return textureIsStreamed(h) ? streamedSlots[h.index].fallback : TEXTURE_HANDLE_INVALID;
        }

        // streamovana mista: f(TextureHandle) - upload walk je ohlasi backendu
        // (GuardedBackend::textureReserve), aby jejich pozdejsi zapojeni nealokovalo
        template<typename F>
        void textureStreamedForEach(F&& f) const
        {
            textures.forEach([&](TextureHandle h, const TextureData&)
            {
                if (textureIsStreamed(h))
                {
                    f(h);
                }
            });
        }

        // textury s kanonickymi daty (upload walk); streamovana mista ne
        template<typename F>
        void textureForEach(F&& f) const
        {
            textures.forEach([&](TextureHandle h, const TextureData& texture)
            {
                if (!textureIsStreamed(h))
                {
                    f(h, texture);
                }
            });
        }

        // vola render vlakno (FramePipeline::uploadResources) - od te chvile je registrace zakazana
        void freeze() noexcept
        {
            frozen.store(true, std::memory_order_release);
        }

    private:

        // poradi odpovida kWhat v rejected
        enum class Misuse : uint32_t
        {
            AfterFreeze,
            InvalidTextureData,
            InvalidFallback,
            InvalidTexture,
            InvalidMeshData,
            InvalidMaterial,
            InvalidStaticInstance,
            BakedMeshChanged,
            InvalidFont,
            MissingMeshSource,
        };

        static constexpr uint32_t kNoTint = 0xFFFFFFFFu;

        // Vlastnosti materialu, ktere se s ostatnimi neprojevi (Engine-35). Hra by
        // jinak hledala, proc neni nic videt. Drateny model vetsinu vlastnosti
        // ignoruje z podstaty, u nej se nehlasi nic.
        void warnAboutIdleProperties(const Material& material, MaterialHandle handle) noexcept
        {
            if (material.wireframe)
            {
                return;
            }
            const bool lit = usesNormalMap(material.shader);
            const bool hasNormalMap = material.normalMap != TEXTURE_HANDLE_INVALID;
            const bool distorts = material.distortion > 0.0f;

            // TexturedLit s texturou a UvDebug vraci vzdy plnou alfu; tu pak muze
            // zeslabit jen ztraceni u kamery nebo mekky okraj (zmeni to Engine-36)
            const bool alwaysOpaque = material.shader == FragmentShaderId::UvDebug
                || (material.shader == FragmentShaderId::TexturedLit && material.texture != TEXTURE_HANDLE_INVALID);
            const bool fades = material.nearFadeStart > 0.0f || material.softDistance > 0.0f;

            warnIdle(material.blend && alwaysOpaque && !fades && !distorts, IdleProperty::Blend, handle,
                     "blend: shader vraci plnou alfu, povrch bude nepruhledny (TexturedLitColored alfu cte)");
            warnIdle(hasNormalMap && !lit, IdleProperty::NormalMap, handle,
                     "normalMap: shader nepocita se svetlem (usesNormalMap)");
            warnIdle(material.parallaxDepth > 0.0f && !(lit && hasNormalMap && !material.alphaTest && !distorts), IdleProperty::Parallax,
                     handle, "parallaxDepth: plati jen s normalMap a shaderem se svetlem, ne s alphaTest a distortion");
            const bool displaceable = material.vertexShader->displaceable;
            warnIdle(material.displacement > 0.0f && (material.displacementMap == TEXTURE_HANDLE_INVALID || !displaceable), IdleProperty::Displacement,
                     handle, "displacement: plati jen s displacementMap a vertex shaderem, ktery ho dovoli (kDisplaceable)");
            warnIdle(material.measured.heightRange > 0.0f && !displaceable, IdleProperty::Measured, handle,
                     "measured: plati jen s vertex shaderem, ktery ho dovoli (kDisplaceable)");
            warnIdle(material.specular > 0.0f && !lit, IdleProperty::Specular, handle,
                     "specular: shader nepocita se svetlem (usesNormalMap)");
            warnIdle(distorts && !material.blend, IdleProperty::Distortion, handle, "distortion: plati jen s blend");
            warnIdle(distorts && material.blend && !(lit && hasNormalMap), IdleProperty::DistortionShader, handle,
                     "distortion: bez normalMap a shaderu se svetlem se povrch nenakresli vubec");
            warnIdle(material.softDistance > 0.0f && !material.blend, IdleProperty::SoftDistance, handle,
                     "softDistance: plati jen s blend");
        }

        // Druh varovani; kazdy se hlasi jednou (bit v idleReported).
        enum class IdleProperty : uint32_t
        {
            Blend,
            NormalMap,
            Parallax,
            Displacement,
            Measured,
            Specular,
            Distortion,
            DistortionShader,
            SoftDistance,
        };

        void warnIdle(bool idle, IdleProperty kind, MaterialHandle handle, const char* what) noexcept
        {
            const uint32_t bit = 1u << static_cast<uint32_t>(kind);
            if (!idle || (idleReported.fetch_or(bit, std::memory_order_relaxed) & bit) != 0)
            {
                return;
            }
            Core::Log::warning("material %u: %s; dalsi takovy se nehlasi", static_cast<unsigned>(handle.index), what);
        }

        bool isNoneOrValid(TextureHandle h) const noexcept
        {
            return h == TEXTURE_HANDLE_INVALID || textures.isValid(h);
        }

        // Mesh je zapeceny v nejake sade - uz se nesmi menit (meshGetDynamic).
        void markMeshBaked(MeshHandle h)
        {
            if (meshInStaticSet.size() <= h.index)
            {
                meshInStaticSet.resize(size_t(h.index) + 1);
            }
            meshInStaticSet[h.index] = 1;
        }

        bool isFrozen() const noexcept
        {
            return frozen.load(std::memory_order_acquire);
        }

        // true = kontrakt je poruseny a volajici volani preskoci. Kazdy druh
        // se nahlasi jen poprve; hlaseni vznikne driv nez Debug assert.
        bool rejected(bool violated, Misuse kind, const char* call) noexcept
        {
            if (!violated) [[likely]]
            {
                return false;
            }

            static constexpr const char* kWhat[] = {
                "registrace assetu po startu vykreslovani (freeze)",
                "neplatna data textury",
                "nahradni textura streamovaneho mista neni platna nedynamicka textura",
                "neplatny handle textury",
                "neplatna data meshe (index mimo vrcholy, pocet indexu neni nasobek tri, nebo spatny pocet UV)",
                "neplatny material (shader mimo FragmentShaderId, chybejici vertex shader nebo cizi textura)",
                "instance staticke sady ma cizi mesh nebo material",
                "zmena meshe zapeceneho ve staticke sade",
                "neplatna data pisma (obrazek, poradi znaku, vyska radku nebo chybejici otaznik)",
                "streamovana sit bez zdroje",
            };
            const uint32_t bit = 1u << static_cast<uint32_t>(kind);
            if ((reported.fetch_or(bit, std::memory_order_relaxed) & bit) == 0)
            {
                Core::Log::error("assety: %s: %s - volani se preskoci; dalsi takove se nehlasi",
                                 call, kWhat[static_cast<uint32_t>(kind)]);
            }
            GLIBPP_CONTRACT_ASSERT(false, "porusen kontrakt ResourceManager - viz hlaseni (Core::Log)");
            return true;
        }

        Core::StableRegistry<Geometry::MeshData> meshes;
        std::vector<Geometry::MeshBounds> meshBoundsByIndex;   // podle indexu handlu meshe
        std::vector<MeshSource> meshSources;                   // totez; prazdny = bezny mesh
        Core::StableRegistry<TextureData> textures;
        Core::StableRegistry<Material> materials;
        Core::StableRegistry<StaticSet> staticSets;
        std::vector<std::unique_ptr<Font>> fonts;              // hra drzi ukazatele, adresa se nesmi zmenit
        std::vector<uint8_t> meshInStaticSet;                  // podle indexu handlu meshe
        size_t largestRun = 0;

        // streamovana mista, indexovana indexem handlu (self rozlisuje generaci)
        struct StreamedSlot
        {
            TextureHandle self = TEXTURE_HANDLE_INVALID;
            TextureHandle fallback = TEXTURE_HANDLE_INVALID;
        };
        std::vector<StreamedSlot> streamedSlots;
        std::vector<uint32_t> debugTints;
        std::atomic<bool> frozen{ false };
        std::atomic<uint32_t> reported{ 0 };   // bit = Misuse, ktery uz byl nahlasen
        std::atomic<uint32_t> idleReported{ 0 };   // bit = druh varovani warnAboutIdleProperties
    };

}
