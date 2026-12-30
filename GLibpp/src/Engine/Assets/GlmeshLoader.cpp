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

    uint32_t readU32(const uint8_t* source)
    {
        uint32_t value = 0;
        std::memcpy(&value, source, sizeof(value));
        return value;
    }

    // overena hlavicka a velikost souboru, kterou z ni plyne
    struct Header
    {
        uint32_t vertexCount = 0;
        uint32_t indexCount = 0;
        bool hasUv = false;
        bool hasColors = false;
        bool hasNormals = false;
        // velikosti casti v bajtech, v poradi, v jakem v souboru lezi
        uint64_t positionBytes = 0;
        uint64_t uvBytes = 0;
        uint64_t colorBytes = 0;
        uint64_t normalBytes = 0;
        uint32_t customCount = 0;
        uint64_t customBytes = 0;
        uint64_t indexBytes = 0;
        uint64_t totalSize = 0;   // i s hlavickou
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
        Header header;
        header.vertexCount = readU32(data + 16);
        header.indexCount = readU32(data + 20);

        if (version != GlmeshLoader::kVersion)
        {
            fail("nepodporovana verze " + std::to_string(version));
        }
        constexpr uint32_t kKnownFlags = GlmeshLoader::kFlagUv | GlmeshLoader::kFlagColors | GlmeshLoader::kFlagNormals
            | GlmeshLoader::kCustomMask;
        header.customCount = (flags & GlmeshLoader::kCustomMask) >> GlmeshLoader::kCustomShift;
        if ((flags & ~kKnownFlags) != 0 || header.customCount > GLibpp::Geometry::MeshData::kMaxCustom)
        {
            fail("nezname priznaky " + std::to_string(flags));
        }
        if (header.vertexCount == 0)
        {
            fail("sit nema zadny vrchol");
        }
        if (header.indexCount == 0 || header.indexCount % 3 != 0)
        {
            fail("pocet indexu " + std::to_string(header.indexCount) + " neni kladny nasobek 3");
        }

        header.hasUv = (flags & GlmeshLoader::kFlagUv) != 0;
        header.hasColors = (flags & GlmeshLoader::kFlagColors) != 0;
        header.hasNormals = (flags & GlmeshLoader::kFlagNormals) != 0;
        // v 64 bitech: 32bitove pocty ani jejich nasobky nepretecou
        header.positionBytes = uint64_t(header.vertexCount) * 12u;
        header.uvBytes = header.hasUv ? uint64_t(header.vertexCount) * 8u : 0u;
        header.colorBytes = header.hasColors ? uint64_t(header.vertexCount) * 4u : 0u;
        header.normalBytes = header.hasNormals ? uint64_t(header.vertexCount) * 12u : 0u;
        header.customBytes = uint64_t(header.vertexCount) * header.customCount * 4u;
        header.indexBytes = uint64_t(header.indexCount) * 4u;
        const uint64_t dataBytes = header.positionBytes + header.uvBytes + header.colorBytes
            + header.normalBytes + header.customBytes + header.indexBytes;
        header.totalSize = uint64_t(GlmeshLoader::kHeaderSize) + dataBytes;
        return header;
    }

    [[noreturn]] void failSize(uint64_t size, uint64_t expected)
    {
        fail("velikost dat " + std::to_string(size) + " B neodpovida hlavicce"
            + " (ceka " + std::to_string(expected) + " B)");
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
        const Header header = parseHeader(data);
        if (uint64_t(size) != header.totalSize)
        {
            failSize(size, header.totalSize);
        }

        const uint32_t vertexCount = header.vertexCount;
        const uint8_t* source = data + kHeaderSize;   // kde zacina prave ctena cast

        std::vector<Vec4> positions;
        positions.reserve(vertexCount);
        for (uint32_t i = 0; i < vertexCount; ++i)
        {
            float xyz[3];
            std::memcpy(xyz, source, sizeof(xyz));
            source += sizeof(xyz);
            if (!std::isfinite(xyz[0]) || !std::isfinite(xyz[1]) || !std::isfinite(xyz[2]))
            {
                fail("pozice vrcholu " + std::to_string(i) + " neni konecne cislo");
            }
            positions.emplace_back(xyz[0], xyz[1], xyz[2], 1.0f);
        }

        std::vector<float> uvs;
        if (header.hasUv)
        {
            uvs.resize(size_t(vertexCount) * 2u);
            std::memcpy(uvs.data(), source, size_t(header.uvBytes));
            source += header.uvBytes;
        }

        std::vector<uint32_t> colors;
        if (header.hasColors)
        {
            colors.resize(vertexCount);
            std::memcpy(colors.data(), source, size_t(header.colorBytes));
            source += header.colorBytes;
        }

        std::vector<float> normals;
        if (header.hasNormals)
        {
            normals.resize(size_t(vertexCount) * 3u);
            std::memcpy(normals.data(), source, size_t(header.normalBytes));
            source += header.normalBytes;
            for (size_t i = 0; i < normals.size(); ++i)
            {
                if (!std::isfinite(normals[i]))
                {
                    fail("normala vrcholu " + std::to_string(i / 3) + " neni konecne cislo");
                }
            }
        }

        std::vector<float> custom(size_t(vertexCount) * header.customCount);
        if (!custom.empty())
        {
            std::memcpy(custom.data(), source, size_t(header.customBytes));
            source += header.customBytes;
            for (size_t i = 0; i < custom.size(); ++i)
            {
                if (!std::isfinite(custom[i]))
                {
                    fail("vlastni hodnota vrcholu " + std::to_string(i / header.customCount) + " neni konecne cislo");
                }
            }
        }

        std::vector<uint32_t> indices(header.indexCount);
        std::memcpy(indices.data(), source, size_t(header.indexBytes));
        for (uint32_t i = 0; i < header.indexCount; ++i)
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
        mesh.custom = std::move(custom);
        mesh.customCount = header.customCount;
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
            uint8_t headerBytes[kHeaderSize];
            file.seekg(0);
            if (!file.read(reinterpret_cast<char*>(headerBytes), kHeaderSize))
            {
                fail("cteni hlavicky selhalo");
            }
            const Header header = parseHeader(headerBytes);
            if (uint64_t(length) != header.totalSize)
            {
                failSize(uint64_t(length), header.totalSize);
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
