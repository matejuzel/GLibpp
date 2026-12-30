#include "GlmeshLoader.h"

#include <bit>
#include <cmath>
#include <cstring>
#include <fstream>
#include <stdexcept>
#include <vector>

#include "Utf8Path.h"

static_assert(std::endian::native == std::endian::little, "format .glmesh je little-endian a cte se bez prevodu");

namespace
{

    [[noreturn]] void fail(const std::string& what)
    {
        throw std::runtime_error("GlmeshLoader: " + what);
    }

    uint32_t readU32(const uint8_t* p)
    {
        uint32_t v = 0;
        std::memcpy(&v, p, sizeof(v));
        return v;
    }

    // overena hlavicka a velikost souboru, kterou z ni plyne
    struct Header
    {
        uint32_t vertexCount = 0;
        uint32_t indexCount = 0;
        bool hasUv = false;
        bool hasColors = false;
        bool hasNormals = false;
        uint64_t positionBytes = 0, uvBytes = 0, colorBytes = 0, normalBytes = 0, indexBytes = 0;
        uint64_t totalSize = 0;
    };

    // Overi prvnich kHeaderSize bajtu (volajici zajisti, ze jich tolik je).
    Header parseHeader(const uint8_t* data)
    {
        using GLibpp::Assets::GlmeshLoader;
        if (std::memcmp(data, GlmeshLoader::kMagic, sizeof(GlmeshLoader::kMagic)) != 0)
        {
            fail("neni to soubor .glmesh (spatna magie)");
        }

        const uint32_t version = readU32(data + 8);
        const uint32_t flags = readU32(data + 12);
        Header h;
        h.vertexCount = readU32(data + 16);
        h.indexCount = readU32(data + 20);

        if (version != GlmeshLoader::kVersion)
        {
            fail("nepodporovana verze " + std::to_string(version));
        }
        if ((flags & ~(GlmeshLoader::kFlagUv | GlmeshLoader::kFlagColors | GlmeshLoader::kFlagNormals)) != 0)
        {
            fail("nezname priznaky " + std::to_string(flags));
        }
        if (h.vertexCount == 0)
        {
            fail("sit nema zadny vrchol");
        }
        if (h.indexCount == 0 || h.indexCount % 3 != 0)
        {
            fail("pocet indexu " + std::to_string(h.indexCount) + " neni kladny nasobek 3");
        }

        h.hasUv = (flags & GlmeshLoader::kFlagUv) != 0;
        h.hasColors = (flags & GlmeshLoader::kFlagColors) != 0;
        h.hasNormals = (flags & GlmeshLoader::kFlagNormals) != 0;
        // v 64 bitech: 32bitove pocty ani jejich nasobky nepretecou
        h.positionBytes = uint64_t(h.vertexCount) * 12u;
        h.uvBytes = h.hasUv ? uint64_t(h.vertexCount) * 8u : 0u;
        h.colorBytes = h.hasColors ? uint64_t(h.vertexCount) * 4u : 0u;
        h.normalBytes = h.hasNormals ? uint64_t(h.vertexCount) * 12u : 0u;
        h.indexBytes = uint64_t(h.indexCount) * 4u;
        h.totalSize = uint64_t(GlmeshLoader::kHeaderSize) + h.positionBytes + h.uvBytes + h.colorBytes + h.normalBytes + h.indexBytes;
        return h;
    }

    [[noreturn]] void failSize(uint64_t size, uint64_t expected)
    {
        fail("velikost dat " + std::to_string(size) + " B neodpovida hlavicce (ceka " + std::to_string(expected) + " B)");
    }

}

namespace GLibpp::Assets
{

    bool GlmeshLoader::supportsExtension(std::string_view ext) const
    {
        return ext == ".glmesh";
    }

    Geometry::MeshData GlmeshLoader::LoadFromBytes(const uint8_t* data, size_t size)
    {
        if (data == nullptr || size < kHeaderSize)
        {
            fail("soubor je kratsi nez hlavicka");
        }
        const Header h = parseHeader(data);
        if (uint64_t(size) != h.totalSize)
        {
            failSize(size, h.totalSize);
        }

        const uint32_t vertexCount = h.vertexCount;
        const uint32_t indexCount = h.indexCount;
        const bool hasUv = h.hasUv;
        const uint64_t uvBytes = h.uvBytes;
        const uint64_t indexBytes = h.indexBytes;

        const uint8_t* p = data + kHeaderSize;

        std::vector<Vec4> positions;
        positions.reserve(vertexCount);
        for (uint32_t i = 0; i < vertexCount; ++i, p += 12)
        {
            float xyz[3];
            std::memcpy(xyz, p, sizeof(xyz));
            if (!std::isfinite(xyz[0]) || !std::isfinite(xyz[1]) || !std::isfinite(xyz[2]))
            {
                fail("pozice vrcholu " + std::to_string(i) + " neni konecne cislo");
            }
            positions.emplace_back(xyz[0], xyz[1], xyz[2], 1.0f);
        }

        std::vector<float> uvs;
        if (hasUv)
        {
            uvs.resize(size_t(vertexCount) * 2u);
            std::memcpy(uvs.data(), p, size_t(uvBytes));
            p += uvBytes;
        }

        std::vector<uint32_t> colors;
        if (h.hasColors)
        {
            colors.resize(vertexCount);
            std::memcpy(colors.data(), p, size_t(h.colorBytes));
            p += h.colorBytes;
        }

        std::vector<float> normals;
        if (h.hasNormals)
        {
            normals.resize(size_t(vertexCount) * 3u);
            std::memcpy(normals.data(), p, size_t(h.normalBytes));
            p += h.normalBytes;
            for (size_t i = 0; i < normals.size(); ++i)
            {
                if (!std::isfinite(normals[i]))
                {
                    fail("normala vrcholu " + std::to_string(i / 3) + " neni konecne cislo");
                }
            }
        }

        std::vector<uint32_t> indices(indexCount);
        std::memcpy(indices.data(), p, size_t(indexBytes));
        for (uint32_t i = 0; i < indexCount; ++i)
        {
            if (indices[i] >= vertexCount)
            {
                fail("index " + std::to_string(indices[i]) + " (pozice " + std::to_string(i) + ") miri mimo "
                    + std::to_string(vertexCount) + " vrcholu");
            }
        }

        Geometry::MeshData mesh{ std::move(positions), std::move(indices), std::move(uvs) };
        mesh.colors = std::move(colors);
        mesh.normals = std::move(normals);
        return mesh;
    }

    ModelData GlmeshLoader::load(const std::string& path) const
    {
        try
        {
            // cesta je UTF-8 (std::string by MSVC vykladal v ANSI kodove strance)
            std::ifstream file(Core::pathFromUtf8(path), std::ios::binary | std::ios::ate);
            if (!file)
            {
                fail("nelze otevrit soubor");
            }

            const std::streamoff length = file.tellg();
            if (length < 0)
            {
                fail("nelze zjistit velikost souboru");
            }

            // nejdriv hlavicka: spatny nebo cizi soubor se odmitne bez cteni
            // a bez alokace celeho souboru
            if (length < std::streamoff(kHeaderSize))
            {
                fail("soubor je kratsi nez hlavicka");
            }
            uint8_t header[kHeaderSize];
            file.seekg(0);
            if (!file.read(reinterpret_cast<char*>(header), kHeaderSize))
            {
                fail("cteni hlavicky selhalo");
            }
            const Header h = parseHeader(header);
            if (uint64_t(length) != h.totalSize)
            {
                failSize(uint64_t(length), h.totalSize);
            }

            std::vector<uint8_t> bytes(static_cast<size_t>(length));
            file.seekg(0);
            if (!file.read(reinterpret_cast<char*>(bytes.data()), length))
            {
                fail("cteni selhalo");
            }
            return ModelData{ LoadFromBytes(bytes.data(), bytes.size()) };
        }
        catch (const std::exception& e)
        {
            // cesta, aby hlaska rekla i KTERY soubor je poskozeny - i pri
            // nedostatku pameti (bad_alloc)
            throw std::runtime_error(std::string(e.what()) + " [" + path + "]");
        }
    }

}
