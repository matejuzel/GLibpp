#pragma once

// Co z popisu sceny (scena.json, Assets::SceneDescription) vznikne v prohlizeci
// Svet: materialy, site, seznam kusu a svetla. Jen tady je, co popis nerika a
// patri k tomuto klientovi: vitr, ztraceni listi u kamery, lom vody, pochoden.

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <map>
#include <optional>
#include <stdexcept>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

#include "AssetLoader.h"
#include "Color.h"
#include "FragmentShaderId.h"
#include "Json.h"
#include "Log.h"
#include "MeshInstance.h"
#include "Mtx4.h"
#include "PointLight.h"
#include "ResourceManager.h"
#include "SceneDescription.h"
#include "SceneReader.h"
#include "Vec4.h"
#include "VertexProgram.h"
#include "VertexWind.h"

namespace SceneWorld
{

    namespace Assets = GLibpp::Assets;
    namespace Core = GLibpp::Core;
    namespace Render = GLibpp::Render;

    using MeshInstances = std::vector<Assets::MeshInstance>;

    struct Lamp
    {
        Render::PointLight light;
        float flicker = 0.0f;   // mihotani, 0 = sviti stale stejne
    };

    // Faze pohybu textur podle mista ve svete, 0 az 64 s: kazdy plamen hori jinak,
    // ale pri kazdem spusteni stejne.
    inline float motionPhaseAt(const Vec4& place)
    {
        const float mixed = std::sin(place.x * 12.9898f + place.y * 39.425f + place.z * 78.233f) * 43758.547f;
        const float fraction = mixed - std::floor(mixed);
        return 64.0f * fraction;
    }

    inline Vec4 originOf(const Mtx4& place)
    {
        return Vec4(place.at(0, 3), place.at(1, 3), place.at(2, 3), 1.0f);
    }

    // Dil modelu; mista ve svete se mu davaji az pri kresleni.
    struct ModelPart
    {
        Assets::MeshInstance piece;   // i s dosahem materialu ve visibleTo
        bool blends = false;
        bool burns = false;           // stridane obrazky: kazdy umisteny ma mit svou fazi (motionPhase)
    };

    struct Model
    {
        std::string name;
        std::vector<ModelPart> parts;
    };

    // Objekt, ktery smi program za behu odebrat ("static": false).
    struct MovableObject
    {
        size_t model = 0;            // index do World::models
        Mtx4 place = Mtx4::Identity();
        std::optional<Lamp> lamp;    // poloha v souradnicich modelu
        std::string source;          // jeho text ve scene
    };

    // Site, textury a materialy uz jsou v ulozisti.
    struct World
    {
        MeshInstances pieces;
        Vec4 boundsMin{ 0.0f, 0.0f, 0.0f, 1.0f };
        Vec4 boundsMax{ 0.0f, 0.0f, 0.0f, 1.0f };
        std::vector<Lamp> lamps;
        std::vector<MovableObject> movable;
        std::vector<std::string> keptObjects;    // texty objektu, ktere jdou menit, ale nemaji co ukazat
        Lamp handLamp;        // poloha = nad pocatkem modelu v ruce
        MeshInstances hand;   // model v ruce, nejdriv neprusvitne dily; prazdny = svet ho nema
        std::vector<Model> models;         // vsechny modely podle abecedy, i ty, ktere nikde nestoji
        std::optional<size_t> handModel;   // ktery z nich je model v ruce
    };

    // "hand": { "model", "light" }: pochoden, kterou jde nest v ruce
    inline constexpr const char* kHandSection = "hand";

    class Builder
    {
    public:

        // maxHandParts = z kolika dilu se smi skladat model v ruce
        Builder(Assets::AssetLoader& assets, Assets::ResourceManager& resources, Core::TaskSystem& tasks,
                size_t maxHandParts)
            : m_assets(assets)
            , m_tasks(tasks)
            , m_resources(resources)
            , m_maxHandParts(maxHandParts)
        {
        }

        // Nacte, co scena potrebuje, a sestavi z ni svet; neuplna scena nebo chybejici
        // soubor = std::runtime_error.
        World build(const Assets::SceneDescription& scene)
        {
            m_scene = &scene;
            if (!scene.bounds)
            {
                throw invalid("nema bounds (obalku sveta)");
            }
            m_world.boundsMin = scene.bounds->min;
            m_world.boundsMax = scene.bounds->max;
            readFiles();

            for (const Assets::ScenePieces& pieces : scene.pieces)
            {
                for (const std::string& mesh : pieces.meshes)
                {
                    addPiece(pieceOf(mesh, pieces.material));
                }
            }
            m_parts.reserve(scene.models.size());
            for (const Assets::SceneModel& model : scene.models)
            {
                m_parts.push_back(partsOf(model));
            }
            takeModels();
            takeHand();
            for (const Assets::SceneObject& object : scene.objects)
            {
                addObject(object);
            }
            for (const Assets::SceneScatter& scatter : scene.scatter)
            {
                const MeshInstances& parts = m_parts[scene.modelIndex.at(scatter.model)];
                for (const Assets::ScenePlacement& placement : scatter.places)
                {
                    place(parts, placement.transform, scatter.colored ? &placement.color : nullptr);
                }
            }
            if (m_world.pieces.empty())
            {
                throw invalid("nic nekresli");
            }
            Core::Log::info("Svet: %zu kusu (z toho %zu umistenych modelu), %zu materialu podle %s",
                m_world.pieces.size(), m_placedModels, m_materials.size(), scene.document->name().c_str());
            return std::move(m_world);
        }

    private:

        static constexpr float kLeafFadeStart = 1.5f;   // m od kamery
        static constexpr float kLeafFadeEnd = 0.45f;    // tak daleko sahaji rohy blizke roviny

        struct HandleOrder
        {
            bool operator()(const Assets::MaterialHandle& a, const Assets::MaterialHandle& b) const
            {
                return std::tie(a.index, a.generation) < std::tie(b.index, b.generation);
            }
        };

        std::runtime_error invalid(const std::string& what) const
        {
            return std::runtime_error("Svet: " + m_scene->document->name() + " " + what);
        }

        // Soubory vsech kusu a modelu najednou na vice vlaknech.
        void readFiles()
        {
            std::vector<std::string> meshes;
            std::vector<std::string> images;
            const auto addMaterial = [&](const std::string& name)
            {
                const auto known = m_scene->materialIndex.find(name);
                if (known == m_scene->materialIndex.end())
                {
                    return;
                }
                const Assets::SceneMaterial& material = m_scene->materials[known->second];
                if (!material.texture.empty())
                {
                    images.push_back(material.texture);
                }
                // jen jedno z obojiho, jako normalMapOf
                const std::string& relief = material.heightMap.empty() ? material.normalMap : material.heightMap;
                if (!relief.empty())
                {
                    images.push_back(relief);
                }
            };
            for (const Assets::ScenePieces& pieces : m_scene->pieces)
            {
                meshes.insert(meshes.end(), pieces.meshes.begin(), pieces.meshes.end());
                addMaterial(pieces.material);
            }
            for (const Assets::SceneModel& model : m_scene->models)
            {
                for (const Assets::ScenePart& part : model.parts)
                {
                    if (!part.mesh.empty())
                    {
                        meshes.push_back(part.mesh);
                    }
                    addMaterial(part.material);
                }
            }
            m_assets.prepare(meshes, images, m_tasks);
        }

        // ---- kusy a modely ----

        // Pred prvni lamajici hladinu patri vsechny povrchy, ktere lamou obraz pod
        // hladinami: jdou po sobe, takze sdili jednu kopii obrazu (Material::distortion).
        void addPiece(const Assets::MeshInstance& piece)
        {
            const auto known = m_refractions.find(piece.material);
            if (known == m_refractions.end())
            {
                m_world.pieces.push_back(piece);
                return;
            }
            if (!m_nextRefraction)
            {
                m_nextRefraction = m_world.pieces.size();
            }
            Assets::MeshInstance refraction = piece;
            refraction.material = known->second;
            refraction.color = Core::Color(255, 255, 255);
            m_world.pieces.insert(m_world.pieces.begin() + static_cast<std::ptrdiff_t>(*m_nextRefraction), refraction);
            ++*m_nextRefraction;
            m_world.pieces.push_back(piece);
        }

        Assets::MeshInstance pieceOf(const std::string& meshFile, const std::string& materialName)
        {
            const Assets::MeshHandle mesh = m_assets.mesh(meshFile);
            // vlastni hodnoty vrcholu = jak se hybe ve vetru (VertexWind.h)
            const bool sways = m_resources.meshGet(mesh).customCount > 0 && !isDisplaced(materialName);
            return Assets::MeshInstance{
                .mesh = mesh,
                .color = Core::Color(180, 180, 180),   // pouzije ji jen kus bez textury
                .material = materialFor(materialName, sways),
            };
        }

        MeshInstances partsOf(const Assets::SceneModel& model)
        {
            MeshInstances parts;
            for (const Assets::ScenePart& description : model.parts)
            {
                if (!description.shape.empty())
                {
                    throw invalid("ma v modelu " + model.name + " tvar " + description.shape
                        + ", Svet umi jen site ze souboru (mesh)");
                }
                Assets::MeshInstance part = pieceOf(description.mesh, description.material);
                part.visibleFrom = description.visibleFrom;
                part.visibleTo = description.visibleTo;
                part.casterDetail = model.shadowDetail;
                parts.push_back(part);
            }
            return parts;
        }

        // Modely pro vkladani za behu, podle abecedy.
        void takeModels()
        {
            for (size_t i = 0; i < m_parts.size(); ++i)
            {
                Model model{ .name = m_scene->models[i].name };
                for (const Assets::MeshInstance& piece : m_parts[i])
                {
                    const Assets::Material& material = m_resources.materialGet(piece.material);
                    ModelPart part{
                        .piece = piece,
                        .blends = material.blend,
                        .burns = material.motion.frameRate != 0.0f,
                    };
                    if (material.maxDistance > 0.0f)
                    {
                        const float own = piece.visibleTo > 0.0f ? piece.visibleTo : material.maxDistance;
                        part.piece.visibleTo = std::min(own, material.maxDistance);
                    }
                    model.parts.push_back(part);
                }
                if (!model.parts.empty())
                {
                    m_world.models.push_back(std::move(model));
                }
            }
            const auto byName = [](const Model& a, const Model& b) { return a.name < b.name; };
            std::sort(m_world.models.begin(), m_world.models.end(), byName);
        }

        // Kde je model v World::models; nullopt = nema zadny dil.
        std::optional<size_t> modelNumber(const std::string& name) const
        {
            const auto isWanted = [&name](const Model& model) { return model.name == name; };
            const auto found = std::find_if(m_world.models.begin(), m_world.models.end(), isWanted);
            if (found == m_world.models.end())
            {
                return std::nullopt;
            }
            return static_cast<size_t>(found - m_world.models.begin());
        }

        void takeHand()
        {
            const Assets::SceneSection* const section = m_scene->section(kHandSection);
            if (section == nullptr)
            {
                return;
            }
            Assets::warnUnknownMembers(section->value, "hand", { "model", "light" });
            const Core::JsonValue name = section->value.required("model");
            const auto model = m_scene->modelIndex.find(name.text());
            if (model == m_scene->modelIndex.end())
            {
                throw name.error("model " + name.text() + " neni ve scene");
            }
            m_world.hand = m_parts[model->second];
            if (m_world.hand.empty() || m_world.hand.size() > m_maxHandParts)
            {
                throw name.error("model do ruky smi mit 1 az " + std::to_string(m_maxHandParts) + " dilu");
            }
            const auto isOpaque = [this](const Assets::MeshInstance& part)
            {
                return !m_resources.materialGet(part.material).blend;
            };
            std::stable_partition(m_world.hand.begin(), m_world.hand.end(), isOpaque);
            m_world.handModel = modelNumber(name.text());
            m_world.handLamp = lampOf(Assets::readSceneLight(section->value.required("light")));
        }

        // ---- umisteni ----

        // poloha zustava v souradnicich objektu
        static Lamp lampOf(const Assets::SceneLight& light)
        {
            Lamp lamp;
            lamp.light.position = light.offset;
            lamp.light.color = { light.color[0], light.color[1], light.color[2] };
            lamp.light.range = light.range;
            lamp.flicker = light.flicker;
            return lamp;
        }

        void addObject(const Assets::SceneObject& object)
        {
            std::optional<Lamp> lamp;
            if (object.light)
            {
                lamp = lampOf(*object.light);
            }
            const std::optional<size_t> model = modelNumber(object.model);
            if (!object.isStatic && model)
            {
                m_world.movable.push_back(MovableObject{
                    .model = *model,
                    .place = object.transform,
                    .lamp = lamp,
                    .source = object.source,
                });
                return;
            }
            if (!object.isStatic)
            {
                m_world.keptObjects.push_back(object.source);   // pri ulozeni se nesmi ztratit
            }
            if (lamp)
            {
                lamp->light.position = object.transform * lamp->light.position;
                m_world.lamps.push_back(*lamp);
            }
            if (!object.model.empty())
            {
                place(m_parts[m_scene->modelIndex.at(object.model)], object.transform, object.color ? &*object.color : nullptr);
            }
        }

        // color == nullptr = barva dilu
        void place(const MeshInstances& parts, const Mtx4& transform, const Core::Color* color)
        {
            const float phase = motionPhaseAt(originOf(transform));
            for (Assets::MeshInstance part : parts)
            {
                part.localTransform = transform;
                if (color != nullptr)
                {
                    part.color = *color;
                }
                // jen stridane obrazky (ohen): tekouci dily na sebe mohou navazovat
                const bool burns = m_resources.materialGet(part.material).motion.frameRate != 0.0f;
                part.motionPhase = burns ? phase : 0.0f;
                m_world.pieces.push_back(part);
            }
            ++m_placedModels;
        }

        // ---- materialy ----

        // Shader je pro vsechny osvetlene kusy tyz (TexturedLitColored: kus bez
        // barev vrcholu kresli jako TexturedLit), takze se kusy s barvami a bez
        // nich na CUDA nerozdeli do ruznych davek (zmereno: 170 davek na snimek
        // a 34 FPS proti 67 se dvema shadery).
        // Kus s posunem povrchu ma v hodnotach vrcholu posun, ne ohebnost rostlin.
        bool isDisplaced(const std::string& materialName) const
        {
            return !materialName.empty() && !m_scene->materials[m_scene->materialIndex.at(materialName)].displacementMap.empty();
        }

        Assets::MaterialHandle materialFor(const std::string& name, bool sways)
        {
            const std::pair key(name, sways);
            const auto known = m_materials.find(key);
            if (known != m_materials.end())
            {
                return known->second;
            }
            Assets::SceneMaterial description;
            if (!name.empty())
            {
                description = m_scene->materials[m_scene->materialIndex.at(name)];
            }

            const bool blend = description.blend;
            const Assets::TextureHandle normalMap = normalMapOf(description);
            // listim a travou kamera projde: tesne pred ni se ztrati, at nezakryji cely obraz
            const bool isLeaf = description.alphaTest && !blend;
            const Assets::MaterialHandle material = m_resources.materialRegister({
                .shader = description.unlit
                    ? Assets::FragmentShaderId::TexturedAniso
                    : Assets::FragmentShaderId::TexturedLitColored,
                .texture = description.texture.empty()
                    ? Assets::TEXTURE_HANDLE_INVALID
                    : m_assets.texture(description.texture),
                .alphaTest = description.alphaTest,
                .blend = blend,
                .cullBack = description.solid,
                .shadowOpacity = description.shadowOpacity,
                .normalMap = normalMap,
                .normalStrength = description.normalStrength,
                .parallaxDepth = description.alphaTest ? 0.0f : description.parallaxDepth,
                .displacement = description.displacementMap.empty() ? 0.0f : description.displacement,
                .displacementMap = description.displacementMap.empty()
                    ? Assets::TEXTURE_HANDLE_INVALID
                    : m_assets.texture(description.displacementMap),
                .displacementTile = description.displacementTile,
                .specular = description.specular,
                .shininess = description.shininess,
                .secondNormalScale = description.secondNormalScale,
                .secondNormalMotion = description.secondNormalMotion,
                .nearFadeStart = isLeaf ? kLeafFadeStart : 0.0f,
                .nearFadeEnd = isLeaf ? kLeafFadeEnd : 0.0f,
                .maxDistance = description.maxDistance,
                .motion = description.motion,
                .vertexShader = sways ? &Assets::kVertexProgram<VertexWind> : &Assets::kVertexProgram<Assets::VertexTransform>,
            });
            m_materials.emplace(key, material);
            if (blend && description.refraction > 0.0f && !(normalMap == Assets::TEXTURE_HANDLE_INVALID))
            {
                m_refractions.emplace(material, refractionOf(description, normalMap));
            }
            return material;
        }

        Assets::TextureHandle normalMapOf(const Assets::SceneMaterial& description)
        {
            if (!description.heightMap.empty())
            {
                return m_assets.normalMapFromHeight(description.heightMap, description.heightDepth);
            }
            if (!description.normalMap.empty())
            {
                return m_assets.texture(description.normalMap);
            }
            return Assets::TEXTURE_HANDLE_INVALID;
        }

        // Neviditelny povrch pod hladinou, stejne vlny jako na ni. U brehu a kolem
        // kamenu, kde je melko, lame min (softDistance), at tam neni videt hrana.
        Assets::MaterialHandle refractionOf(const Assets::SceneMaterial& description, Assets::TextureHandle normalMap)
        {
            constexpr float kFullDepth = 0.6f;   // m za hladinou
            return m_resources.materialRegister({
                .shader = Assets::FragmentShaderId::TexturedLitColored,
                .blend = true,
                .cullBack = description.solid,
                .normalMap = normalMap,
                .normalStrength = description.normalStrength,
                .softDistance = kFullDepth,
                .secondNormalScale = description.secondNormalScale,
                .secondNormalMotion = description.secondNormalMotion,
                .distortion = description.refraction,
                .maxDistance = description.maxDistance,
                .motion = description.motion,
            });
        }

        Assets::AssetLoader& m_assets;
        Core::TaskSystem& m_tasks;
        Assets::ResourceManager& m_resources;
        size_t m_maxHandParts;

        const Assets::SceneDescription* m_scene = nullptr;
        World m_world;
        std::vector<MeshInstances> m_parts;   // dily modelu, poradi jako SceneDescription::models
        std::map<std::pair<std::string, bool>, Assets::MaterialHandle> m_materials;   // jmeno a jestli se hybe ve vetru
        // material hladiny -> material, ktery pod ni lame obraz
        std::map<Assets::MaterialHandle, Assets::MaterialHandle, HandleOrder> m_refractions;
        std::optional<size_t> m_nextRefraction;   // kam do pieces patri dalsi
        size_t m_placedModels = 0;
    };

}
