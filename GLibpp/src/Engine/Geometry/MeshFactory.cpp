
#include "MeshData.h"
#include "MeshFactory.h"
#include "MeshModifier.h"
#include "Mathematics.h"
#include "ValueNoise.h"

namespace GLibpp::Geometry
{

namespace
{

    constexpr float kPi = static_cast<float>(GLibpp::Math::pi);

    void addTriangle(MeshData& msh, uint32_t a, uint32_t b, uint32_t c)
    {
        msh.indices.push_back(a);
        msh.indices.push_back(b);
        msh.indices.push_back(c);
    }

}

MeshData MeshFactory::CreateQuad(float size)
{
    MeshData msh;

    const float half = size * 0.5f;

    // Simple quad in XY plane
    msh.positions.emplace_back(-half, -half, 0.f, 1.f);
    msh.positions.emplace_back(half, -half, 0.f, 1.f);
    msh.positions.emplace_back(half, half, 0.f, 1.f);
    msh.positions.emplace_back(-half, half, 0.f, 1.f);

    // texturovaci UV: cela textura pres quad; v = 0 nahore (obrazkova konvence,
    // +y meshe miri nahoru, proto se v obraci)
    msh.uvs = {
        0.f, 1.f,
        1.f, 1.f,
        1.f, 0.f,
        0.f, 0.f,
    };

    msh.indices = {
        0, 1, 2,
        2, 3, 0
    };
    return msh;
}

MeshData MeshFactory::CreateQuadFrame(float size, float thickness)
{
    MeshData msh;

    const float outer = size * 0.5f;           // vnejsi polostrana
    const float inner = outer - thickness;     // vnitrni polostrana

    // vnejsi obvod 0..3, vnitrni 4..7 (CCW od leveho dolniho rohu)
    msh.positions.emplace_back(-outer, -outer, 0.f, 1.f);
    msh.positions.emplace_back(outer, -outer, 0.f, 1.f);
    msh.positions.emplace_back(outer, outer, 0.f, 1.f);
    msh.positions.emplace_back(-outer, outer, 0.f, 1.f);
    msh.positions.emplace_back(-inner, -inner, 0.f, 1.f);
    msh.positions.emplace_back(inner, -inner, 0.f, 1.f);
    msh.positions.emplace_back(inner, inner, 0.f, 1.f);
    msh.positions.emplace_back(-inner, inner, 0.f, 1.f);

    // 4 pasy po 2 trojuhelnicich (spodni, pravy, horni, levy)
    msh.indices = {
        0, 1, 5,  5, 4, 0,
        1, 2, 6,  6, 5, 1,
        2, 3, 7,  7, 6, 2,
        3, 0, 4,  4, 7, 3,
    };
    return msh;
}

MeshData MeshFactory::CreateTriangle(float size)
{
    MeshData msh;
    msh.positions.clear();
    msh.indices.clear();

    const float height = size * sqrtf(3.f) * 0.5f; // výška rovnostranného trojúhelníku

    // Rovnostranný trojúhelník v XY rovině
    msh.positions.emplace_back(-size * 0.5f, -height / 3.f, 0.f, 1.f);
    msh.positions.emplace_back(size * 0.5f, -height / 3.f, 0.f, 1.f);
    msh.positions.emplace_back(0.f, height * 2.f / 3.f, 0.f, 1.f);
    msh.indices = { 0, 1, 2 };
    return msh;
}

MeshData MeshFactory::CreateCube(float side)
{

    MeshData msh;

    msh.positions.clear();
    msh.indices.clear();

    msh.positions.reserve(8);
    msh.indices.reserve(36);
    const float half = side * 0.5f;

    msh.positions.push_back({ -half, -half, -half, 1.f });
    msh.positions.push_back({ half, -half, -half, 1.f });
    msh.positions.push_back({ half, half, -half, 1.f });
    msh.positions.push_back({ -half, half, -half, 1.f });

    msh.positions.push_back({ -half, -half, half, 1.f });
    msh.positions.push_back({ half, -half, half, 1.f });
    msh.positions.push_back({ half, half, half, 1.f });
    msh.positions.push_back({ -half, half, half, 1.f });

    msh.indices = {
        0,2,1,  2,0,3,
        4,5,6,  6,7,4,
        0,1,5,  5,4,0,
        3,6,2,  6,3,7,
        0,4,7,  7,3,0,
        1,2,6,  6,5,1
    };

    return msh;
}

MeshData MeshFactory::CreateSphere(float radius, uint32_t segments)
{
    MeshData msh;
    msh.positions.clear();
    msh.indices.clear();

    if (segments < 3)
    {
        return msh;
    }

    const uint32_t rings = segments;
    const uint32_t sectors = segments;

    msh.positions.reserve((rings + 1) * (sectors + 1));
    msh.indices.reserve(rings * sectors * 6);
    const float ringStep = 1.0f / float(rings);
    const float sectorStep = 1.0f / float(sectors);

    for (uint32_t ring = 0; ring <= rings; ring++)
    {
        const float phi = ring * ringStep * kPi;   // 0 = horni pol, pi = dolni
        const float sinPhi = sinf(phi);
        const float cosPhi = cosf(phi);

        for (uint32_t sector = 0; sector <= sectors; sector++)
        {
            const float theta = sector * sectorStep * 2.0f * kPi;   // 0..2PI
            const float x = cosf(theta) * sinPhi;
            const float y = cosPhi;
            const float z = sinf(theta) * sinPhi;

            msh.positions.emplace_back(x * radius, y * radius, z * radius, 1.0f);
        }
    }

    // --- indexy ---
    for (uint32_t ring = 0; ring < rings; ring++)
    {
        for (uint32_t sector = 0; sector < sectors; sector++)
        {
            const uint32_t i0 = ring * (sectors + 1) + sector;
            const uint32_t i1 = i0 + 1;
            const uint32_t i2 = i0 + (sectors + 1);
            const uint32_t i3 = i2 + 1;

            // poradi vrcholu = lic ven (viz konvence v MeshData.h)
            addTriangle(msh, i0, i1, i2);   // prvni trojuhelnik pasu koule
            addTriangle(msh, i1, i3, i2);   // druhy trojuhelnik pasu koule
        }
    }

    return msh;
}

MeshData MeshFactory::CreateCylinder(float radius, float height, uint32_t segments)
{
    MeshData msh;

    // pod 3 segmenty je valec degenerovany (stejna ochrana jako CreateSphere)
    if (segments < 3)
    {
        return msh;
    }

    const float halfHeight = height * 0.5f;

    // stredy podstav
    const uint32_t topCenter = 0;
    const uint32_t bottomCenter = 1;
    msh.positions.emplace_back(0.0f, halfHeight, 0.0f, 1.0f);
    msh.positions.emplace_back(0.0f, -halfHeight, 0.0f, 1.0f);

    // obvod: na kazdy segment horni a dolni vrchol
    for (uint32_t i = 0; i < segments; i++)
    {
        const float angle = float(i) / segments * 2.0f * kPi;
        const float x = std::cos(angle) * radius;
        const float z = std::sin(angle) * radius;
        msh.positions.emplace_back(x, halfHeight, z, 1.0f);
        msh.positions.emplace_back(x, -halfHeight, z, 1.0f);
    }

    // za poslednim segmentem nasleduje zase prvni
    const auto topVertex = [segments](uint32_t segment)
    {
        return 2 + (segment % segments) * 2;
    };
    const auto bottomVertex = [segments](uint32_t segment)
    {
        return 3 + (segment % segments) * 2;
    };

    // poradi vrcholu = lic ven, viz konvence v MeshData.h
    for (uint32_t i = 0; i < segments; i++)
    {
        addTriangle(msh, topCenter, topVertex(i + 1), topVertex(i));
    }
    for (uint32_t i = 0; i < segments; i++)
    {
        addTriangle(msh, bottomCenter, bottomVertex(i), bottomVertex(i + 1));
    }
    for (uint32_t i = 0; i < segments; i++)   // plast
    {
        addTriangle(msh, topVertex(i), topVertex(i + 1), bottomVertex(i));
        addTriangle(msh, topVertex(i + 1), bottomVertex(i + 1), bottomVertex(i));
    }

    return msh;
}

MeshData MeshFactory::CreateIcosan(float radius)
{
    MeshData msh;

    msh.positions.clear();
    msh.indices.clear();

    const float golden = (1.0f + sqrtf(5.0f)) * 0.5f;   // zlaty rez

    // 12 vertexů icosahedronu
    msh.positions = {
        { -1.0f, golden, 0.0f, 1.0f },
        { 1.0f, golden, 0.0f, 1.0f },
        { -1.0f, -golden, 0.0f, 1.0f },
        { 1.0f, -golden, 0.0f, 1.0f },
        { 0.0f, -1.0f, golden, 1.0f },
        { 0.0f, 1.0f, golden, 1.0f },
        { 0.0f, -1.0f, -golden, 1.0f },
        { 0.0f, 1.0f, -golden, 1.0f },
        { golden, 0.0f, -1.0f, 1.0f },
        { golden, 0.0f, 1.0f, 1.0f },
        { -golden, 0.0f, -1.0f, 1.0f },
        { -golden, 0.0f, 1.0f, 1.0f },
    };

    // normalizace na radius
    for (auto& v : msh.positions)
    {
        float len = sqrtf(v.x * v.x + v.y * v.y + v.z * v.z);
        v.x = (v.x / len) * radius;
        v.y = (v.y / len) * radius;
        v.z = (v.z / len) * radius;
    }

    // 20 trojúhelníků
    msh.indices = {
        0,11,5,  0,5,1,  0,1,7,  0,7,10, 0,10,11,
        1,5,9,   5,11,4, 11,10,2, 10,7,6, 7,1,8,
        3,9,4,   3,4,2,  3,2,6,  3,6,8,  3,8,9,
        4,9,5,   2,4,11, 6,2,10, 8,6,7,  9,8,1
    };

    return msh;
}

MeshData MeshFactory::CreateIcosphere(float radius, uint32_t subdivisions)
{
    MeshData msh = MeshFactory::CreateIcosan(radius);

    for (uint32_t i = 0; i < subdivisions; i++)
    {
        MeshModifier::Subdivide(msh);
    }

    // 3) normalizovat vertexy na radius
    for (auto& v : msh.positions)
    {
        float invLen = 1.0f / sqrtf(v.x * v.x + v.y * v.y + v.z * v.z);
        v.x = (v.x * invLen) * radius;
        v.y = (v.y * invLen) * radius;
        v.z = (v.z * invLen) * radius;
    }

    return msh;
}

namespace
{

    // frakralni sum: oktavy s dvojnasobnou frekvenci a polovicni amplitudou;
    // normalizace souctem amplitud drzi vysledek v [0, 1)
    inline float fractalNoise(float x, float y, uint32_t seed, int octaves) noexcept
    {
        float sum = 0.0f;
        float amplitudeSum = 0.0f;
        float amplitude = 1.0f;
        float frequency = 1.0f;
        for (int octave = 0; octave < octaves; ++octave)
        {
            const uint32_t octaveSeed = seed + uint32_t(octave) * 101u;
            sum += GLibpp::Math::valueNoise(x * frequency, y * frequency, octaveSeed) * amplitude;
            amplitudeSum += amplitude;
            amplitude *= 0.5f;
            frequency *= 2.0f;
        }
        return sum / amplitudeSum;
    }

}

MeshData MeshFactory::CreateGridHeightmap(uint32_t size, float spacing, float amplitude, uint32_t seed,
                                      float uvRepeat, const std::function<float(float x, float y)>& heightScale)
{
    MeshData msh;

    // mrizka potrebuje aspon 2x2 vrcholy. Pri size == 0 by "size - 1" v triangulaci
    // podteklo (unsigned) na 4 miliardy iteraci a snedlo pamet; size == 1 nema quad.
    if (size < 2)
    {
        return msh;
    }

    msh.positions.reserve(size_t(size) * size); // size_t: uint32 by pretekl nad 65535
    msh.uvs.reserve(size_t(size) * size * 2);

    // vse ostatni pocitame ve SVETOVYCH jednotkach, aby tvar terenu nezavisel
    // na rozliseni mrizky (zjemneni mrizky ma pridat detail, ne zmenit kopce)
    const float extent = float(size - 1) * spacing;

    // meritko sumu vztazene k rozloze - pocet kopcu pres teren zustava stejny
    const float noiseScale = 8.0f / extent;
    const float invUvRepeat = (uvRepeat > 0.0f) ? (1.0f / uvRepeat) : 1.0f;

    // --- Generovani vrcholu ---
    for (uint32_t y = 0; y < size; ++y)
    {
        for (uint32_t x = 0; x < size; ++x)
        {

            const float worldX = float(x) * spacing;
            const float worldY = float(y) * spacing;

            // sum je v [0, 1) -> prevod na [-amplitude, amplitude]
            constexpr int kOctaves = 5;
            const float noise = fractalNoise(worldX * noiseScale, worldY * noiseScale, seed, kOctaves);
            float height = (noise * 2.0f - 1.0f) * amplitude;

            // tvarovani klientem (napr. rovny pruh vozovky dema)
            if (heightScale)
            {
                height *= heightScale(worldX, worldY);
            }

            msh.positions.emplace_back(worldX, worldY, height, 1.f);

            // UV zamerne prerusta pres 1 - samplery wrapuji (repeat), takze se
            // textura po terenu opakuje misto roztazeni pres celou plochu
            msh.uvs.push_back(worldX * invUvRepeat);
            msh.uvs.push_back(worldY * invUvRepeat);
        }
    }

    // --- Triangulace mrizky ---
    for (uint32_t y = 0; y < size - 1; ++y)
    {
        for (uint32_t x = 0; x < size - 1; ++x)
        {
            uint32_t i0 = y * size + x;
            uint32_t i1 = i0 + 1;
            uint32_t i2 = i0 + size;
            uint32_t i3 = i2 + 1;

            addTriangle(msh, i0, i1, i2);
            addTriangle(msh, i1, i3, i2);
        }
    }
    return msh;
}

}
