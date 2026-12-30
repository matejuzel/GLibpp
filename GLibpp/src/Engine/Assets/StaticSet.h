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
    //  - useky: polozky se stejnym meshem a materialem lezi za sebou, takze se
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

            static Range of(const MeshInstance& in)
            {
                Range r;
                if (in.visibleFrom > 0.0f)
                {
                    r.from = in.visibleFrom * in.visibleFrom;
                }
                if (in.visibleTo > 0.0f)
                {
                    r.to = in.visibleTo * in.visibleTo;
                }
                return r;
            }

            bool limited() const
            {
                return from > 0.0f || to < std::numeric_limits<float>::infinity();
            }

            void join(const Range& o)
            {
                from = (std::min)(from, o.from);
                to = (std::max)(to, o.to);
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
            Vec4 center;         // koule kolem objektu ve svete; polomer neohraniceneho je nekonecny
            float radius;
        };
        struct Part
        {
            uint32_t cell;       // index do cells
            uint32_t first;      // index do items
            uint32_t count;
            Range range;         // sjednoceni rozsahu polozek casti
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
        };
        std::vector<BlendedItem> blended;          // pruhledne polozky v poradi registrace

        // Postavi sadu. boundsOf(mesh) vraci obalku meshe v jeho souradnicich.
        // Instance bez meshe (MESH_HANDLE_INVALID) se vynechaji. Objekt bez
        // obalky nebo s nekonecnou polohou patri do neohranicene bunky, ktera
        // se nezahazuje nikdy. Stejny vstup da vzdy stejnou sadu. isBlended(material)
        // = material michá (ty polozky jdou do blended).
        template <typename BoundsOf, typename IsBlended>
        static StaticSet build(const std::vector<MeshInstance>& instances, BoundsOf&& boundsOf, IsBlended&& isBlended)
        {
            struct Entry
            {
                uint32_t source, run, cell;
                Geometry::MeshBounds world;
            };

            StaticSet set;
            std::vector<Entry> bounded, unbounded;
            std::map<std::tuple<uint32_t, uint32_t, uint32_t, uint32_t>, uint32_t> runOf;   // v poradi prvniho vyskytu

            for (uint32_t i = 0; i < instances.size(); ++i)
            {
                const MeshInstance& in = instances[i];
                if (in.mesh == MESH_HANDLE_INVALID)
                {
                    continue;
                }
                if (isBlended(in.material))
                {
                    set.blended.push_back(BlendedItem{ in.mesh, in.material, in.localTransform, in.color, Range::of(in) });
                    continue;
                }
                const auto key = std::make_tuple(in.mesh.index, in.mesh.generation, in.material.index, in.material.generation);
                const auto [run, added] = runOf.try_emplace(key, static_cast<uint32_t>(set.runs.size()));
                if (added)
                {
                    set.runs.push_back(Run{ in.mesh, in.material, 0, 0 });
                }

                Entry e{ i, run->second, 0, worldBounds(in.localTransform, boundsOf(in.mesh)) };
                (e.world.bounded ? bounded : unbounded).push_back(e);
            }

            // bunka ma nejvys target polozek a (krome jedine) aspon polovinu
            // z toho, takze jich je nejvys 2 * n / target <= 512
            const size_t target = (std::max)(size_t(16), (bounded.size() + 255) / 256);
            split(set, bounded, 0, bounded.size(), target);
            if (!unbounded.empty())
            {
                for (Entry& e : unbounded)
                {
                    e.cell = static_cast<uint32_t>(set.cells.size());
                }
                set.cells.push_back(Geometry::MeshBounds{});
                bounded.insert(bounded.end(), unbounded.begin(), unbounded.end());
            }
            assert(set.cells.size() <= kMaxCells);

            std::sort(bounded.begin(), bounded.end(), [](const Entry& a, const Entry& b)
            {
                return std::tie(a.run, a.cell, a.source) < std::tie(b.run, b.cell, b.source);
            });

            set.items.reserve(bounded.size());
            size_t inRun = 0;
            for (size_t i = 0; i < bounded.size(); ++i)
            {
                const Entry& e = bounded[i];
                const bool newRun = i == 0 || bounded[i - 1].run != e.run;
                if (newRun)
                {
                    set.runs[e.run].firstPart = static_cast<uint32_t>(set.parts.size());
                    inRun = 0;
                }
                if (newRun || bounded[i - 1].cell != e.cell)
                {
                    set.parts.push_back(Part{ e.cell, static_cast<uint32_t>(i), 0, Range::of(instances[e.source]), 0.0f });
                    ++set.runs[e.run].partCount;
                }
                ++set.parts.back().count;
                set.parts.back().range.join(Range::of(instances[e.source]));
                set.largestRun = (std::max)(set.largestRun, ++inRun);
                Item item{ instances[e.source].localTransform, instances[e.source].color, Range::of(instances[e.source]),
                           Vec4(0.0f, 0.0f, 0.0f, 1.0f), std::numeric_limits<float>::infinity() };
                if (e.world.bounded)
                {
                    const Vec4& a = e.world.min;
                    const Vec4& b = e.world.max;
                    const float x = (b.x - a.x) * 0.5f, y = (b.y - a.y) * 0.5f, z = (b.z - a.z) * 0.5f;
                    item.center = Vec4(a.x + x, a.y + y, a.z + z, 1.0f);
                    item.radius = std::sqrt(x * x + y * y + z * z);
                }
                set.parts.back().largest = (std::max)(set.parts.back().largest, item.radius);
                set.items.push_back(item);
            }
            set.measureOrigins();
            return set;
        }

    private:

        void measureOrigins()
        {
            std::vector<Geometry::MeshBounds> boxes(cells.size());
            for (const Part& part : parts)
            {
                for (uint32_t i = part.first; i < part.first + part.count; ++i)
                {
                    const Mtx4& m = items[i].model;
                    const Vec4 p(m.at(0, 3), m.at(1, 3), m.at(2, 3), 1.0f);
                    Geometry::MeshBounds& box = boxes[part.cell];
                    if (!box.bounded)
                    {
                        box.min = p;
                        box.max = p;
                        box.bounded = true;
                    }
                    else
                    {
                        grow(box, p, p);
                    }
                }
            }
            for (const Geometry::MeshBounds& b : boxes)
            {
                const float x = (b.max.x - b.min.x) * 0.5f, y = (b.max.y - b.min.y) * 0.5f, z = (b.max.z - b.min.z) * 0.5f;
                Origins o{ Vec4(b.min.x + x, b.min.y + y, b.min.z + z, 1.0f), std::sqrt(x * x + y * y + z * z) };
                // rezerva na zaokrouhleni jako v padded; nekonecna poloha = bez omezeni
                o.radius += 1e-4f * (o.radius + std::fabs(o.center.x) + std::fabs(o.center.y) + std::fabs(o.center.z));
                if (!std::isfinite(o.radius))
                {
                    o = { Vec4(0.0f, 0.0f, 0.0f, 1.0f), std::numeric_limits<float>::infinity() };
                }
                cellOrigins.push_back(o);
            }
        }


        // obalka ve svete: osovy kvadr kolem vsech osmi premistenych rohu
        static Geometry::MeshBounds worldBounds(const Mtx4& model, const Geometry::MeshBounds& local)
        {
            Geometry::MeshBounds w;
            if (!local.bounded)
            {
                return w;
            }
            for (int i = 0; i < 8; ++i)
            {
                const Vec4 p = model * Vec4((i & 1) ? local.max.x : local.min.x,
                                            (i & 2) ? local.max.y : local.min.y,
                                            (i & 4) ? local.max.z : local.min.z, 1.0f);
                // obalka plati jen pro konecne body a afinni transformaci
                if (!std::isfinite(p.x) || !std::isfinite(p.y) || !std::isfinite(p.z) || p.w != 1.0f)
                {
                    return {};
                }
                if (i == 0)
                {
                    w.min = p;
                    w.max = p;
                    continue;
                }
                grow(w, p, p);
            }
            w.bounded = true;
            return w;
        }

        static void grow(Geometry::MeshBounds& b, const Vec4& min, const Vec4& max)
        {
            b.min = { (std::min)(b.min.x, min.x), (std::min)(b.min.y, min.y), (std::min)(b.min.z, min.z), 1.0f };
            b.max = { (std::max)(b.max.x, max.x), (std::max)(b.max.y, max.y), (std::max)(b.max.z, max.z), 1.0f };
        }

        // Obalka bunky s malou rezervou: test bunky a test objektu nasobi
        // matice v jinem poradi, a bez ni by zaokrouhleni mohlo na hrane
        // zaberu zahodit bunku s objektem, ktery jeste videt je.
        static Geometry::MeshBounds padded(Geometry::MeshBounds b)
        {
            float size = 0.0f;
            for (const float v : { b.min.x, b.min.y, b.min.z, b.max.x, b.max.y, b.max.z })
            {
                size = (std::max)(size, std::fabs(v));
            }
            const float pad = 1e-4f * size;
            b.min = { b.min.x - pad, b.min.y - pad, b.min.z - pad, 1.0f };
            b.max = { b.max.x + pad, b.max.y + pad, b.max.z + pad, 1.0f };
            return b;
        }

        // Rozdeli polozky [first, last) na bunky: v pulce podle stredu na
        // nejdelsi ose, dokud se nevejdou do target.
        template <typename Entry>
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

            const float x = box.max.x - box.min.x, y = box.max.y - box.min.y, z = box.max.z - box.min.z;
            const int axis = (x >= y && x >= z) ? 0 : (y >= z ? 1 : 2);
            const auto center = [axis](const Entry& e)
            {
                const Vec4& a = e.world.min;
                const Vec4& b = e.world.max;
                return axis == 0 ? a.x * 0.5f + b.x * 0.5f : (axis == 1 ? a.y * 0.5f + b.y * 0.5f : a.z * 0.5f + b.z * 0.5f);
            };
            const size_t middle = first + (last - first) / 2;
            std::nth_element(entries.begin() + first, entries.begin() + middle, entries.begin() + last,
                [&](const Entry& a, const Entry& b)
                {
                    const float ca = center(a), cb = center(b);
                    return ca != cb ? ca < cb : a.source < b.source;
                });
            split(set, entries, first, middle, target);
            split(set, entries, middle, last, target);
        }
    };

}
