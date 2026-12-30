#pragma once

#include "HandleMap.h"
#include "MeshData.h"
#include "ResourceHandles.h"
#include "Vec4.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace GLibpp::Render
{

    // Kde ve spolecnych polich lezi jeden mesh. Offsety jsou vnitrni vec
    // backendu; ResourceManager zna jen handle.
    struct MeshRange
    {
        uint32_t vertexOffset = 0;
        uint32_t vertexCount = 0;
        uint32_t indexOffset = 0;
        uint32_t indexCount = 0;

        // prvni normala (v normalach, ne floatech); mesh bez normal kNoNormals
        static constexpr uint32_t kNoNormals = 0xFFFFFFFFu;
        uint32_t normalOffset = kNoNormals;

        // prvni barva vrcholu (v barvach); mesh bez barev kNoColors
        static constexpr uint32_t kNoColors = 0xFFFFFFFFu;
        uint32_t colorOffset = kNoColors;

        // vlastni hodnoty: prvni cislo a kolik jich ma vrchol; 0 = mesh je nema
        uint32_t customOffset = 0;
        uint32_t customCount = 0;
    };

    // Geometrie vsech meshu v jednech velkych polich na strane procesoru.
    // DIB z nich primo kresli, CUDA je pouziva jako predlohu, kterou kopiruje
    // na GPU - rozlozeni je proto v obou backendech stejne.
    //
    // Kontrakt:
    //  - add() data jen prida na konec; predpoklada, ze jsou platna
    //    (MeshData::isValid overil GuardedBackend::meshRegister). Mesh bez UV
    //    dostane nuly, takze UV lezi vzdy na dvojnasobku offsetu vrcholu
    //  - normaly, barvy a vlastni hodnoty maji jen meshe, ktere s nimi prisly
    //    (MeshRange::normalOffset, colorOffset, customCount); ostatni za ne neplati pamet
    //  - indexy zustavaji lokalni vuci meshi (0 = jeho prvni vrchol)
    //  - update() prepise pozice, UV, normaly, barvy a vlastni hodnoty, indexy ne (neoverene by pri kresleni
    //    cetly mimo pole). Neznamy handle nebo jiny pocet vrcholu = nic se
    //    nezmeni a vrati nullptr; UV jine delky nez 2 na vrchol a normaly,
    //    barvy nebo vlastni hodnoty jineho poctu na vrchol, nez mel mesh pri
    //    add, zustanou puvodni (hlaseni: Chyba-26)
    //  - add() muze hodit pri nedostatku pameti, update() a find() nealokuji
    class MeshResidency
    {
    public:
        void add(Assets::MeshHandle h, const Geometry::MeshData& mesh)
        {
            MeshRange range;
            range.vertexOffset = static_cast<uint32_t>(positionData.size());
            range.vertexCount = static_cast<uint32_t>(mesh.positions.size());
            range.indexOffset = static_cast<uint32_t>(indexData.size());
            range.indexCount = static_cast<uint32_t>(mesh.indices.size());

            positionData.insert(positionData.end(), mesh.positions.begin(), mesh.positions.end());
            indexData.insert(indexData.end(), mesh.indices.begin(), mesh.indices.end());
            if (hasUVs(mesh))
            {
                uvData.insert(uvData.end(), mesh.uvs.begin(), mesh.uvs.end());
            }
            else
            {
                uvData.insert(uvData.end(), mesh.positions.size() * 2, 0.0f);
            }

            if (hasNormals(mesh))
            {
                range.normalOffset = static_cast<uint32_t>(normalData.size() / 3);
                normalData.insert(normalData.end(), mesh.normals.begin(), mesh.normals.end());
            }
            if (hasColors(mesh))
            {
                range.colorOffset = static_cast<uint32_t>(colorData.size());
                colorData.insert(colorData.end(), mesh.colors.begin(), mesh.colors.end());
            }
            if (!mesh.custom.empty())
            {
                range.customOffset = static_cast<uint32_t>(customData.size());
                range.customCount = mesh.customCount;
                customData.insert(customData.end(), mesh.custom.begin(), mesh.custom.end());
            }

            ranges.put(h) = range;
        }

        [[nodiscard]] const MeshRange* find(Assets::MeshHandle h) const noexcept
        {
            return ranges.find(h);
        }

        const MeshRange* update(Assets::MeshHandle h, const Geometry::MeshData& mesh) noexcept
        {
            const MeshRange* range = ranges.find(h);
            if (!range || mesh.positions.size() != range->vertexCount)
            {
                return nullptr;
            }

            std::copy(mesh.positions.begin(), mesh.positions.end(), positionData.begin() + range->vertexOffset);
            if (hasUVs(mesh))
            {
                std::copy(mesh.uvs.begin(), mesh.uvs.end(), uvData.begin() + size_t(range->vertexOffset) * 2);
            }
            if (hasNormals(mesh) && range->normalOffset != MeshRange::kNoNormals)
            {
                std::copy(mesh.normals.begin(), mesh.normals.end(), normalData.begin() + size_t(range->normalOffset) * 3);
            }
            if (hasColors(mesh) && range->colorOffset != MeshRange::kNoColors)
            {
                std::copy(mesh.colors.begin(), mesh.colors.end(), colorData.begin() + range->colorOffset);
            }
            if (mesh.customCount == range->customCount && mesh.custom.size() == size_t(range->vertexCount) * range->customCount)
            {
                std::copy(mesh.custom.begin(), mesh.custom.end(), customData.begin() + range->customOffset);
            }
            return range;
        }

        const std::vector<Vec4>& positions() const noexcept
        {
            return positionData;
        }

        // 2 floaty na vrchol
        const std::vector<float>& uvs() const noexcept
        {
            return uvData;
        }

        // 3 floaty, jen meshe s normalami
        const std::vector<float>& normals() const noexcept
        {
            return normalData;
        }

        // ARGB, jen meshe s barvami
        const std::vector<uint32_t>& colors() const noexcept
        {
            return colorData;
        }

        // MeshData::custom, jen meshe, ktere je maji
        const std::vector<float>& custom() const noexcept
        {
            return customData;
        }

        const std::vector<uint32_t>& indices() const noexcept
        {
            return indexData;
        }

    private:
        static bool hasUVs(const Geometry::MeshData& mesh) noexcept
        {
            return mesh.uvs.size() == mesh.positions.size() * 2;
        }

        static bool hasNormals(const Geometry::MeshData& mesh) noexcept
        {
            return !mesh.normals.empty() && mesh.normals.size() == mesh.positions.size() * 3;
        }

        static bool hasColors(const Geometry::MeshData& mesh) noexcept
        {
            return !mesh.colors.empty() && mesh.colors.size() == mesh.positions.size();
        }

        std::vector<Vec4> positionData;
        std::vector<float> uvData;
        std::vector<float> normalData;
        std::vector<uint32_t> colorData;
        std::vector<float> customData;
        std::vector<uint32_t> indexData;
        Core::HandleMap<MeshRange, Geometry::MeshData> ranges;
    };

}
