#include "ObjLoader.h"

#include <charconv>
#include <cmath>
#include <fstream>
#include <iterator>
#include <stdexcept>
#include <string_view>
#include <unordered_map>
#include <vector>

#include "Utf8Path.h"

namespace
{

    bool isSpace(char c)
    {
        return c == ' ' || c == '\t';
    }

    // orizne uvodni/koncove mezery a pripadny \r (soubory s CRLF ctene po \n)
    std::string_view trim(std::string_view text)
    {
        while (!text.empty() && isSpace(text.front()))
        {
            text.remove_prefix(1);
        }
        while (!text.empty() && (isSpace(text.back()) || text.back() == '\r'))
        {
            text.remove_suffix(1);
        }
        return text;
    }

    // vrati dalsi whitespace-oddeleny token a posune vstup za nej; prazdny token = konec radku
    std::string_view nextToken(std::string_view& text)
    {
        while (!text.empty() && isSpace(text.front()))
        {
            text.remove_prefix(1);
        }
        size_t end = 0;
        while (end < text.size() && !isSpace(text[end]))
        {
            ++end;
        }
        std::string_view token = text.substr(0, end);
        text.remove_prefix(end);
        return token;
    }

    [[noreturn]] void fail(const std::string& what, size_t lineNo)
    {
        throw std::runtime_error("ObjLoader: " + what + " (radek " + std::to_string(lineNo) + ")");
    }

    // parsovani floatu pres from_chars - nezavisle na locale (ceska Windows!).
    // Cely token musi byt cislo ("1.0abc" je chyba, drive se vzalo 1.0) a
    // konecne (nan, inf jsou poskozena data).
    float parseFloat(std::string_view token, size_t lineNo)
    {
        if (token.empty())
        {
            fail("chybi ciselna hodnota", lineNo);
        }
        const std::string_view original = token;
        // from_chars '+' neakceptuje; za nim uz znamenko byt nesmi ("+-1")
        if (token.front() == '+')
        {
            token.remove_prefix(1);
            if (!token.empty() && (token.front() == '-' || token.front() == '+'))
            {
                fail("neplatne cislo '" + std::string(original) + "'", lineNo);
            }
        }
        float value = 0.0f;
        auto [ptr, ec] = std::from_chars(token.data(), token.data() + token.size(), value);
        if (ec != std::errc() || ptr != token.data() + token.size() || !std::isfinite(value))
        {
            fail("neplatne cislo '" + std::string(original) + "'", lineNo);
        }
        return value;
    }

    // 1-based nebo zaporny (relativni od konce) index .obj -> 0-based;
    // count = kolik prvku daneho druhu (v nebo vt) uz je nacteno
    uint32_t resolveIndex(std::string_view part, size_t count, std::string_view token, size_t lineNo)
    {
        long long index = 0;
        auto [ptr, ec] = std::from_chars(part.data(), part.data() + part.size(), index);
        if (ec != std::errc() || ptr != part.data() + part.size() || index == 0)
        {
            fail("neplatny index facu '" + std::string(token) + "'", lineNo);
        }

        // zaporny index = relativne od konce dosud nactenych (-1 = posledni)
        long long resolved = (index > 0) ? index - 1 : static_cast<long long>(count) + index;
        if (resolved < 0 || resolved >= static_cast<long long>(count))
        {
            fail("index facu '" + std::string(token) + "' miri mimo dosud nactene vrcholy", lineNo);
        }
        return static_cast<uint32_t>(resolved);
    }

    constexpr uint32_t kNoUv = UINT32_MAX;

    // roh facu: index pozice a index vt (kNoUv = roh vt nema)
    struct Corner
    {
        uint32_t position;
        uint32_t uv;
    };

    // z tokenu tvaru "v", "v/vt", "v//vn" nebo "v/vt/vn" vytahne index pozice
    // a pripadne vt; vn se zahazuje
    Corner parseCorner(std::string_view token, size_t positionCount, size_t uvCount, size_t lineNo)
    {
        const size_t slash = token.find('/');
        const std::string_view positionPart = token.substr(0, slash);   // bez lomitka cely token
        Corner corner{
            .position = resolveIndex(positionPart, positionCount, token, lineNo),
            .uv = kNoUv,
        };
        if (slash != std::string_view::npos)
        {
            const std::string_view rest = token.substr(slash + 1);
            const std::string_view uvPart = rest.substr(0, rest.find('/'));
            if (!uvPart.empty())
            {
                corner.uv = resolveIndex(uvPart, uvCount, token, lineNo);
            }
        }
        return corner;
    }

    // Sbira geometrii ze souboru radek po radku.
    class ObjReader
    {

    public:

        void readLine(std::string_view line)
        {
            ++lineNo;
            line = trim(line);
            if (line.empty() || line.front() == '#')
            {
                return;
            }

            const std::string_view keyword = nextToken(line);
            if (keyword == "v")
            {
                readPosition(line);
            }
            else if (keyword == "vt")
            {
                readUv(line);
            }
            else if (keyword == "f")
            {
                readFace(line);
            }
            // vn, vp, s, o, g, l, p a nezname keywordy tise preskakujeme, a
            // zatim i mtllib a usemtl: az ModelData dostane materialy, tady se
            // sesbira jmeno .mtl souboru a hranice usemtl skupin
        }

        // Vola se jednou, po poslednim radku (data se odtud presunou).
        GLibpp::Geometry::MeshData takeMesh()
        {
            if (positions.empty() || corners.empty())
            {
                throw std::runtime_error("ObjLoader: data neobsahuji zadnou pouzitelnou geometrii (v + f)");
            }
            if (cornersWithUv == 0)
            {
                return GLibpp::Geometry::MeshData{ std::move(positions), positionIndices() };
            }
            // rychla cesta: vt ke kazde pozici se stejnym indexem (tak pise
            // vetsina exportu terenu) - vrcholy zustanou, jak jsou
            if (uvsFollowPositions())
            {
                return GLibpp::Geometry::MeshData{ std::move(positions), positionIndices(), std::move(uvs) };
            }
            return joinPositionsWithUvs();
        }

    private:

        void readPosition(std::string_view line)
        {
            const float x = parseFloat(nextToken(line), lineNo);
            const float y = parseFloat(nextToken(line), lineNo);
            const float z = parseFloat(nextToken(line), lineNo);
            // pripadny 4. parametr (w) a barevne rozsireni (r g b) ignorujeme - w drzime 1
            positions.emplace_back(x, y, z, 1.0f);
        }

        void readUv(std::string_view line)
        {
            const float u = parseFloat(nextToken(line), lineNo);
            // v je podle specifikace volitelne (vychozi 0)
            const std::string_view vToken = nextToken(line);
            const float v = vToken.empty() ? 0.0f : parseFloat(vToken, lineNo);
            // OBJ: v = 0 dole; MeshData: v = 0 horni radek textury
            uvs.push_back(u);
            uvs.push_back(1.0f - v);
        }

        void readFace(std::string_view line)
        {
            face.clear();
            for (std::string_view token = nextToken(line); !token.empty(); token = nextToken(line))
            {
                face.push_back(parseCorner(token, positions.size(), uvs.size() / 2, lineNo));
            }
            if (face.size() < 3)
            {
                fail("fac ma mene nez 3 vrcholy", lineNo);
            }

            size_t withUv = 0;
            for (const Corner& corner : face)
            {
                if (corner.uv != kNoUv)
                {
                    ++withUv;
                }
            }
            if (withUv != 0 && withUv != face.size())
            {
                fail("fac ma vt jen u nekterych rohu", lineNo);
            }
            if (!corners.empty() && (withUv != 0) != (cornersWithUv != 0))
            {
                fail("facy s vt a bez vt nejdou smichat", lineNo);
            }

            // fan triangulace - trojuhelniky projdou beze zmeny, polygony se rozpadnou
            for (size_t i = 1; i + 1 < face.size(); ++i)
            {
                corners.push_back(face[0]);
                corners.push_back(face[i]);
                corners.push_back(face[i + 1]);
            }
            if (withUv != 0)
            {
                cornersWithUv += 3 * (face.size() - 2);
            }
        }

        std::vector<uint32_t> positionIndices() const
        {
            std::vector<uint32_t> indices;
            indices.reserve(corners.size());
            for (const Corner& corner : corners)
            {
                indices.push_back(corner.position);
            }
            return indices;
        }

        // kazda pozice ma vt se stejnym indexem
        bool uvsFollowPositions() const
        {
            if (uvs.size() / 2 != positions.size())
            {
                return false;
            }
            for (const Corner& corner : corners)
            {
                if (corner.position != corner.uv)
                {
                    return false;
                }
            }
            return true;
        }

        // obecne: kazda dvojice (pozice, vt) je jeden vrchol meshe
        GLibpp::Geometry::MeshData joinPositionsWithUvs() const
        {
            std::unordered_map<uint64_t, uint32_t> vertexOf;
            vertexOf.reserve(corners.size());
            std::vector<uint32_t> indices;
            indices.reserve(corners.size());
            std::vector<Vec4> outPositions;
            std::vector<float> outUvs;
            for (const Corner& corner : corners)
            {
                const uint64_t key = (static_cast<uint64_t>(corner.position) << 32) | corner.uv;
                const uint32_t newVertex = static_cast<uint32_t>(outPositions.size());
                const auto [found, inserted] = vertexOf.try_emplace(key, newVertex);
                if (inserted)
                {
                    outPositions.push_back(positions[corner.position]);
                    outUvs.push_back(uvs[2 * size_t(corner.uv)]);
                    outUvs.push_back(uvs[2 * size_t(corner.uv) + 1]);
                }
                indices.push_back(found->second);
            }
            return GLibpp::Geometry::MeshData{ std::move(outPositions), std::move(indices), std::move(outUvs) };
        }

        size_t lineNo = 0;
        std::vector<Vec4> positions;
        std::vector<float> uvs;         // [u0, v0, u1, v1, ...], v uz otocene (1 - v)
        std::vector<Corner> corners;    // rohy trojuhelniku po trojicich
        size_t cornersWithUv = 0;
        std::vector<Corner> face;       // jeden fac; clen, aby se alokoval jen jednou
    };

}

namespace GLibpp::Assets
{

    bool ObjLoader::supportsExtension(std::string_view ext) const
    {
        return ext == ".obj";
    }

    Geometry::MeshData ObjLoader::LoadFromString(const std::string& text)
    {
        std::string_view rest(text);
        // UTF-8 BOM na zacatku (soubor ulozeny v Notepadu): drive se s nim
        // prvni radek tise zahodil jako neznamy keyword a indexy facu se
        // posunuly
        if (rest.substr(0, 3) == "\xEF\xBB\xBF")
        {
            rest.remove_prefix(3);
        }

        ObjReader reader;
        while (!rest.empty())
        {
            const size_t newline = rest.find('\n');
            if (newline == std::string_view::npos)
            {
                reader.readLine(rest);
                break;
            }
            reader.readLine(rest.substr(0, newline));
            rest.remove_prefix(newline + 1);
        }
        return reader.takeMesh();
    }

    ModelData ObjLoader::load(const std::string& path) const
    {
        // cesta je UTF-8 (std::string by MSVC vykladal v ANSI kodove strance)
        std::ifstream file(Core::pathFromUtf8(path), std::ios::binary);
        if (!file)
        {
            throw std::runtime_error("ObjLoader: nelze otevrit soubor: " + path);
        }

        std::string text((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());

        try
        {
            return ModelData{ LoadFromString(text) };
        }
        catch (const std::exception& e)
        {
            // pridame cestu, aby chybova hlaska rekla i KTERY soubor je poskozeny
            throw std::runtime_error(std::string(e.what()) + " [" + path + "]");
        }
    }

}
