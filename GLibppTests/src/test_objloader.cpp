// ObjLoader: pozice, facy a texturovaci souradnice (vt) podle kontraktu v
// ObjLoader.h (backlog Funkce-13).

#include <cmath>
#include <stdexcept>
#include <string>

#include "ObjLoader.h"

#include "TestRunner.h"

using GLibpp::Assets::ObjLoader;
using GLibpp::Geometry::Mesh;
using GLibppTests::check;

namespace {

    bool near(float a, float b) { return std::fabs(a - b) < 1e-6f; }

    bool throws(const std::string& text)
    {
        try { (void)ObjLoader::LoadFromString(text); }
        catch (const std::runtime_error&) { return true; }
        return false;
    }

    // UV vrcholu i, jak ho Mesh nese
    float u(const Mesh& m, size_t i) { return m.getUVBuffer()[2 * i]; }
    float v(const Mesh& m, size_t i) { return m.getUVBuffer()[2 * i + 1]; }

    void testPositionsOnly()
    {
        const Mesh m = ObjLoader::LoadFromString(
            "# ctverec\n"
            "v 0 0 0\nv 1 0 0\nv 1 1 0\nv 0 1 0\n"
            "vt 0.5 0.5\n"           // vt bez odkazu z facu se ignoruje
            "f 1 2 3 4\n");
        check(m.getVertexBuffer().size() == 4, "obj: bez vt ve facech zustanou 4 vrcholy");
        check(m.getIndexBuffer().size() == 6, "obj: ctyruhelnik se rozpadne na 2 trojuhelniky");
        check(m.getUVBuffer().empty(), "obj: facy bez vt -> Mesh bez UV");
        const auto& ix = m.getIndexBuffer();
        check(ix[0] == 0 && ix[1] == 1 && ix[2] == 2 && ix[3] == 0 && ix[4] == 2 && ix[5] == 3,
            "obj: fan triangulace z prvniho vrcholu");
    }

    void testUvSameIndex()
    {
        // export terenu: vt k pozici se stejnym indexem
        const Mesh m = ObjLoader::LoadFromString(
            "v 0 0 0\nv 1 0 0\nv 0 1 0\n"
            "vt 0 0\nvt 1 0.25\nvt 0 1\n"
            "f 1/1 2/2 3/3\n");
        check(m.getVertexBuffer().size() == 3 && m.getUVBuffer().size() == 6,
            "obj vt: stejne indexy v a vt -> 3 vrcholy, kazdy s UV");
        const auto& ix = m.getIndexBuffer();
        check(ix.size() == 3 && ix[0] == 0 && ix[1] == 1 && ix[2] == 2, "obj vt: stejne indexy -> poradi vrcholu jako v souboru");
        check(near(u(m, 1), 1.0f) && near(v(m, 1), 0.75f), "obj vt: v se otoci (OBJ ma v = 0 dole, Mesh nahore)");
        check(near(v(m, 0), 1.0f) && near(v(m, 2), 0.0f), "obj vt: v = 0 -> 1 a v = 1 -> 0");
    }

    void testUvSplit()
    {
        // jedna pozice se dvema ruznymi UV (sev textury) a vt v jinem poradi nez v
        const Mesh m = ObjLoader::LoadFromString(
            "v 0 0 0\nv 1 0 0\nv 0 1 0\nv 1 1 0\n"
            "vt 0.1 0.1\nvt 0.2 0.2\nvt 0.3 0.3\nvt 0.4 0.4\n"
            "f 1/4 2/3 3/2\n"
            "f 2/1 4/3 3/2\n");
        const auto& pos = m.getVertexBuffer();
        const auto& ix = m.getIndexBuffer();
        check(ix.size() == 6, "obj vt: 2 trojuhelniky");
        check(pos.size() == 5, "obj vt: dvojice (v, vt) jsou vrcholy - 5 ruznych dvojic, ne 4 pozice (ma "
            + std::to_string(pos.size()) + ")");
        check(m.getUVBuffer().size() == 2 * pos.size(), "obj vt: UV pro kazdy vrchol");

        // kazdy roh musi nest presne svou pozici a svuj vt
        struct Want { float x, y, uu; };
        const Want want[6] = { {0,0,0.4f}, {1,0,0.3f}, {0,1,0.2f}, {1,0,0.1f}, {1,1,0.3f}, {0,1,0.2f} };
        bool allMatch = true;
        for (size_t k = 0; k < 6; ++k) {
            const size_t i = ix[k];
            allMatch = allMatch && near(pos[i].x, want[k].x) && near(pos[i].y, want[k].y)
                && near(u(m, i), want[k].uu) && near(v(m, i), 1.0f - want[k].uu);
        }
        check(allMatch, "obj vt: kazdy roh nese svou pozici i svuj vt (zadne smichani)");
        check(ix[2] == ix[5], "obj vt: stejna dvojice (v, vt) se sdili, nezdvoji se");
        check(ix[1] != ix[3], "obj vt: stejna pozice s jinym vt je jiny vrchol");
    }

    void testUvForms()
    {
        // "v/vt/vn" a zaporne indexy
        const Mesh m = ObjLoader::LoadFromString(
            "v 0 0 0\nv 1 0 0\nv 0 1 0\n"
            "vt 0 0\nvt 1 0\nvt 0 1\n"
            "vn 0 0 1\n"
            "f -3/-3/1 -2/-2/1 -1/-1/1\n");
        check(m.getVertexBuffer().size() == 3 && m.getUVBuffer().size() == 6, "obj vt: tvar v/vt/vn a zaporne indexy");

        const Mesh one = ObjLoader::LoadFromString("v 0 0 0\nv 1 0 0\nv 0 1 0\nvt 0.5\nvt 1\nvt 0\nf 1/1 2/2 3/3\n");
        check(near(u(one, 0), 0.5f) && near(v(one, 0), 1.0f), "obj vt: chybejici v je 0 (po otoceni 1)");

        const Mesh n = ObjLoader::LoadFromString("v 0 0 0\nv 1 0 0\nv 0 1 0\nvn 0 0 1\nf 1//1 2//1 3//1\n");
        check(n.getUVBuffer().empty(), "obj: tvar v//vn je bez UV");
    }

    void testErrors()
    {
        check(throws("v 0 0 0\nv 1 0 0\nv 0 1 0\nvt 0 0\nf 1/1 2 3\n"), "obj vt: vt jen u nekterych rohu facu je chyba");
        check(throws("v 0 0 0\nv 1 0 0\nv 0 1 0\nvt 0 0\nf 1/1 2/1 3/1\nf 1 2 3\n"), "obj vt: smichane facy s vt a bez nej jsou chyba");
        check(throws("v 0 0 0\nv 1 0 0\nv 0 1 0\nvt 0 0\nf 1/2 2/1 3/1\n"), "obj vt: index vt mimo nactene vt je chyba");
        check(throws("v 0 0 0\nv 1 0 0\nv 0 1 0\nf 1/1 2/1 3/1\n"), "obj vt: odkaz na vt, kdyz zadne neni, je chyba");
        check(throws("v 0 0 0\nv 1 0 0\nv 0 1 0\nf 1 2 4\n"), "obj: index pozice mimo nactene vrcholy je chyba");
        check(throws("v 0 0 0\nv 1 0 0\nf 1 2\n"), "obj: fac se 2 vrcholy je chyba");
        check(throws("# nic\n"), "obj: bez geometrie je chyba");
    }

}

namespace GLibppTests {

    void runObjLoaderTests()
    {
        testPositionsOnly();
        testUvSameIndex();
        testUvSplit();
        testUvForms();
        testErrors();
    }

}
