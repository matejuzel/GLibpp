#pragma once

// Rozrezani hrube site podle ctvercove mrizky (Funkce-113): podrobne dlazdice ji pak
// nahrazuji po kouscich. Kousky na sebe navazuji presne, rez ma na obou stranach tytez body;
// od nej dolu vede svisly okraj, ktery zakryje skvirku k dlazdici v jine vysce.

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <unordered_map>
#include <vector>

#include "MeshData.h"
#include "Vec4.h"

namespace MeshSplit
{

    namespace Geometry = GLibpp::Geometry;

    // Mrizka ve vodorovne rovine, v souradnicich meshe.
    struct Grid
    {
        float left = 0.0f;     // x leveho horniho rohu
        float top = 0.0f;      // a jeho z
        float width = 1.0f;    // rozmer policka
        float depth = 1.0f;
        int columns = 1;
        int rows = 1;
    };

    class Splitter
    {
    public:

        // Kousky po radcich mrizky; co je mimo ni, patri krajnimu policku.
        static std::vector<Geometry::MeshData> split(const Geometry::MeshData& mesh, const Grid& grid)
        {
            Splitter splitter(mesh, grid);
            for (size_t i = 0; i + 2 < mesh.indices.size(); i += 3)
            {
                splitter.add(&mesh.indices[i]);
            }
            return std::move(splitter.m_pieces);
        }

    private:

        struct Corner
        {
            Vec4 position;
            float u = 0.0f;
            float v = 0.0f;
            Vec4 normal;
            int64_t source = -1;   // vrchol puvodni site; -1 = vznikl rezem
        };

        Splitter(const Geometry::MeshData& mesh, const Grid& grid)
            : m_mesh(mesh), m_grid(grid), m_pieces(size_t(grid.columns) * grid.rows), m_known(m_pieces.size())
        {
        }

        int columnOf(float x) const
        {
            return std::clamp(int(std::floor((x - m_grid.left) / m_grid.width)), 0, m_grid.columns - 1);
        }

        int rowOf(float z) const
        {
            return std::clamp(int(std::floor((z - m_grid.top) / m_grid.depth)), 0, m_grid.rows - 1);
        }

        Corner cornerOf(uint32_t index) const
        {
            Corner corner;
            corner.position = m_mesh.positions[index];
            if (!m_mesh.uvs.empty())
            {
                corner.u = m_mesh.uvs[size_t(index) * 2];
                corner.v = m_mesh.uvs[size_t(index) * 2 + 1];
            }
            if (!m_mesh.normals.empty())
            {
                const float* const normal = &m_mesh.normals[size_t(index) * 3];
                corner.normal = Vec4(normal[0], normal[1], normal[2], 0.0f);
            }
            corner.source = index;
            return corner;
        }

        void add(const uint32_t* triangle)
        {
            const Corner corners[3] = { cornerOf(triangle[0]), cornerOf(triangle[1]), cornerOf(triangle[2]) };
            const auto [lowX, highX] = std::minmax({ corners[0].position.x, corners[1].position.x, corners[2].position.x });
            const auto [lowZ, highZ] = std::minmax({ corners[0].position.z, corners[1].position.z, corners[2].position.z });
            const int lastColumn = columnOf(highX);
            const int lastRow = rowOf(highZ);
            for (int row = rowOf(lowZ); row <= lastRow; ++row)
            {
                for (int column = columnOf(lowX); column <= lastColumn; ++column)
                {
                    std::vector<Corner> part(corners, corners + 3);
                    if (column > 0)
                    {
                        part = cut(part, 1.0f, 0.0f, m_grid.left + float(column) * m_grid.width);
                    }
                    if (column + 1 < m_grid.columns)
                    {
                        part = cut(part, -1.0f, 0.0f, -(m_grid.left + float(column + 1) * m_grid.width));
                    }
                    if (row > 0)
                    {
                        part = cut(part, 0.0f, 1.0f, m_grid.top + float(row) * m_grid.depth);
                    }
                    if (row + 1 < m_grid.rows)
                    {
                        part = cut(part, 0.0f, -1.0f, -(m_grid.top + float(row + 1) * m_grid.depth));
                    }
                    append(part, size_t(row) * m_grid.columns + column);
                }
            }
        }

        // Ponecha cast mnohouhelniku, kde alongX * x + alongZ * z >= limit.
        static std::vector<Corner> cut(const std::vector<Corner>& polygon, float alongX, float alongZ, float limit)
        {
            std::vector<Corner> kept;
            for (size_t i = 0; i < polygon.size(); ++i)
            {
                const Corner& from = polygon[i];
                const Corner& to = polygon[(i + 1) % polygon.size()];
                const float before = alongX * from.position.x + alongZ * from.position.z - limit;
                const float after = alongX * to.position.x + alongZ * to.position.z - limit;
                if (before >= 0.0f)
                {
                    kept.push_back(from);
                }
                if ((before > 0.0f && after < 0.0f) || (before < 0.0f && after > 0.0f))
                {
                    // vzdy od tehoz konce hrany, aby oba sousedi dostali stejny bod
                    const bool forward = from.source < to.source;
                    kept.push_back(forward ? between(from, to, before / (before - after)) : between(to, from, after / (after - before)));
                }
            }
            return kept;
        }

        static Corner between(const Corner& a, const Corner& b, float t)
        {
            Corner middle;
            middle.position = a.position + (b.position - a.position) * t;
            middle.position.w = 1.0f;
            middle.u = a.u + (b.u - a.u) * t;
            middle.v = a.v + (b.v - a.v) * t;
            middle.normal = a.normal + (b.normal - a.normal) * t;
            return middle;
        }

        uint32_t indexOf(const Corner& corner, size_t piece)
        {
            Geometry::MeshData& out = m_pieces[piece];
            const uint32_t fresh = uint32_t(out.positions.size());
            if (corner.source >= 0)
            {
                const auto [known, added] = m_known[piece].try_emplace(uint32_t(corner.source), fresh);
                if (!added)
                {
                    return known->second;
                }
            }
            out.positions.push_back(corner.position);
            if (!m_mesh.uvs.empty())
            {
                out.uvs.insert(out.uvs.end(), { corner.u, corner.v });
            }
            if (!m_mesh.normals.empty())
            {
                const float length = corner.normal.length();
                const Vec4 normal = length > 0.0f ? corner.normal * (1.0f / length) : corner.normal;
                out.normals.insert(out.normals.end(), { normal.x, normal.y, normal.z });
            }
            return fresh;
        }

        void append(const std::vector<Corner>& polygon, size_t piece)
        {
            if (polygon.size() < 3)
            {
                return;
            }
            const uint32_t first = indexOf(polygon[0], piece);
            uint32_t previous = indexOf(polygon[1], piece);
            for (size_t i = 2; i < polygon.size(); ++i)
            {
                const uint32_t next = indexOf(polygon[i], piece);
                m_pieces[piece].indices.insert(m_pieces[piece].indices.end(), { first, previous, next });
                previous = next;
            }
            for (size_t i = 0; i < polygon.size(); ++i)
            {
                const Corner& from = polygon[i];
                const Corner& to = polygon[(i + 1) % polygon.size()];
                if (isOnCut(from.position, to.position))
                {
                    appendSkirt(from, to, piece);
                }
            }
        }

        // Lezi hrana na vnitrni care mrizky?
        bool isOnCut(const Vec4& from, const Vec4& to) const
        {
            constexpr float kTolerance = 0.01f;   // m
            const auto lineOf = [](float value, float start, float step, int count)
            {
                const float line = std::round((value - start) / step);
                const bool inner = line >= 1.0f && line <= float(count - 1);
                return inner && std::fabs(value - (start + line * step)) < kTolerance;
            };
            const bool alongZ = std::fabs(from.x - to.x) < kTolerance && lineOf(from.x, m_grid.left, m_grid.width, m_grid.columns);
            const bool alongX = std::fabs(from.z - to.z) < kTolerance && lineOf(from.z, m_grid.top, m_grid.depth, m_grid.rows);
            return alongZ || alongX;
        }

        void appendSkirt(const Corner& from, const Corner& to, size_t piece)
        {
            constexpr float kSkirt = 60.0f;   // m
            Corner lowFrom = from;
            Corner lowTo = to;
            lowFrom.position.y -= kSkirt;
            lowTo.position.y -= kSkirt;
            lowFrom.source = -1;
            lowTo.source = -1;
            const uint32_t a = indexOf(from, piece);
            const uint32_t b = indexOf(to, piece);
            const uint32_t lowA = indexOf(lowFrom, piece);
            const uint32_t lowB = indexOf(lowTo, piece);
            m_pieces[piece].indices.insert(m_pieces[piece].indices.end(), { a, lowB, b, a, lowA, lowB });
        }

        const Geometry::MeshData& m_mesh;
        Grid m_grid;
        std::vector<Geometry::MeshData> m_pieces;
        std::vector<std::unordered_map<uint32_t, uint32_t>> m_known;   // vrchol puvodni site -> v kousku
    };

}
