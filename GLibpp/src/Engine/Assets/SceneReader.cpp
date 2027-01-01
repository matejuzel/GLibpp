#include "SceneReader.h"

#include "Log.h"
#include "Mathematics.h"
#include "Utf8Path.h"

#include <algorithm>
#include <cmath>
#include <format>
#include <iterator>
#include <limits>
#include <memory>
#include <set>
#include <stdexcept>
#include <string>
#include <system_error>
#include <unordered_map>
#include <utility>

namespace GLibpp::Assets
{

    namespace
    {

        using Core::JsonMember;
        using Core::JsonValue;

        constexpr uint32_t kNewestVersion = 1;

        float radians(const JsonValue& degrees)
        {
            return static_cast<float>(Math::deg2rad(degrees.real()));
        }

        Vec4 pointOf(const JsonValue& value)
        {
            float numbers[3] = {};
            value.reals(numbers);
            return Vec4(numbers[0], numbers[1], numbers[2], 1.0f);
        }

        uint8_t colorLevel(float value)
        {
            return static_cast<uint8_t>(std::clamp(value, 0.0f, 1.0f) * 255.0f + 0.5f);
        }

        Core::Color colorOf(const float (&rgb)[3])
        {
            return Core::Color(colorLevel(rgb[0]), colorLevel(rgb[1]), colorLevel(rgb[2]));
        }

        // matice 3x4 po radcich
        Mtx4 matrixOf(const float (&numbers)[12])
        {
            Mtx4 matrix = Mtx4::Identity();
            for (int row = 0; row < 3; ++row)
            {
                for (int column = 0; column < 4; ++column)
                {
                    matrix.at(row, column) = numbers[row * 4 + column];
                }
            }
            return matrix;
        }

        TextureMotion scrollOf(const JsonValue& value)
        {
            float speed[2] = {};
            value.reals(speed);
            TextureMotion motion;
            motion.scrollU = speed[0];
            motion.scrollV = speed[1];
            return motion;
        }

        // Sloupce hromadneho umisteni a kam patri jejich cisla.
        struct Row
        {
            SceneTransform transform;
            float uniformScale = 1.0f;
            float color[3] = { 1.0f, 1.0f, 1.0f };
        };

        float* columnTarget(Row& row, std::string_view column)
        {
            const std::pair<std::string_view, float*> targets[] = {
                { "x", &row.transform.position[0] },
                { "y", &row.transform.position[1] },
                { "z", &row.transform.position[2] },
                { "pitch", &row.transform.rotation[0] },
                { "yaw", &row.transform.rotation[1] },
                { "roll", &row.transform.rotation[2] },
                { "scale", &row.uniformScale },
                { "scaleX", &row.transform.scale[0] },
                { "scaleY", &row.transform.scale[1] },
                { "scaleZ", &row.transform.scale[2] },
                { "r", &row.color[0] },
                { "g", &row.color[1] },
                { "b", &row.color[2] },
            };
            for (const auto& [name, target] : targets)
            {
                if (name == column)
                {
                    return target;
                }
            }
            return nullptr;
        }

        // Neznama vlastnost se ohlasi jednou, i kdyz ji ma tisic polozek.
        // reported == nullptr = ohlasit vzdy
        void reportUnknownMembers(const JsonValue& object, std::string_view where,
            std::initializer_list<std::string_view> known, std::set<std::string>* reported)
        {
            for (const JsonMember& member : object.members())
            {
                if (std::find(known.begin(), known.end(), member.name) != known.end())
                {
                    continue;
                }
                const std::string what = "neznam vlastnost " + std::string(where) + " \"" + member.name + "\", preskakuji ji";
                if (reported == nullptr || reported->insert(what).second)
                {
                    Core::Log::warning("%s", member.value.error(what).what());
                }
            }
        }

        SceneLight lightOf(const JsonValue& value, std::set<std::string>* reported)
        {
            reportUnknownMembers(value, "light", { "offset", "color", "range", "flicker" }, reported);
            SceneLight light;
            if (const JsonValue offset = value.find("offset"))
            {
                light.offset = pointOf(offset);
            }
            value.required("color").reals(light.color);
            light.range = value.required("range").realIn(0.0f, std::numeric_limits<float>::max());
            if (const JsonValue flicker = value.find("flicker"))
            {
                light.flicker = flicker.realIn(0.0f, 1.0f);
            }
            return light;
        }

        class Reader
        {
        public:

            SceneDescription read(const std::filesystem::path& file)
            {
                m_scene.file = file;
                m_rootFolder = file.parent_path();
                readFile(file, true);
                checkReferences();
                return std::move(m_scene);
            }

        private:

            void warnUnknown(const JsonValue& object, std::string_view where, std::initializer_list<std::string_view> known)
            {
                reportUnknownMembers(object, where, known, &m_reported);
            }

            void readFile(const std::filesystem::path& file, bool isRoot)
            {
                const std::filesystem::path normal = file.lexically_normal();
                std::error_code ignored;   // jina velikost pismen nebo odkaz je porad tentyz soubor
                const std::filesystem::path real = std::filesystem::weakly_canonical(normal, ignored);
                if (!m_files.insert(real.empty() ? normal : real).second)
                {
                    return;   // uz je vlozeny (nebo se vklada do sebe)
                }
                const std::shared_ptr<const Core::JsonDocument> document = Core::JsonDocument::read(normal);
                const JsonValue root = document->root();
                const uint32_t version = root.required("version").wholeIn(1, std::numeric_limits<uint32_t>::max());
                if (version > kNewestVersion)
                {
                    throw root.error(std::format("verze {} je novejsi, nez program umi ({})", version, kNewestVersion));
                }
                const std::filesystem::path folder = normal.parent_path();
                if (const JsonValue include = root.find("include"))
                {
                    for (const JsonValue item : include.items())
                    {
                        includeFile(folder, item);
                    }
                }

                m_document = document;
                m_isRoot = isRoot;
                m_folder = folder.lexically_relative(m_rootFolder.lexically_normal());
                if (folder == m_rootFolder.lexically_normal())
                {
                    m_folder.clear();
                }
                if (isRoot)
                {
                    m_scene.document = document;
                }
                std::set<std::string> names;
                for (const JsonMember& member : root.members())
                {
                    if (!names.insert(member.name).second)
                    {
                        throw member.value.error("\"" + member.name + "\" je v souboru dvakrat");
                    }
                    readMember(member);
                }
                if (!m_scene.editable)
                {
                    fixObjects();
                }
            }

            // Objekty z vlozenych souboru a ze sceny, ktera se neuklada, program menit nesmi.
            void fixObjects()
            {
                for (SceneObject& object : m_scene.objects)
                {
                    object.isStatic = true;
                    object.source.clear();
                }
            }

            void includeFile(const std::filesystem::path& folder, const JsonValue& item)
            {
                const std::filesystem::path file = folder / Core::pathFromUtf8(item.text());
                std::error_code ignored;
                if (!std::filesystem::is_regular_file(file, ignored))
                {
                    throw item.error("vkladany soubor " + Core::pathToUtf8(file) + " neexistuje");
                }
                readFile(file, false);
            }

            void readMember(const JsonMember& member)
            {
                const std::string& name = member.name;
                const JsonValue& value = member.value;
                if (name == "version" || name == "include")
                {
                    return;
                }
                if (name == "name")
                {
                    m_scene.name = value.text();
                }
                else if (name == "editable")
                {
                    m_scene.editable = m_isRoot && value.flag();
                }
                else if (name == "start")
                {
                    m_scene.start = readStart(value);
                }
                else if (name == "bounds")
                {
                    warnUnknown(value, "bounds", { "min", "max" });
                    m_scene.bounds = SceneBounds{
                        .min = pointOf(value.required("min")),
                        .max = pointOf(value.required("max")),
                    };
                }
                else if (name == "materials")
                {
                    for (const JsonMember& material : value.members())
                    {
                        put(m_scene.materials, m_scene.materialIndex, readMaterial(material));
                    }
                }
                else if (name == "models")
                {
                    for (const JsonMember& model : value.members())
                    {
                        put(m_scene.models, m_scene.modelIndex, readModel(model));
                    }
                }
                else if (name == "pieces")
                {
                    for (const JsonValue pieces : value.items())
                    {
                        m_scene.pieces.push_back(readPieces(pieces));
                    }
                }
                else if (name == "objects")
                {
                    for (const JsonValue object : value.items())
                    {
                        addObject(object);
                    }
                }
                else if (name == "scatter")
                {
                    for (const JsonValue scatter : value.items())
                    {
                        m_scene.scatter.push_back(readScatter(scatter));
                    }
                }
                else
                {
                    m_scene.sections.push_back(sectionOf(member));
                }
            }

            // stejne jmeno nahradi drivejsi
            template <typename T>
            static void put(std::vector<T>& list, std::unordered_map<std::string, size_t>& index, T item)
            {
                const auto [known, isNew] = index.try_emplace(item.name, list.size());
                if (isNew)
                {
                    list.push_back(std::move(item));
                }
                else
                {
                    list[known->second] = std::move(item);
                }
            }

            SceneSection sectionOf(const JsonMember& member) const
            {
                return SceneSection{
                    .name = member.name,
                    .document = m_document,
                    .value = member.value,
                };
            }

            // Cesta k souboru, jak plati od slozky ctene sceny.
            std::string fileOf(const JsonValue& value) const
            {
                std::string file = value.text();
                if (m_folder.empty() || file.empty())
                {
                    return file;
                }
                return Core::pathToUtf8((m_folder / Core::pathFromUtf8(file)).lexically_normal());
            }

            SceneStart readStart(const JsonValue& value)
            {
                warnUnknown(value, "start", { "position", "yaw", "pitch" });
                SceneStart start;
                start.position = pointOf(value.required("position"));
                if (const JsonValue yaw = value.find("yaw"))
                {
                    start.yaw = radians(yaw);
                }
                if (const JsonValue pitch = value.find("pitch"))
                {
                    start.pitch = radians(pitch);
                }
                return start;
            }

            // ---- materialy a modely ----

            SceneMaterial readMaterial(const JsonMember& member)
            {
                constexpr float kLargest = std::numeric_limits<float>::max();
                SceneMaterial material{ .name = member.name };
                for (const JsonMember& property : member.value.members())
                {
                    const std::string& name = property.name;
                    const JsonValue& value = property.value;
                    if (name == "texture")
                    {
                        material.texture = fileOf(value);
                    }
                    else if (name == "blend")
                    {
                        material.blend = value.flag();
                    }
                    else if (name == "alphaTest")
                    {
                        material.alphaTest = value.flag();
                    }
                    else if (name == "solid")
                    {
                        material.solid = value.flag();
                    }
                    else if (name == "unlit")
                    {
                        material.unlit = value.flag();
                    }
                    else if (name == "shadowOpacity")
                    {
                        material.shadowOpacity = value.realIn(0.0f, 1.0f);
                    }
                    else if (name == "range")
                    {
                        material.maxDistance = value.realIn(0.0f, kLargest);
                    }
                    else if (name == "bump")
                    {
                        material.heightMap = fileOf(value);
                    }
                    else if (name == "bumpDepth")
                    {
                        material.heightDepth = value.real();
                    }
                    else if (name == "normalMap")
                    {
                        material.normalMap = fileOf(value);
                    }
                    else if (name == "normalStrength")
                    {
                        material.normalStrength = value.real();
                    }
                    else if (name == "parallax")
                    {
                        material.parallaxDepth = value.realIn(0.0f, 1.0f);
                    }
                    else if (name == "displacement")
                    {
                        material.displacement = value.realIn(0.0f, 100.0f);
                    }
                    else if (name == "displacementMap")
                    {
                        material.displacementMap = fileOf(value);
                    }
                    else if (name == "displacementTile")
                    {
                        material.displacementTile = value.realIn(0.01f, 100000.0f);
                    }
                    else if (name == "specular")
                    {
                        material.specular = value.realIn(0.0f, 1.0f);
                    }
                    else if (name == "shininess")
                    {
                        material.shininess = value.realIn(1.0f, 1000.0f);
                    }
                    else if (name == "scroll")
                    {
                        const TextureMotion scroll = scrollOf(value);
                        material.motion.scrollU = scroll.scrollU;
                        material.motion.scrollV = scroll.scrollV;
                    }
                    else if (name == "frames")
                    {
                        readFrames(value, material.motion);
                    }
                    else if (name == "ripple")
                    {
                        warnUnknown(value, "ripple", { "scale", "scroll" });
                        material.secondNormalScale = value.required("scale").realIn(0.0f, 100.0f);
                        material.secondNormalMotion = scrollOf(value.required("scroll"));
                    }
                    else if (name == "refraction")
                    {
                        material.refraction = value.realIn(0.0f, 100.0f);
                    }
                }
                warnUnknown(member.value, "materialu", { "texture", "blend", "alphaTest", "solid", "unlit",
                    "shadowOpacity", "range", "bump", "bumpDepth", "normalMap", "normalStrength", "parallax",
                    "displacement", "displacementMap", "displacementTile", "specular",
                    "shininess", "scroll", "frames", "ripple", "refraction" });
                if (!material.heightMap.empty() && !material.normalMap.empty())
                {
                    throw member.value.error("material smi mit bump, nebo normalMap, ne oboji");
                }
                return material;
            }

            void readFrames(const JsonValue& value, TextureMotion& motion)
            {
                constexpr uint32_t kMostFrames = 256;   // v jednom smeru
                warnUnknown(value, "frames", { "columns", "rows", "rate" });
                motion.columns = static_cast<int>(value.required("columns").wholeIn(1, kMostFrames));
                motion.rows = static_cast<int>(value.required("rows").wholeIn(1, kMostFrames));
                motion.frameRate = value.required("rate").real();
            }

            SceneModel readModel(const JsonMember& member)
            {
                warnUnknown(member.value, "modelu", { "parts", "shadowDetail" });
                SceneModel model{ .name = member.name };
                if (const JsonValue detail = member.value.find("shadowDetail"))
                {
                    model.shadowDetail = detail.realIn(0.0f, 1.0f);
                }
                for (const JsonValue part : member.value.required("parts").items())
                {
                    model.parts.push_back(readPart(part));
                }
                return model;
            }

            ScenePart readPart(const JsonValue& value)
            {
                constexpr float kLargest = std::numeric_limits<float>::max();
                warnUnknown(value, "dilu modelu", { "mesh", "shape", "material", "from", "to" });
                ScenePart part;
                const JsonValue mesh = value.find("mesh");
                const JsonValue shape = value.find("shape");
                if (bool(mesh) == bool(shape))
                {
                    throw value.error("dil modelu ma mit bud mesh, nebo shape");
                }
                if (mesh)
                {
                    part.mesh = fileOf(mesh);
                }
                else
                {
                    part.shape = shape.text();
                }
                if (const JsonValue material = value.find("material"))
                {
                    part.material = material.text();
                }
                if (const JsonValue from = value.find("from"))
                {
                    part.visibleFrom = from.realIn(0.0f, kLargest);
                }
                if (const JsonValue to = value.find("to"))
                {
                    part.visibleTo = to.realIn(0.0f, kLargest);
                }
                return part;
            }

            ScenePieces readPieces(const JsonValue& value)
            {
                warnUnknown(value, "pieces", { "material", "meshes" });
                ScenePieces pieces;
                if (const JsonValue material = value.find("material"))
                {
                    pieces.material = material.text();
                }
                for (const JsonValue mesh : value.required("meshes").items())
                {
                    pieces.meshes.push_back(fileOf(mesh));
                }
                return pieces;
            }

            // ---- umisteni ----

            static Mtx4 readPlace(const JsonValue& value)
            {
                if (const JsonValue matrix = value.find("matrix"))
                {
                    float numbers[12] = {};
                    matrix.reals(numbers);
                    return matrixOf(numbers);
                }
                SceneTransform transform;
                if (const JsonValue position = value.find("position"))
                {
                    position.reals(transform.position);
                }
                if (const JsonValue rotation = value.find("rotation"))
                {
                    rotation.reals(transform.rotation);
                }
                if (const JsonValue scale = value.find("scale"))
                {
                    if (scale.isNumber())
                    {
                        std::fill(std::begin(transform.scale), std::end(transform.scale), scale.real());
                    }
                    else
                    {
                        scale.reals(transform.scale);
                    }
                }
                return transform.matrix();
            }

            void addObject(const JsonValue& value)
            {
                static constexpr std::string_view kPlace[] = { "position", "rotation", "scale", "matrix" };
                SceneObject object;
                object.transform = readPlace(value);
                for (const JsonMember& member : value.members())
                {
                    const std::string& name = member.name;
                    if (name == "name")
                    {
                        object.name = member.value.text();
                    }
                    else if (name == "model")
                    {
                        object.model = member.value.text();
                    }
                    else if (name == "parent")
                    {
                        object.transform = transformOfParent(member.value) * object.transform;
                    }
                    else if (name == "color")
                    {
                        float rgb[3] = {};
                        member.value.reals(rgb);
                        object.color = colorOf(rgb);
                    }
                    else if (name == "static")
                    {
                        object.isStatic = member.value.flag();
                    }
                    else if (name == "light")
                    {
                        object.light = lightOf(member.value, &m_reported);
                    }
                    else if (std::find(std::begin(kPlace), std::end(kPlace), name) == std::end(kPlace))
                    {
                        object.components.push_back(sectionOf(member));
                    }
                }
                if (!object.isStatic)
                {
                    object.source = std::string(value.source());
                }
                if (!object.name.empty())
                {
                    m_named.insert_or_assign(object.name, m_scene.objects.size());
                }
                m_scene.objects.push_back(std::move(object));
            }

            // rodic musi byt v souboru driv
            const Mtx4& transformOfParent(const JsonValue& name) const
            {
                const auto parent = m_named.find(name.text());
                if (parent == m_named.end())
                {
                    throw name.error("rodic \"" + name.text() + "\" pred timto objektem neni");
                }
                const SceneObject& object = m_scene.objects[parent->second];
                if (!object.isStatic)
                {
                    throw name.error("rodic \"" + object.name + "\" ma \"static\": false, smel by zmizet");
                }
                return object.transform;
            }

            SceneScatter readScatter(const JsonValue& value)
            {
                warnUnknown(value, "scatter", { "model", "columns", "items" });
                SceneScatter scatter;
                scatter.model = value.required("model").text();
                const JsonValue columns = value.required("columns");
                std::vector<std::string> names;
                for (const JsonValue column : columns.items())
                {
                    names.push_back(column.text());
                }
                if (names.size() == 1 && names[0] == "matrix")
                {
                    readMatrices(value.required("items"), scatter);
                    return scatter;
                }

                Row row;
                std::vector<float*> targets;   // kam patri kolikate cislo radku
                for (const std::string& name : names)
                {
                    float* const target = columnTarget(row, name);
                    if (target == nullptr || std::find(targets.begin(), targets.end(), target) != targets.end())
                    {
                        throw columns.error("sloupec \"" + name + "\" neznam nebo je dvakrat");
                    }
                    targets.push_back(target);
                    scatter.colored = scatter.colored || name == "r" || name == "g" || name == "b";
                }
                for (const JsonValue item : value.required("items").items())
                {
                    size_t count = 0;
                    for (const JsonValue number : item.items())
                    {
                        if (count < targets.size())
                        {
                            *targets[count] = number.real();
                        }
                        ++count;
                    }
                    if (count != targets.size())
                    {
                        throw item.error(std::format("radek ma {} cisel, sloupcu je {}", count, targets.size()));
                    }
                    scatter.places.push_back(placementOf(row));
                }
                return scatter;
            }

            static ScenePlacement placementOf(const Row& row)
            {
                SceneTransform transform = row.transform;
                for (float& scale : transform.scale)
                {
                    scale *= row.uniformScale;
                }
                return ScenePlacement{
                    .transform = transform.matrix(),
                    .color = colorOf(row.color),
                };
            }

            static void readMatrices(const JsonValue& items, SceneScatter& scatter)
            {
                for (const JsonValue item : items.items())
                {
                    float numbers[12] = {};
                    item.reals(numbers);
                    scatter.places.push_back({ .transform = matrixOf(numbers) });
                }
            }

            // ---- odkazy ----

            // Az po precteni vseho: material smi byt i v pozdejsim souboru.
            void checkReferences() const
            {
                for (const SceneModel& model : m_scene.models)
                {
                    for (const ScenePart& part : model.parts)
                    {
                        check(m_scene.materialIndex, part.material, "material", "model " + model.name);
                    }
                }
                for (const ScenePieces& pieces : m_scene.pieces)
                {
                    check(m_scene.materialIndex, pieces.material, "material", "pieces");
                }
                for (const SceneObject& object : m_scene.objects)
                {
                    check(m_scene.modelIndex, object.model, "model", "objekt " + object.name);
                }
                for (const SceneScatter& scatter : m_scene.scatter)
                {
                    check(m_scene.modelIndex, scatter.model, "model", "scatter");
                }
            }

            void check(const std::unordered_map<std::string, size_t>& known, const std::string& name,
                const char* what, const std::string& user) const
            {
                if (!name.empty() && !known.contains(name))
                {
                    throw std::runtime_error(std::format("{}: {} \"{}\" neni ve scene (chce ho {})",
                        m_scene.document->name(), what, name, user));
                }
            }

            SceneDescription m_scene;
            std::filesystem::path m_rootFolder;
            std::set<std::filesystem::path> m_files;            // uz vlozene
            std::set<std::string> m_reported;                   // ohlasene nezname vlastnosti
            std::unordered_map<std::string, size_t> m_named;    // jmeno -> index do objects

            // prave cteny soubor
            std::shared_ptr<const Core::JsonDocument> m_document;
            std::filesystem::path m_folder;   // jeho slozka od slozky sceny; prazdna = tataz
            bool m_isRoot = false;
        };

    }

    Mtx4 SceneTransform::matrix() const
    {
        const float x = static_cast<float>(Math::deg2rad(rotation[0]));
        const float y = static_cast<float>(Math::deg2rad(rotation[1]));
        const float z = static_cast<float>(Math::deg2rad(rotation[2]));
        const float cosX = std::cos(x);
        const float sinX = std::sin(x);
        const float cosY = std::cos(y);
        const float sinY = std::sin(y);
        const float cosZ = std::cos(z);
        const float sinZ = std::sin(z);

        // posun * RotationY * RotationX * RotationZ * meritko, uz vynasobene
        const float numbers[12] = {
            (cosY * cosZ + sinY * sinX * sinZ) * scale[0],
            (sinY * sinX * cosZ - cosY * sinZ) * scale[1],
            sinY * cosX * scale[2],
            position[0],

            cosX * sinZ * scale[0],
            cosX * cosZ * scale[1],
            -sinX * scale[2],
            position[1],

            (cosY * sinX * sinZ - sinY * cosZ) * scale[0],
            (cosY * sinX * cosZ + sinY * sinZ) * scale[1],
            cosY * cosX * scale[2],
            position[2],
        };
        return matrixOf(numbers);
    }

    SceneDescription readScene(const std::filesystem::path& file)
    {
        return Reader().read(file);
    }

    SceneLight readSceneLight(const Core::JsonValue& value)
    {
        return lightOf(value, nullptr);
    }

    void warnUnknownMembers(const Core::JsonValue& object, std::string_view where,
        std::initializer_list<std::string_view> known)
    {
        reportUnknownMembers(object, where, known, nullptr);
    }

    void warnUnknownSections(const SceneDescription& scene, std::initializer_list<std::string_view> knownSections,
        std::initializer_list<std::string_view> knownComponents)
    {
        std::set<std::string> reported;   // stejna slozka u tisice objektu se ohlasi jednou
        const auto check = [&reported](const SceneSection& section, std::initializer_list<std::string_view> known)
        {
            const bool isKnown = std::find(known.begin(), known.end(), section.name) != known.end();
            if (!isKnown && reported.insert(section.name).second)
            {
                const std::string text = section.value.error("neznam \"" + section.name + "\", preskakuji").what();
                Core::Log::warning("%s", text.c_str());
            }
        };
        for (const SceneSection& section : scene.sections)
        {
            check(section, knownSections);
        }
        for (const SceneObject& object : scene.objects)
        {
            for (const SceneSection& component : object.components)
            {
                check(component, knownComponents);
            }
        }
    }

}
