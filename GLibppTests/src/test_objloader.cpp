// ObjLoader: pozice, facy a texturovaci souradnice (vt) podle kontraktu v
// ObjLoader.h (backlog Funkce-13); format textu (BOM, CRLF, cisla, indexy,
// preskakovane radky), chybne vstupy a nacteni souboru s cestou v UTF-8
// (Test-4, Chyba-11).

#include <cmath>
#include <filesystem>
#include <fstream>
#include <stdexcept>
#include <string>

#include "ObjLoader.h"

#include "ReferenceImage.h"
#include "TestRunner.h"
#include "Utf8Path.h"

using GLibpp::Assets::ObjLoader;
using GLibpp::Geometry::MeshData;
using GLibppTests::check;

namespace
{

    bool closeTo(float a, float b)
    {
        return std::fabs(a - b) < 1e-6f;
    }

    bool throws(const std::string& text)
    {
        try
        {
            (void)ObjLoader::LoadFromString(text);
        }
        catch (const std::runtime_error&)
        {
            return true;
        }
        return false;
    }

    // UV vrcholu i, jak ho MeshData nese
    float u(const MeshData& m, size_t i)
    {
        return m.uvs[2 * i];
    }

    float v(const MeshData& m, size_t i)
    {
        return m.uvs[2 * i + 1];
    }

    void testPositionsOnly()
    {
        const MeshData m = ObjLoader::LoadFromString(
            "# ctverec\n"
            "v 0 0 0\nv 1 0 0\nv 1 1 0\nv 0 1 0\n"
            "vt 0.5 0.5\n"           // vt bez odkazu z facu se ignoruje
            "f 1 2 3 4\n");
        check(m.positions.size() == 4, "obj: bez vt ve facech zustanou 4 vrcholy");
        check(m.indices.size() == 6, "obj: ctyruhelnik se rozpadne na 2 trojuhelniky");
        check(m.uvs.empty(), "obj: facy bez vt -> MeshData bez UV");
        const auto& ix = m.indices;
        check(ix[0] == 0 && ix[1] == 1 && ix[2] == 2 && ix[3] == 0 && ix[4] == 2 && ix[5] == 3,
            "obj: fan triangulace z prvniho vrcholu");
    }

    void testUvSameIndex()
    {
        // export terenu: vt k pozici se stejnym indexem
        const MeshData m = ObjLoader::LoadFromString(
            "v 0 0 0\nv 1 0 0\nv 0 1 0\n"
            "vt 0 0\nvt 1 0.25\nvt 0 1\n"
            "f 1/1 2/2 3/3\n");
        check(m.positions.size() == 3 && m.uvs.size() == 6,
            "obj vt: stejne indexy v a vt -> 3 vrcholy, kazdy s UV");
        const auto& ix = m.indices;
        check(ix.size() == 3 && ix[0] == 0 && ix[1] == 1 && ix[2] == 2, "obj vt: stejne indexy -> poradi vrcholu jako v souboru");
        check(closeTo(u(m, 1), 1.0f) && closeTo(v(m, 1), 0.75f), "obj vt: v se otoci (OBJ ma v = 0 dole, MeshData nahore)");
        check(closeTo(v(m, 0), 1.0f) && closeTo(v(m, 2), 0.0f), "obj vt: v = 0 -> 1 a v = 1 -> 0");
    }

    void testUvSplit()
    {
        // jedna pozice se dvema ruznymi UV (sev textury) a vt v jinem poradi nez v
        const MeshData m = ObjLoader::LoadFromString(
            "v 0 0 0\nv 1 0 0\nv 0 1 0\nv 1 1 0\n"
            "vt 0.1 0.1\nvt 0.2 0.2\nvt 0.3 0.3\nvt 0.4 0.4\n"
            "f 1/4 2/3 3/2\n"
            "f 2/1 4/3 3/2\n");
        const auto& pos = m.positions;
        const auto& ix = m.indices;
        check(ix.size() == 6, "obj vt: 2 trojuhelniky");
        check(pos.size() == 5, "obj vt: dvojice (v, vt) jsou vrcholy - 5 ruznych dvojic, ne 4 pozice (ma "
            + std::to_string(pos.size()) + ")");
        check(m.uvs.size() == 2 * pos.size(), "obj vt: UV pro kazdy vrchol");

        // kazdy roh musi nest presne svou pozici a svuj vt
        struct Want
        {
            float x, y, uu;
        };
        const Want want[6] = { {0,0,0.4f}, {1,0,0.3f}, {0,1,0.2f}, {1,0,0.1f}, {1,1,0.3f}, {0,1,0.2f} };
        bool allMatch = true;
        for (size_t k = 0; k < 6; ++k)
        {
            const size_t i = ix[k];
            allMatch = allMatch && closeTo(pos[i].x, want[k].x) && closeTo(pos[i].y, want[k].y)
                && closeTo(u(m, i), want[k].uu) && closeTo(v(m, i), 1.0f - want[k].uu);
        }
        check(allMatch, "obj vt: kazdy roh nese svou pozici i svuj vt (zadne smichani)");
        check(ix[2] == ix[5], "obj vt: stejna dvojice (v, vt) se sdili, nezdvoji se");
        check(ix[1] != ix[3], "obj vt: stejna pozice s jinym vt je jiny vrchol");
    }

    void testUvForms()
    {
        // "v/vt/vn" a zaporne indexy
        const MeshData m = ObjLoader::LoadFromString(
            "v 0 0 0\nv 1 0 0\nv 0 1 0\n"
            "vt 0 0\nvt 1 0\nvt 0 1\n"
            "vn 0 0 1\n"
            "f -3/-3/1 -2/-2/1 -1/-1/1\n");
        check(m.positions.size() == 3 && m.uvs.size() == 6, "obj vt: tvar v/vt/vn a zaporne indexy");

        const MeshData one = ObjLoader::LoadFromString("v 0 0 0\nv 1 0 0\nv 0 1 0\nvt 0.5\nvt 1\nvt 0\nf 1/1 2/2 3/3\n");
        check(closeTo(u(one, 0), 0.5f) && closeTo(v(one, 0), 1.0f), "obj vt: chybejici v je 0 (po otoceni 1)");

        const MeshData n = ObjLoader::LoadFromString("v 0 0 0\nv 1 0 0\nv 0 1 0\nvn 0 0 1\nf 1//1 2//1 3//1\n");
        check(n.uvs.empty(), "obj: tvar v//vn je bez UV");
    }

    // chybova hlaska pri parsovani (prazdna = nehodilo)
    std::string errorOf(const std::string& text)
    {
        try
        {
            (void)ObjLoader::LoadFromString(text);
        }
        catch (const std::runtime_error& e)
        {
            return e.what();
        }
        return std::string();
    }

    const char* const kTriangle = "v 0 0 0\nv 1 0 0\nv 0 1 0\nf 1 2 3\n";

    bool isTriangle(const MeshData& m)
    {
        const auto& p = m.positions;
        const auto& ix = m.indices;
        return p.size() == 3 && ix.size() == 3 && ix[0] == 0 && ix[1] == 1 && ix[2] == 2
            && p[0].x == 0.0f && p[1].x == 1.0f && p[2].y == 1.0f;
    }

    void testTextFormat()
    {
        // Chyba-11: BOM na zacatku souboru - drive se s nim prvni radek
        // (prvni vrchol) tise zahodil a indexy se posunuly
        bool bomOk = false;
        try
        {
            bomOk = isTriangle(ObjLoader::LoadFromString(std::string("\xEF\xBB\xBF") + kTriangle));
        }
        catch (const std::exception&) {}
        check(bomOk, "obj: UTF-8 BOM na zacatku se preskoci, prvni vrchol zustane");

        bool crlfOk = false;
        try
        {
            crlfOk = isTriangle(ObjLoader::LoadFromString("v 0 0 0\r\nv 1 0 0\r\nv 0 1 0\r\nf 1 2 3\r\n"));
        }
        catch (const std::exception&) {}
        check(crlfOk, "obj: radky ukoncene CRLF");

        const MeshData skipped = ObjLoader::LoadFromString(
            "mtllib a.mtl\no kus\ng skupina\ns 1\nv 0 0 0\nvn 0 0 1\nv 1 0 0\nvp 0.5\nv 0 1 0\n"
            "usemtl b\nl 1 2\n# komentar\n\n   \nf 1 2 3\n");
        check(isTriangle(skipped), "obj: vn, vp, s, o, g, l, mtllib, usemtl, komentare a prazdne radky se preskoci");

        const MeshData negative = ObjLoader::LoadFromString("v 0 0 0\nv 1 0 0\nv 0 1 0\nf -3 -2 -1\n");
        check(isTriangle(negative), "obj: zaporne (relativni) indexy pozic");

        const MeshData w = ObjLoader::LoadFromString("v +1 2 3 0.5\nv 1 0 0\nv 0 1 0\nf 1 2 3\n");
        const Vec4 p0 = w.positions[0];
        check(p0.x == 1.0f && p0.y == 2.0f && p0.z == 3.0f && p0.w == 1.0f,
            "obj: znamenko + se prijme, 4. souradnice w se ignoruje (w = 1)");

        const MeshData fan = ObjLoader::LoadFromString("v 0 0 0\nv 1 0 0\nv 1 1 0\nv 0.5 2 0\nv 0 1 0\nf 1 2 3 4 5\n");
        check(fan.indices.size() == 9, "obj: petiuhelnik se rozpadne na 3 trojuhelniky (vejir)");
    }

    void testErrors()
    {
        // Chyba-11: cely token musi byt cislo - drive se "1.0abc" vzalo jako 1.0
        check(throws("v 1.0abc 0 0\nv 1 0 0\nv 0 1 0\nf 1 2 3\n"), "obj: cislo se zbytkem tokenu (1.0abc) je chyba");
        check(throws("v 0 0 0\nv 1 0 0\nv 0 1 0\nvt 0.5x 0\nf 1/1 2/1 3/1\n"), "obj: vt se zbytkem tokenu je chyba");
        check(throws("v +-1 0 0\nv 1 0 0\nv 0 1 0\nf 1 2 3\n"), "obj: dve znamenka (+-1) jsou chyba");
        check(throws("v nan 0 0\nv 1 0 0\nv 0 1 0\nf 1 2 3\n") && throws("v inf 0 0\nv 1 0 0\nv 0 1 0\nf 1 2 3\n"),
            "obj: nan a inf v souradnici jsou chyba");
        check(throws("v 1 2\nv 1 0 0\nv 0 1 0\nf 1 2 3\n"), "obj: vrchol bez z je chyba");
        check(throws("v 0 0 0\nv 1 0 0\nv 0 1 0\nf 0 1 2\n"), "obj: index 0 je chyba (indexy jsou od 1)");
        check(throws("v 0 0 0\nv 1 0 0\nv 0 1 0\nf 1 2 3x\n"), "obj: index se zbytkem tokenu je chyba");
        check(throws("v 0 0 0\nv 1 0 0\nv 0 1 0\nf 1 2 -4\n"), "obj: zaporny index pred prvni vrchol je chyba");
        check(errorOf("v 0 0 0\nv 1,5 0 0\n").find("radek 2") != std::string::npos,
            "obj: chybova hlaska uvede cislo radku");

        check(throws("v 0 0 0\nv 1 0 0\nv 0 1 0\nvt 0 0\nf 1/1 2 3\n"), "obj vt: vt jen u nekterych rohu facu je chyba");
        check(throws("v 0 0 0\nv 1 0 0\nv 0 1 0\nvt 0 0\nf 1/1 2/1 3/1\nf 1 2 3\n"), "obj vt: smichane facy s vt a bez nej jsou chyba");
        check(throws("v 0 0 0\nv 1 0 0\nv 0 1 0\nvt 0 0\nf 1/2 2/1 3/1\n"), "obj vt: index vt mimo nactene vt je chyba");
        check(throws("v 0 0 0\nv 1 0 0\nv 0 1 0\nf 1/1 2/1 3/1\n"), "obj vt: odkaz na vt, kdyz zadne neni, je chyba");
        check(throws("v 0 0 0\nv 1 0 0\nv 0 1 0\nf 1 2 4\n"), "obj: index pozice mimo nactene vrcholy je chyba");
        check(throws("v 0 0 0\nv 1 0 0\nf 1 2\n"), "obj: fac se 2 vrcholy je chyba");
        check(throws("# nic\n"), "obj: bez geometrie je chyba");
    }

    // Chyba-11: cesta je UTF-8 - soubor s diakritikou ve jmene se najde
    void testDisk()
    {
        const std::filesystem::path dir = GLibppTests::detail::repoRoot() / "work" / "test-obj";
        std::error_code ec;
        std::filesystem::create_directories(dir, ec);
        const std::string utf8Path = GLibpp::Core::pathToUtf8(dir) + "/\xC4\x8Dtverec \xC5\xBElut\xC3\xBD.obj"; // "čtverec žlutý.obj"
        check(GLibpp::Core::pathToUtf8(GLibpp::Core::pathFromUtf8(utf8Path)) == utf8Path,
            "Utf8Path: pathFromUtf8 a pathToUtf8 jsou navzajem opacne");
        {
            std::ofstream out(GLibpp::Core::pathFromUtf8(utf8Path), std::ios::binary);
            out << kTriangle;
        }
        bool loaded = false;
        try
        {
            loaded = isTriangle(ObjLoader().load(utf8Path).mesh);
        }
        catch (const std::exception&) {}
        check(loaded, "obj: soubor s diakritikou v ceste (UTF-8) se nacte");

        std::string message;
        try
        {
            (void)ObjLoader().load(GLibpp::Core::pathToUtf8(dir) + "/neexistuje.obj");
        }
        catch (const std::runtime_error& e)
        {
            message = e.what();
        }
        check(message.find("neexistuje.obj") != std::string::npos, "obj: chybejici soubor - hlaska uvede cestu");
    }

}

namespace GLibppTests
{

    void runObjLoaderTests()
    {
        testPositionsOnly();
        testUvSameIndex();
        testUvSplit();
        testUvForms();
        testTextFormat();
        testErrors();
        testDisk();
    }

}
