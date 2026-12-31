#pragma once

// Popis sveta prohlizece Svet: soubor scena.txt ve slozce s daty. Co znamenaji
// jednotliva slova na zacatku radku, je popsano v main.cpp.
//
// Vlastnosti textury (alpha, solid, bump, ...) musi byt pred prvnim kusem,
// ktery ji pouziva: tehdy z nich vznikne material.

#include <algorithm>
#include <cmath>
#include <fstream>
#include <map>
#include <optional>
#include <sstream>
#include <stdexcept>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

#include "AssetLoader.h"
#include "Color.h"
#include "FragmentShaderId.h"
#include "Log.h"
#include "MeshInstance.h"
#include "Mtx4.h"
#include "PointLight.h"
#include "ResourceManager.h"
#include "TextureMotion.h"
#include "Utf8Path.h"
#include "Vec4.h"
#include "VertexProgram.h"
#include "VertexWind.h"

namespace SceneFile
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

    // Kde zacina kamera.
    struct Start
    {
        Vec4 position{ 0.0f, 0.0f, 0.0f, 1.0f };
        float yaw = 0.0f;
    };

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

    // Obsah souboru; site, textury a materialy uz jsou v ulozisti.
    struct World
    {
        MeshInstances pieces;
        Vec4 boundsMin{ 0.0f, 0.0f, 0.0f, 1.0f };
        Vec4 boundsMax{ 0.0f, 0.0f, 0.0f, 1.0f };
        std::optional<Start> start;
        std::vector<Lamp> lamps;
        Lamp handLamp;        // poloha = nad pocatkem modelu v ruce
        MeshInstances hand;   // model v ruce, nejdriv neprusvitne dily; prazdny = svet ho nema
        std::vector<Model> models;         // vsechny modely podle abecedy, i ty, ktere nikde nestoji
        std::optional<size_t> handModel;   // ktery z nich je model v ruce
    };

    class Reader
    {
    public:

        // maxHandParts = z kolika dilu se smi skladat model v ruce
        Reader(Assets::AssetLoader& assets, Assets::ResourceManager& resources, size_t maxHandParts)
            : m_assets(assets)
            , m_resources(resources)
            , m_maxHandParts(maxHandParts)
        {
        }

        // Precte soubor; chybny nebo neuplny = std::runtime_error.
        World read(const std::string& path)
        {
            m_path = path;
            std::ifstream file(Core::pathFromUtf8(path));
            if (!file)
            {
                throw std::runtime_error("Svet: nelze otevrit " + path);
            }
            while (std::getline(file, m_line))
            {
                readLine();
            }
            takeHandModel();
            takeModels();
            if (m_world.pieces.empty())
            {
                throw std::runtime_error("Svet: " + path + " neobsahuje zadny kus");
            }
            if (!m_hasBounds)
            {
                throw std::runtime_error("Svet: " + path + " nema radek bounds");
            }
            warnAboutUnusedAlpha();
            const size_t textureCount = m_textures.size() - m_textures.count(kNoTexture);
            Core::Log::info("Svet: %zu kusu (z toho %zu umistenych modelu), %zu textur podle %s",
                m_world.pieces.size(), m_placedModels, textureCount, path.c_str());
            return std::move(m_world);
        }

    private:

        static constexpr const char* kNoTexture = "-";
        static constexpr float kLeafFadeStart = 1.5f;   // m od kamery
        static constexpr float kLeafFadeEnd = 0.45f;    // tak daleko sahaji rohy blizke roviny

        // Co radky souboru rikaji o jedne texture.
        struct HandleOrder
        {
            bool operator()(const Assets::MaterialHandle& a, const Assets::MaterialHandle& b) const
            {
                return std::tie(a.index, a.generation) < std::tie(b.index, b.generation);
            }
        };

        struct TextureTraits
        {
            bool alphaTest = false;            // alpha
            bool unlit = false;                // unlit: sviti sama
            bool solid = false;                // solid: uzavrene teleso, rub se nekresli
            float shadowOpacity = 1.0f;        // shadow: kolik svetla zastavi
            float range = 0.0f;                // range: dosah zobrazeni v metrech, 0 = bez omezeni
            Assets::TextureHandle normalMap = Assets::TEXTURE_HANDLE_INVALID;   // bump, normal
            float normalStrength = 1.0f;
            float specular = 0.0f;             // gloss
            float shininess = 32.0f;
            Assets::TextureMotion motion;      // scroll, frames
            float refraction = 0.0f;                 // refract
            float secondNormalScale = 0.0f;          // ripple
            Assets::TextureMotion secondNormalMotion;
        };

        void readLine()
        {
            std::istringstream in(m_line);
            std::string keyword;
            in >> keyword;

            // cely svet
            if (keyword == "bounds")
            {
                readBounds(in);
            }
            else if (keyword == "start")
            {
                readStart(in);
            }
            else if (keyword == "light")
            {
                readLight(in);
            }
            else if (keyword == "hand")
            {
                readHand(in);
            }
            // vlastnosti textury
            else if (keyword == "alpha")
            {
                readAlpha(in);
            }
            else if (keyword == "unlit")
            {
                readUnlit(in);
            }
            else if (keyword == "solid")
            {
                readSolid(in);
            }
            else if (keyword == "bump" || keyword == "normal")
            {
                readNormalMap(in, keyword);
            }
            else if (keyword == "gloss")
            {
                readGloss(in);
            }
            else if (keyword == "shadow")
            {
                readShadow(in);
            }
            else if (keyword == "range")
            {
                readRange(in);
            }
            else if (keyword == "ripple")
            {
                readRipple(in);
            }
            else if (keyword == "refract")
            {
                readRefract(in);
            }
            else if (keyword == "scroll")
            {
                readScroll(in);
            }
            else if (keyword == "frames")
            {
                readFrames(in);
            }
            // kusy a modely
            else if (keyword == "model")
            {
                std::string name;
                in >> name;
                m_currentModel = &m_models[name];
                m_currentCasterDetail = 1.0f;
            }
            else if (keyword == "shadowdetail")
            {
                readShadowDetail(in);
            }
            else if (keyword == "part" || keyword == "partblend")
            {
                readModelPart(in, keyword == "partblend");
            }
            else if (keyword == "place")
            {
                readPlace(in);
            }
            else if (keyword == "mesh" || keyword == "meshblend")
            {
                addPiece(readPiece(in, keyword == "meshblend"));
            }
            // jine slovo (i komentar) se preskoci
        }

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

        std::runtime_error invalidLine() const
        {
            return std::runtime_error("Svet: " + m_path + " ma neplatny radek: " + m_line);
        }

        // Jmeno je zbytek radku, muze obsahovat mezeru.
        static std::string readName(std::istringstream& in)
        {
            std::string name;
            std::getline(in >> std::ws, name);
            while (!name.empty() && (name.back() == ' ' || name.back() == '\r'))
            {
                name.pop_back();
            }
            return name;
        }

        // ---- cely svet ----

        void readBounds(std::istringstream& in)
        {
            Vec4& lowest = m_world.boundsMin;
            Vec4& highest = m_world.boundsMax;
            in >> lowest.x >> lowest.y >> lowest.z;
            in >> highest.x >> highest.y >> highest.z;
            m_hasBounds = !in.fail();
        }

        void readStart(std::istringstream& in)
        {
            m_world.start.reset();
            Start start;
            in >> start.position.x >> start.position.y >> start.position.z;
            if (in.fail())
            {
                return;
            }
            start.yaw = readOptional(in);
            m_world.start = start;
        }

        void readLight(std::istringstream& in)
        {
            Lamp lamp;
            Render::PointLight& light = lamp.light;
            in >> light.position.x >> light.position.y >> light.position.z;
            in >> light.color.r >> light.color.g >> light.color.b >> light.range;
            if (in.fail() || !light.shines())
            {
                throw invalidLine();
            }
            lamp.flicker = readOptional(in);
            m_world.lamps.push_back(lamp);
        }

        void readHand(std::istringstream& in)
        {
            Render::PointLight& light = m_world.handLamp.light;
            light.position = Vec4(0.0f, 0.0f, 0.0f, 1.0f);
            in >> m_handModel >> light.position.y;
            in >> light.color.r >> light.color.g >> light.color.b >> light.range;
            if (in.fail() || !light.shines())
            {
                throw invalidLine();
            }
            m_world.handLamp.flicker = readOptional(in);
        }

        // cislo na konci radku, ktere tam byt nemusi (pak 0)
        static float readOptional(std::istringstream& in)
        {
            float value = 0.0f;
            return in >> value ? value : 0.0f;
        }

        // ---- vlastnosti textury ----

        void readAlpha(std::istringstream& in)
        {
            const std::string name = readName(in);
            if (!name.empty())
            {
                m_traits[name].alphaTest = true;
            }
        }

        void readUnlit(std::istringstream& in)
        {
            const std::string name = readName(in);
            if (!name.empty())
            {
                m_traits[name].unlit = true;
            }
            warnIfLate(name, "unlit");
        }

        void readSolid(std::istringstream& in)
        {
            const std::string name = readName(in);
            if (!name.empty())
            {
                m_traits[name].solid = true;
            }
            warnIfLate(name, "solid");
        }

        // "bump <vyska> <obrazek vysek>" nebo "normal <sila> <normalova mapa>"
        void readNormalMap(std::istringstream& in, const std::string& keyword)
        {
            float amount = 0.0f;
            std::string image;
            in >> amount >> image;
            const std::string name = readName(in);
            if (name.empty() || !std::isfinite(amount))
            {
                throw invalidLine();
            }
            TextureTraits& traits = m_traits[name];
            if (keyword == "bump")
            {
                traits.normalMap = m_assets.normalMapFromHeight(image, amount);
                traits.normalStrength = 1.0f;
            }
            else
            {
                traits.normalMap = m_assets.texture(image);
                traits.normalStrength = amount;
            }
            warnIfLate(name, keyword.c_str());
        }

        void readGloss(std::istringstream& in)
        {
            float specular = 0.0f;
            float shininess = 0.0f;
            in >> specular >> shininess;
            const std::string name = readName(in);
            const bool validSpecular = specular >= 0.0f && specular <= 1.0f;
            const bool validShininess = shininess >= 1.0f && shininess <= 1000.0f;
            if (name.empty() || !validSpecular || !validShininess)
            {
                throw invalidLine();
            }
            m_traits[name].specular = specular;
            m_traits[name].shininess = shininess;
            warnIfLate(name, "gloss");
        }

        void readShadow(std::istringstream& in)
        {
            float opacity = 0.0f;
            in >> opacity;
            const std::string name = readName(in);
            const bool validOpacity = opacity >= 0.0f && opacity <= 1.0f;
            if (name.empty() || !validOpacity)
            {
                throw invalidLine();
            }
            m_traits[name].shadowOpacity = opacity;
            warnIfLate(name, "shadow");
        }

        void readRange(std::istringstream& in)
        {
            float meters = 0.0f;
            in >> meters;
            const std::string name = readName(in);
            if (!name.empty() && meters > 0.0f)
            {
                m_traits[name].range = meters;
            }
        }

        // scroll a frames teze textury se scitaji
        void readScroll(std::istringstream& in)
        {
            float speedU = 0.0f;
            float speedV = 0.0f;
            in >> speedU >> speedV;
            const std::string name = readName(in);
            if (in.fail() || name.empty())
            {
                throw invalidLine();
            }
            Assets::TextureMotion& motion = m_traits[name].motion;
            motion.scrollU = speedU;
            motion.scrollV = speedV;
            warnIfLate(name, "scroll");
        }

        // druha vrstva normalove mapy: vlny, ktere se kriji s prvni
        void readRipple(std::istringstream& in)
        {
            float scale = 0.0f;
            float speedU = 0.0f;
            float speedV = 0.0f;
            in >> scale >> speedU >> speedV;
            const std::string name = readName(in);
            if (in.fail() || name.empty() || !(scale > 0.0f && scale <= 100.0f))
            {
                throw invalidLine();
            }
            TextureTraits& traits = m_traits[name];
            traits.secondNormalScale = scale;
            traits.secondNormalMotion = { .scrollU = speedU, .scrollV = speedV };
            warnIfLate(name, "ripple");
        }

        // pruhledny povrch lame obraz za sebou podle sve normalove mapy
        void readRefract(std::istringstream& in)
        {
            float strength = 0.0f;
            in >> strength;
            const std::string name = readName(in);
            if (in.fail() || name.empty() || !(strength > 0.0f && strength <= 100.0f))
            {
                throw invalidLine();
            }
            m_traits[name].refraction = strength;
            warnIfLate(name, "refract");
        }

        void readFrames(std::istringstream& in)
        {
            Assets::TextureMotion grid;
            in >> grid.columns >> grid.rows >> grid.frameRate;
            const std::string name = readName(in);
            if (in.fail() || name.empty() || grid.columns < 1 || grid.rows < 1)
            {
                throw invalidLine();
            }
            Assets::TextureMotion& motion = m_traits[name].motion;
            motion.columns = grid.columns;
            motion.rows = grid.rows;
            motion.frameRate = grid.frameRate;
            warnIfLate(name, "frames");
        }

        void warnIfLate(const std::string& textureName, const char* keyword) const
        {
            if (m_textures.count(textureName))
            {
                Core::Log::warning("Svet: radek '%s' pro %s je az za jejim kusem a nema vliv",
                    keyword, textureName.c_str());
            }
        }

        // radek alpha za radky mesh nebo s jinym jmenem
        void warnAboutUnusedAlpha() const
        {
            for (const auto& [name, traits] : m_traits)
            {
                if (traits.alphaTest && !m_textures.count(name))
                {
                    Core::Log::warning("Svet: radek 'alpha %s' nepouzila zadna textura (musi byt pred radky mesh)",
                        name.c_str());
                }
            }
        }

        // ---- kusy a modely ----

        // "<soubor .glmesh> <textura>"
        Assets::MeshInstance readPiece(std::istringstream& in, bool blend)
        {
            std::string meshName;
            in >> meshName;
            const std::string textureName = readName(in);
            if (meshName.empty() || textureName.empty())
            {
                throw invalidLine();
            }
            const Assets::MeshHandle mesh = m_assets.mesh(meshName);
            // vlastni hodnoty vrcholu = jak se hybe ve vetru (VertexWind.h)
            const bool sways = m_resources.meshGet(mesh).customCount > 0;
            const Assets::MaterialHandle material = materialFor(textureName, blend, sways);
            return Assets::MeshInstance{
                .mesh = mesh,
                .color = Core::Color(180, 180, 180),   // pouzije ji jen kus bez textury
                .material = material,
            };
        }

        // plati pro dily modelu, ktere jsou za nim
        void readShadowDetail(std::istringstream& in)
        {
            float detail = 0.0f;
            in >> detail;
            if (in.fail() || !m_currentModel || !(detail > 0.0f && detail <= 1.0f))
            {
                throw invalidLine();
            }
            m_currentCasterDetail = detail;
        }

        void readModelPart(std::istringstream& in, bool blend)
        {
            float visibleFrom = 0.0f;
            float visibleTo = 0.0f;
            in >> visibleFrom >> visibleTo;
            if (in.fail() || !m_currentModel)
            {
                throw invalidLine();
            }
            Assets::MeshInstance part = readPiece(in, blend);
            part.visibleFrom = visibleFrom;
            part.visibleTo = visibleTo;
            part.casterDetail = m_currentCasterDetail;
            m_currentModel->push_back(part);
        }

        // "<model> <12 cisel matice po radcich>"
        void readPlace(std::istringstream& in)
        {
            std::string name;
            in >> name;
            Mtx4 transform = Mtx4::Identity();
            for (int row = 0; row < 3; ++row)
            {
                for (int column = 0; column < 4; ++column)
                {
                    in >> transform.at(row, column);
                }
            }
            const auto model = m_models.find(name);
            if (in.fail() || model == m_models.end())
            {
                throw invalidLine();
            }
            const Vec4 origin(transform.at(0, 3), transform.at(1, 3), transform.at(2, 3), 1.0f);
            const float phase = motionPhaseAt(origin);
            for (Assets::MeshInstance part : model->second)
            {
                part.localTransform = transform;
                // jen stridane obrazky (ohen): tekouci dily na sebe mohou navazovat
                const bool burns = m_resources.materialGet(part.material).motion.frameRate != 0.0f;
                part.motionPhase = burns ? phase : 0.0f;
                m_world.pieces.push_back(part);
            }
            ++m_placedModels;
        }

        void takeHandModel()
        {
            if (m_handModel.empty())
            {
                return;
            }
            const auto model = m_models.find(m_handModel);
            if (model == m_models.end() || model->second.empty() || model->second.size() > m_maxHandParts)
            {
                throw std::runtime_error("Svet: " + m_path + ": model " + m_handModel
                    + " z radku hand chybi nebo ma vic nez " + std::to_string(m_maxHandParts) + " dilu");
            }
            m_world.hand = model->second;
            const auto isOpaque = [&](const Assets::MeshInstance& part)
            {
                return !m_resources.materialGet(part.material).blend;
            };
            std::stable_partition(m_world.hand.begin(), m_world.hand.end(), isOpaque);
        }

        void takeModels()
        {
            for (const auto& [name, pieces] : m_models)
            {
                Model model{ .name = name };
                for (const Assets::MeshInstance& piece : pieces)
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
                if (model.parts.empty())
                {
                    continue;
                }
                if (name == m_handModel)
                {
                    m_world.handModel = m_world.models.size();
                }
                m_world.models.push_back(std::move(model));
            }
        }

        // Material podle textury a michani; kusy s toutez texturou ho sdili.
        // Shader je pro vsechny osvetlene kusy tyz (TexturedLitColored: kus bez
        // barev vrcholu kresli jako TexturedLit), takze se kusy s barvami a bez
        // nich na CUDA nerozdeli do ruznych davek (zmereno: 170 davek na snimek
        // a 34 FPS proti 67 se dvema shadery).
        Assets::MaterialHandle materialFor(const std::string& textureName, bool blend, bool sways)
        {
            const std::tuple key(textureName, blend, sways);
            const auto known = m_materials.find(key);
            if (known != m_materials.end())
            {
                return known->second;
            }
            const TextureTraits& traits = m_traits[textureName];
            // listim a travou kamera projde: tesne pred ni se ztrati, at nezakryji cely obraz
            const float fadeStart = traits.alphaTest && !blend ? kLeafFadeStart : 0.0f;
            const float fadeEnd = traits.alphaTest && !blend ? kLeafFadeEnd : 0.0f;
            const Assets::MaterialHandle material = m_resources.materialRegister({
                .shader = traits.unlit
                    ? Assets::FragmentShaderId::TexturedAniso
                    : Assets::FragmentShaderId::TexturedLitColored,
                .texture = textureFor(textureName),
                .alphaTest = traits.alphaTest,
                .blend = blend,
                .cullBack = traits.solid,
                .shadowOpacity = traits.shadowOpacity,
                .normalMap = traits.normalMap,
                .normalStrength = traits.normalStrength,
                .specular = traits.specular,
                .shininess = traits.shininess,
                .secondNormalScale = traits.secondNormalScale,
                .secondNormalMotion = traits.secondNormalMotion,
                .nearFadeStart = fadeStart,
                .nearFadeEnd = fadeEnd,
                .maxDistance = traits.range,
                .motion = traits.motion,
                .vertexShader = sways ? &Assets::kVertexProgram<VertexWind> : &Assets::kVertexProgram<Assets::VertexTransform>,
            });
            m_materials.emplace(key, material);
            const bool refracts = blend && traits.refraction > 0.0f && !(traits.normalMap == Assets::TEXTURE_HANDLE_INVALID);
            if (refracts)
            {
                m_refractions.emplace(material, refractionOf(traits));
            }
            return material;
        }

        // Neviditelny povrch pod hladinou, stejne vlny jako na ni. U brehu a kolem
        // kamenu, kde je melko, lame min (softDistance), at tam neni videt hrana.
        Assets::MaterialHandle refractionOf(const TextureTraits& traits)
        {
            constexpr float kFullDepth = 0.6f;   // m za hladinou
            return m_resources.materialRegister({
                .shader = Assets::FragmentShaderId::TexturedLitColored,
                .blend = true,
                .cullBack = traits.solid,
                .normalMap = traits.normalMap,
                .normalStrength = traits.normalStrength,
                .softDistance = kFullDepth,
                .secondNormalScale = traits.secondNormalScale,
                .secondNormalMotion = traits.secondNormalMotion,
                .distortion = traits.refraction,
                .maxDistance = traits.range,
                .motion = traits.motion,
            });
        }

        // Texturu sdili vic materialu.
        Assets::TextureHandle textureFor(const std::string& name)
        {
            const auto known = m_textures.find(name);
            if (known != m_textures.end())
            {
                return known->second;
            }
            const Assets::TextureHandle texture = name == kNoTexture
                ? Assets::TEXTURE_HANDLE_INVALID
                : m_assets.texture(name);
            m_textures.emplace(name, texture);
            return texture;
        }

        Assets::AssetLoader& m_assets;
        Assets::ResourceManager& m_resources;
        size_t m_maxHandParts;

        std::string m_path;
        std::string m_line;   // prave cteny radek
        World m_world;
        bool m_hasBounds = false;
        // material hladiny -> material, ktery pod ni lame obraz
        std::map<Assets::MaterialHandle, Assets::MaterialHandle, HandleOrder> m_refractions;
        std::optional<size_t> m_nextRefraction;   // kam do pieces patri dalsi
        size_t m_placedModels = 0;
        std::string m_handModel;

        // vsechno podle jmena textury ("-" = bez textury)
        std::map<std::string, TextureTraits> m_traits;
        std::map<std::string, Assets::TextureHandle> m_textures;
        std::map<std::tuple<std::string, bool, bool>, Assets::MaterialHandle> m_materials;

        std::map<std::string, MeshInstances> m_models;   // dily modelu (radky model, part)
        MeshInstances* m_currentModel = nullptr;
        float m_currentCasterDetail = 1.0f;              // radek shadowdetail modelu
    };

}
