
#include "MeshData.h"
#include "MeshFactory.h"
#include "MeshModifier.h"
#include "Mathematics.h"
#include "ValueNoise.h"

namespace GLibpp::Geometry
{

MeshData MeshFactory::CreateQuad(float size)
{
    MeshData msh;

    float s = size * 0.5f;

    // Simple quad in XY plane
    msh.positions.emplace_back(-s, -s, 0.f, 1.f);
    msh.positions.emplace_back(s, -s, 0.f, 1.f);
    msh.positions.emplace_back(s, s, 0.f, 1.f);
    msh.positions.emplace_back(-s, s, 0.f, 1.f);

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

    float o = size * 0.5f;      // vnejsi polostrana
    float i = o - thickness;    // vnitrni polostrana

    // vnejsi obvod 0..3, vnitrni 4..7 (CCW od leveho dolniho rohu)
    msh.positions.emplace_back(-o, -o, 0.f, 1.f);
    msh.positions.emplace_back( o, -o, 0.f, 1.f);
    msh.positions.emplace_back( o,  o, 0.f, 1.f);
    msh.positions.emplace_back(-o,  o, 0.f, 1.f);
    msh.positions.emplace_back(-i, -i, 0.f, 1.f);
    msh.positions.emplace_back( i, -i, 0.f, 1.f);
    msh.positions.emplace_back( i,  i, 0.f, 1.f);
    msh.positions.emplace_back(-i,  i, 0.f, 1.f);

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

    float h = size * sqrtf(3.f) * 0.5f; // výška rovnostranného trojúhelníku

    // Rovnostranný trojúhelník v XY rovině
    msh.positions.emplace_back(-size * 0.5f, -h / 3.f, 0.f, 1.f);
    msh.positions.emplace_back(size * 0.5f, -h / 3.f, 0.f, 1.f);
    msh.positions.emplace_back(0.f, h * 2.f / 3.f, 0.f, 1.f);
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
    float s = side * 0.5f;

    msh.positions.push_back({ -s, -s, -s, 1.f });
    msh.positions.push_back({ s, -s, -s, 1.f });
    msh.positions.push_back({ s,  s, -s, 1.f });
    msh.positions.push_back({ -s,  s, -s, 1.f });

    msh.positions.push_back({ -s, -s,  s, 1.f });
    msh.positions.push_back({ s, -s,  s, 1.f });
    msh.positions.push_back({ s,  s,  s, 1.f });
    msh.positions.push_back({ -s,  s,  s, 1.f });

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
    const float R = 1.0f / float(rings);
    const float S = 1.0f / float(sectors);

    for (uint32_t r = 0; r <= rings; r++)
    {
        float v = r * R;
        float phi = v * static_cast<float>(GLibpp::Math::pi);

        float sinPhi = sinf(phi);
        float cosPhi = cosf(phi);

        for (uint32_t s = 0; s <= sectors; s++)
        {
            float u = s * S;
            float theta = u * 2.0f * static_cast<float>(GLibpp::Math::pi); // 0..2PI

            float sinTheta = sinf(theta);
            float cosTheta = cosf(theta);

            float x = cosTheta * sinPhi;
            float y = cosPhi;
            float z = sinTheta * sinPhi;

            msh.positions.emplace_back(
                x * radius,
                y * radius,
                z * radius,
                1.0f
            );
        }
    }

    // --- indexy ---
    for (uint32_t r = 0; r < rings; r++)
    {
        for (uint32_t s = 0; s < sectors; s++)
        {
            uint32_t i0 = r * (sectors + 1) + s;
            uint32_t i1 = i0 + 1;
            uint32_t i2 = i0 + (sectors + 1);
            uint32_t i3 = i2 + 1;

            // poradi vrcholu = lic ven (viz konvence v MeshData.h)
            // prvni trojuhelnik pasu koule
            msh.indices.push_back(i0);
            msh.indices.push_back(i1);
            msh.indices.push_back(i2);

            // druhy trojuhelnik pasu koule
            msh.indices.push_back(i1);
            msh.indices.push_back(i3);
            msh.indices.push_back(i2);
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

    const float halfH = height * 0.5f;
    const uint32_t baseIndex = static_cast<uint32_t>(msh.positions.size());

    // --- Top + bottom center vertices ---
    uint32_t topCenter = baseIndex + 0;
    uint32_t bottomCenter = baseIndex + 1;

    msh.positions.emplace_back(0.0f, halfH, 0.0f, 1.0f);
    msh.positions.emplace_back(0.0f, -halfH, 0.0f, 1.0f);

    // --- Ring vertices ---
    for (uint32_t i = 0; i < segments; i++)
    {
        float angle = (float)i / segments * 2.0f * static_cast<float>(GLibpp::Math::pi);
        float x = std::cos(angle) * radius;
        float z = std::sin(angle) * radius;

        // top ring
        msh.positions.emplace_back(x, halfH, z, 1.0f);
        // bottom ring
        msh.positions.emplace_back(x, -halfH, z, 1.0f);
    }

    // --- Indices --- (poradi vrcholu = lic ven, viz konvence v MeshData.h)
    // Top cap
    for (uint32_t i = 0; i < segments; i++)
    {
        uint32_t a = topCenter;
        uint32_t b = baseIndex + 2 + ((i * 2 + 2) % (segments * 2));
        uint32_t c = baseIndex + 2 + (i * 2);
        msh.indices.push_back(a);
        msh.indices.push_back(b);
        msh.indices.push_back(c);
    }

    // Bottom cap
    for (uint32_t i = 0; i < segments; i++)
    {
        uint32_t a = bottomCenter;
        uint32_t b = baseIndex + 3 + (i * 2);
        uint32_t c = baseIndex + 3 + ((i * 2 + 2) % (segments * 2));
        msh.indices.push_back(a);
        msh.indices.push_back(b);
        msh.indices.push_back(c);
    }

    // Side walls
    for (uint32_t i = 0; i < segments; i++)
    {
        uint32_t topA = baseIndex + 2 + (i * 2);
        uint32_t botA = baseIndex + 3 + (i * 2);
        uint32_t topB = baseIndex + 2 + ((i * 2 + 2) % (segments * 2));
        uint32_t botB = baseIndex + 3 + ((i * 2 + 2) % (segments * 2));

        // quad = two triangles
        msh.indices.push_back(topA);
        msh.indices.push_back(topB);
        msh.indices.push_back(botA);

        msh.indices.push_back(topB);
        msh.indices.push_back(botB);
        msh.indices.push_back(botA);
    }

    return msh;
}


MeshData MeshFactory::CreateIcosan(float radius)
{
    MeshData msh;

    msh.positions.clear();
    msh.indices.clear();

    const float t = (1.0f + sqrtf(5.0f)) * 0.5f;

    // 12 vertexů icosahedronu
    msh.positions = {
        { -1.0f,  t,  0.0f, 1.0f },{ 1.0f,  t,  0.0f, 1.0f },{ -1.0f, -t,  0.0f, 1.0f },{ 1.0f, -t,  0.0f, 1.0f },
        { 0.0f, -1.0f,  t, 1.0f },{ 0.0f,  1.0f,  t, 1.0f },{ 0.0f, -1.0f, -t, 1.0f },{ 0.0f,  1.0f, -t, 1.0f },
        { t,  0.0f, -1.0f, 1.0f },{ t,  0.0f,  1.0f, 1.0f },{ -t,  0.0f, -1.0f, 1.0f },{ -t,  0.0f,  1.0f, 1.0f }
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
        float sum = 0.0f, amp = 1.0f, norm = 0.0f, freq = 1.0f;
        for (int o = 0; o < octaves; ++o)
        {
            sum += GLibpp::Math::valueNoise(x * freq, y * freq, seed + uint32_t(o) * 101u) * amp;
            norm += amp;
            amp *= 0.5f;
            freq *= 2.0f;
        }
        return sum / norm;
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

            const float wx = float(x) * spacing;
            const float wy = float(y) * spacing;

            // sum je v [0, 1) -> prevod na [-amplitude, amplitude]
            float h = fractalNoise(wx * noiseScale, wy * noiseScale, seed, 5);
            h = (h * 2.0f - 1.0f) * amplitude;

            // tvarovani klientem (napr. rovny pruh vozovky dema)
            if (heightScale)
            {
                h *= heightScale(wx, wy);
            }

            msh.positions.emplace_back(wx, wy, h, 1.f);

            // UV zamerne prerusta pres 1 - samplery wrapuji (repeat), takze se
            // textura po terenu opakuje misto roztazeni pres celou plochu
            msh.uvs.push_back(wx * invUvRepeat);
            msh.uvs.push_back(wy * invUvRepeat);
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

            msh.indices.push_back(i0);
            msh.indices.push_back(i1);
            msh.indices.push_back(i2);

            msh.indices.push_back(i1);
            msh.indices.push_back(i3);
            msh.indices.push_back(i2);
        }
    }
    return msh;
}

}
