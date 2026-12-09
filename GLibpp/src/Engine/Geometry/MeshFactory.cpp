
#include "Mesh.h"
#include "MeshFactory.h"
#include "MeshModifier.h"
#include "Mathematics.h"

namespace GLibpp::Geometry {

Mesh MeshFactory::CreateQuad(float size)
{
    Mesh msh;

    float s = size * 0.5f;

    // Simple quad in XY plane
    msh.vertexBuffer.emplace_back(-s, -s, 0.f, 1.f);
    msh.vertexBuffer.emplace_back(s, -s, 0.f, 1.f);
    msh.vertexBuffer.emplace_back(s, s, 0.f, 1.f);
    msh.vertexBuffer.emplace_back(-s, s, 0.f, 1.f);

    // texturovaci UV: cela textura pres quad; v = 0 nahore (obrazkova konvence,
    // +y meshe miri nahoru, proto se v obraci)
    msh.uvBuffer = {
        0.f, 1.f,
        1.f, 1.f,
        1.f, 0.f,
        0.f, 0.f,
    };

    msh.indexBuffer = {
        0, 1, 2,
        2, 3, 0
    };
    return msh;
}

Mesh MeshFactory::CreateQuadFrame(float size, float thickness)
{
    Mesh msh;

    float o = size * 0.5f;      // vnejsi polostrana
    float i = o - thickness;    // vnitrni polostrana

    // vnejsi obvod 0..3, vnitrni 4..7 (CCW od leveho dolniho rohu)
    msh.vertexBuffer.emplace_back(-o, -o, 0.f, 1.f);
    msh.vertexBuffer.emplace_back( o, -o, 0.f, 1.f);
    msh.vertexBuffer.emplace_back( o,  o, 0.f, 1.f);
    msh.vertexBuffer.emplace_back(-o,  o, 0.f, 1.f);
    msh.vertexBuffer.emplace_back(-i, -i, 0.f, 1.f);
    msh.vertexBuffer.emplace_back( i, -i, 0.f, 1.f);
    msh.vertexBuffer.emplace_back( i,  i, 0.f, 1.f);
    msh.vertexBuffer.emplace_back(-i,  i, 0.f, 1.f);

    // 4 pasy po 2 trojuhelnicich (spodni, pravy, horni, levy)
    msh.indexBuffer = {
        0, 1, 5,  5, 4, 0,
        1, 2, 6,  6, 5, 1,
        2, 3, 7,  7, 6, 2,
        3, 0, 4,  4, 7, 3,
    };
    return msh;
}

Mesh MeshFactory::CreateTriangle(float size)
{
    Mesh msh;
    msh.vertexBuffer.clear();
    msh.indexBuffer.clear();

    float h = size * sqrtf(3.f) * 0.5f; // výška rovnostranného trojúhelníku

    // Rovnostranný trojúhelník v XY rovině
    msh.vertexBuffer.emplace_back(-size * 0.5f, -h / 3.f, 0.f, 1.f);
    msh.vertexBuffer.emplace_back(size * 0.5f, -h / 3.f, 0.f, 1.f);
    msh.vertexBuffer.emplace_back(0.f, h * 2.f / 3.f, 0.f, 1.f);
    msh.indexBuffer = { 0, 1, 2 };
    return msh;
}

Mesh MeshFactory::CreateCube(float side) {
	
    Mesh msh;

    msh.vertexBuffer.clear();
    msh.indexBuffer.clear();

    msh.vertexBuffer.reserve(8);
    msh.indexBuffer.reserve(36);
    float s = side * 0.5f;

    msh.vertexBuffer.push_back({ -s, -s, -s, 1.f });
    msh.vertexBuffer.push_back({ s, -s, -s, 1.f });
    msh.vertexBuffer.push_back({ s,  s, -s, 1.f });
    msh.vertexBuffer.push_back({ -s,  s, -s, 1.f });

    msh.vertexBuffer.push_back({ -s, -s,  s, 1.f });
    msh.vertexBuffer.push_back({ s, -s,  s, 1.f });
    msh.vertexBuffer.push_back({ s,  s,  s, 1.f });
    msh.vertexBuffer.push_back({ -s,  s,  s, 1.f });

    msh.indexBuffer = {
        0,2,1,  2,0,3,
        4,5,6,  6,7,4,
        0,1,5,  5,4,0,
        3,6,2,  6,3,7,
        0,4,7,  7,3,0,
        1,2,6,  6,5,1
    };

    return msh;
}

Mesh MeshFactory::CreateSphere(float radius, uint32_t segments) 
{
    Mesh msh;
    msh.vertexBuffer.clear();
    msh.indexBuffer.clear();

    if (segments < 3) return msh;

    const uint32_t rings = segments;
    const uint32_t sectors = segments;

    msh.vertexBuffer.reserve((rings + 1) * (sectors + 1));
    msh.indexBuffer.reserve(rings * sectors * 6);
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

            msh.vertexBuffer.emplace_back(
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

            // poradi vrcholu = lic ven (viz konvence v Mesh.h)
            // prvni trojuhelnik pasu koule
            msh.indexBuffer.push_back(i0);
            msh.indexBuffer.push_back(i1);
            msh.indexBuffer.push_back(i2);

            // druhy trojuhelnik pasu koule
            msh.indexBuffer.push_back(i1);
            msh.indexBuffer.push_back(i3);
            msh.indexBuffer.push_back(i2);
        }
    }

    return msh;
}

Mesh MeshFactory::CreateCylinder(float radius, float height, uint32_t segments) 
{
    Mesh msh;

    // pod 3 segmenty je valec degenerovany (stejna ochrana jako CreateSphere)
    if (segments < 3) return msh;

    const float halfH = height * 0.5f;
    const uint32_t baseIndex = static_cast<uint32_t>(msh.vertexBuffer.size());

    // --- Top + bottom center vertices ---
    uint32_t topCenter = baseIndex + 0;
    uint32_t bottomCenter = baseIndex + 1;

    msh.vertexBuffer.emplace_back(0.0f, halfH, 0.0f, 1.0f);
    msh.vertexBuffer.emplace_back(0.0f, -halfH, 0.0f, 1.0f);

    // --- Ring vertices ---
    for (uint32_t i = 0; i < segments; i++) {
        float angle = (float)i / segments * 2.0f * 3.1415926535f;
        float x = std::cos(angle) * radius;
        float z = std::sin(angle) * radius;

        // top ring
        msh.vertexBuffer.emplace_back(x, halfH, z, 1.0f);
        // bottom ring
        msh.vertexBuffer.emplace_back(x, -halfH, z, 1.0f);
    }

    // --- Indices --- (poradi vrcholu = lic ven, viz konvence v Mesh.h)
    // Top cap
    for (uint32_t i = 0; i < segments; i++) {
        uint32_t a = topCenter;
        uint32_t b = baseIndex + 2 + ((i * 2 + 2) % (segments * 2));
        uint32_t c = baseIndex + 2 + (i * 2);
        msh.indexBuffer.push_back(a);
        msh.indexBuffer.push_back(b);
        msh.indexBuffer.push_back(c);
    }

    // Bottom cap
    for (uint32_t i = 0; i < segments; i++) {
        uint32_t a = bottomCenter;
        uint32_t b = baseIndex + 3 + (i * 2);
        uint32_t c = baseIndex + 3 + ((i * 2 + 2) % (segments * 2));
        msh.indexBuffer.push_back(a);
        msh.indexBuffer.push_back(b);
        msh.indexBuffer.push_back(c);
    }

    // Side walls
    for (uint32_t i = 0; i < segments; i++) {
        uint32_t topA = baseIndex + 2 + (i * 2);
        uint32_t botA = baseIndex + 3 + (i * 2);
        uint32_t topB = baseIndex + 2 + ((i * 2 + 2) % (segments * 2));
        uint32_t botB = baseIndex + 3 + ((i * 2 + 2) % (segments * 2));

        // quad = two triangles
        msh.indexBuffer.push_back(topA);
        msh.indexBuffer.push_back(topB);
        msh.indexBuffer.push_back(botA);

        msh.indexBuffer.push_back(topB);
        msh.indexBuffer.push_back(botB);
        msh.indexBuffer.push_back(botA);
    }

    return msh;
}


Mesh MeshFactory::CreateIcosan(float radius)
{
    Mesh msh;

    msh.vertexBuffer.clear();
    msh.indexBuffer.clear();

    const float t = (1.0f + sqrtf(5.0f)) * 0.5f;

    // 12 vertexů icosahedronu
    msh.vertexBuffer = {
        { -1.0f,  t,  0.0f, 1.0f },{ 1.0f,  t,  0.0f, 1.0f },{ -1.0f, -t,  0.0f, 1.0f },{ 1.0f, -t,  0.0f, 1.0f },
        { 0.0f, -1.0f,  t, 1.0f },{ 0.0f,  1.0f,  t, 1.0f },{ 0.0f, -1.0f, -t, 1.0f },{ 0.0f,  1.0f, -t, 1.0f },
        { t,  0.0f, -1.0f, 1.0f },{ t,  0.0f,  1.0f, 1.0f },{ -t,  0.0f, -1.0f, 1.0f },{ -t,  0.0f,  1.0f, 1.0f }
    };

    // normalizace na radius
    for (auto& v : msh.vertexBuffer) {
        float len = sqrtf(v.x * v.x + v.y * v.y + v.z * v.z);
        v.x = (v.x / len) * radius;
        v.y = (v.y / len) * radius;
        v.z = (v.z / len) * radius;
    }

    // 20 trojúhelníků
    msh.indexBuffer = {
        0,11,5,  0,5,1,  0,1,7,  0,7,10, 0,10,11,
        1,5,9,   5,11,4, 11,10,2, 10,7,6, 7,1,8,
        3,9,4,   3,4,2,  3,2,6,  3,6,8,  3,8,9,
        4,9,5,   2,4,11, 6,2,10, 8,6,7,  9,8,1
    };

    return msh;
}

Mesh MeshFactory::CreateIcosphere(float radius, uint32_t subdivisions) 
{
    Mesh msh = MeshFactory::CreateIcosan(radius);

    for (uint32_t i = 0; i < subdivisions; i++) 
    {
        MeshModifier::Subdivide(msh);
    }
    
    // 3) normalizovat vertexy na radius
    for (auto& v : msh.vertexBuffer) {
        float invLen = 1.0f / sqrtf(v.x * v.x + v.y * v.y + v.z * v.z);
        v.x = (v.x * invLen) * radius;
        v.y = (v.y * invLen) * radius;
        v.z = (v.z * invLen) * radius;
    }

    return msh;
}

Mesh MeshFactory::CreateGrid(uint32_t size, float distort) 
{
    Mesh msh;

    // mrizka potrebuje aspon 2x2 vrcholy. Pri size == 0 by "size - 1" v triangulaci
    // podteklo (unsigned) na 4 miliardy iteraci a snedlo pamet; size == 1 nema quad.
    if (size < 2) return msh;

    // Simple grid in XY plane
    msh.vertexBuffer.reserve(size_t(size) * size); // size_t: uint32 by pretekl nad 65535

    for (uint32_t y = 0; y < size; ++y) {
        for (uint32_t x = 0; x < size; ++x) {
            msh.vertexBuffer.emplace_back(
                static_cast<float>(x) + distort * (static_cast<float>(rand()) / RAND_MAX - 0.5f),
                static_cast<float>(y) + distort * (static_cast<float>(rand()) / RAND_MAX - 0.5f),
                0.f,
                1.f
            );
        }
    }

    // Triangulate grid
    for (uint32_t y = 0; y < size - 1; ++y) {
        for (uint32_t x = 0; x < size - 1; ++x) {
            uint32_t i0 = y * size + x;
            uint32_t i1 = i0 + 1;
            uint32_t i2 = i0 + size;
            uint32_t i3 = i2 + 1;

            // two triangles
            msh.indexBuffer.push_back(i0);
            msh.indexBuffer.push_back(i1);
            msh.indexBuffer.push_back(i2);

            msh.indexBuffer.push_back(i1);
            msh.indexBuffer.push_back(i3);
            msh.indexBuffer.push_back(i2);
        }
    }

    return msh;
}

Mesh MeshFactory::CreateGridWave(uint32_t size, float waveHeight, float time, float speed) 
{
    Mesh msh;

    // viz CreateGrid: size < 2 nema co triangulovat a size == 0 by podteklo
    if (size < 2) return msh;

    msh.vertexBuffer.reserve(size_t(size) * size); // size_t: uint32 by pretekl nad 65535
    msh.uvBuffer.reserve(size_t(size) * size * 2);

    // Střed mřížky
    const float cx = (size - 1) * 0.5f;
    const float cy = (size - 1) * 0.5f;

    // Frekvence vlny (můžeš si upravit)
    const float frequency = 1.0f;

    // --- Generování vertexů ---
    for (uint32_t y = 0; y < size; ++y) {
        for (uint32_t x = 0; x < size; ++x) {

            float dx = float(x) - cx;
            float dy = float(y) - cy;

            // Vzdálenost od středu
            float dist = std::sqrt(dx * dx + dy * dy);

            // Radiální vlna
            float wave = std::sin(dist * frequency - time * speed);

            msh.vertexBuffer.emplace_back(
                float(x),
                float(y),
                waveHeight * wave,
                1.f
            );

            // texturovaci UV: mrizka mapuje texturu 1:1 pres celou plochu
            msh.uvBuffer.push_back(float(x) / float(size - 1));
            msh.uvBuffer.push_back(float(y) / float(size - 1));
        }
    }

    // --- Triangulace mřížky ---
    for (uint32_t y = 0; y < size - 1; ++y) {
        for (uint32_t x = 0; x < size - 1; ++x) {
            uint32_t i0 = y * size + x;
            uint32_t i1 = i0 + 1;
            uint32_t i2 = i0 + size;
            uint32_t i3 = i2 + 1;

            msh.indexBuffer.push_back(i0);
            msh.indexBuffer.push_back(i1);
            msh.indexBuffer.push_back(i2);

            msh.indexBuffer.push_back(i1);
            msh.indexBuffer.push_back(i3);
            msh.indexBuffer.push_back(i2);
        }
    }
    return msh;
}

namespace {

    // ---- hodnotovy sum pro staticky teren ----
    // Zamerne bez <random> a bez tabulek: deterministicky z (x, y, seed), takze
    // stejny svet pri kazdem startu a zadny stav k udrzovani. Stejny princip
    // jako LCG u rozeseti scenerie, jen hashovany po souradnicich.

    inline float terrainHash(int32_t x, int32_t y, uint32_t seed) noexcept
    {
        uint32_t h = seed + uint32_t(x) * 0x9E3779B1u + uint32_t(y) * 0x85EBCA77u;
        h ^= h >> 15; h *= 0x2545F491u;
        h ^= h >> 13; h *= 0x9E3779B1u;
        h ^= h >> 16;
        return float(h >> 8) * (1.0f / 16777216.0f); // [0, 1)
    }

    inline float smoothstep01(float t) noexcept { return t * t * (3.0f - 2.0f * t); }

    // bilinearni interpolace mrizky nahodnych hodnot, smoothstep vahami
    // (hermitovska hrana - linearni vahy by delaly viditelne kosociverce)
    inline float valueNoise(float x, float y, uint32_t seed) noexcept
    {
        const float fx = std::floor(x);
        const float fy = std::floor(y);
        const int32_t ix = int32_t(fx);
        const int32_t iy = int32_t(fy);
        const float tx = smoothstep01(x - fx);
        const float ty = smoothstep01(y - fy);

        const float n00 = terrainHash(ix, iy, seed);
        const float n10 = terrainHash(ix + 1, iy, seed);
        const float n01 = terrainHash(ix, iy + 1, seed);
        const float n11 = terrainHash(ix + 1, iy + 1, seed);

        const float a = n00 + (n10 - n00) * tx;
        const float b = n01 + (n11 - n01) * tx;
        return a + (b - a) * ty;
    }

    // frakralni sum: oktavy s dvojnasobnou frekvenci a polovicni amplitudou;
    // normalizace souctem amplitud drzi vysledek v [0, 1)
    inline float fractalNoise(float x, float y, uint32_t seed, int octaves) noexcept
    {
        float sum = 0.0f, amp = 1.0f, norm = 0.0f, freq = 1.0f;
        for (int o = 0; o < octaves; ++o) {
            sum += valueNoise(x * freq, y * freq, seed + uint32_t(o) * 101u) * amp;
            norm += amp;
            amp *= 0.5f;
            freq *= 2.0f;
        }
        return sum / norm;
    }

}

Mesh MeshFactory::CreateGridHeightmap(uint32_t size, float spacing, float amplitude, uint32_t seed,
                                      float flatCorridorHalf, float corridorFade, float uvRepeat)
{
    Mesh msh;

    // viz CreateGrid: size < 2 nema co triangulovat a size == 0 by podteklo
    if (size < 2) return msh;

    msh.vertexBuffer.reserve(size_t(size) * size); // size_t: uint32 by pretekl nad 65535
    msh.uvBuffer.reserve(size_t(size) * size * 2);

    // vse ostatni pocitame ve SVETOVYCH jednotkach, aby tvar terenu nezavisel
    // na rozliseni mrizky (zjemneni mrizky ma pridat detail, ne zmenit kopce)
    const float extent = float(size - 1) * spacing;
    const float cxWorld = extent * 0.5f;

    // meritko sumu vztazene k rozloze - pocet kopcu pres teren zustava stejny
    const float noiseScale = 8.0f / extent;
    const float invUvRepeat = (uvRepeat > 0.0f) ? (1.0f / uvRepeat) : 1.0f;

    // --- Generovani vrcholu ---
    for (uint32_t y = 0; y < size; ++y) {
        for (uint32_t x = 0; x < size; ++x) {

            const float wx = float(x) * spacing;
            const float wy = float(y) * spacing;

            // sum je v [0, 1) -> prevod na [-amplitude, amplitude]
            float h = fractalNoise(wx * noiseScale, wy * noiseScale, seed, 5);
            h = (h * 2.0f - 1.0f) * amplitude;

            // rovny koridor vozovky: uvnitr pasu nulova vyska, za nim smoothstep
            // nabeh pres corridorFade do plne vysky
            if (flatCorridorHalf > 0.0f) {
                const float fade = (corridorFade > 0.0f) ? corridorFade : flatCorridorHalf;
                const float d = std::fabs(wx - cxWorld);
                const float t = (d - flatCorridorHalf) / fade;
                h *= (t <= 0.0f) ? 0.0f : ((t >= 1.0f) ? 1.0f : smoothstep01(t));
            }

            msh.vertexBuffer.emplace_back(wx, wy, h, 1.f);

            // UV zamerne prerusta pres 1 - samplery wrapuji (repeat), takze se
            // textura po terenu opakuje misto roztazeni pres celou plochu
            msh.uvBuffer.push_back(wx * invUvRepeat);
            msh.uvBuffer.push_back(wy * invUvRepeat);
        }
    }

    // --- Triangulace mrizky (shodna s CreateGridWave) ---
    for (uint32_t y = 0; y < size - 1; ++y) {
        for (uint32_t x = 0; x < size - 1; ++x) {
            uint32_t i0 = y * size + x;
            uint32_t i1 = i0 + 1;
            uint32_t i2 = i0 + size;
            uint32_t i3 = i2 + 1;

            msh.indexBuffer.push_back(i0);
            msh.indexBuffer.push_back(i1);
            msh.indexBuffer.push_back(i2);

            msh.indexBuffer.push_back(i1);
            msh.indexBuffer.push_back(i3);
            msh.indexBuffer.push_back(i2);
        }
    }
    return msh;
}

void MeshFactory::UpdateGridWave(Mesh& msh, uint32_t size, float waveHeight, float time, float speed)
{
    if (msh.vertexBuffer.size() != size_t(size) * size) return;

    const float cx = (size - 1) * 0.5f;
    const float cy = (size - 1) * 0.5f;
    const float frequency = 1.0f;

    size_t i = 0;
    for (uint32_t y = 0; y < size; ++y) {
        for (uint32_t x = 0; x < size; ++x, ++i) {

            float dx = float(x) - cx;
            float dy = float(y) - cy;
            float dist = std::sqrt(dx * dx + dy * dy);

            msh.vertexBuffer[i].z = waveHeight * std::sin(dist * frequency - time * speed);
        }
    }
}

}


