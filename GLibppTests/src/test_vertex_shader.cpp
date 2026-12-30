// Hladke osvetleni (Funkce-1) a vertex shadery (Funkce-22): normaly vrcholu od
// meshe az po pixel, zakriveni Zeme a jeho dopad na odrezani mimo pohled.
//
// Ocekavane hodnoty pocita test sam: normalu koule z rovnice koule, normalu
// podlahy z mista, kam pixel miri, a zakrivenou scenu tim, ze vrcholy ohne
// dopredu a nakresli je vychozim shaderem.

#define NOMINMAX          // jinak makra min/max z windows.h rozbiji std::min/std::max
#include <windows.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <limits>
#include <string>
#include <vector>

#include "Contract.h"
#include "GuardedBackendDIB.h"
#include "DrawCommand.h"
#include "DrawListSubmit.h"
#include "MeshFactory.h"
#include "MeshModifier.h"
#include "MeshResidency.h"
#include "ResourceManager.h"

#include "VertexEarthCurvature.h"
#include "TestRunner.h"

namespace
{

    namespace Assets = GLibpp::Assets;
    namespace Core = GLibpp::Core;
    namespace Geometry = GLibpp::Geometry;
    namespace Render = GLibpp::Render;
    using Assets::FragmentShaderId;
    using Assets::VertexProgram;
    constexpr const VertexProgram* kTransform = &Assets::kVertexProgram<Assets::VertexTransform>;
    constexpr const VertexProgram* kEarth = &Assets::kVertexProgram<VertexEarthCurvature>;

    void setBend(Render::DrawingState& drawingState, float bend)
    {
        unsigned char params[Assets::kMaxVertexParams] = {};
        std::memcpy(params, &bend, sizeof(bend));
        drawingState.setVertexParams(kEarth, params);
    }

    // shader, ktery nerekne, kam az posouva: objekt pod zaberem zvedne o 40
    struct VertexLift
    {
        // kdyby je dostal jiny shader, pozna se to
        struct Params
        {
            float nothing = 7.0f;
        };

        struct Block
        {
            float clipUp[4];
        };

        static Block prepare(const Params&, const Mtx4&, const Mtx4& projection) noexcept
        {
            const Vec4 c = projection * Vec4(0.0f, 40.0f, 0.0f, 0.0f);
            return { { c.x, c.y, c.z, c.w } };
        }

        static Assets::VertexPosition position(const Assets::VertexInput& in, const Assets::VertexUniforms& uni, const Block& b) noexcept
        {
            Assets::VertexPosition p = Assets::VertexTransform::position(in, uni, {});
            p.clipX += b.clipUp[0];
            p.clipY += b.clipUp[1];
            p.clipZ += b.clipUp[2];
            p.clipW += b.clipUp[3];
            p.viewY += 40.0f;
            return p;
        }
        static constexpr const char* kName = "zdvih";
        static constexpr const Assets::GlslFile* kGlsl = nullptr;
        static constexpr const Assets::DxilVertexProgram* kHlsl = nullptr;
    };
    using Geometry::MeshData;
    using Geometry::MeshFactory;
    using Geometry::MeshModifier;
    using GLibppTests::check;

    constexpr uint32_t W = 320, H = 240;
    const Core::Color kGray(200, 200, 200);

    // ohnisko 1,5 x 2, near 1, far 33 (stejny tvar jako Mtx4::Perspective)
    Mtx4 projection()
    {
        return Mtx4(1.5f, 0.0f, 0.0f, 0.0f,
                    0.0f, 2.0f, 0.0f, 0.0f,
                    0.0f, 0.0f, -1.0625f, -2.0625f,
                    0.0f, 0.0f, -1.0f, 0.0f);
    }

    // sklopeni pohledu (cos 0,8, sin 0,6): smer nahoru pak neni osa Y kamery
    Mtx4 tilted()
    {
        return Mtx4(1.0f, 0.0f, 0.0f, 0.0f,
                    0.0f, 0.8f, -0.6f, 0.0f,
                    0.0f, 0.6f, 0.8f, 0.0f,
                    0.0f, 0.0f, 0.0f, 1.0f);
    }

    struct Stage
    {
        Render::GuardedBackendDIB backend;
        Assets::ResourceManager resources;
        Render::DrawingState drawingState;

        Stage()
        {
            drawingState = backend.createDrawingState();
            drawingState.framebufferHandle = backend.targetCreate(Render::RenderTargetDescriptor::FramebufferRGBA32bit(W, H));
            drawingState.depthbufferHandle = backend.targetCreate(Render::RenderTargetDescriptor::Depthbuffer32F(W, H));
            drawingState.setViewport({ 0, 0, W, H });
            drawingState.setProjection(projection());
        }

        // obraz jednoho meshe; 0 = pozadi
        std::vector<uint32_t> draw(const MeshData& mesh, const Mtx4& model, FragmentShaderId shader,
                                   const VertexProgram* vertexShader = kTransform)
        {
            const Assets::MeshHandle h = resources.meshRegister(MeshData(mesh));
            backend.meshRegister(h, resources.meshGet(h));
            drawingState.clearColor = Core::Color(0, 0, 0, 0);
            backend.clear(drawingState);
            drawingState.fragmentShader = shader;
            drawingState.vertexShader = vertexShader;
            backend.drawMesh(drawingState, h, model, kGray, false);
            const uint32_t* fb = backend.targetGet(drawingState.framebufferHandle).framebuffer;
            return std::vector<uint32_t>(fb, fb + size_t(W) * H);
        }
    };

    int red(uint32_t p)
    {
        return int((p >> 16) & 0xFF);
    }

    // jas sede plochy s danym cos(N, L)
    double brightness(double cosine)
    {
        return 200.0 * (0.2 + 0.8 * std::clamp(cosine, 0.0, 1.0));
    }

    struct N3
    {
        double x, y, z;
    };

    N3 normalOf(const MeshData& m, size_t v)
    {
        return { m.normals[3 * v], m.normals[3 * v + 1], m.normals[3 * v + 2] };
    }

    double distance(const N3& a, const N3& b)
    {
        return std::fabs(a.x - b.x) + std::fabs(a.y - b.y) + std::fabs(a.z - b.z);
    }

    // nejvetsi odchylka normal vrcholu od smeru z pocatku
    double worstRadial(const MeshData& m)
    {
        double worst = 0.0;
        for (size_t v = 0; v < m.positions.size(); ++v)
        {
            const Vec4& p = m.positions[v];
            const double l = std::sqrt(double(p.x) * p.x + double(p.y) * p.y + double(p.z) * p.z);
            worst = std::max(worst, distance(normalOf(m, v), { p.x / l, p.y / l, p.z / l }));
        }
        return worst;
    }

    void testSmoothNormals()
    {
        MeshData ball = MeshFactory::CreateIcosphere(2.0f, 2);
        const size_t ballVertices = ball.positions.size();
        MeshModifier::SmoothNormals(ball);
        check(ball.isValid() && ball.normals.size() == ball.positions.size() * 3 && ball.positions.size() == ballVertices,
            "normaly: koule ma tri slozky na vrchol a zadny vrchol navic");
        check(worstRadial(ball) < 0.02, "normaly: na kouli miri od stredu (odchylka " + std::to_string(worstRadial(ball)) + ")");

        // sev a poly UV koule: ruzne vrcholy v jednom bode musi dat jednu normalu
        MeshData uvBall = MeshFactory::CreateSphere(1.0f, 24);
        MeshModifier::SmoothNormals(uvBall, 60.0f);
        double seam = 0.0;
        for (uint32_t r = 1; r < 24; ++r)
        {
            seam = std::max(seam, distance(normalOf(uvBall, r * 25), normalOf(uvBall, r * 25 + 24)));
        }
        check(seam < 1e-3, "normaly: na svu koule neni hrana (rozdil " + std::to_string(seam) + ")");

        // krychle: hrany 90 stupnu zustanou ostre, s vetsim uhlem se vyhladi
        MeshData cube = MeshFactory::CreateCube(2.0f), roundCube = cube;
        MeshModifier::SmoothNormals(cube);
        bool axis = cube.isValid() && cube.positions.size() == 24;
        for (size_t v = 0; v < cube.positions.size(); ++v)
        {
            const N3 n = normalOf(cube, v);
            axis = axis && std::fabs(std::max({ std::fabs(n.x), std::fabs(n.y), std::fabs(n.z) }) - 1.0) < 1e-5;
        }
        check(axis, "normaly: krychle ma 24 vrcholu, kazdy s normalou sve steny");
        MeshModifier::SmoothNormals(roundCube, 100.0f);
        check(roundCube.positions.size() == 8 && worstRadial(roundCube) < 1e-3,
            "normaly: uhel nad 90 stupnu krychli vyhladi - normaly do rohu, bez ohledu na deleni sten na trojuhelniky");

        // valec: podstavy rovne, plast po obvodu, hrana mezi nimi ostra
        MeshData cylinder = MeshFactory::CreateCylinder(1.0f, 2.0f, 16);
        cylinder.customCount = 2;
        cylinder.colors.clear();
        for (size_t v = 0; v < cylinder.positions.size(); ++v)
        {
            // hodnoty podle polohy: kopie vrcholu je musi mit stejne
            cylinder.custom.push_back(cylinder.positions[v].x);
            cylinder.custom.push_back(cylinder.positions[v].y);
            cylinder.colors.push_back(uint32_t(int(cylinder.positions[v].y * 100.0f) + 1000));
        }
        const size_t originalCount = cylinder.positions.size();
        MeshModifier::SmoothNormals(cylinder);
        bool copied = cylinder.isValid() && cylinder.positions.size() > originalCount;
        for (size_t v = 0; copied && v < cylinder.positions.size(); ++v)
        {
            copied = cylinder.custom[2 * v] == cylinder.positions[v].x && cylinder.custom[2 * v + 1] == cylinder.positions[v].y
                && cylinder.colors[v] == uint32_t(int(cylinder.positions[v].y * 100.0f) + 1000);
        }
        check(copied, "SmoothNormals: zdvojeny vrchol ma i barvu a vlastni hodnoty");
        double worst = 0.0;
        bool capsKept = true;
        for (size_t c = 0; c < cylinder.indices.size(); ++c)
        {
            const size_t v = cylinder.indices[c];
            const Vec4& p = cylinder.positions[v];
            const bool cap = c < 2 * 16 * 3;   // MeshFactory: nejdriv horni a dolni podstava
            const N3 expected = cap ? N3{ 0.0, p.y > 0.0f ? 1.0 : -1.0, 0.0 } : N3{ p.x, 0.0, p.z };
            worst = std::max(worst, distance(normalOf(cylinder, v), expected));
            capsKept = capsKept && std::fabs(std::fabs(p.y) - 1.0f) < 1e-6f;
        }
        check(cylinder.isValid() && worst < 2e-3 && capsKept, "normaly: valec ma rovne podstavy a obly plast (odchylka " + std::to_string(worst) + ")");

        // UV zdvojeneho vrcholu: dve steny strechy se sdilenym hrebenem
        MeshData roof;
        roof.positions = { Vec4(-1, 0, 0, 1), Vec4(0, 1, 0, 1), Vec4(0, 1, -1, 1), Vec4(1, 0, 0, 1) };
        roof.indices = { 0, 1, 2, 1, 3, 2 };
        roof.uvs = { 0.0f, 0.0f, 0.5f, 0.25f, 0.75f, 1.0f, 1.0f, 0.0f };
        const MeshData before = roof;
        MeshModifier::SmoothNormals(roof);
        bool same = roof.isValid() && roof.positions.size() == 6;
        for (size_t c = 0; same && c < roof.indices.size(); ++c)
        {
            const uint32_t a = roof.indices[c], b = before.indices[c];
            same = roof.uvs[2 * a] == before.uvs[2 * b] && roof.uvs[2 * a + 1] == before.uvs[2 * b + 1]
                && roof.positions[a].x == before.positions[b].x && roof.positions[a].z == before.positions[b].z;
        }
        check(same, "normaly: zdvojeny vrchol si nese polohu i UV puvodniho");

        MeshData empty;
        MeshModifier::SmoothNormals(empty);
        check(empty.isValid() && empty.normals.empty(), "normaly: prazdny mesh zustane prazdny a platny");
    }

    void testMeshDataNormals()
    {
        MeshData m = MeshFactory::CreateQuad(2.0f);
        m.normals.assign(12, 0.0f);
        check(m.isValid(), "MeshData: tri slozky normaly na vrchol jsou platne");
        m.normals.pop_back();
        check(!m.isValid(), "MeshData: jina delka normal je neplatna");

        // sikma plocha: normala po transformaci musi byt kolma na transformovany trojuhelnik
        for (const bool mirrored : { false, true })
        {
            MeshData t;
            t.positions = { Vec4(0, 0, 0, 1), Vec4(1, 0, -1, 1), Vec4(0, 1, -2, 1) };
            t.indices = { 0, 1, 2 };
            MeshModifier::SmoothNormals(t);
            t.applyTransformation(Mtx4::Translation(5.0f, 6.0f, 7.0f) * tilted() * Mtx4::Scaling(mirrored ? -2.0f : 2.0f, 1.0f, 5.0f));
            MeshData expected = t;
            MeshModifier::SmoothNormals(expected);
            check(distance(normalOf(t, 1), normalOf(expected, 1)) < 1e-4,
                std::string("MeshData: normala zustane kolma i pri nestejnem meritku") + (mirrored ? " a zrcadleni" : ""));
            t.flipFaces();
            MeshModifier::SmoothNormals(expected = t);
            check(distance(normalOf(t, 1), normalOf(expected, 1)) < 1e-4, "MeshData: flipFaces otoci i normaly");
        }
    }

    void testResidencyNormals()
    {
        Assets::ResourceManager res;
        MeshData smooth = MeshFactory::CreateIcosphere(1.0f, 0);
        MeshModifier::SmoothNormals(smooth);
        const Assets::MeshHandle plain = res.meshRegister(MeshFactory::CreateCube(1.0f));
        const Assets::MeshHandle first = res.meshRegister(MeshData(smooth)), second = res.meshRegister(MeshData(smooth));

        Render::MeshResidency r;
        for (const auto h : { plain, first, second })
        {
            r.add(h, res.meshGet(h));
        }
        check(r.find(plain)->normalOffset == Render::MeshRange::kNoNormals && r.find(first)->normalOffset == 0
            && r.find(second)->normalOffset == smooth.positions.size() && r.normals().size() == 2 * smooth.normals.size(),
            "ulozeni meshu: normaly maji misto jen u meshu, ktere je maji");

        MeshData changed = smooth;
        changed.flipFaces();
        (void)r.update(second, changed);
        check(r.normals()[0] == smooth.normals[0] && r.normals()[smooth.normals.size()] == changed.normals[0],
            "ulozeni meshu: update prepise normaly sveho meshe a jineho ne");
    }

    void testSmoothShading()
    {
        // koule se stredem (0, 0, -6), polomer 2: normala v pixelu z pruseciku paprsku
        MeshData ball = MeshFactory::CreateIcosphere(2.0f, 2);
        const Mtx4 model = Mtx4::Translation(0.0f, 0.0f, -6.0f);
        Stage flatStage;
        const std::vector<uint32_t> flat = flatStage.draw(ball, model, FragmentShaderId::Lambert);
        const std::vector<uint32_t> missing = flatStage.draw(ball, model, FragmentShaderId::SmoothLambert);
        MeshModifier::SmoothNormals(ball);
        Stage s;
        const std::vector<uint32_t> smooth = s.draw(ball, model, FragmentShaderId::SmoothLambert);

        double worstSmooth = 0.0, worstFlat = 0.0;
        int inside = 0, differs = 0;
        for (uint32_t y = 0; y < H; ++y)
        {
            for (uint32_t x = 0; x < W; ++x)
            {
                const size_t i = size_t(y) * W + x;
                if (std::abs(red(flat[i]) - red(missing[i])) > 1)
                {
                    ++differs;
                }
                const double rx = ((x + 0.5) / W * 2.0 - 1.0) / 1.5, ry = (1.0 - (y + 0.5) / H * 2.0) / 2.0;
                // paprsek t * (rx, ry, -1) proti kouli
                const double a = rx * rx + ry * ry + 1.0, disc = 36.0 - a * (36.0 - 4.0);
                if (disc < 1.5)
                {
                    continue;   // u okraje je sit znatelne mensi nez koule
                }
                const double t = (6.0 - std::sqrt(disc)) / a;
                const double expected = brightness((6.0 - t) / 2.0);
                ++inside;
                worstSmooth = std::max(worstSmooth, std::fabs(red(smooth[i]) - expected));
                worstFlat = std::max(worstFlat, std::fabs(red(flat[i]) - expected));
            }
        }
        check(inside > 5000 && worstSmooth < 5.0, "hladke osvetleni: koule ma jas podle rovnice koule (nejvetsi odchylka " + std::to_string(worstSmooth) + ")");
        check(worstFlat > 10.0, "hladke osvetleni: plochy Lambert se od koule lisi znatelne vic, test je prukazny (" + std::to_string(worstFlat) + ")");
        check(differs == 0, "hladke osvetleni: mesh bez normal vypada jako s plochym Lambertem");

        // Podlaha pres near rovinu, normala se podel ni meni linearne: overi
        // perspektivni interpolaci i normaly vrcholu vzniklych orezem.
        MeshData floor;
        floor.positions = { Vec4(-8, -1, 4, 1), Vec4(8, -1, 4, 1), Vec4(8, -1, -12, 1), Vec4(-8, -1, -12, 1) };
        floor.indices = { 0, 1, 2, 2, 3, 0 };
        const N3 nearNormal{ 0.0, 0.6, 0.8 }, farNormal{ 0.0, 1.0, 0.0 };
        for (const N3& n : { nearNormal, nearNormal, farNormal, farNormal })
        {
            floor.normals.insert(floor.normals.end(), { float(n.x), float(n.y), float(n.z) });
        }
        const std::vector<uint32_t> image = s.draw(floor, Mtx4::Identity(), FragmentShaderId::SmoothLambert);
        double worst = 0.0;
        int rows = 0;
        for (uint32_t y = 0; y < H; ++y)
        {
            const uint32_t p = image[size_t(y) * W + W / 2];
            if (p == 0)
            {
                continue;
            }
            const double z = -2.0 / ((y + 0.5) / H * 2.0 - 1.0);   // -1 = 2 y / -z
            const double k = (4.0 - z) / 16.0;
            const N3 n{ 0.0, 0.6 + 0.4 * k, 0.8 - 0.8 * k };
            worst = std::max(worst, std::fabs(red(p) - brightness(n.z / std::sqrt(n.y * n.y + n.z * n.z))));
            ++rows;
        }
        check(rows > 80 && worst < 1.6, "hladke osvetleni: normala se interpoluje podle mista na podlaze, i po orezu (odchylka " + std::to_string(worst) + ")");

        // Vrchol s nulovou normalou pouzije plochou.
        for (float& n : floor.normals)
        {
            n = 0.0f;
        }
        const auto zero = s.draw(floor, tilted(), FragmentShaderId::SmoothLambert);
        const auto flatFloor = s.draw(floor, tilted(), FragmentShaderId::Lambert);
        int wrong = 0;
        for (size_t i = 0; i < zero.size(); ++i)
        {
            if (std::abs(red(zero[i]) - red(flatFloor[i])) > 1)
            {
                ++wrong;
            }
        }
        check(wrong == 0 && std::count(zero.begin(), zero.end(), 0u) < int(zero.size()), "hladke osvetleni: nulova normala = plocha normala trojuhelniku");

        // Nestejne meritko, otoceni a zrcadleni v modelu: na jemne siti se
        // hladke osvetleni lisi od plocheho jen o plosky.
        MeshData fine = MeshFactory::CreateIcosphere(1.0f, 4);
        MeshModifier::SmoothNormals(fine);
        for (const float mirror : { 1.0f, -1.0f })
        {
            const Mtx4 stretched = model * tilted() * Mtx4::Scaling(mirror * 2.0f, 0.5f, 1.0f);
            const auto a = s.draw(fine, stretched, FragmentShaderId::SmoothLambert);
            const auto b = s.draw(fine, stretched, FragmentShaderId::Lambert);
            double sum = 0.0;
            int n = 0;
            for (size_t i = 0; i < a.size(); ++i)
            {
                if (b[i] != 0)
                {
                    sum += std::abs(red(a[i]) - red(b[i]));
                    ++n;
                }
            }
            check(n > 1000 && sum / n < 4.0, std::string("hladke osvetleni: protazena koule sviti jako jeji plosky")
                + (mirror < 0.0f ? " i zrcadlena" : "") + " (prumerny rozdil " + std::to_string(n ? sum / n : -1.0) + ")");
        }
    }

    void testEarthShader()
    {
        // vzorec: 30 km pri bezne refrakci 61 m, bez vzduchu 71 m; vyska kamery nehraje roli
        const auto dropAt = [](float bend, float x, float y, float z)
        {
            return VertexEarthCurvature::drop(VertexEarthCurvature::prepare({ bend }, Mtx4::Identity(), Mtx4::Identity()), x, y, z);
        };
        check(std::fabs(dropAt(earthBend(), 18000.0f, -2500.0f, -24000.0f) - 61.4f) < 0.2f, "zakriveni: 30 km daleko klesne o 61 m");
        check(std::fabs(dropAt(earthBend(6371000.0f, 0.0f), 0.0f, 0.0f, -30000.0f) - 70.6f) < 0.2f, "zakriveni: bez refrakce o 71 m");
        const float nan = std::numeric_limits<float>::quiet_NaN(), inf = std::numeric_limits<float>::infinity();
        const volatile float tiny = 1e-44f;   // volatile: v Release by prekladac preteceni spocital predem a varoval (C4756)
        check(earthBend(0.0f, 0.0f) == 0.0f && earthBend(-5.0f, 0.0f) == 0.0f && earthBend(nan, 0.0f) == 0.0f && earthBend(inf, 0.0f) == 0.0f
            && earthBend(tiny, 0.0f) == 0.0f, "zakriveni: neplatny polomer = rovna zem");
        check(earthBend(10.0f, nan) == earthBend(10.0f, 0.0f) && earthBend(10.0f, -3.0f) == earthBend(10.0f, 0.0f) && earthBend(10.0f, 7.0f) == 0.0f,
            "zakriveni: refrakce se orizne na 0..1");

        // Mrizka pred kamerou i za ni (orez near rovinou), sklopeny pohled z
        // vysky: obraz musi byt stejny jako u meshe, ktery test ohnul sam.
        MeshData grid = MeshFactory::CreateGridHeightmap(17, 2.0f, 0.6f, 7);
        const Mtx4 lay(1.0f, 0.0f, 0.0f, -16.0f,
                       0.0f, 0.0f, 1.0f, 0.0f,
                       0.0f, -1.0f, 0.0f, 8.0f,
                       0.0f, 0.0f, 0.0f, 1.0f);
        grid.applyTransformation(lay);
        MeshModifier::SmoothNormals(grid, 180.0f);
        const Vec4 eye(1.0f, 3.0f, 2.0f, 1.0f);
        constexpr float kBend = 1.0f / 64.0f;
        MeshData bent = grid;
        for (Vec4& v : bent.positions)
        {
            v.y -= kBend * ((v.x - eye.x) * (v.x - eye.x) + (v.z - eye.z) * (v.z - eye.z));
        }

        for (const FragmentShaderId shader : { FragmentShaderId::Lambert, FragmentShaderId::SmoothLambert })
        {
            Stage s;
            s.drawingState.setView(tilted() * Mtx4::Translation(-eye.x, -eye.y, -eye.z));
            const auto flatEarth = s.draw(grid, Mtx4::Identity(), shader);
            const auto noCommand = s.draw(grid, Mtx4::Identity(), shader, kEarth);
            const auto expected = s.draw(bent, Mtx4::Identity(), shader);
            setBend(s.drawingState, kBend);
            const auto ignored = s.draw(grid, Mtx4::Identity(), shader);
            const auto curved = s.draw(grid, Mtx4::Identity(), shader, kEarth);
            const auto different = [](const std::vector<uint32_t>& a, const std::vector<uint32_t>& b)
            {
                int n = 0;
                for (size_t i = 0; i < a.size(); ++i)
                {
                    if ((a[i] == 0) != (b[i] == 0) || std::abs(red(a[i]) - red(b[i])) > 2)
                    {
                        ++n;
                    }
                }
                return n;
            };
            const std::string name = shader == FragmentShaderId::Lambert ? " (Lambert)" : " (SmoothLambert)";
            check(noCommand == flatEarth, "vertex shader: zakriveni bez nastaveneho polomeru nic nemeni" + name);
            check(ignored == flatEarth, "vertex shader: material bez zakriveni si nastaveni nevsima" + name);
            check(different(flatEarth, expected) > 3000, "vertex shader: ohnuta scena je znatelne jina, test je prukazny" + name);
            const int wrong = different(curved, expected);
            check(wrong < 40, "vertex shader: zakriveni da stejny obraz jako predem ohnuty mesh" + name + " (jinych pixelu " + std::to_string(wrong) + ")");
        }
    }

    // Odrezani mimo pohled: co nakresli prehrani proti kresleni bez odrezani.
    void testEarthCulling()
    {
        Stage s;
        Assets::ResourceManager& res = s.resources;
        const Assets::MeshHandle cube = res.meshRegister(MeshFactory::CreateCube(1.0f));
        s.backend.meshRegister(cube, res.meshGet(cube));
        const Assets::MaterialHandle curved = res.materialRegister({ .vertexShader = kEarth });
        const Assets::MaterialHandle plain = res.materialRegister({ .shader = FragmentShaderId::Lambert });

        // Nad zabernem uhlem (ten je +-10 na vzdalenost 20): rovne neni videt,
        // pri poklesu 12 je uprostred obrazu.
        const auto place = [](float y) { return Mtx4::Translation(0.0f, y, -20.0f); };
        const Assets::MeshInstance above{ cube, place(12.0f), kGray, curved }, aboveFlat{ cube, place(12.0f), kGray, plain };
        const Assets::MeshInstance higher{ cube, place(60.0f), kGray, curved };
        const Assets::StaticSetHandle set = res.staticSetRegister(std::vector<Assets::MeshInstance>{ above });

        constexpr float kBend = 12.0f / 400.0f;   // pokles 12 na vzdalenosti 20
        const auto pixels = [&](float bend, auto&& emit)
        {
            s.drawingState.setView(Mtx4::Identity());
            setBend(s.drawingState, 0.0f);
            Render::DrawList list(8);
            list.setFramebuffer(s.drawingState.framebufferHandle);
            list.setDepthbuffer(s.drawingState.depthbufferHandle);
            list.clear(Core::Color(0, 0, 0, 0));
            list.setVertexParams<VertexEarthCurvature>({ bend });
            emit(list);
            Render::MeshDrawItem arena[8];
            Render::SubmitState state;
            s.backend.frameStatsEnable(true);
            (void)s.backend.frameStatsTake();
            Render::submitDrawList(s.backend, s.drawingState, list.begin(), list.end(), res, arena, 8, state);
            const uint32_t* fb = s.backend.targetGet(s.drawingState.framebufferHandle).framebuffer;
            return std::pair<size_t, uint64_t>(size_t(W) * H - std::count(fb, fb + size_t(W) * H, 0u),
                                               s.backend.frameStatsTake().trianglesSubmitted);
        };
        const auto one = [](const Assets::MeshInstance& i) { return [i](Render::DrawList& l) { l.drawMesh(Mtx4::Identity(), i); }; };
        const auto baked = [set](Render::DrawList& l) { l.drawStatic(set); };

        check(pixels(0.0f, one(above)).second == 0, "odrezani: na rovne zemi je objekt nad zaberem a nekresli se");
        check(pixels(kBend, one(above)).first > 50, "odrezani: objekt, ktery zakriveni prinese do zaberu, se nakresli");
        check(pixels(kBend, baked).first > 50, "odrezani: totez v zapecene sade");
        check(pixels(kBend, one(aboveFlat)).second == 0, "odrezani: material bez zakriveni se reze podle puvodni polohy");
        check(pixels(kBend, one(higher)).second == 0, "odrezani: co je mimo zaber pred poklesem i po nem, se dal preskakuje");

        // obalka velkeho objektu: pokles se lisi roh od rohu
        const Geometry::MeshBounds wide{ Vec4(-1.0f, 12.0f, -21.0f, 1.0f), Vec4(1.0f, 13.0f, 0.0f, 1.0f), true };
        const Mtx4 p = projection();
        const auto outside = [&p](const Mtx4& view, const Geometry::MeshBounds& box)
        {
            const auto block = VertexEarthCurvature::prepare({ 12.0f / 400.0f }, Mtx4::Identity(), p);
            return Geometry::boundsOutsideClip(p * view, view, box, [&block](const Vec4* c) { return VertexEarthCurvature::sweep(c, block); });
        };
        check(!outside(Mtx4::Identity(), wide), "odrezani: rozhoduje nejvetsi pokles obalky, ne posledni roh");
        // tataz obalka videna z druhe strany: nejdal je posledni roh, ne prvni
        const Geometry::MeshBounds behind{ Vec4(-1.0f, 12.0f, 0.0f, 1.0f), Vec4(1.0f, 13.0f, 21.0f, 1.0f), true };
        const Mtx4 turned = Mtx4::Scaling(-1.0f, 1.0f, -1.0f);
        check(!outside(turned, behind), "odrezani: rozhoduje nejvetsi pokles obalky, ne prvni roh");

        // shader bez sweep: neodrezava se nic, ani v sade spolu s jinym
        const Assets::MaterialHandle lifted = res.materialRegister({ .vertexShader = &Assets::kVertexProgram<VertexLift> });
        const Assets::MeshInstance below{ cube, place(-40.0f), kGray, lifted }, lowFlat{ cube, place(-40.0f), kGray, plain };
        const Assets::StaticSetHandle mixed = res.staticSetRegister(std::vector<Assets::MeshInstance>{ lowFlat, below });
        check(pixels(0.0f, one(below)).first > 50, "odrezani: shader, ktery posun nehlasi, se kresli vzdy");
        check(pixels(0.0f, one(lowFlat)).second == 0 && pixels(0.0f, [mixed](Render::DrawList& l) { l.drawStatic(mixed); }).second == 12,
            "odrezani: ve smisene sade rozhoduje kazdy material za sebe");
        const Assets::StaticSetHandle reversed = res.staticSetRegister(std::vector<Assets::MeshInstance>{ below, lowFlat });
        check(pixels(0.0f, [reversed](Render::DrawList& l) { l.drawStatic(reversed); }).second == 12,
            "odrezani: ve smisene sade nezalezi na poradi materialu");

        Core::ScopedContractAssertsOff releaseBehaviour;
        check(res.materialRegister({ .vertexShader = nullptr }) == Assets::MATERIAL_HANDLE_INVALID,
            "material bez vertex shaderu uloziste odmitne");
    }

    // Parametry shaderu: plati jen pro ten, komu je hra dala, a jen do konce snimku.
    void testVertexParams()
    {
        Render::DrawingState drawingState;
        drawingState.setView(tilted());
        drawingState.setProjection(projection());
        const auto bendOf = [&drawingState] { return drawingState.vertexBlock(*kEarth).data[0]; };
        check(bendOf() == 0.0f, "parametry shaderu: bez prikazu vychozi");

        Render::DrawList list(4);
        list.setVertexParams<VertexEarthCurvature>({ 0.25f });
        list.setVertexParams<VertexLift>({});
        const auto* c = list.begin();
        drawingState.setVertexParams(c[0].vertexParams.shader, c[0].vertexParams.data);
        check(bendOf() == 0.25f, "parametry shaderu: dojdou do prepare");
        check(VertexEarthCurvature::prepare({ -0.25f }, tilted(), projection()).bend == 0.0f
            && VertexEarthCurvature::prepare({ std::nanf("") }, tilted(), projection()).bend == 0.0f,
            "zakriveni: zaporny nebo neplatny pokles = rovna zem (jinak by sweep nerekl pravdu)");
        // smer nahoru je druhy sloupec pohledu
        const Assets::VertexBlock b = drawingState.vertexBlock(*kEarth);
        check(b.data[1] == 0.0f && b.data[2] == 0.8f && b.data[3] == 0.6f, "parametry shaderu: prepare dostane pohled");
        drawingState.setVertexParams(c[1].vertexParams.shader, c[1].vertexParams.data);
        check(bendOf() == 0.0f, "parametry shaderu: po nastaveni jineho shaderu plati vychozi");
    }

}

namespace GLibppTests
{

    void runVertexShaderTests()
    {
        section("Hladke osvetleni: normaly vrcholu");
        testSmoothNormals();
        testMeshDataNormals();
        testResidencyNormals();
        testSmoothShading();

        section("Vertex shader: zakriveni Zeme");
        testEarthShader();
        testEarthCulling();
        testVertexParams();
    }

}
