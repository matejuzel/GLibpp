// MeshFactory: degenerovane vstupy, integrita index bufferu a orientace
// trojuhelniku (konvence z Mesh.h, backlog Chyba-8).
//
// Pozn.: chyba 7 z docs/analyzy/2026-08-07-codebase.md se nedala "nejdriv otestovat a pak opravit" -
// pri size == 0 podteklo "size - 1" na 4 miliardy iteraci, takze test by se zasekl
// a snedl pamet, misto aby selhal. Ochrany proto vznikly zaroven s temito testy.

#include <cmath>
#include <string>

#include "MeshFactory.h"
#include "Mtx4.h"

#include "TestRunner.h"

using GLibpp::Geometry::Mesh;
using GLibpp::Geometry::MeshFactory;

namespace {

    // Rasterizer smi predpokladat, ze indexy miri do vertex bufferu a jdou po trojicich
    void checkMeshIntegrity(const Mesh& msh, const std::string& label)
    {
        const size_t vertexCount = msh.getVertexBuffer().size();
        const auto& indices = msh.getIndexBuffer();

        GLibppTests::check(indices.size() % 3 == 0,
            label + ": index buffer je nasobek 3 (ma " + std::to_string(indices.size()) + ")");

        size_t outOfRange = 0;
        for (uint32_t i : indices)
            if (i >= vertexCount) ++outOfRange;

        GLibppTests::check(outOfRange == 0,
            label + ": vsechny indexy miri do vertex bufferu (mimo: " + std::to_string(outOfRange) + ")");
    }

    // ---- orientace trojuhelniku ----
    // Konvence (Mesh.h): lic je tam, kam miri normala (B - A) x (C - A).

    struct Facing {
        size_t front = 0;       // normala miri pozadovanym smerem
        size_t back = 0;        // normala miri opacne
        size_t degenerate = 0;  // nulova plocha (napr. poly koule) - smer nema
    };

    // Uzavrene konvexni teleso: lic kazdeho trojuhelniku ma mirit od stredu.
    Facing facingAwayFrom(const Mesh& msh, float cx, float cy, float cz)
    {
        Facing f;
        const auto& v = msh.getVertexBuffer();
        const auto& idx = msh.getIndexBuffer();

        for (size_t i = 0; i + 2 < idx.size(); i += 3)
        {
            const auto& a = v[idx[i]];
            const auto& b = v[idx[i + 1]];
            const auto& c = v[idx[i + 2]];

            const float abx = b.x - a.x, aby = b.y - a.y, abz = b.z - a.z;
            const float acx = c.x - a.x, acy = c.y - a.y, acz = c.z - a.z;
            const float nx = aby * acz - abz * acy;
            const float ny = abz * acx - abx * acz;
            const float nz = abx * acy - aby * acx;

            // degenerovany = plocha zanedbatelna proti delkam hran (relativne,
            // aby kriterium nezaviselo na velikosti telesa)
            const float lenAB = std::sqrt(abx * abx + aby * aby + abz * abz);
            const float lenAC = std::sqrt(acx * acx + acy * acy + acz * acz);
            if (std::sqrt(nx * nx + ny * ny + nz * nz) <= 1e-5f * lenAB * lenAC) { ++f.degenerate; continue; }

            // od stredu telesa k tezisti trojuhelniku
            const float ox = (a.x + b.x + c.x) / 3.0f - cx;
            const float oy = (a.y + b.y + c.y) / 3.0f - cy;
            const float oz = (a.z + b.z + c.z) / 3.0f - cz;

            if (nx * ox + ny * oy + nz * oz > 0.0f) ++f.front; else ++f.back;
        }
        return f;
    }

    // Plochy utvar v rovine XY (i vyskova mapa nad ni): lic ma mirit k +Z.
    Facing facingPlusZ(const Mesh& msh)
    {
        Facing f;
        const auto& v = msh.getVertexBuffer();
        const auto& idx = msh.getIndexBuffer();

        for (size_t i = 0; i + 2 < idx.size(); i += 3)
        {
            const auto& a = v[idx[i]];
            const auto& b = v[idx[i + 1]];
            const auto& c = v[idx[i + 2]];
            const float nz = (b.x - a.x) * (c.y - a.y) - (b.y - a.y) * (c.x - a.x);

            if (std::fabs(nz) < 1e-7f) ++f.degenerate;
            else if (nz > 0.0f) ++f.front;
            else ++f.back;
        }
        return f;
    }

    std::string facingText(const Facing& f)
    {
        return "lic " + std::to_string(f.front) + ", rub " + std::to_string(f.back)
            + ", degenerovanych " + std::to_string(f.degenerate);
    }

    void checkOutward(const Mesh& msh, const std::string& label)
    {
        const Facing f = facingAwayFrom(msh, 0.0f, 0.0f, 0.0f);
        GLibppTests::check(f.front > 0 && f.back == 0,
            label + ": vsechny trojuhelniky maji lic ven (" + facingText(f) + ")");
    }

    void checkFacesPlusZ(const Mesh& msh, const std::string& label)
    {
        const Facing f = facingPlusZ(msh);
        GLibppTests::check(f.front > 0 && f.back == 0 && f.degenerate == 0,
            label + ": vsechny trojuhelniky maji lic k +Z (" + facingText(f) + ")");
    }

    void testOrientation()
    {
        using GLibppTests::check;

        // uzavrena telesa se stredem v pocatku
        checkOutward(MeshFactory::CreateCube(2.0f), "CreateCube");
        checkOutward(MeshFactory::CreateSphere(1.5f, 12), "CreateSphere(12)");
        checkOutward(MeshFactory::CreateSphere(500.0f, 24), "CreateSphere(24), polomer 500");
        checkOutward(MeshFactory::CreateCylinder(1.0f, 3.0f, 12), "CreateCylinder(12)");
        checkOutward(MeshFactory::CreateIcosan(1.0f), "CreateIcosan");
        checkOutward(MeshFactory::CreateIcosphere(1.0f, 2), "CreateIcosphere(2)");

        // ploche utvary v rovine XY
        checkFacesPlusZ(MeshFactory::CreateQuad(2.0f), "CreateQuad");
        checkFacesPlusZ(MeshFactory::CreateQuadFrame(2.0f, 0.2f), "CreateQuadFrame");
        checkFacesPlusZ(MeshFactory::CreateTriangle(1.0f), "CreateTriangle");
        checkFacesPlusZ(MeshFactory::CreateGrid(5, 0.0f), "CreateGrid(5)");
        checkFacesPlusZ(MeshFactory::CreateGridWave(6, 0.4f, 1.0f, 1.0f), "CreateGridWave(6)");
        checkFacesPlusZ(MeshFactory::CreateGridHeightmap(9, 2.0f, 3.0f, 1234u, 0.0f, 0.0f, 1.0f),
            "CreateGridHeightmap(9)");

        // co slibuji komentare u Mesh::applyTransformation a Mesh::flipFaces
        {
            Mesh moved = MeshFactory::CreateCube(2.0f);
            moved.applyTransformation(Mtx4::Translation(5.0f, -3.0f, 2.0f) * Mtx4::RotationX(0.9f) * Mtx4::Scaling(2.0f, 0.5f, 3.0f));
            const Facing f = facingAwayFrom(moved, 5.0f, -3.0f, 2.0f);
            check(f.front == 12 && f.back == 0,
                "orientace: rotace, posun a kladne meritko lic nemeni (" + facingText(f) + ")");
        }
        {
            Mesh flipped = MeshFactory::CreateCube(2.0f);
            flipped.flipFaces();
            const Facing f = facingAwayFrom(flipped, 0.0f, 0.0f, 0.0f);
            check(f.front == 0 && f.back == 12,
                "orientace: flipFaces prohodi lic a rub vsech trojuhelniku (" + facingText(f) + ")");
        }
        {
            Mesh mirrored = MeshFactory::CreateCube(2.0f);
            mirrored.applyTransformation(Mtx4::Scaling(-1.0f, 1.0f, 1.0f));
            const Facing f = facingAwayFrom(mirrored, 0.0f, 0.0f, 0.0f);
            check(f.front == 0 && f.back == 12,
                "orientace: zrcadleni lic a rub prohodi, jak upozornuje komentar (" + facingText(f) + ")");
        }
    }

}

namespace GLibppTests {

    void runMeshFactoryTests()
    {
        section("MeshFactory - orientace trojuhelniku");
        testOrientation();

        section("MeshFactory - degenerovane vstupy");

        // Kdyby chybela ochrana, tyhle dva radky se nedobehnou (OOM smycka)
        const Mesh emptyWave = MeshFactory::CreateGridWave(0, 0.2f, 0.0f, 0.05f);
        check(emptyWave.getVertexBuffer().empty() && emptyWave.getIndexBuffer().empty(),
            "CreateGridWave(0) vraci prazdny mesh a nezasekne se");

        const Mesh emptyGrid = MeshFactory::CreateGrid(0, 0.0f);
        check(emptyGrid.getVertexBuffer().empty() && emptyGrid.getIndexBuffer().empty(),
            "CreateGrid(0) vraci prazdny mesh a nezasekne se");

        const Mesh onePointGrid = MeshFactory::CreateGrid(1, 0.0f);
        check(onePointGrid.getIndexBuffer().empty(),
            "CreateGrid(1) nema co triangulovat");

        const Mesh degenerateCylinder = MeshFactory::CreateCylinder(1.0f, 1.0f, 0);
        check(degenerateCylinder.getVertexBuffer().empty(),
            "CreateCylinder(segments = 0) vraci prazdny mesh");

        section("MeshFactory - rozmery a integrita");

        // 4x4 vrcholy = 3x3 quadu = 18 trojuhelniku = 54 indexu
        const Mesh wave4 = MeshFactory::CreateGridWave(4, 0.2f, 0.0f, 0.05f);
        check(wave4.getVertexBuffer().size() == 16,
            "CreateGridWave(4) ma 16 vrcholu (ma " + std::to_string(wave4.getVertexBuffer().size()) + ")");
        check(wave4.getIndexBuffer().size() == 54,
            "CreateGridWave(4) ma 54 indexu (ma " + std::to_string(wave4.getIndexBuffer().size()) + ")");

        checkMeshIntegrity(wave4, "CreateGridWave(4)");
        checkMeshIntegrity(MeshFactory::CreateCube(1.0f), "CreateCube");
        checkMeshIntegrity(MeshFactory::CreateCylinder(1.0f, 2.0f, 16), "CreateCylinder(16)");
        checkMeshIntegrity(MeshFactory::CreateSphere(1.0f, 16), "CreateSphere(16)");
        checkMeshIntegrity(MeshFactory::CreateIcosphere(1.0f, 2), "CreateIcosphere(2)");

        section("MeshFactory - UpdateGridWave");

        // in-place update nesmi menit velikosti a pri nesouhlasnem size nesmi nic delat
        Mesh wave = MeshFactory::CreateGridWave(8, 0.2f, 0.0f, 0.05f);
        const size_t vertexCountBefore = wave.getVertexBuffer().size();
        const float zBefore = wave.getVertexBuffer()[10].z;

        MeshFactory::UpdateGridWave(wave, 8, 0.2f, 3.0f, 0.05f);
        check(wave.getVertexBuffer().size() == vertexCountBefore,
            "UpdateGridWave nemeni velikost vertex bufferu");
        check(!nearlyEqual(wave.getVertexBuffer()[10].z, zBefore),
            "UpdateGridWave se spravnym size zmeni vysku vlny");

        const float zAfter = wave.getVertexBuffer()[10].z;
        MeshFactory::UpdateGridWave(wave, 9, 0.2f, 6.0f, 0.05f); // nesouhlasny size
        check(nearlyEqual(wave.getVertexBuffer()[10].z, zAfter),
            "UpdateGridWave s nesouhlasnym size mesh nechava byt");
    }

}
