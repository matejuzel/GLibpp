#pragma once

#include "Bounds.h"
#include "Color.h"
#include "MeshInstance.h"
#include "Mtx4.h"
#include "ResourceHandles.h"
#include "VertexProgram.h"

#include <algorithm>
#include <cassert>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <map>
#include <tuple>
#include <utility>
#include <vector>

namespace GLibpp::Assets
{

    // Zapecena sada nemennych objektu (backlog Engine-21): instance ze setup
    // serazene tak, aby je prehrani draw listu zvladlo levne. Vznika v
    // ResourceManager::staticSetRegister a pak se nemeni; hra ji kresli jednim
    // commandem DrawList::drawStatic.
    //
    // Dve nezavisla cleneni tychz polozek:
    //  - bunky: prostorove skupiny blizkych objektu se spolecnou obalkou ve
    //    svete. Bunka mimo zaber se zahodi jednim testem, na jeji polozky se
    //    nesahne.
    //  - useky: polozky se stejnym meshem, materialem a fazi pohybu lezi za sebou, takze se
    //    kresli spolecnou davkou i pres hranice bunek.
    // Usek se sklada z casti, cast = polozky jednoho useku v jedne bunce.
    //
    // Pruhledne polozky (material s blend, Funkce-34) do bunek ani useku
    // nepatri: michani zavisi na poradi, takze lezi zvlast v poradi
    // registrace (blended) a prehrani je kresli az po ostatnich, kazdou samu.
    struct StaticSet
    {

        // Rozsah vzdalenosti instance (MeshInstance::visibleFrom, visibleTo)
        // v druhych mocninach, at prehravac nepocita odmocninu.
        struct Range
        {
            float from = 0.0f;
            float to = std::numeric_limits<float>::infinity();

            static Range of(const MeshInstance& instance)
            {
                Range range;
                if (instance.visibleFrom > 0.0f)
                {
                    range.from = instance.visibleFrom * instance.visibleFrom;
                }
                if (instance.visibleTo > 0.0f)
                {
                    range.to = instance.visibleTo * instance.visibleTo;
                }
                return range;
            }

            // rozsah pro kresleni stinu (MeshInstance::casterDetail)
            static Range ofCaster(const MeshInstance& instance)
            {
                Range range = of(instance);
                const float detail = instance.casterDetail;
                if (detail > 0.0f && detail <= 1.0f)
                {
                    range.from *= detail * detail;
                    range.to *= detail * detail;
                }
                return range;
            }

            bool limited() const
            {
                return from > 0.0f || to < std::numeric_limits<float>::infinity();
            }

            void join(const Range& other)
            {
                from = (std::min)(from, other.from);
                to = (std::max)(to, other.to);
            }

            bool contains(float distanceSquared) const
            {
                return distanceSquared >= from && distanceSquared < to;
            }
        };

        struct Item
        {
            Mtx4 model;          // localTransform instance = misto ve svete
            Core::Color color;
            Range range;
            Range casterRange;   // totez pro stiny
            Vec4 center;         // koule kolem objektu ve svete; polomer neohraniceneho je nekonecny
            float radius;
        };
        struct Part
        {
            uint32_t cell;       // index do cells
            uint32_t first;      // index do items
            uint32_t count;
            Range range;         // sjednoceni rozsahu polozek casti
            Range casterRange;
            float largest;       // nejvetsi polomer polozky (Item::radius)
        };
        // Koule kolem pocatku objektu bunky (od nich se meri vzdalenost, a do
        // obalky bunky patrit nemusi): cast, jejiz rozsah koule nikde neprotne,
        // se zahodi jednim testem.
        struct Origins
        {
            Vec4 center;
            float radius;
        };
        struct Run
        {
            MeshHandle mesh;
            MaterialHandle material;
            float motionPhase;   // MeshInstance::motionPhase
            uint32_t firstPart;  // index do parts
            uint32_t partCount;
        };

        // Bunek je nejvys tolik (512 z deleni + jedna neohranicena), aby mel
        // prehravac viditelnost bunek v poli na zasobniku.
        static constexpr size_t kMaxCells = 513;

        std::vector<Item> items;
        std::vector<Part> parts;
        std::vector<Run> runs;
        std::vector<Geometry::MeshBounds> cells;   // ve svetovych souradnicich
        std::vector<Origins> cellOrigins;          // ke kazde bunce z cells
        size_t largestRun = 0;                     // nejvic polozek v jednom useku

        // vertex shadery materialu sady, kazdy jednou (doplni ResourceManager):
        // bunka se smi zahodit, jen kdyz je mimo zaber se vsemi
        std::vector<const VertexProgram*> vertexShaders;

        struct BlendedItem
        {
            MeshHandle mesh;
            MaterialHandle material;
            Mtx4 model;
            Core::Color color;
            Range range;
            float motionPhase;
        };
        std::vector<BlendedItem> blended;          // pruhledne polozky v poradi registrace

        // Postavi sadu. boundsOf(instance) vraci obalku toho, co se kresli, v souradnicich meshe.
        // Instance bez meshe (MESH_HANDLE_INVALID) se vynechaji. Objekt bez
        // obalky nebo s nekonecnou polohou patri do neohranicene bunky, ktera
        // se nezahazuje nikdy. Stejny vstup da vzdy stejnou sadu. isBlended(material)
        // = material micha (ty polozky jdou do blended). phaseOf(instance) = faze
        // pohybu textur, konecne cislo; ruzna deli useky.
        template <typename BoundsOf, typename IsBlended, typename PhaseOf>
        static StaticSet build(const std::vector<MeshInstance>& instances, BoundsOf&& boundsOf, IsBlended&& isBlended, PhaseOf&& phaseOf)
        {
            StaticSet set;
            std::vector<Entry> bounded;
            std::vector<Entry> unbounded;
            using RunKey = std::tuple<uint32_t, uint32_t, uint32_t, uint32_t, float>;
            std::map<RunKey, uint32_t> runOf;   // useky v poradi prvniho vyskytu

            for (uint32_t i = 0; i < instances.size(); ++i)
            {
                const MeshInstance& instance = instances[i];
                const MeshHandle mesh = instance.mesh;
                const MaterialHandle material = instance.material;
                if (mesh == MESH_HANDLE_INVALID)
                {
                    continue;
                }
                const float phase = phaseOf(instance);
                if (isBlended(material))
                {
                    set.blended.push_back(BlendedItem{
                        .mesh = mesh,
                        .material = material,
                        .model = instance.localTransform,
                        .color = instance.color,
                        .range = Range::of(instance),
                        .motionPhase = phase,
                    });
                    continue;
                }
                const RunKey key(mesh.index, mesh.generation, material.index, material.generation, phase);
                const auto [run, added] = runOf.try_emplace(key, static_cast<uint32_t>(set.runs.size()));
                if (added)
                {
                    set.runs.push_back(Run{
                        .mesh = mesh,
                        .material = material,
                        .motionPhase = phase,
                        .firstPart = 0,
                        .partCount = 0,
                    });
                }

                const Entry entry{
                    .source = i,
                    .run = run->second,
                    .cell = 0,
                    .world = worldBounds(instance.localTransform, boundsOf(instance)),
                };
                if (entry.world.bounded)
                {
                    bounded.push_back(entry);
                }
                else
                {
                    unbounded.push_back(entry);
                }
            }

            // bunka ma nejvys target polozek a (krome jedine) aspon polovinu
            // z toho, takze jich je nejvys 2 * n / target <= 512
            const size_t target = (std::max)(size_t(16), (bounded.size() + 255) / 256);
            split(set, bounded, 0, bounded.size(), target);

            std::vector<Entry> entries = std::move(bounded);
            if (!unbounded.empty())
            {
                for (Entry& entry : unbounded)
                {
                    entry.cell = static_cast<uint32_t>(set.cells.size());
                }
                set.cells.push_back(Geometry::MeshBounds{});
                entries.insert(entries.end(), unbounded.begin(), unbounded.end());
            }
            assert(set.cells.size() <= kMaxCells);

            std::sort(entries.begin(), entries.end(), [](const Entry& a, const Entry& b)
            {
                return std::tie(a.run, a.cell, a.source) < std::tie(b.run, b.cell, b.source);
            });
            set.addItems(instances, entries);
            set.measureOrigins();
            return set;
        }

    private:

        // jedna instance behem stavby sady
        struct Entry
        {
            uint32_t source;   // index do instances
            uint32_t run;      // index do runs
            uint32_t cell;     // index do cells
            Geometry::MeshBounds world;
        };

        // Koule kolem kvadru.
        struct Sphere
        {
            Vec4 center;
            float radius;
        };

        static Sphere sphereAround(const Geometry::MeshBounds& box)
        {
            const float halfX = (box.max.x - box.min.x) * 0.5f;
            const float halfY = (box.max.y - box.min.y) * 0.5f;
            const float halfZ = (box.max.z - box.min.z) * 0.5f;
            return Sphere{
                .center = Vec4(box.min.x + halfX, box.min.y + halfY, box.min.z + halfZ, 1.0f),
                .radius = std::sqrt(halfX * halfX + halfY * halfY + halfZ * halfZ),
            };
        }

        static Sphere unlimitedSphere()
        {
            return Sphere{
                .center = Vec4(0.0f, 0.0f, 0.0f, 1.0f),
                .radius = std::numeric_limits<float>::infinity(),
            };
        }

        // Polozky, casti a useky z instanci serazenych podle useku a bunky.
        void addItems(const std::vector<MeshInstance>& instances, const std::vector<Entry>& entries)
        {
            items.reserve(entries.size());
            size_t itemsInRun = 0;
            for (size_t i = 0; i < entries.size(); ++i)
            {
                const Entry& entry = entries[i];
                const MeshInstance& instance = instances[entry.source];
                const Range range = Range::of(instance);
                const Range casterRange = Range::ofCaster(instance);
                const Sphere sphere = entry.world.bounded ? sphereAround(entry.world) : unlimitedSphere();

                const bool newRun = i == 0 || entries[i - 1].run != entry.run;
                if (newRun)
                {
                    runs[entry.run].firstPart = static_cast<uint32_t>(parts.size());
                    itemsInRun = 0;
                }
                if (newRun || entries[i - 1].cell != entry.cell)
                {
                    parts.push_back(Part{
                        .cell = entry.cell,
                        .first = static_cast<uint32_t>(i),
                        .count = 0,
                        .range = range,
                        .casterRange = casterRange,
                        .largest = 0.0f,
                    });
                    ++runs[entry.run].partCount;
                }
                Part& part = parts.back();
                ++part.count;
                part.range.join(range);
                part.casterRange.join(casterRange);
                part.largest = (std::max)(part.largest, sphere.radius);
                ++itemsInRun;
                largestRun = (std::max)(largestRun, itemsInRun);
                items.push_back(Item{
                    .model = instance.localTransform,
                    .color = instance.color,
                    .range = range,
                    .casterRange = casterRange,
                    .center = sphere.center,
                    .radius = sphere.radius,
                });
            }
        }

        void measureOrigins()
        {
            std::vector<Geometry::MeshBounds> boxes(cells.size());   // kolem pocatku objektu bunky
            for (const Part& part : parts)
            {
                for (uint32_t i = part.first; i < part.first + part.count; ++i)
                {
                    const Mtx4& model = items[i].model;
                    const Vec4 origin(model.at(0, 3), model.at(1, 3), model.at(2, 3), 1.0f);
                    Geometry::MeshBounds& box = boxes[part.cell];
                    if (!box.bounded)
                    {
                        box.min = origin;
                        box.max = origin;
                        box.bounded = true;
                    }
                    else
                    {
                        grow(box, origin, origin);
                    }
                }
            }
            for (const Geometry::MeshBounds& box : boxes)
            {
                Sphere sphere = sphereAround(box);
                // rezerva na zaokrouhleni jako v padded; nekonecna poloha = bez omezeni
                const Vec4& center = sphere.center;
                const float farthest = sphere.radius + std::fabs(center.x) + std::fabs(center.y) + std::fabs(center.z);
                sphere.radius += 1e-4f * farthest;
                if (!std::isfinite(sphere.radius))
                {
                    sphere = unlimitedSphere();
                }
                cellOrigins.push_back(Origins{
                    .center = sphere.center,
                    .radius = sphere.radius,
                });
            }
        }

        // obalka ve svete: osovy kvadr kolem vsech osmi premistenych rohu
        static Geometry::MeshBounds worldBounds(const Mtx4& model, const Geometry::MeshBounds& local)
        {
            Geometry::MeshBounds world;
            if (!local.bounded)
            {
                return world;
            }
            for (int i = 0; i < Geometry::kBoundsCorners; ++i)
            {
                const Vec4 corner = model * Geometry::boundsCorner(local, i);
                const bool finite = std::isfinite(corner.x) && std::isfinite(corner.y) && std::isfinite(corner.z);
                const bool affine = corner.w == 1.0f;
                if (!finite || !affine)
                {
                    return Geometry::MeshBounds{};   // obalka by neplatila
                }
                if (i == 0)
                {
                    world.min = corner;
                    world.max = corner;
                    continue;
                }
                grow(world, corner, corner);
            }
            world.bounded = true;
            return world;
        }

        static void grow(Geometry::MeshBounds& box, const Vec4& min, const Vec4& max)
        {
            box.min.x = (std::min)(box.min.x, min.x);
            box.min.y = (std::min)(box.min.y, min.y);
            box.min.z = (std::min)(box.min.z, min.z);
            box.min.w = 1.0f;
            box.max.x = (std::max)(box.max.x, max.x);
            box.max.y = (std::max)(box.max.y, max.y);
            box.max.z = (std::max)(box.max.z, max.z);
            box.max.w = 1.0f;
        }

        // Obalka bunky s malou rezervou: test bunky a test objektu nasobi
        // matice v jinem poradi, a bez ni by zaokrouhleni mohlo na hrane
        // zaberu zahodit bunku s objektem, ktery jeste videt je.
        static Geometry::MeshBounds padded(const Geometry::MeshBounds& box)
        {
            float size = 0.0f;
            for (const float bound : { box.min.x, box.min.y, box.min.z, box.max.x, box.max.y, box.max.z })
            {
                size = (std::max)(size, std::fabs(bound));
            }
            const float reserve = 1e-4f * size;
            Geometry::MeshBounds larger = box;
            larger.min = Vec4(box.min.x - reserve, box.min.y - reserve, box.min.z - reserve, 1.0f);
            larger.max = Vec4(box.max.x + reserve, box.max.y + reserve, box.max.z + reserve, 1.0f);
            return larger;
        }

        // Rozdeli polozky [first, last) na bunky: v pulce podle stredu na
        // nejdelsi ose, dokud se nevejdou do target.
        static void split(StaticSet& set, std::vector<Entry>& entries, size_t first, size_t last, size_t target)
        {
            if (first == last)
            {
                return;
            }
            Geometry::MeshBounds box = entries[first].world;
            for (size_t i = first + 1; i < last; ++i)
            {
                grow(box, entries[i].world.min, entries[i].world.max);
            }

            if (last - first <= target)
            {
                for (size_t i = first; i < last; ++i)
                {
                    entries[i].cell = static_cast<uint32_t>(set.cells.size());
                }
                set.cells.push_back(padded(box));
                return;
            }

            const Axis axis = longestAxis(box);
            const size_t middle = first + (last - first) / 2;
            std::nth_element(entries.begin() + first, entries.begin() + middle, entries.begin() + last,
                [axis](const Entry& a, const Entry& b)
                {
                    const float centerA = centerOn(axis, a);
                    const float centerB = centerOn(axis, b);
                    if (centerA != centerB)
                    {
                        return centerA < centerB;
                    }
                    return a.source < b.source;
                });
            split(set, entries, first, middle, target);
            split(set, entries, middle, last, target);
        }

        enum class Axis
        {
            X,
            Y,
            Z,
        };

        static Axis longestAxis(const Geometry::MeshBounds& box)
        {
            const float sizeX = box.max.x - box.min.x;
            const float sizeY = box.max.y - box.min.y;
            const float sizeZ = box.max.z - box.min.z;
            if (sizeX >= sizeY && sizeX >= sizeZ)
            {
                return Axis::X;
            }
            return sizeY >= sizeZ ? Axis::Y : Axis::Z;
        }

        // Stred objektu na dane ose; pulky zvlast, at soucet nepretece.
        static float centerOn(Axis axis, const Entry& entry)
        {
            const Geometry::MeshBounds& box = entry.world;
            switch (axis)
            {
            case Axis::X: return box.min.x * 0.5f + box.max.x * 0.5f;
            case Axis::Y: return box.min.y * 0.5f + box.max.y * 0.5f;
            default: return box.min.z * 0.5f + box.max.z * 0.5f;
            }
        }
    };

}
