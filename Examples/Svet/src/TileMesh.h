#pragma once

// Sit jednoho kusu z projektu s terenem (Funkce-113): soubor .ply, jak ho pise jeho
// dem_to_tin.py - vrcholy "float x y z" (x na vychod, y na sever, z vyska) a trojuhelniky
// "uchar 3, int i j k". Nekopiruje se ani neprevadi na disku: osy sveta, UV, normaly a
// zaplneni mist bez dat vzniknou pri cteni. Cte se za letu na pracovnim vlakne.

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <fstream>
#include <limits>
#include <optional>
#include <sstream>
#include <stdexcept>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

#include "MeshData.h"
#include "Utf8Path.h"
#include "Vec4.h"

namespace TileMesh
{

    namespace Geometry = GLibpp::Geometry;

    // Obdelnik kusu v souradnicich souboru.
    struct Area
    {
        float left = 0.0f;
        float bottom = 0.0f;
        float width = 0.0f;
        float height = 0.0f;
    };

    // Zaplni mista bez dat (vodni plochy, husty les) trojuhelniky natazenymi mezi jejich
    // okraji. Misto, ktere saha az na hranici kusu, se uzavre po ni; vyska tam plynule
    // prechazi mezi obema konci. Kde se okraje dotykaji nebo krizi a obejit nejdou, zakryje zbytek
    // zaplata z pravidelne mrizky, polozena tesne pod okoli.
    class HoleFiller
    {
    public:

        HoleFiller(std::vector<Vec4>& points, std::vector<uint32_t>& triangles, const Area& area)
            : m_points(points), m_triangles(triangles), m_area(area)
        {
        }

        void fill()
        {
            collectEdges();
            while (!m_next.empty())
            {
                const std::vector<uint32_t> outline = takeOutline();
                if (outline.size() >= 3 && areaOf(outline) > 0.0f)   // zaporna = ostruvek uvnitr diry
                {
                    triangulate(outline);
                }
            }
            if (m_hadHoles)
            {
                collectEdges();
                if (!m_next.empty())
                {
                    patchRest();
                }
            }
        }

    private:

        static constexpr float kBorder = 1.2f;         // m, site presahuji hranici kusu o pul bodu
        static constexpr size_t kLongestOutline = 20000;
        static constexpr float kPatchCell = 4.0f;      // m
        static constexpr float kPatchBelow = 0.3f;     // m, aby zaplata neprosvitala pres povrch kolem

        static uint64_t keyOf(uint32_t from, uint32_t to)
        {
            return (uint64_t(from) << 32) | to;
        }

        float cross(uint32_t a, uint32_t b, uint32_t c) const
        {
            const Vec4& origin = m_points[a];
            const float firstX = m_points[b].x - origin.x;
            const float firstY = m_points[b].y - origin.y;
            const float secondX = m_points[c].x - origin.x;
            const float secondY = m_points[c].y - origin.y;
            return firstX * secondY - firstY * secondX;
        }

        float areaOf(const std::vector<uint32_t>& outline) const
        {
            float sum = 0.0f;
            for (size_t i = 1; i + 1 < outline.size(); ++i)
            {
                sum += cross(outline[0], outline[i], outline[i + 1]);
            }
            return sum;
        }

        // strany hranice kusu, na kterych bod lezi
        uint32_t sidesOf(uint32_t point) const
        {
            const Vec4& p = m_points[point];
            uint32_t sides = 0;
            sides |= std::fabs(p.y - m_area.bottom) < kBorder ? 1u : 0u;
            sides |= std::fabs(p.x - m_area.left - m_area.width) < kBorder ? 2u : 0u;
            sides |= std::fabs(p.y - m_area.bottom - m_area.height) < kBorder ? 4u : 0u;
            sides |= std::fabs(p.x - m_area.left) < kBorder ? 8u : 0u;
            return sides;
        }

        // vzdalenost po hranici proti smeru hodin od leveho dolniho rohu
        float alongBorder(uint32_t point) const
        {
            const Vec4& p = m_points[point];
            const float x = std::clamp(p.x - m_area.left, 0.0f, m_area.width);
            const float y = std::clamp(p.y - m_area.bottom, 0.0f, m_area.height);
            const uint32_t sides = sidesOf(point);
            if (sides & 1u)
            {
                return x;
            }
            if (sides & 2u)
            {
                return m_area.width + y;
            }
            if (sides & 4u)
            {
                return m_area.width + m_area.height + (m_area.width - x);
            }
            return 2.0f * m_area.width + m_area.height + (m_area.height - y);
        }

        // Okraje der: hrany jen s jednim trojuhelnikem, obracene, aby dira lezela vlevo.
        // Sukne (svisle trojuhelniky) a hranice kusu nejsou okraj.
        void collectEdges()
        {
            m_next.clear();
            m_hasIncoming.clear();
            m_starts.clear();
            m_covered.assign(size_t(std::ceil(2.0f * (m_area.width + m_area.height))) + 1, false);
            std::vector<uint64_t> edges;
            edges.reserve(m_triangles.size());
            for (size_t i = 0; i + 2 < m_triangles.size(); i += 3)
            {
                const uint32_t corners[3] = { m_triangles[i], m_triangles[i + 1], m_triangles[i + 2] };
                if (std::fabs(cross(corners[0], corners[1], corners[2])) < 1e-4f)
                {
                    continue;
                }
                for (int side = 0; side < 3; ++side)
                {
                    edges.push_back(keyOf(corners[side], corners[(side + 1) % 3]));
                }
            }
            std::sort(edges.begin(), edges.end());
            for (const uint64_t edge : edges)
            {
                const uint32_t from = uint32_t(edge >> 32);
                const uint32_t to = uint32_t(edge);
                const bool shared = std::binary_search(edges.begin(), edges.end(), keyOf(to, from));
                if (shared)
                {
                    continue;
                }
                if ((sidesOf(from) & sidesOf(to)) == 0)
                {
                    m_next.emplace(to, from);
                }
                else
                {
                    cover(from, to);
                }
            }
            m_hadHoles = m_hadHoles || !m_next.empty();
            for (const auto& [from, to] : m_next)
            {
                m_hasIncoming[to] = true;
            }
            for (const auto& [from, to] : m_next)
            {
                if (!m_hasIncoming.contains(from) && sidesOf(from) != 0)
                {
                    m_starts.push_back({ alongBorder(from), from });
                }
            }
            std::sort(m_starts.begin(), m_starts.end());
        }

        // Hranice kusu, po ktere povrch je, po metrech.
        void cover(uint32_t from, uint32_t to)
        {
            const float first = std::min(alongBorder(from), alongBorder(to));
            const float last = std::max(alongBorder(from), alongBorder(to));
            if (last - first > m_area.width + m_area.height)   // hrana pres roh, kde mereni zacina
            {
                coverMeters(0.0f, first);
                coverMeters(last, 2.0f * (m_area.width + m_area.height));
                return;
            }
            coverMeters(first, last);
        }

        void coverMeters(float first, float last)
        {
            for (size_t meter = size_t(std::ceil(first)); float(meter) < last && meter < m_covered.size(); ++meter)
            {
                m_covered[meter] = true;
            }
        }

        // Chybi na hranici povrch od mista start na vzdalenost distance proti smeru hodin?
        bool isOpen(float start, float distance) const
        {
            constexpr int kTolerance = 5;   // m, konce okraju a body u hranice
            const int round = int(2.0f * (m_area.width + m_area.height));
            int covered = 0;
            for (int meter = 0; meter < int(distance); ++meter)
            {
                covered += m_covered[size_t((int(start) + meter) % round)] ? 1 : 0;
            }
            return covered <= kTolerance;
        }

        // Jeden uzavreny okraj; co se uzavrit neda, vrati prazdne.
        std::vector<uint32_t> takeOutline()
        {
            std::vector<uint32_t> outline;
            uint32_t at = m_starts.empty() ? m_next.begin()->first : m_starts.front().second;
            const uint32_t first = at;
            while (outline.size() < kLongestOutline)
            {
                outline.push_back(at);
                const auto edge = m_next.find(at);
                if (edge != m_next.end())
                {
                    at = edge->second;
                    m_next.erase(edge);
                    forgetStart(outline.back());
                }
                else if (sidesOf(at) != 0)
                {
                    const std::optional<uint32_t> target = followBorder(at, first, outline);
                    if (!target)
                    {
                        return {};
                    }
                    at = *target;
                }
                else
                {
                    return {};
                }
                if (at == first)
                {
                    return outline;
                }
            }
            return {};
        }

        void forgetStart(uint32_t point)
        {
            std::erase_if(m_starts, [point](const std::pair<float, uint32_t>& start)
            {
                return start.second == point;
            });
        }

        // Po hranici k nejblizsimu dalsimu okraji (nebo zpet na zacatek), cestou prida rohy.
        // nullopt = povrch tam po hranici je, okraje k sobe nepatri.
        std::optional<uint32_t> followBorder(uint32_t from, uint32_t first, std::vector<uint32_t>& outline)
        {
            const float round = 2.0f * (m_area.width + m_area.height);
            const float start = alongBorder(from);
            const auto ahead = [round, start](float place)
            {
                constexpr float kSamePlace = 3.0f;   // m; kousek zpatky neni cesta kolem celeho kusu
                const float distance = place - start;
                const float forward = distance < 0.0f ? distance + round : distance;
                return forward > round - kSamePlace ? 0.0f : forward;
            };
            uint32_t target = first;
            float nearest = sidesOf(first) != 0 ? ahead(alongBorder(first)) : round;
            for (const auto& [place, point] : m_starts)
            {
                if (ahead(place) < nearest)
                {
                    nearest = ahead(place);
                    target = point;
                }
            }
            if (!isOpen(start, nearest))
            {
                return std::nullopt;
            }
            const std::array<Vec4, 4> corners{
                Vec4(m_area.left, m_area.bottom, 0.0f, 1.0f),
                Vec4(m_area.left + m_area.width, m_area.bottom, 0.0f, 1.0f),
                Vec4(m_area.left + m_area.width, m_area.bottom + m_area.height, 0.0f, 1.0f),
                Vec4(m_area.left, m_area.bottom + m_area.height, 0.0f, 1.0f),
            };
            const float places[4] = { 0.0f, m_area.width, m_area.width + m_area.height, 2.0f * m_area.width + m_area.height };
            const float startHeight = m_points[from].z;
            const float endHeight = m_points[target].z;
            std::array<std::pair<float, int>, 4> order;
            for (int i = 0; i < 4; ++i)
            {
                order[i] = { ahead(places[i]), i };
            }
            std::sort(order.begin(), order.end());
            for (const auto& [distance, corner] : order)
            {
                if (distance > 0.0f && distance < nearest)
                {
                    Vec4 point = corners[corner];
                    point.z = startHeight + (endHeight - startHeight) * distance / nearest;
                    outline.push_back(uint32_t(m_points.size()));
                    m_points.push_back(point);
                }
            }
            return target;
        }

        bool isInside(uint32_t point, uint32_t a, uint32_t b, uint32_t c) const
        {
            return cross(a, b, point) >= 0.0f && cross(b, c, point) >= 0.0f && cross(c, a, point) >= 0.0f;
        }

        // Odrezava usi, dokud neco zbyva.
        void triangulate(std::vector<uint32_t> outline)
        {
            size_t at = 0;
            size_t sinceCut = 0;
            while (outline.size() > 3 && sinceCut <= outline.size())
            {
                const size_t count = outline.size();
                at %= count;
                const uint32_t before = outline[(at + count - 1) % count];
                const uint32_t corner = outline[at];
                const uint32_t after = outline[(at + 1) % count];
                bool ear = cross(before, corner, after) > 0.0f;
                for (size_t i = 0; ear && i < count; ++i)
                {
                    const uint32_t other = outline[i];
                    const bool own = other == before || other == corner || other == after;
                    ear = own || !isInside(other, before, corner, after);
                }
                if (!ear)
                {
                    ++at;
                    ++sinceCut;
                    continue;
                }
                m_triangles.insert(m_triangles.end(), { before, corner, after });
                outline.erase(outline.begin() + ptrdiff_t(at));
                sinceCut = 0;
                ++at;   // dal, ne dokola z jednoho mista: trojuhelniky by byly uzke
            }
            if (outline.size() == 3)
            {
                m_triangles.insert(m_triangles.end(), outline.begin(), outline.end());
            }
        }

        // ---- zaplata ----

        struct PatchGrid
        {
            int columns = 0;
            int rows = 0;
            std::vector<float> height;    // ve stredu bunky; NaN = povrch tam neni
            std::vector<uint8_t> wanted;  // bunka potrebuje zaplatu

            size_t at(int column, int row) const
            {
                return size_t(row) * size_t(columns) + size_t(column);
            }
        };

        void patchRest()
        {
            PatchGrid grid;
            grid.columns = int(std::ceil(m_area.width / kPatchCell));
            grid.rows = int(std::ceil(m_area.height / kPatchCell));
            grid.height.assign(size_t(grid.columns) * grid.rows, std::numeric_limits<float>::quiet_NaN());
            grid.wanted.assign(grid.height.size(), 0);
            sampleSurface(grid);
            for (size_t i = 0; i < grid.height.size(); ++i)
            {
                grid.wanted[i] = std::isnan(grid.height[i]) ? 1 : 0;
            }
            markOpenEdges(grid);
            widen(grid);
            spreadHeights(grid);
            addPatch(grid);
        }

        void sampleSurface(PatchGrid& grid) const
        {
            for (size_t i = 0; i + 2 < m_triangles.size(); i += 3)
            {
                const uint32_t corners[3] = { m_triangles[i], m_triangles[i + 1], m_triangles[i + 2] };
                const float area = cross(corners[0], corners[1], corners[2]);
                if (std::fabs(area) < 1e-4f)
                {
                    continue;
                }
                const Vec4& a = m_points[corners[0]];
                const Vec4& b = m_points[corners[1]];
                const Vec4& c = m_points[corners[2]];
                const int firstColumn = std::max(0, int(std::ceil((std::min({ a.x, b.x, c.x }) - m_area.left) / kPatchCell - 0.5f)));
                const int lastColumn = std::min(grid.columns - 1, int(std::floor((std::max({ a.x, b.x, c.x }) - m_area.left) / kPatchCell - 0.5f)));
                const int firstRow = std::max(0, int(std::ceil((std::min({ a.y, b.y, c.y }) - m_area.bottom) / kPatchCell - 0.5f)));
                const int lastRow = std::min(grid.rows - 1, int(std::floor((std::max({ a.y, b.y, c.y }) - m_area.bottom) / kPatchCell - 0.5f)));
                for (int row = firstRow; row <= lastRow; ++row)
                {
                    for (int column = firstColumn; column <= lastColumn; ++column)
                    {
                        const float x = m_area.left + (float(column) + 0.5f) * kPatchCell;
                        const float y = m_area.bottom + (float(row) + 0.5f) * kPatchCell;
                        const float ofB = ((x - a.x) * (c.y - a.y) - (y - a.y) * (c.x - a.x)) / area;
                        const float ofC = ((b.x - a.x) * (y - a.y) - (b.y - a.y) * (x - a.x)) / area;
                        if (ofB >= 0.0f && ofC >= 0.0f && ofB + ofC <= 1.0f)
                        {
                            grid.height[grid.at(column, row)] = a.z + (b.z - a.z) * ofB + (c.z - a.z) * ofC;
                        }
                    }
                }
            }
        }

        // i uzka skvira, do ktere se zadny stred bunky netrefi
        void markOpenEdges(PatchGrid& grid) const
        {
            for (const auto& [from, to] : m_next)
            {
                const Vec4& start = m_points[from];
                const Vec4& end = m_points[to];
                const int steps = 1 + int(std::hypot(end.x - start.x, end.y - start.y) / (kPatchCell * 0.5f));
                for (int step = 0; step <= steps; ++step)
                {
                    const float part = float(step) / float(steps);
                    const int column = int((start.x + (end.x - start.x) * part - m_area.left) / kPatchCell);
                    const int row = int((start.y + (end.y - start.y) * part - m_area.bottom) / kPatchCell);
                    if (column >= 0 && column < grid.columns && row >= 0 && row < grid.rows)
                    {
                        grid.wanted[grid.at(column, row)] = 1;
                    }
                }
            }
        }

        // o bunku dal, at zaplata vsude saha pod okoli
        static void widen(PatchGrid& grid)
        {
            const std::vector<uint8_t> before = grid.wanted;
            for (int row = 0; row < grid.rows; ++row)
            {
                for (int column = 0; column < grid.columns; ++column)
                {
                    for (int dy = -1; dy <= 1; ++dy)
                    {
                        for (int dx = -1; dx <= 1; ++dx)
                        {
                            const int x = std::clamp(column + dx, 0, grid.columns - 1);
                            const int y = std::clamp(row + dy, 0, grid.rows - 1);
                            grid.wanted[grid.at(column, row)] |= before[grid.at(x, y)];
                        }
                    }
                }
            }
        }

        // Vysky z okraju dovnitr, po vrstvach; kazda bunka prumer znamych sousedu.
        static void spreadHeights(PatchGrid& grid)
        {
            std::vector<std::pair<size_t, float>> layer;
            do
            {
                layer.clear();
                for (int row = 0; row < grid.rows; ++row)
                {
                    for (int column = 0; column < grid.columns; ++column)
                    {
                        if (!std::isnan(grid.height[grid.at(column, row)]))
                        {
                            continue;
                        }
                        float sum = 0.0f;
                        int known = 0;
                        for (int dy = -1; dy <= 1; ++dy)
                        {
                            for (int dx = -1; dx <= 1; ++dx)
                            {
                                const int x = std::clamp(column + dx, 0, grid.columns - 1);
                                const int y = std::clamp(row + dy, 0, grid.rows - 1);
                                const float height = grid.height[grid.at(x, y)];
                                if (!std::isnan(height))
                                {
                                    sum += height;
                                    ++known;
                                }
                            }
                        }
                        if (known > 0)
                        {
                            layer.push_back({ grid.at(column, row), sum / float(known) });
                        }
                    }
                }
                for (const auto& [cell, height] : layer)
                {
                    grid.height[cell] = height;
                }
            }
            while (!layer.empty());
        }

        void addPatch(const PatchGrid& grid)
        {
            std::vector<uint32_t> corners(size_t(grid.columns + 1) * (grid.rows + 1), std::numeric_limits<uint32_t>::max());
            const auto cornerOf = [&](int column, int row)
            {
                uint32_t& index = corners[size_t(row) * (grid.columns + 1) + column];
                if (index == std::numeric_limits<uint32_t>::max())
                {
                    float lowest = std::numeric_limits<float>::max();
                    for (const int y : { std::max(row - 1, 0), std::min(row, grid.rows - 1) })
                    {
                        for (const int x : { std::max(column - 1, 0), std::min(column, grid.columns - 1) })
                        {
                            lowest = std::min(lowest, grid.height[grid.at(x, y)]);
                        }
                    }
                    index = uint32_t(m_points.size());
                    m_points.push_back(Vec4(m_area.left + std::min(float(column) * kPatchCell, m_area.width),
                                            m_area.bottom + std::min(float(row) * kPatchCell, m_area.height), lowest - kPatchBelow, 1.0f));
                }
                return index;
            };
            for (int row = 0; row < grid.rows; ++row)
            {
                for (int column = 0; column < grid.columns; ++column)
                {
                    if (!grid.wanted[grid.at(column, row)] || std::isnan(grid.height[grid.at(column, row)]))
                    {
                        continue;
                    }
                    const uint32_t a = cornerOf(column, row);
                    const uint32_t b = cornerOf(column + 1, row);
                    const uint32_t c = cornerOf(column + 1, row + 1);
                    const uint32_t d = cornerOf(column, row + 1);
                    m_triangles.insert(m_triangles.end(), { a, b, c, a, c, d });
                }
            }
        }

        std::vector<Vec4>& m_points;
        std::vector<uint32_t>& m_triangles;
        Area m_area;
        bool m_hadHoles = false;
        std::unordered_multimap<uint32_t, uint32_t> m_next;      // okraj: odkud kam
        std::unordered_map<uint32_t, bool> m_hasIncoming;
        std::vector<bool> m_covered;                             // po metrech hranice: povrch tam je
        std::vector<std::pair<float, uint32_t>> m_starts;        // okraje zacinajici na hranici kusu
    };

    namespace detail
    {

        struct Header
        {
            size_t vertices = 0;
            size_t triangles = 0;
            size_t size = 0;   // bajtu
        };

        inline Header readHeader(const std::string& bytes, const std::string& path)
        {
            constexpr std::string_view kEnd = "end_header\n";
            const size_t end = bytes.substr(0, 4096).find(kEnd);
            Header header;
            if (end != std::string::npos)
            {
                header.size = end + kEnd.size();
                std::istringstream lines(bytes.substr(0, end));
                std::string line;
                while (std::getline(lines, line))
                {
                    std::istringstream words(line);
                    std::string word;
                    std::string kind;
                    words >> word >> kind;
                    if (word == "element")
                    {
                        words >> (kind == "vertex" ? header.vertices : header.triangles);
                    }
                }
            }
            constexpr size_t kVertexBytes = 12;
            constexpr size_t kTriangleBytes = 13;
            const bool binary = bytes.find("format binary_little_endian") < header.size;
            if (!binary || bytes.size() != header.size + header.vertices * kVertexBytes + header.triangles * kTriangleBytes)
            {
                throw std::runtime_error(path + " neni sit, jakou pise dem_to_tin.py");
            }
            return header;
        }

        // Prodlouzi svisle okraje (sukne) kusu dolu: kde vedle lezi hruby teren, byva i o
        // desitky metru niz a pod kratkou sukni by bylo videt nebe.
        inline void lengthenSkirts(Geometry::MeshData& mesh)
        {
            constexpr float kLonger = 60.0f;   // m
            std::vector<bool> isBottom(mesh.positions.size(), false);
            for (size_t i = 0; i + 2 < mesh.indices.size(); i += 3)
            {
                for (size_t k = 0; k < 3; ++k)
                {
                    const uint32_t index = mesh.indices[i + k];
                    const Vec4& point = mesh.positions[index];
                    for (size_t other = 1; other < 3; ++other)
                    {
                        const Vec4& above = mesh.positions[mesh.indices[i + (k + other) % 3]];
                        isBottom[index] = isBottom[index] || (above.x == point.x && above.y == point.y && above.z > point.z);
                    }
                }
            }
            for (size_t i = 0; i < mesh.positions.size(); ++i)
            {
                mesh.positions[i].z -= isBottom[i] ? kLonger : 0.0f;
            }
        }

        // normaly vrcholu vazene plochou trojuhelniku
        inline void addNormals(Geometry::MeshData& mesh)
        {
            mesh.normals.assign(mesh.positions.size() * 3, 0.0f);
            for (size_t i = 0; i + 2 < mesh.indices.size(); i += 3)
            {
                const Vec4& corner = mesh.positions[mesh.indices[i]];
                const Vec4 normal = Vec4::cross(mesh.positions[mesh.indices[i + 1]] - corner, mesh.positions[mesh.indices[i + 2]] - corner);
                for (size_t k = 0; k < 3; ++k)
                {
                    float* const sum = &mesh.normals[size_t(mesh.indices[i + k]) * 3];
                    sum[0] += normal.x;
                    sum[1] += normal.y;
                    sum[2] += normal.z;
                }
            }
            for (size_t i = 0; i + 2 < mesh.normals.size(); i += 3)
            {
                float* const normal = &mesh.normals[i];
                const float length = std::sqrt(normal[0] * normal[0] + normal[1] * normal[1] + normal[2] * normal[2]);
                const float inverse = length > 0.0f ? 1.0f / length : 0.0f;
                normal[0] *= inverse;
                normal[1] *= inverse;
                normal[2] *= inverse;
            }
        }
    }

    // Sit se stredem kusu v nule, vyska zustava nadmorska. Selhani = std::runtime_error.
    inline Geometry::MeshData read(const std::string& path, const Area& area)
    {
        std::ifstream file(GLibpp::Core::pathFromUtf8(path), std::ios::binary | std::ios::ate);
        if (!file)
        {
            throw std::runtime_error("nelze otevrit " + path);
        }
        std::string bytes(size_t(file.tellg()), '\0');
        file.seekg(0);
        file.read(bytes.data(), std::streamsize(bytes.size()));
        const detail::Header header = detail::readHeader(bytes, path);

        Geometry::MeshData mesh;
        mesh.positions.resize(header.vertices);
        const char* source = bytes.data() + header.size;
        for (Vec4& point : mesh.positions)
        {
            float coordinates[3];
            std::memcpy(coordinates, source, sizeof(coordinates));
            source += sizeof(coordinates);
            point = Vec4(coordinates[0], coordinates[1], coordinates[2], 1.0f);
        }
        mesh.indices.resize(header.triangles * 3);
        for (size_t i = 0; i < header.triangles; ++i)
        {
            uint32_t* const corners = &mesh.indices[i * 3];
            if (*source != 3)
            {
                throw std::runtime_error(path + " nema jen trojuhelniky");
            }
            std::memcpy(corners, source + 1, 3 * sizeof(uint32_t));
            source += 1 + 3 * sizeof(uint32_t);
            if (std::max({ corners[0], corners[1], corners[2] }) >= header.vertices)
            {
                throw std::runtime_error(path + " ma index mimo vrcholy");
            }
        }
        detail::lengthenSkirts(mesh);
        HoleFiller(mesh.positions, mesh.indices, area).fill();

        constexpr float kInset = 1.0f;   // m, aby opakovana textura na hranici nebrala protejsi kraj
        mesh.uvs.resize(mesh.positions.size() * 2);
        for (size_t i = 0; i < mesh.positions.size(); ++i)
        {
            Vec4& point = mesh.positions[i];
            const float east = point.x - area.left;
            const float south = area.bottom + area.height - point.y;
            mesh.uvs[i * 2] = std::clamp(east, kInset, area.width - kInset) / area.width;
            mesh.uvs[i * 2 + 1] = std::clamp(south, kInset, area.height - kInset) / area.height;
            point = Vec4(east - area.width * 0.5f, point.z, south - area.height * 0.5f, 1.0f);
        }
        detail::addNormals(mesh);
        return mesh;
    }

}
