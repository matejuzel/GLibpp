// Zapecena sada nemennych objektu (backlog Engine-21): Assets::StaticSet,
// ResourceManager::staticSetRegister a command DrawList::drawStatic.
//
// Hlida se hlavne slib z DrawListSubmit.h: sada nakresli presne totez, co by
// nakreslily jeji objekty vydane po jednom pres drawMesh - stejne instance
// stejnym meshem a materialem, jen v jinem poradi. Porovnava se proti
// backendu, ktery jen zapisuje, i proti skutecnemu DIB (obraz bod po bodu).

#include "TestRunner.h"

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
#include "HeapOps.h"
#include "Log.h"
#include "MeshFactory.h"
#include "ResourceManager.h"
#include "StaticSet.h"

using namespace GLibpp;
using Assets::MeshInstance;
using Assets::StaticSet;
using Assets::StaticSetHandle;
using Core::Color;
using GLibppTests::check;
using GLibppTests::HeapOpsScope;
using Render::MeshDrawItem;

namespace StaticSetTest
{

    // jedna nakreslena instance: co, cim a kam
    struct Drawn
    {
        uint32_t mesh = 0;
        uint32_t shader = 0;
        bool wired = false;
        uint32_t color = 0;
        float model[16] = {};   // matice s neplatnym cislem = same 12345, at jde porovnat

        auto key() const
        {
            return std::tie(mesh, shader, wired, color);
        }

        bool operator<(const Drawn& o) const
        {
            if (key() != o.key())
            {
                return key() < o.key();
            }
            return std::lexicographical_compare(model, model + 16, o.model, o.model + 16);
        }

        bool operator==(const Drawn& o) const
        {
            return key() == o.key() && std::equal(model, model + 16, o.model);
        }
    };

    // backend, ktery nic nekresli a jen zapisuje
    struct Recorder
    {
        struct
        {
            struct
            {
                uint32_t width = 0, height = 0;
                Render::TextureFormat format = Render::TextureFormat::RGBA8;
            } descriptor;
        } target;

        std::vector<Drawn> drawn;
        std::vector<float> scroll;     // posun U, se kterym se kreslilo; ke kazdemu z drawn
        std::vector<size_t> batches;   // jen volani drawMeshBatch
        size_t calls = 0;

        void add(const Render::DrawingState& drawingState, Assets::MeshHandle mesh, const Mtx4& m, Color c, bool wired)
        {
            Drawn d{ mesh.index, uint32_t(drawingState.fragmentShader), wired, c.toRGBA() };
            const bool finite = std::all_of(m.data, m.data + 16, [](float v) { return std::isfinite(v); });
            if (finite)
            {
                std::copy(m.data, m.data + 16, d.model);
            }
            else
            {
                std::fill(d.model, d.model + 16, 12345.0f);
            }
            drawn.push_back(d);
            scroll.push_back(drawingState.uvOffset.u);
        }

        void drawMesh(Render::DrawingState& drawingState, Assets::MeshHandle mesh, const Mtx4& m, Color c, bool wired)
        {
            ++calls;
            add(drawingState, mesh, m, c, wired);
        }

        void drawMeshBatch(Render::DrawingState& drawingState, Assets::MeshHandle mesh, const MeshDrawItem* items, uint32_t count, bool wired)
        {
            ++calls;
            batches.push_back(count);
            for (uint32_t i = 0; i < count; ++i)
            {
                add(drawingState, mesh, items[i].transform, items[i].color, wired);
            }
        }

        void drawAxis(Render::DrawingState&, const Mtx4&) {}
        void drawQuads(const Render::DrawingState&, const Render::OverlayQuad*, uint32_t) noexcept {}
        void clear(Render::DrawingState&) {}

        bool targetIsValid(Render::TargetHandle) const
        {
            return true;
        }

        auto& targetGet(Render::TargetHandle)
        {
            return target;
        }

        bool textureResident(Assets::TextureHandle) const
        {
            return true;
        }

        Render::TargetHandle textureTargetGet(Assets::TextureHandle) const
        {
            return Render::TARGET_INVALID;
        }

        Render::TargetHandle captureTargetResize(Render::TargetHandle, uint32_t, uint32_t)
        {
            return Render::TARGET_INVALID;
        }

        void targetCopyColor(Render::TargetHandle, Render::TargetHandle) {}
        void targetCopyDepthGray(Render::TargetHandle, Render::TargetHandle) {}
        size_t shadowMaps = 0;   // kolikrat se zacala kreslit mapa stinu

        void pointLightSet(uint32_t, const Render::PointLightData&) {}
        void shadowMapClear(Render::TargetHandle, const Render::Viewport&) {}

        void shadowMapBegin(Render::TargetHandle, bool)
        {
            ++shadowMaps;
        }

        void shadowMapEnd(Render::TargetHandle) {}
    };

    float nextRandom(uint32_t& state)
    {
        state ^= state << 13;
        state ^= state >> 17;
        state ^= state << 5;
        return float(state >> 8) / 16777216.0f;
    }

    // svet: krychle, koule a dratene krychle nahodne rozesete po plose
    // 200 x 200, natocene a ruzne velke, prostridane, kazda s vlastnim odstinem
    struct World
    {
        Assets::ResourceManager resources;
        std::vector<MeshInstance> objects;

        explicit World(size_t count, bool wires = true)
        {
            const auto cube = resources.meshRegister(Geometry::MeshFactory::CreateCube(1.0f));
            const auto ball = resources.meshRegister(Geometry::MeshFactory::CreateIcosphere(1.0f, 1));
            const auto solid = resources.materialRegister({ .shader = Assets::FragmentShaderId::Solid });
            const auto wire = resources.materialRegister({ .wireframe = true });
            uint32_t random = 4711;
            for (size_t i = 0; i < count; ++i)
            {
                const float x = 200.0f * nextRandom(random) - 100.0f, z = 200.0f * nextRandom(random) - 100.0f;
                const float y = 6.0f * nextRandom(random) - 3.0f, angle = 6.0f * nextRandom(random), size = 0.5f + 2.0f * nextRandom(random);
                MeshInstance m;
                m.mesh = i % 3 == 0 ? ball : cube;
                m.material = i % 7 == 3 && wires ? wire : (i % 2 ? solid : Assets::MATERIAL_HANDLE_INVALID);
                m.localTransform = Mtx4::Translation(x, y, z) * Mtx4::RotationY(angle) * Mtx4::Scaling(size);
                m.color = Color(uint8_t(i), uint8_t(i >> 8), 200);
                objects.push_back(m);
            }
        }
    };

    struct View
    {
        Vec4 eye;
        Vec4 target;
    };

    const View kViews[] = {
        { Vec4(0, 3, 0, 1), Vec4(0, 2, -50, 1) },        // uprostred, na -z
        { Vec4(0, 3, 0, 1), Vec4(50, 2, 10, 1) },        // uprostred, na +x
        { Vec4(-90, 8, -90, 1), Vec4(0, 0, 0, 1) },      // z rohu pres celou plochu
        { Vec4(0, 200, 1, 1), Vec4(0, 0, 0, 1) },        // shora
        { Vec4(0, 3, 300, 1), Vec4(0, 3, 600, 1) },      // zady ke vsemu
    };

    void frame(Render::DrawList& list, const View& view)
    {
        list.setView(Mtx4::LookAt(view.eye, view.target, Vec4(0, 1, 0, 0)));
        list.setProjection(Mtx4::Perspective(0.8f, 1.5f, 0.1f, 400.0f));
    }

    // depth = kresli se s hloubkou? Target se nastavi primo ve stavu kresleni.
    Recorder replay(const Assets::ResourceManager& resources, const Render::DrawList& list, bool depth,
                    size_t arenaCapacity, Render::SubmitState& state)
    {
        Recorder backend;
        Render::DrawingState drawingState;
        if (depth)
        {
            drawingState.depthbufferHandle = Render::TargetHandle{ 2, 0 };
        }
        std::vector<MeshDrawItem> arena(arenaCapacity + 1);
        Render::submitDrawList(backend, drawingState, list.begin(), list.end(), resources, arena.data(), arenaCapacity, state);
        return backend;
    }

    Recorder drawSet(const World& w, StaticSetHandle set, const View& view, bool depth, size_t arenaCapacity, Render::SubmitState& state)
    {
        Render::DrawList list(16);
        frame(list, view);
        list.drawStatic(set);
        return replay(w.resources, list, depth, arenaCapacity, state);
    }

    Recorder drawSingly(const World& w, const View& view, bool depth)
    {
        Render::DrawList list(16 + w.objects.size());
        frame(list, view);
        for (const MeshInstance& m : w.objects)
        {
            list.drawMesh(Mtx4::Identity(), m);
        }
        Render::SubmitState state;
        return replay(w.resources, list, depth, 1024, state);
    }

    bool sameDraws(Recorder a, Recorder b)
    {
        std::sort(a.drawn.begin(), a.drawn.end());
        std::sort(b.drawn.begin(), b.drawn.end());
        return a.drawn == b.drawn;
    }

    // ---- 1) stavba sady ----
    void testBuild()
    {
        for (const size_t n : { size_t(0), size_t(1), size_t(16), size_t(17), size_t(300), size_t(4096), size_t(4097), size_t(20000) })
        {
            World w(n);
            const StaticSetHandle h = w.resources.staticSetRegister(w.objects);
            const std::string tag = "sada (" + std::to_string(n) + " objektu): ";
            check(w.resources.staticSetIsValid(h), tag + "registrace vrati platny handle");
            if (!w.resources.staticSetIsValid(h))
            {
                continue;
            }
            const StaticSet& set = w.resources.staticSetGet(h);

            // useky a casti pokryvaji polozky prave jednou a za sebou
            size_t next = 0, nextPart = 0, largest = 0;
            bool contiguous = true, contained = true;
            for (const StaticSet::Run& run : set.runs)
            {
                contiguous = contiguous && run.firstPart == nextPart && run.partCount > 0;
                nextPart += run.partCount;
                size_t inRun = 0;
                for (uint32_t p = run.firstPart; p < run.firstPart + run.partCount && p < set.parts.size(); ++p)
                {
                    const StaticSet::Part& part = set.parts[p];
                    contiguous = contiguous && part.first == next && part.count > 0;
                    next += part.count;
                    inRun += part.count;
                    // stred objektu (posunuti v modelu) musi lezet v obalce bunky
                    const Geometry::MeshBounds& cell = set.cells[part.cell];
                    for (uint32_t i = part.first; i < part.first + part.count; ++i)
                    {
                        const Vec4 c = set.items[i].model * Vec4(0, 0, 0, 1);
                        contained = contained && cell.bounded && c.x > cell.min.x && c.x < cell.max.x
                            && c.y > cell.min.y && c.y < cell.max.y && c.z > cell.min.z && c.z < cell.max.z;
                    }
                }
                largest = (std::max)(largest, inRun);
            }
            check(set.items.size() == n && next == n && nextPart == set.parts.size() && contiguous, tag + "kazdy objekt je v ni jednou, useky na sebe navazuji");
            check(contained, tag + "obalka bunky obsahuje sve objekty");
            check(set.cells.size() <= StaticSet::kMaxCells, tag + "bunek je nejvys kMaxCells (" + std::to_string(set.cells.size()) + ")");
            check(set.largestRun == largest && w.resources.staticSetLargestRun() == largest, tag + "nejdelsi usek je spocitany spravne");
            check(set.runs.size() <= 6, tag + "stejny mesh a material tvori jeden usek");
        }

        // k cemu bunky jsou: velka sada se rozpadne na prostorove male kusy
        World w(4000);
        const StaticSet& set = w.resources.staticSetGet(w.resources.staticSetRegister(w.objects));
        float widest = 0.0f;
        for (const Geometry::MeshBounds& c : set.cells)
        {
            widest = (std::max)(widest, (std::max)(c.max.x - c.min.x, c.max.z - c.min.z));
        }
        check(set.cells.size() >= 128 && widest < 40.0f, "sada: 4000 objektu na plose 200 x 200 se rozdeli na male bunky (nejsirsi " + std::to_string(widest) + ")");
    }

    // ---- 2) stejne kresleni jako po jednom ----
    void testSameAsSingly()
    {
        World w(3000);
        const StaticSetHandle set = w.resources.staticSetRegister(w.objects);
        size_t most = 0, least = w.objects.size();
        for (size_t v = 0; v < std::size(kViews); ++v)
        {
            for (const bool depth : { true, false })
            {
                Render::SubmitState state;
                const Recorder expected = drawSingly(w, kViews[v], depth);
                const Recorder got = drawSet(w, set, kViews[v], depth, 1024, state);
                const std::string tag = "sada (pohled " + std::to_string(v) + (depth ? ", s hloubkou): " : ", bez hloubky): ");
                check(sameDraws(expected, got), tag + "nakresli presne tytez objekty jako drawMesh po jednom ("
                    + std::to_string(got.drawn.size()) + " proti " + std::to_string(expected.drawn.size()) + ")");
                if (!depth)
                {
                    check(got.batches.empty(), tag + "bez hloubky se nic neslucuje");
                }
                most = (std::max)(most, got.drawn.size());
                least = (std::min)(least, got.drawn.size());
            }
        }
        check(most > 500 && least == 0, "sada: pohledy zkousi plny i prazdny zaber");
    }

    // ---- 3) davky ----
    void testBatches()
    {
        World w(3000, false);
        const StaticSetHandle set = w.resources.staticSetRegister(w.objects);
        const View& view = kViews[3];
        Render::SubmitState state;
        const Recorder large = drawSet(w, set, view, true, 3000, state);
        check(large.calls == w.resources.staticSetGet(set).runs.size() && large.drawn.size() > 1000,
            "sada: jeden usek je jedna davka i pres hranice bunek (volani " + std::to_string(large.calls) + ")");

        const Recorder split = drawSet(w, set, view, true, 64, state);
        const size_t biggest = split.batches.empty() ? 0 : *std::max_element(split.batches.begin(), split.batches.end());
        check(biggest == 64 && sameDraws(large, split), "sada: usek delsi nez arena se rozdeli a nic se neztrati");
        check(sameDraws(large, drawSet(w, set, view, true, 0, state)), "sada: bez areny se kresli po jednom");

        state.reserveStaticArena(w.resources.staticSetLargestRun());
        Render::DrawList list(16);
        frame(list, view);
        list.drawStatic(set);
        Recorder backend;
        backend.drawn.reserve(3000);
        backend.scroll.reserve(3000);
        backend.batches.reserve(3000);
        Render::DrawingState drawingState;
        drawingState.depthbufferHandle = Render::TargetHandle{ 2, 0 };
        MeshDrawItem small[16];
        long ops = -1;
        {
            HeapOpsScope heap;
            Render::submitDrawList(backend, drawingState, list.begin(), list.end(), w.resources, small, 16, state);
            ops = heap.ops();
        }
        check(backend.calls == large.calls && sameDraws(large, backend), "sada: s pripravenou arenou se nedeli, i kdyz je arena seznamu mala");
        check(ops == 0, "sada: prehrani nesahne na haldu (operaci " + std::to_string(ops) + ")");
    }

    // ---- 4) objekty bez obalky a s nekonecnou polohou ----
    void testUnbounded()
    {
        World w(40, false);
        const auto changing = w.resources.meshRegister(Geometry::MeshFactory::CreateCube(1.0f));
        (void)w.resources.meshGetDynamic(changing);   // mesh bez obalky
        MeshInstance m;
        m.mesh = changing;
        m.localTransform = Mtx4::Translation(0.0f, 0.0f, 5000.0f);
        w.objects.push_back(m);
        m.mesh = w.objects[0].mesh;
        m.localTransform = Mtx4::Translation(std::numeric_limits<float>::quiet_NaN(), 0.0f, 0.0f);
        w.objects.push_back(m);

        const StaticSetHandle set = w.resources.staticSetRegister(w.objects);
        Render::SubmitState state;
        const Recorder got = drawSet(w, set, kViews[4], true, 64, state);
        bool found = false;
        for (const Drawn& d : got.drawn)
        {
            found = found || d.mesh == changing.index;
        }
        check(found, "sada: objekt bez obalky se kresli vzdy, i zady k nemu");
        check(sameDraws(got, drawSingly(w, kViews[4], true)), "sada: ani objekt s neplatnou polohou se nelisi od drawMesh");

        // Totez v jedine bunce (do 16 objektu se nedeli), zvlastni objekt je
        // posledni: kdyby se do obalky pocital, bunka by se za zady zahodila.
        // Model s w = 0,5 lezi ve skutecnosti na z = 400, tedy pred kamerou.
        Mtx4 projective = Mtx4::Translation(0.0f, 0.0f, 200.0f);
        projective.data[15] = 0.5f;
        const float inf = std::numeric_limits<float>::infinity();
        for (const Mtx4& odd : { Mtx4::Translation(std::numeric_limits<float>::quiet_NaN(), 0.0f, 0.0f), Mtx4::Translation(inf, 0.0f, 0.0f), projective })
        {
            World small(5, false);
            small.objects.push_back(MeshInstance{ .mesh = small.objects[0].mesh, .localTransform = odd });
            const StaticSetHandle h = small.resources.staticSetRegister(small.objects);
            check(sameDraws(drawSet(small, h, kViews[4], true, 64, state), drawSingly(small, kViews[4], true)),
                "sada: objekt s nekonecnou nebo neafinni polohou se nezahodi s bunkou");
        }
    }

    // ---- 5) chyby hry ----
    int takeErrors(const char* text)
    {
        Core::LogRecord r;
        int count = 0;
        while (Core::Log::buffer().pop(r))
        {
            if (r.level == Core::LogLevel::Error && std::strstr(r.text, text))
            {
                ++count;
            }
        }
        return count;
    }

    void testMisuse()
    {
        const Core::ScopedContractAssertsOff off;
        World w(20);
        const StaticSetHandle good = w.resources.staticSetRegister(w.objects);
        Render::SubmitState state;
        takeErrors("");

        check(drawSet(w, Assets::STATIC_SET_HANDLE_INVALID, kViews[3], true, 64, state).calls == 0 && takeErrors("DrawStatic") == 0,
            "sada: STATIC_SET_HANDLE_INVALID se tise preskoci");
        const StaticSetHandle foreign{ 77, 5 };
        const bool nothing = drawSet(w, foreign, kViews[3], true, 64, state).calls == 0 && drawSet(w, foreign, kViews[3], true, 64, state).calls == 0;
        check(nothing && takeErrors("DrawStatic") == 1, "sada: cizi handle nekresli nic a nahlasi se jednou");

        std::vector<MeshInstance> bad = w.objects;
        bad[3].mesh = Assets::MeshHandle{ 500, 0 };
        check(w.resources.staticSetRegister(bad) == Assets::STATIC_SET_HANDLE_INVALID && takeErrors("staticSetRegister") == 1,
            "sada: instance s cizim meshem - sada se odmitne a nahlasi");
        bad = w.objects;
        bad[3].material = Assets::MaterialHandle{ 500, 0 };
        check(w.resources.staticSetRegister(bad) == Assets::STATIC_SET_HANDLE_INVALID, "sada: instance s cizim materialem - sada se odmitne");
        bad = w.objects;
        bad[3].mesh = Assets::MESH_HANDLE_INVALID;
        const StaticSetHandle skipped = w.resources.staticSetRegister(bad);
        check(w.resources.staticSetIsValid(skipped) && w.resources.staticSetGet(skipped).items.size() == 19, "sada: instance bez meshe se vynecha");

        const auto loose = w.resources.meshRegister(Geometry::MeshFactory::CreateCube(1.0f));
        (void)w.resources.meshGetDynamic(loose);
        const int before = takeErrors("meshGetDynamic");
        (void)w.resources.meshGetDynamic(w.objects[0].mesh);
        check(before == 0 && takeErrors("meshGetDynamic") == 1, "sada: menit zapeceny mesh je chyba hry, menit jiny ne");

        w.resources.freeze();
        check(w.resources.staticSetRegister(w.objects) == Assets::STATIC_SET_HANDLE_INVALID && takeErrors("staticSetRegister") == 1
            && w.resources.staticSetIsValid(good), "sada: po freeze uz registrovat nejde");
    }

    // ---- 6) obraz na skutecnem DIB ----
    std::vector<uint32_t> image(const World& w, StaticSetHandle set, const View& view)
    {
        constexpr uint32_t W = 160, H = 120;
        Render::GuardedBackendDIB backend;
        w.resources.meshForEach([&](Assets::MeshHandle h, const Geometry::MeshData& m) { backend.meshRegister(h, m); });
        const auto color = backend.targetCreate(Render::RenderTargetDescriptor::FramebufferRGBA32bit(W, H));
        const auto depth = backend.targetCreate(Render::RenderTargetDescriptor::Depthbuffer32F(W, H));

        Render::DrawList list(16 + w.objects.size());
        frame(list, view);
        list.setFramebuffer(color);
        list.setDepthbuffer(depth);
        list.setViewport({ 0, 0, W, H });
        list.clear(Color(10, 20, 30));
        if (set == Assets::STATIC_SET_HANDLE_INVALID)
        {
            for (const MeshInstance& m : w.objects)
            {
                list.drawMesh(Mtx4::Identity(), m);
            }
        }
        else
        {
            list.drawStatic(set);
        }

        std::vector<MeshDrawItem> arena(256);
        auto drawingState = backend.createDrawingState();
        Render::SubmitState state;
        Render::submitDrawList(backend, drawingState, list.begin(), list.end(), w.resources, arena.data(), arena.size(), state);
        const uint32_t* pixels = backend.targetGet(color).framebuffer;
        return std::vector<uint32_t>(pixels, pixels + size_t(W) * H);
    }

    // Pruhledne polozky (Material::blend) az po vsech ostatnich a v poradi
    // registrace, at jsou v sade zamichane jakkoli a kazda ma jinou vzdalenost.
    void testBlendedLast()
    {
        World w(60, false);
        const auto glass = w.resources.materialRegister({ .shader = Assets::FragmentShaderId::Textured, .blend = true });
        const auto water = w.resources.materialRegister({ .shader = Assets::FragmentShaderId::TexturedLit, .blend = true });
        std::vector<uint32_t> expected;
        for (size_t i = 0; i < w.objects.size(); ++i)
        {
            w.objects[i].localTransform = Mtx4::Translation(0.0f, 2.0f, -10.0f - float(i * 7 % 60));   // vse v pohledu 0
            if (i % 4 != 1)
            {
                continue;
            }
            w.objects[i].material = i % 8 == 1 ? glass : water;
            expected.push_back(w.objects[i].color.toRGBA());
        }
        const StaticSetHandle set = w.resources.staticSetRegister(w.objects);
        Render::SubmitState state;
        const Recorder got = drawSet(w, set, kViews[0], true, 1024, state);
        bool order = got.drawn.size() == w.objects.size();
        const size_t opaque = w.objects.size() - expected.size();
        for (size_t i = 0; order && i < got.drawn.size(); ++i)
        {
            const uint32_t shader = got.drawn[i].shader;
            const bool blended = shader == uint32_t(Assets::FragmentShaderId::Textured) || shader == uint32_t(Assets::FragmentShaderId::TexturedLit);
            order = blended == (i >= opaque) && (!blended || got.drawn[i].color == expected[i - opaque]);
        }
        check(order, "sada: pruhledne polozky jdou az po ostatnich a v poradi registrace");
    }

    // LOD (MeshInstance::visibleFrom, visibleTo): dve urovne na tomze miste s
    // navazujicim rozsahem - kde by se kreslila jedna instance bez rozsahu, kresli
    // se prave jedna uroven, a to podle vzdalenosti pocatku objektu od kamery.
    // Uroven se pozna podle modre slozky odstinu.
    void testDetailLevels()
    {
        constexpr float kSwitch = 60.0f;
        World w(600, false);
        const auto glass = w.resources.materialRegister({ .blend = true });
        std::vector<MeshInstance> levels, plain;
        for (size_t i = 0; i < w.objects.size(); ++i)
        {
            MeshInstance m = w.objects[i];
            if (i % 5 == 0)
            {
                m.material = glass;
            }
            m.color = Color(uint8_t(i), uint8_t(i >> 8), 7);
            plain.push_back(m);
            m.visibleTo = kSwitch;
            levels.push_back(m);
            m.color = Color(uint8_t(i), uint8_t(i >> 8), 8);
            m.visibleFrom = kSwitch;
            m.visibleTo = 0.0f;
            levels.push_back(m);
        }
        const StaticSetHandle set = w.resources.staticSetRegister(levels);
        const StaticSetHandle reference = w.resources.staticSetRegister(plain);
        const uint32_t farMark = Color(0, 0, 8).toRGBA() ^ Color(0, 0, 7).toRGBA();
        const uint32_t blueMask = Color(0, 0, 255).toRGBA() ^ Color(0, 0, 0).toRGBA();
        const uint32_t farBlue = Color(0, 0, 8).toRGBA() & blueMask;
        bool same = true, byDistance = true;
        size_t closeCount = 0, farCount = 0;
        for (const View& view : kViews)
        {
            Render::SubmitState state;
            Recorder got = drawSet(w, set, view, true, 1024, state);
            for (Drawn& d : got.drawn)
            {
                const bool isFar = (d.color & blueMask) == farBlue;
                const float x = d.model[3] - view.eye.x, y = d.model[7] - view.eye.y, z = d.model[11] - view.eye.z;
                const float distance = std::sqrt(x * x + y * y + z * z);
                if (std::fabs(distance - kSwitch) > 0.01f)
                {
                    byDistance = byDistance && isFar == (distance > kSwitch);
                }
                (isFar ? farCount : closeCount) += 1;
                if (isFar)
                {
                    d.color ^= farMark;
                }
            }
            same = same && sameDraws(got, drawSet(w, reference, view, true, 1024, state));
        }
        check(same, "sada: z urovni detailu na jednom miste se kresli vzdy prave jedna");
        check(byDistance && closeCount > 50 && farCount > 50, "sada: uroven detailu se vybira podle vzdalenosti od kamery");

        // presne na hranici: visibleFrom <= d < visibleTo, kresli se jen vzdalena
        // uroven; objekt je sam v bunce, takze plati i pro zahozeni cele casti
        const auto drawnAt = [&](float from, float to)
        {
            World one(1, false);
            MeshInstance m = one.objects[0];
            m.localTransform = Mtx4::Translation(0.0f, 0.0f, -kSwitch);
            m.visibleFrom = from;
            m.visibleTo = to;
            const std::vector<MeshInstance> only = { m };
            const StaticSetHandle single = one.resources.staticSetRegister(only);
            Render::SubmitState state;
            return drawSet(one, single, View{ Vec4(0, 0, 0, 1), Vec4(0, 0, -1, 1) }, true, 16, state).drawn.size();
        };
        const float nan = std::numeric_limits<float>::quiet_NaN();
        check(drawnAt(0.0f, kSwitch) == 0 && drawnAt(kSwitch, 0.0f) == 1, "sada: presne na hranici rozsahu se kresli jen vzdalena uroven");
        check(drawnAt(-5.0f, -5.0f) == 1 && drawnAt(nan, nan) == 1 && drawnAt(70.0f, 50.0f) == 0,
              "sada: neplatny rozsah nic neomezuje, obraceny nekresli nic");
    }

    // Pohyb textury (Funkce-37): slib TextureMotion::at a cesta casu od hry do kresleni.
    void testTextureMotion()
    {
        using Assets::TextureMotion;
        const auto is = [](Assets::UvOffset o, float u, float v) { return std::fabs(o.u - u) < 1e-5f && std::fabs(o.v - v) < 1e-5f; };
        const auto zero = [](Assets::UvOffset o) { return o.u == 0.0f && o.v == 0.0f; };
        const float inf = std::numeric_limits<float>::infinity();
        const TextureMotion flow{ .scrollU = 0.25f, .scrollV = -0.5f }, fire{ .columns = 4, .rows = 2, .frameRate = 10.0f };
        check(zero(TextureMotion{}.at(1234.5)) && zero(flow.at(0.0)), "pohyb textury: bez pohybu a v case 0 je posun presne nula");
        check(is(flow.at(1.0), 0.25f, 0.5f) && is(flow.at(4.0), 0.0f, 0.0f) && is(flow.at(-1.0), 0.75f, 0.5f)
              && is(flow.at(400001.0), 0.25f, 0.5f), "pohyb textury: tece rychlosti za sekundu a zustava v <0, 1)");
        check(is(fire.at(0.05), 0.0f, 0.0f) && is(fire.at(0.35), 0.75f, 0.0f) && is(fire.at(0.45), 0.0f, 0.5f)
              && is(fire.at(0.75), 0.75f, 0.5f) && is(fire.at(0.85), 0.0f, 0.0f) && is(fire.at(-0.05), 0.75f, 0.5f),
              "pohyb textury: obrazky se stridaji po radcich a dokola");
        check(zero(flow.at(std::numeric_limits<double>::quiet_NaN())) && zero(TextureMotion{ .scrollU = inf }.at(1.0))
              && zero(TextureMotion{ .columns = 0, .frameRate = 5.0f }.at(1.0)), "pohyb textury: neplatna rychlost, cas i mrizka = stoji");
        check(is(TextureMotion{ .scrollU = inf, .scrollV = 0.5f }.at(1.0), 0.0f, 0.5f)
              && is(TextureMotion{ .scrollU = 0.25f, .columns = 4, .frameRate = inf }.at(1.0), 0.25f, 0.0f),
              "pohyb textury: neplatna rychlost zastavi jen svou slozku");

        World w(1, false);
        const auto material = w.resources.materialRegister({ .motion = flow });
        Render::DrawList list(4);
        list.setAnimationTime(1.0);
        MeshInstance m = w.objects[0];
        m.material = material;
        list.drawMesh(Mtx4::Identity(), m);
        Recorder got;
        Render::DrawingState state;
        Render::SubmitState submit;
        MeshDrawItem arena[4];
        Render::submitDrawList(got, state, list.begin(), list.end(), w.resources, arena, 4, submit);
        check(is(state.uvOffset, 0.25f, 0.5f), "pohyb textury: cas z draw listu dojde do kresleni");

        m.material = w.resources.materialRegister({ .shader = Assets::FragmentShaderId::Textured });
        list.drawMesh(Mtx4::Identity(), m);
        Render::submitDrawList(got, state, list.begin(), list.end(), w.resources, arena, 4, submit);
        check(zero(state.uvOffset), "pohyb textury: material bez pohybu nezdedi posun predchoziho");
    }

    // Faze pohybu instance (MeshInstance::motionPhase, Funkce-72) a pohyb druhe
    // vrstvy normalove mapy (Funkce-71): zapecena sada i jednotlive commandy.
    void testMotionPhase()
    {
        constexpr float kPhases[] = { 0.0f, 0.0f, 2.0f, 2.0f, std::numeric_limits<float>::quiet_NaN(), 0.0f };
        constexpr float kScroll[] = { 0.25f, 0.25f, 0.75f, 0.75f, 0.25f, 0.25f };   // rychlost 0.25, cas 1
        const Assets::TextureMotion flow{ .scrollU = 0.25f };

        // Posun U kazde instance (podle jeji barvy) a pocet volani backendu.
        struct Result
        {
            float scroll[6] = { -1.0f, -1.0f, -1.0f, -1.0f, -1.0f, -1.0f };
            size_t calls = 0;
            size_t drawn = 0;
            Assets::UvOffset second;
        };
        const auto run = [&](const Assets::Material& description, bool baked)
        {
            World w(1, false);
            const Assets::MaterialHandle material = w.resources.materialRegister(description);
            std::vector<MeshInstance> objects;
            for (int i = 0; i < 6; ++i)
            {
                MeshInstance m;
                m.mesh = w.objects[0].mesh;
                m.material = material;
                m.localTransform = Mtx4::Translation(3.0f * float(i) - 7.0f, 3.0f, -30.0f);
                m.color = Color(uint8_t(i), 0, 0);
                m.motionPhase = kPhases[i];
                objects.push_back(m);
            }
            Render::DrawList list(16);
            frame(list, kViews[0]);
            list.setAnimationTime(1.0);
            if (baked)
            {
                list.drawStatic(w.resources.staticSetRegister(objects));
            }
            else
            {
                for (const MeshInstance& m : objects)
                {
                    list.drawMesh(Mtx4::Identity(), m);
                }
            }
            Recorder got;
            Render::DrawingState state;
            state.depthbufferHandle = { 0, 0 };
            Render::SubmitState submit;
            MeshDrawItem arena[16];
            Render::submitDrawList(got, state, list.begin(), list.end(), w.resources, arena, 16, submit);
            Result result;
            result.calls = got.calls;
            result.drawn = got.drawn.size();
            result.second = state.secondNormalOffset;
            for (size_t i = 0; i < got.drawn.size(); ++i)
            {
                for (int k = 0; k < 6; ++k)
                {
                    if (got.drawn[i].color == Color(uint8_t(k), 0, 0).toRGBA())
                    {
                        result.scroll[k] = got.scroll[i];
                    }
                }
            }
            return result;
        };
        const auto matches = [&](const Result& result)
        {
            bool same = result.drawn == 6;
            for (int i = 0; i < 6; ++i)
            {
                same = same && std::fabs(result.scroll[i] - kScroll[i]) < 1e-5f;
            }
            return same;
        };
        for (const bool baked : { false, true })
        {
            const std::string how = baked ? "faze pohybu, sada: " : "faze pohybu: ";
            const Result plain = run({ .motion = flow }, baked);
            check(matches(plain), how + "kazda instance je v pohybu o svou fazi napred, neplatna = 0");
            const size_t expected = baked ? 2 : 3;   // sada seradi stejne faze k sobe
            check(plain.calls == expected, how + "stejna faze jde jednou davkou (" + std::to_string(plain.calls) + ")");
            const Result blended = run({ .shader = Assets::FragmentShaderId::TexturedLitColored, .blend = true, .motion = flow }, baked);
            check(matches(blended), how + "plati i pro pruhledne");
            const Result still = run({}, baked);
            check(still.drawn == 6 && still.calls == 1 && still.scroll[2] == 0.0f, how + "bez pohybu davky nedeli");
            const Result off = run({ .secondNormalMotion = flow }, baked);
            check(off.drawn == 6 && off.calls == 1, how + "vypnuta druha vrstva davky nedeli");
            const Result second = run({ .secondNormalScale = 2.0f, .secondNormalMotion = flow }, baked);
            check(second.calls == expected && second.scroll[2] == 0.0f, how + "plati i pro pohyb druhe vrstvy normalove mapy");
            const float last = baked ? 0.75f : 0.25f;   // sada kresli fazi 2 posledni
            check(std::fabs(second.second.u - last) < 1e-5f && second.second.v == 0.0f, how + "druha vrstva ma svuj pohyb");
        }
    }

    // DrawList::setNormalMaps(false): zkreslujicimu povrchu mapa zustane, ostatnim ne.
    void testNormalMapsOff()
    {
        for (const bool blend : { true, false })
        {
            World w(1, false);
            Assets::TextureData flat;
            flat.width = 1;
            flat.height = 1;
            flat.pixels = { 0xFF8080FFu };
            const Assets::TextureHandle map = w.resources.textureRegister(std::move(flat));
            MeshInstance m = w.objects[0];
            m.material = w.resources.materialRegister({
                .shader = Assets::FragmentShaderId::TexturedLitColored,
                .blend = blend,
                .normalMap = map,
                .distortion = 0.5f,
            });
            Render::DrawList list(4);
            list.setNormalMaps(false);
            list.drawMesh(Mtx4::Identity(), m);
            Recorder got;
            Render::DrawingState state;
            Render::SubmitState submit;
            MeshDrawItem arena[4];
            Render::submitDrawList(got, state, list.begin(), list.end(), w.resources, arena, 4, submit);
            const Assets::TextureHandle expected = blend ? map : Assets::TEXTURE_HANDLE_INVALID;
            check(state.normalMap == expected, blend ? "zkresleni: vypnute normalove mapy ho nezrusi" : "zkresleni bez michani normalove mapy nedrzi");
        }
    }

    void testImage()
    {
        World w(600, false);
        const StaticSetHandle set = w.resources.staticSetRegister(w.objects);
        for (const size_t v : { size_t(0), size_t(2) })
        {
            const auto expected = image(w, Assets::STATIC_SET_HANDLE_INVALID, kViews[v]);
            const auto got = image(w, set, kViews[v]);
            const size_t drawn = expected.size() - size_t(std::count(expected.begin(), expected.end(), expected[0]));
            check(expected == got && drawn > 300, "sada (DIB, pohled " + std::to_string(v) + "): obraz je bod po bodu stejny jako po jednom");
        }
    }

}

namespace GLibppTests
{

    void runStaticSetTests()
    {
        section("Zapecena sada nemennych objektu (Engine-21)");
        StaticSetTest::testBuild();
        StaticSetTest::testSameAsSingly();
        StaticSetTest::testBatches();
        StaticSetTest::testUnbounded();
        StaticSetTest::testMisuse();
        StaticSetTest::testBlendedLast();
        StaticSetTest::testDetailLevels();
        StaticSetTest::testTextureMotion();
        StaticSetTest::testMotionPhase();
        StaticSetTest::testNormalMapsOff();
        StaticSetTest::testImage();
    }

}
