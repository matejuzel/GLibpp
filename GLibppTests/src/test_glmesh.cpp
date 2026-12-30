// GlmeshLoader: binarni format siti .glmesh podle kontraktu v GlmeshLoader.h
// (backlog Streaming-6).

#include <cmath>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <limits>
#include <stdexcept>
#include <string>
#include <vector>

#include "Utf8Path.h"
#include "GlmeshLoader.h"
#include "ModelImporter.h"

#include "TestRunner.h"
#include "ReferenceImage.h"   // detail::repoRoot - pracovni soubory jdou do work/

using GLibpp::Assets::GlmeshLoader;
using GLibpp::Geometry::MeshData;
using GLibppTests::check;

namespace
{

    // sestavi soubor .glmesh po polozkach - test pise format podle kontraktu,
    // ne kodem loaderu
    struct Builder
    {
        std::vector<uint8_t> bytes;

        void raw(const void* p, size_t n)
        {
            const uint8_t* b = static_cast<const uint8_t*>(p);
            bytes.insert(bytes.end(), b, b + n);
        }

        void u32(uint32_t v)
        {
            raw(&v, 4);
        }

        void f32(float v)
        {
            raw(&v, 4);
        }

        void header(uint32_t version, uint32_t flags, uint32_t vertices, uint32_t indices)
        {
            const char magic[8] = { 'G', 'L', 'M', 'E', 'S', 'H', '\0', '\0' };
            raw(magic, 8);
            u32(version);
            u32(flags);
            u32(vertices);
            u32(indices);
        }
    };

    // ctverec ze dvou trojuhelniku, volitelne s UV
    Builder quad(bool withUv)
    {
        Builder b;
        b.header(1, withUv ? 1u : 0u, 4, 6);
        const float pos[4][3] = { {0, 0, 0}, {2, 0, 0}, {2, 3, 0}, {0, 3, -1.5f} };
        for (const auto& p : pos)
        {
            b.f32(p[0]);
            b.f32(p[1]);
            b.f32(p[2]);
        }
        if (withUv)
        {
            const float uv[4][2] = { {0, 1}, {1, 1}, {1, 0}, {0.25f, 0.125f} };
            for (const auto& t : uv)
            {
                b.f32(t[0]);
                b.f32(t[1]);
            }
        }
        for (uint32_t i : { 0u, 1u, 2u, 0u, 2u, 3u })
        {
            b.u32(i);
        }
        return b;
    }

    bool throws(const std::vector<uint8_t>& bytes)
    {
        try
        {
            (void)GlmeshLoader::LoadFromBytes(bytes.data(), bytes.size());
        }
        catch (const std::exception&)
        {
            return true;
        }
        return false;
    }

    // vyhodi a v hlasce je dany text (overuje, ze odmitnuti ma spravny duvod)
    bool throwsWith(const std::vector<uint8_t>& bytes, const char* reason)
    {
        try
        {
            (void)GlmeshLoader::LoadFromBytes(bytes.data(), bytes.size());
        }
        catch (const std::exception& e)
        {
            return std::string(e.what()).find(reason) != std::string::npos;
        }
        return false;
    }

    void testValid()
    {
        const Builder b = quad(true);
        const MeshData m = GlmeshLoader::LoadFromBytes(b.bytes.data(), b.bytes.size());
        const auto& v = m.positions;
        const auto& ix = m.indices;
        const auto& uv = m.uvs;
        check(v.size() == 4 && ix.size() == 6 && uv.size() == 8, "glmesh: 4 vrcholy, 6 indexu, 8 hodnot UV");
        check(v[2].x == 2.0f && v[2].y == 3.0f && v[2].z == 0.0f && v[3].z == -1.5f && v[3].w == 1.0f,
            "glmesh: pozice presne ze souboru, w = 1");
        check(ix[0] == 0 && ix[1] == 1 && ix[2] == 2 && ix[3] == 0 && ix[4] == 2 && ix[5] == 3,
            "glmesh: indexy v poradi ze souboru");
        check(uv[0] == 0.0f && uv[1] == 1.0f && uv[6] == 0.25f && uv[7] == 0.125f,
            "glmesh: UV beze zmeny (konvence Meshe, v se neotaci)");

        const Builder n = quad(false);
        const MeshData m2 = GlmeshLoader::LoadFromBytes(n.bytes.data(), n.bytes.size());
        check(m2.positions.size() == 4 && m2.uvs.empty(), "glmesh: bez priznaku UV je MeshData bez UV");
    }

    // proudy za polohami jdou v poradi UV, barvy, normaly
    void testNormals()
    {
        Builder b;
        b.header(1, 7, 3, 3);
        for (int i = 0; i < 9 + 6; ++i)
        {
            b.f32(float(i));
        }
        for (uint32_t c : { 11u, 12u, 13u })
        {
            b.u32(c);
        }
        const size_t at = b.bytes.size();
        for (int i = 0; i < 9; ++i)
        {
            b.f32(0.1f * float(i));
        }
        for (uint32_t i : { 0u, 1u, 2u })
        {
            b.u32(i);
        }
        const MeshData m = GlmeshLoader::LoadFromBytes(b.bytes.data(), b.bytes.size());
        check(m.normals.size() == 9 && m.normals[0] == 0.0f && m.normals[8] == 0.1f * 8.0f && m.colors.size() == 3 && m.colors[2] == 13u && m.uvs[5] == 14.0f
            && m.indices[2] == 2 && m.isValid(), "glmesh: normaly za barvami, beze zmeny");
        const float nan = std::numeric_limits<float>::quiet_NaN();
        std::memcpy(b.bytes.data() + at + 8, &nan, 4);
        check(throwsWith(b.bytes, "normala"), "glmesh: normala NaN je chyba");
        Builder unknown = quad(true);
        const uint32_t flags = 65;
        std::memcpy(unknown.bytes.data() + 12, &flags, 4);
        check(throwsWith(unknown.bytes, "priznaky"), "glmesh: neznamy priznak se odmitne");
    }

    // vlastni hodnoty lezi mezi normalami a indexy, jejich pocet rikaji bity 3 az 5
    void testCustom()
    {
        const auto file = [](uint32_t count, float last)
        {
            Builder b;
            b.header(1, count << 3, 3, 3);
            for (int i = 0; i < 9; ++i)
            {
                b.f32(float(i));
            }
            for (uint32_t i = 0; i < 3 * count; ++i)
            {
                b.f32(i + 1 == 3 * count ? last : float(20 + i));
            }
            for (uint32_t i = 0; i < 3; ++i)
            {
                b.u32(i);
            }
            return b.bytes;
        };
        bool all = true;
        for (uint32_t count = 1; count <= 4; ++count)
        {
            const auto bytes = file(count, 7.5f);
            const MeshData m = GlmeshLoader::LoadFromBytes(bytes.data(), bytes.size());
            all = all && m.customCount == count && m.custom.size() == 3 * count && m.custom[0] == 20.0f
                && m.custom.back() == 7.5f && m.indices[2] == 2 && m.isValid();
        }
        check(all, "glmesh: 1 az 4 vlastni hodnoty na vrchol, beze zmeny");
        check(throwsWith(file(5, 0.0f), "priznaky"), "glmesh: vic nez 4 vlastni hodnoty se odmitnou");
        check(throwsWith(file(2, std::numeric_limits<float>::infinity()), "vlastni hodnota"), "glmesh: nekonecna vlastni hodnota je chyba");

        MeshData m{ { Vec4(0, 0, 0, 1), Vec4(1, 0, 0, 1), Vec4(0, 1, 0, 1) }, { 0, 1, 2 }, {} };
        const bool none = m.isValid();
        m.customCount = 2;
        const bool missing = m.isValid();
        m.custom.assign(6, 1.0f);
        const bool full = m.isValid();
        m.customCount = 5;
        m.custom.assign(15, 1.0f);
        check(none && !missing && full && !m.isValid(), "mesh: vlastnich hodnot je presne customCount na vrchol, nejvys 4");
    }

    void testRejects()
    {
        {
            Builder b = quad(true);
            b.bytes[0] = 'X';
            check(throws(b.bytes), "glmesh: spatna magie je chyba");
        }
        {
            Builder b = quad(true);
            const uint32_t v2 = 2;
            std::memcpy(b.bytes.data() + 8, &v2, 4);
            check(throws(b.bytes), "glmesh: jina verze je chyba");
        }
        {
            Builder b = quad(true);
            const uint32_t f = 3;
            std::memcpy(b.bytes.data() + 12, &f, 4);
            check(throws(b.bytes), "glmesh: nezname priznaky jsou chyba");
        }
        {
            Builder b = quad(true);
            b.bytes.pop_back();
            check(throws(b.bytes), "glmesh: zkraceny soubor je chyba");
        }
        {
            Builder b = quad(true);
            b.bytes.push_back(0);
            check(throws(b.bytes), "glmesh: data navic za indexy jsou chyba");
        }
        {
            // bez UV, ale s daty UV v souboru: velikost nesedi
            Builder b = quad(true);
            const uint32_t f = 0;
            std::memcpy(b.bytes.data() + 12, &f, 4);
            check(throws(b.bytes), "glmesh: priznak UV musi sedet s daty");
        }
        {
            Builder b = quad(true);
            const uint32_t bad = 4;
            std::memcpy(b.bytes.data() + b.bytes.size() - 4, &bad, 4);
            check(throws(b.bytes), "glmesh: index rovny poctu vrcholu je chyba");
        }
        {
            Builder b = quad(true);
            const float nan = std::numeric_limits<float>::quiet_NaN();
            std::memcpy(b.bytes.data() + GlmeshLoader::kHeaderSize + 4, &nan, 4);
            check(throws(b.bytes), "glmesh: pozice NaN je chyba");
        }
        {
            Builder b;
            b.header(1, 0, 3, 4);
            for (int i = 0; i < 9; ++i)
            {
                b.f32(0.0f);
            }
            for (int i = 0; i < 4; ++i)
            {
                b.u32(0);
            }
            check(throws(b.bytes), "glmesh: pocet indexu mimo nasobek 3 je chyba");
        }
        {
            const float inf = std::numeric_limits<float>::infinity();
            Builder b = quad(true);
            std::memcpy(b.bytes.data() + GlmeshLoader::kHeaderSize + 12 + 8, &inf, 4);
            check(throwsWith(b.bytes, "konecne"), "glmesh: pozice nekonecno je chyba");
        }
        {
            Builder b;
            b.header(1, 0, 3, 0);
            for (int i = 0; i < 9; ++i)
            {
                b.f32(0.0f);
            }
            check(throwsWith(b.bytes, "nasobek 3"), "glmesh: nulovy pocet indexu je chyba");
        }
        {
            Builder b;
            b.header(1, 0, 0, 0);
            check(throws(b.bytes), "glmesh: sit bez vrcholu je chyba");
        }
        {
            // obrovsky pocet v hlavicce: velikost se pocita v 64 bitech a nesedi
            Builder b;
            b.header(1, 1, 0xFFFFFFFFu, 0xFFFFFFFDu);
            check(throws(b.bytes), "glmesh: obri pocty v hlavicce nepretecou a jsou chyba");
        }
        {
            // 2^30 vrcholu x 12 B = 3 * 2^32: ve 32 bitech by vyslo 0 a soubor
            // s hlavickou a tremi indexy (36 B) by "sedel" - velikost se musi
            // pocitat v 64 bitech
            Builder b;
            b.header(1, 0, 0x40000000u, 3);
            for (int i = 0; i < 3; ++i)
            {
                b.u32(0);
            }
            check(throwsWith(b.bytes, "neodpovida hlavicce"), "glmesh: velikost se pocita bez preteceni (2^30 vrcholu neprojde)");
        }
        {
            const uint8_t tiny[4] = { 'G', 'L', 'M', 'E' };
            check(throws(std::vector<uint8_t>(tiny, tiny + 4)), "glmesh: kratsi nez hlavicka je chyba");
        }
    }

    // z disku pres ModelImporter: uspech a cesta v hlasce chyby
    void testDisk()
    {
        const std::filesystem::path dir = GLibppTests::detail::repoRoot() / "work" / "test-glmesh";
        std::error_code ec;
        std::filesystem::create_directories(dir, ec);
        const std::filesystem::path good = dir / "ctverec.glmesh";
        const std::filesystem::path bad = dir / "zkraceny.glmesh";
        {
            const Builder b = quad(true);
            std::ofstream(good, std::ios::binary).write(reinterpret_cast<const char*>(b.bytes.data()), std::streamsize(b.bytes.size()));
            std::ofstream(bad, std::ios::binary).write(reinterpret_cast<const char*>(b.bytes.data()), std::streamsize(b.bytes.size() - 1));
        }
        bool loaded = false;
        try
        {
            const MeshData m = GLibpp::Assets::ModelImporter().load(good.string()).mesh;
            loaded = m.positions.size() == 4 && m.indices.size() == 6 && m.uvs.size() == 8
                && m.positions[3].z == -1.5f;
        }
        catch (const std::exception&) {}
        check(loaded, "glmesh: soubor z disku se nacte pres ModelImporter");

        // Chyba-11: cesta je UTF-8 - soubor s diakritikou ve jmene se najde
        {
            const std::string utf8Path = GLibpp::Core::pathToUtf8(dir) + "/\xC4\x8Dtverec.glmesh"; // "čtverec.glmesh"
            std::filesystem::copy_file(good, GLibpp::Core::pathFromUtf8(utf8Path), std::filesystem::copy_options::overwrite_existing, ec);
            bool utf8Loaded = false;
            try
            {
                utf8Loaded = GLibpp::Assets::ModelImporter().load(utf8Path).mesh.positions.size() == 4;
            }
            catch (const std::exception&) {}
            check(utf8Loaded, "glmesh: soubor s diakritikou v ceste (UTF-8) se nacte");
        }

        std::string message;
        try
        {
            (void)GLibpp::Assets::ModelImporter().load(bad.string());
        }
        catch (const std::exception& e)
        {
            message = e.what();
        }
        check(message.find("neodpovida hlavicce") != std::string::npos && message.find("zkraceny.glmesh") != std::string::npos,
            "glmesh: zkraceny soubor z disku se odmitne a hlaska uvede cestu");
    }

    void testImporter()
    {
        // ModelImporter vybere loader podle pripony (a .obj dal funguje)
        GlmeshLoader loader;
        check(loader.supportsExtension(".glmesh") && !loader.supportsExtension(".obj"),
            "glmesh: loader se hlasi jen k pripone .glmesh");
        bool unknownThrows = false;
        try
        {
            GLibpp::Assets::ModelImporter().load("neexistuje.glmesh");
        }
        catch (const std::runtime_error& e)
        {
            unknownThrows = std::string(e.what()).find("GlmeshLoader") != std::string::npos;
        }
        check(unknownThrows, "glmesh: ModelImporter posle .glmesh do GlmeshLoaderu (chybejici soubor hlasi on)");
    }

}

namespace GLibppTests
{

    void runGlmeshTests()
    {
        testValid();
        testNormals();
        testCustom();
        testRejects();
        testDisk();
        testImporter();
    }

}
