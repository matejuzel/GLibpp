#pragma once

#include "DrawConstants.h"
// Sceny, ktere musi na backendu, kde kresli karta, vyjit jako na DIB (backlog
// Funkce-4 a Funkce-5). Pouziva je test_opengl.cpp a test_d3d12.cpp; Hardware je
// zkouseny backend. Obrazy se smi lisit zaokrouhlenim, o pixel na hranach a
// tam, kde se textura filtruje (vlastnik 2026-12-29: v tom presna shoda byt nemusi).

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "FragmentShaderId.h"
#include "DrawCommand.h"
#include "DrawListSubmit.h"
#include "GuardedBackendDIB.h"
#include "MeshFactory.h"
#include "MeshModifier.h"
#include "ReferenceImage.h"
#include "ResourceManager.h"
#include "TestRunner.h"
#include "VertexEarthCurvature.h"
#include "VertexParticles.h"
#include "VertexWind.h"

namespace BackendScenes
{

    using namespace GLibpp;
    using GLibppTests::check;
    using Render::PresentImage;
    using Render::RenderTargetDescriptor;
    using Assets::FragmentShaderId;
    using Geometry::MeshFactory;
    constexpr uint32_t kSceneW = 320, kSceneH = 240;

    // vitr v jednom okamziku; ohyba jen meshe s vlastnimi hodnotami vrcholu
    template <typename Stage>
    void useWind(Stage& s)
    {
        s.backend.vertexShaderRegister(Assets::kVertexProgram<VertexWind>);
        s.drawingState.vertexShader = &Assets::kVertexProgram<VertexWind>;
        const VertexWind::Params wind = VertexWind::at(3.7, 1.0f);
        unsigned char params[Assets::kMaxVertexParams] = {};
        std::memcpy(params, &wind, sizeof(wind));
        s.drawingState.setVertexParams(s.drawingState.vertexShader, params);
    }

    // count ruznych cisel na vrchol; ctvrte VertexWind necte, jen posune dalsi vrchol
    inline void addCustom(Geometry::MeshData& mesh, uint32_t count, float scale)
    {
        mesh.customCount = count;
        mesh.custom.clear();
        for (size_t v = 0; v < mesh.positions.size(); ++v)
        {
            const float values[4] = { 0.4f * float(v % 4) * scale, 0.3f * float(v % 3) * scale, 0.7f * float(v % 9), 50.0f };
            mesh.custom.insert(mesh.custom.end(), values, values + count);
        }
    }

    // dalsi kresleni s vertex shaderem klienta (zakriveni Zeme)
    template <typename Stage>
    void useEarth(Stage& s, float bend)
    {
        s.backend.vertexShaderRegister(Assets::kVertexProgram<VertexEarthCurvature>);
        s.drawingState.vertexShader = &Assets::kVertexProgram<VertexEarthCurvature>;
        unsigned char params[Assets::kMaxVertexParams] = {};
        std::memcpy(params, &bend, sizeof(bend));
        s.drawingState.setVertexParams(s.drawingState.vertexShader, params);
    }
    template <typename Backend>
    struct SceneStage
    {
        static RenderTargetDescriptor with(uint32_t samples, RenderTargetDescriptor d)
        {
            d.samples = samples;
            return d;
        }

        uint32_t samples;   // vzorku na pixel, o ktere se zada
        Backend backend;
        Assets::ResourceManager resources;
        Render::TargetHandle color = backend.targetCreate(with(samples, RenderTargetDescriptor::FramebufferRGBA32bit(kSceneW, kSceneH)));
        Render::TargetHandle depth = backend.targetCreate(with(samples, RenderTargetDescriptor::Depthbuffer32F(kSceneW, kSceneH)));
        Render::DrawingState drawingState = backend.createDrawingState();

        explicit SceneStage(uint32_t samples = 1) : samples(samples)
        {
            drawingState.framebufferHandle = color;
            drawingState.depthbufferHandle = depth;
            drawingState.setViewport({ 0, 0, kSceneW, kSceneH });
            drawingState.setProjection(Mtx4::Perspective(0.9f, 4.0f / 3.0f, 0.5f, 60.0f));
            drawingState.setView(Mtx4::Identity());
            drawingState.clearColor = Core::Color(16, 24, 64);
            backend.clear(drawingState);
        }

        Assets::MeshHandle add(Geometry::MeshData mesh)
        {
            const Assets::MeshHandle h = resources.meshRegister(std::move(mesh));
            backend.meshRegister(h, resources.meshGet(h));
            return h;
        }

        // zapne texturu width x height pro dalsi kresleni; barvy podle color(x, y)
        template <typename ColorFn>
        void texture(uint32_t width, uint32_t height, ColorFn&& pixel, bool dynamic = false)
        {
            Assets::TextureData data;
            data.width = width;
            data.height = height;
            data.dynamic = dynamic;
            for (uint32_t y = 0; y < height; ++y)
            {
                for (uint32_t x = 0; x < width; ++x)
                {
                    data.pixels.push_back(pixel(x, y));
                }
            }
            drawingState.texture = resources.textureRegister(std::move(data));
            backend.textureRegister(drawingState.texture, resources.textureGet(drawingState.texture));
        }

        void draw(Assets::MeshHandle h, const Mtx4& model, const Core::Color& c, bool wired = false)
        {
            backend.drawMesh(drawingState, h, model, c, wired);
        }
    };

    template <typename Backend, typename SceneFn>
    GLibppTests::Image pictureOf(SceneFn scene, uint32_t samples = 1)
    {
        SceneStage<Backend> s(samples);
        scene(s);
        GLibppTests::Image out;
        const PresentImage image = s.backend.finishFrame(s.color);
        if (image.empty())
        {
            return out;
        }
        out.width = image.width;
        out.height = image.height;
        out.pixels.assign(image.pixels, image.pixels + size_t(image.width) * image.height);
        return out;
    }

    inline bool similar(uint32_t a, uint32_t b, int levels)
    {
        for (int shift = 0; shift <= 24; shift += 8)   // i alfa
        {
            if (std::abs(int((a >> shift) & 0xFF) - int((b >> shift) & 0xFF)) > levels)
            {
                return false;
            }
        }
        return true;
    }

    // Je barva p nekde nejvys radius pixelu od (x, y)?
    inline bool nearby(const GLibppTests::Image& image, int x, int y, uint32_t p, int radius, int levels)
    {
        for (int dy = -radius; dy <= radius; ++dy)
        {
            for (int dx = -radius; dx <= radius; ++dx)
            {
                const int nx = x + dx, ny = y + dy;
                if (nx >= 0 && ny >= 0 && nx < int(image.width) && ny < int(image.height) && similar(image.at(nx, ny), p, levels))
                {
                    return true;
                }
            }
        }
        return false;
    }

    // Obrazy se smi lisit o levels urovni kanalu (zaokrouhleni) a na hrane
    // o radius vedle (jina pravidla ovladace); takovych pixelu nejvys maxEdge.
    // Cary maji radius 2: kde se krizi dve, scitaji se posuny obou.
    template <typename Hardware, typename SceneFn>
    void compareWithDib(const char* name, int maxEdge, SceneFn scene, int radius = 1, int levels = 1)
    {
        const GLibppTests::Image card = pictureOf<Hardware>(scene), dib = pictureOf<Render::GuardedBackendDIB>(scene);
        if (!card.width || !card.sameSize(dib))
        {
            check(false, std::string(Hardware::kBackendName) + ", " + name + ": obraz vznikl");
            return;
        }
        int edge = 0, wrong = 0;
        std::set<uint32_t> colors;
        for (int y = 0; y < int(dib.height); ++y)
        {
            for (int x = 0; x < int(dib.width); ++x)
            {
                colors.insert(dib.at(x, y));
                if (similar(card.at(x, y), dib.at(x, y), levels))
                {
                    continue;
                }
                if (nearby(dib, x, y, card.at(x, y), radius, levels) && nearby(card, x, y, dib.at(x, y), radius, levels))
                {
                    ++edge;
                }
                else
                {
                    ++wrong;
                }
            }
        }
        const bool ok = wrong == 0 && edge <= maxEdge && colors.size() > 1;
        if (!ok)
        {
            GLibppTests::savePng(GLibppTests::failureDir() / (std::string(Hardware::kBackendName) + "-" + name + ".png"), card);
            GLibppTests::savePng(GLibppTests::failureDir() / (std::string(Hardware::kBackendName) + "-" + name + "-dib.png"), dib);
        }
        check(ok, std::string(Hardware::kBackendName) + ", scena '" + name + "' je jako na DIB (na hrane jinak " + std::to_string(edge)
            + ", spatne " + std::to_string(wrong) + ")");
    }

    // barvy bez vzoru, aby se poznal kazdy prohozeny texel
    inline uint32_t noise(uint32_t x, uint32_t y)
    {
        uint32_t h = (x * 374761393u + y * 668265263u) ^ 0x5bf03635u;
        h = (h ^ (h >> 13)) * 1274126177u;
        return 0xFF000000u | ((h ^ (h >> 16)) & 0x00FFFFFFu);
    }

    // Ulozi do s.drawingState.texture prazdnou dynamickou texturu velikosti sceny.
    template <typename Stage>
    Render::TargetHandle captureTexture(Stage& s)
    {
        s.texture(4, 4, noise, true);
        const Render::TargetHandle h = s.backend.textureTargetGet(s.drawingState.texture);
        return s.backend.captureTargetResize(h, kSceneW, kSceneH);
    }

    // Ukaze s.drawingState.texture pres cely obraz, texel na pixel.
    template <typename Stage>
    void showTexture(Stage& s)
    {
        s.drawingState.framebufferHandle = s.color;
        s.drawingState.depthbufferHandle = s.depth;
        s.drawingState.setView(Mtx4::Identity());
        s.drawingState.setProjection(Mtx4::Identity());
        s.drawingState.fragmentShader = FragmentShaderId::Textured;
        s.backend.clear(s.drawingState);
        s.draw(s.add(MeshFactory::CreateQuad(2.0f)), Mtx4::Identity(), Core::Color(1, 2, 3));
    }

    template <typename Hardware>
    void compareCapture(int filterLevels = 4)
    {
        const Core::Color orange(200, 120, 40, 90), blue(40, 90, 220);
        const Mtx4 model = Mtx4::Translation(-1.2f, 0.7f, -5.0f) * Mtx4::RotationY(0.6f) * Mtx4::RotationX(0.4f);

        compareWithDib<Hardware>("zachyceni barvy", 20, [&](auto& s)
        {
            const auto capture = captureTexture(s);
            const auto cube = s.add(MeshFactory::CreateCube(2.0f));
            s.draw(cube, model, orange);
            s.backend.targetCopyColor(s.color, capture);
            s.draw(cube, Mtx4::Translation(0.0f, 0.0f, -4.0f), blue);   // az po zachyceni
            showTexture(s);
        });
        compareWithDib<Hardware>("zachyceni hloubky", 40, [&](auto& s)
        {
            const auto capture = captureTexture(s);
            const auto cube = s.add(MeshFactory::CreateCube(2.0f));
            const auto floor = s.add(MeshFactory::CreateQuad(80.0f));
            s.draw(cube, model, orange);
            s.draw(floor, Mtx4::Translation(0.0f, -1.5f, 0.0f) * Mtx4::RotationX(-1.5707963f), blue);
            s.draw(cube, Mtx4::Translation(0.0f, 0.0f, -7.0f), blue, true);   // po dratech
            s.backend.targetCopyDepthGray(s.depth, capture);
            s.draw(cube, Mtx4::Translation(1.5f, 0.0f, -5.0f), blue);         // hloubka dal funguje
            showTexture(s);
        });
        compareWithDib<Hardware>("kresleni do textury", 60, [&](auto& s)
        {
            const auto cube = s.add(MeshFactory::CreateCube(2.0f));
            const auto quad = s.add(MeshFactory::CreateQuad(4.0f));
            s.texture(200, 150, noise, true);
            const auto image = s.backend.textureTargetGet(s.drawingState.texture);
            s.drawingState.framebufferHandle = image;
            s.drawingState.depthbufferHandle = s.backend.targetCreate(RenderTargetDescriptor::Depthbuffer32F(200, 150));
            s.drawingState.setViewport({ 0, 0, 200, 150 });
            s.backend.clear(s.drawingState);
            s.draw(cube, model, orange);
            s.draw(cube, Mtx4::Translation(1.0f, 0.0f, -7.0f), blue);
            s.drawingState.framebufferHandle = s.color;
            s.drawingState.depthbufferHandle = s.depth;
            s.drawingState.setViewport({ 0, 0, kSceneW, kSceneH });
            s.drawingState.fragmentShader = FragmentShaderId::TexturedBilinear;
            s.draw(quad, Mtx4::Translation(-1.0f, 0.0f, -6.0f) * Mtx4::RotationY(0.5f), orange);
        }, 1, 4);
        // sikmo a zmensene, jen s urovni 0: backend smi filtrovat lip nez DIB
        compareWithDib<Hardware>("sikma textura bez zmensenych urovni", 60, [&](auto& s)
        {
            const auto quad = s.add(MeshFactory::CreateQuad(4.0f));
            s.texture(200, 150, [](uint32_t x, uint32_t y) { return 0xFF000000u | (x << 16) | (y << 8) | 0x40u; }, true);
            s.drawingState.fragmentShader = FragmentShaderId::TexturedAniso;
            s.draw(quad, Mtx4::Translation(0.0f, 0.0f, -9.0f) * Mtx4::RotationY(-1.1f), orange);
        }, 1, filterLevels);
        compareWithDib<Hardware>("streamovana textura", 60, [&](auto& s)
        {
            const auto quad = s.add(MeshFactory::CreateQuad(4.0f));
            Assets::TextureData data;
            data.width = 5;
            data.height = 3;
            for (uint32_t i = 0; i < 15; ++i)
            {
                data.pixels.push_back(noise(i, 4));
            }
            s.drawingState.texture = Assets::TextureHandle{ 6, 0 };
            s.backend.textureReserve(s.drawingState.texture);
            s.drawingState.fragmentShader = FragmentShaderId::Textured;
            s.backend.textureStream(s.drawingState.texture, Render::prepareTexture(data));
            s.draw(quad, Mtx4::Translation(-1.5f, 0.0f, -7.0f), blue);
            data.pixels[7] = 0xFFFFFFFFu;
            s.backend.textureStream(s.drawingState.texture, Render::prepareTexture(data));   // nakreslene uz se nezmeni
            s.draw(quad, Mtx4::Translation(1.8f, 1.0f, -9.0f), blue);
            s.backend.textureEvict(s.drawingState.texture);
            s.draw(quad, Mtx4::Translation(1.8f, -2.5f, -12.0f), blue);            // bez obsahu barva instance
        });
        compareWithDib<Hardware>("zmena meshe", 60, [&](auto& s)
        {
            Geometry::MeshData ball = MeshFactory::CreateIcosphere(1.0f, 1);
            Geometry::MeshModifier::SmoothNormals(ball, 180.0f);
            const auto h = s.add(ball);
            const auto quad = s.add(MeshFactory::CreateQuad(2.0f));
            Geometry::MeshData bare = MeshFactory::CreateQuad(2.0f);
            const std::vector<float> uvs = bare.uvs;
            bare.uvs.clear();
            const auto noUv = s.add(bare);
            s.drawingState.lightX = 0.6f;
            s.drawingState.lightY = 0.7f;
            s.drawingState.lightZ = 0.4f;
            s.drawingState.fragmentShader = FragmentShaderId::SmoothLambert;
            s.draw(h, Mtx4::Translation(-2.0f, 1.0f, -7.0f), orange);
            for (Vec4& p : ball.positions)
            {
                p.x *= 1.8f;
            }
            for (float& n : ball.normals)
            {
                n = -n;
            }
            ball.indices[4] = ball.indices[3];                       // indexy se neprenesou
            s.backend.meshUpdate(h, ball);
            s.draw(h, Mtx4::Translation(2.0f, 1.0f, -7.0f), orange);
            ball.positions.pop_back();
            for (Vec4& p : ball.positions)
            {
                p.y *= 5.0f;
            }
            s.backend.meshUpdate(h, ball);                            // jiny pocet vrcholu: preskoci se
            s.backend.meshUpdate(Assets::MeshHandle{ 99, 0 }, ball);  // neznamy taky
            s.draw(h, Mtx4::Translation(2.0f, -1.5f, -8.0f), blue);

            s.texture(5, 3, noise);
            s.drawingState.fragmentShader = FragmentShaderId::Textured;
            Geometry::MeshData moved = MeshFactory::CreateQuad(2.0f);
            for (float& uv : moved.uvs)
            {
                uv *= 2.0f;
            }
            s.backend.meshUpdate(quad, moved);
            s.draw(quad, Mtx4::Translation(-2.5f, -1.5f, -8.0f), orange);
            moved.uvs.pop_back();
            for (float& uv : moved.uvs)
            {
                uv = 0.0f;
            }
            for (Vec4& p : moved.positions)
            {
                p.y *= 0.4f;              // polohy se zmeni i tak, uz nakreslene ne
            }
            s.backend.meshUpdate(quad, moved);                        // UV spatne delky zustanou puvodni
            s.draw(quad, Mtx4::Translation(-0.3f, -1.5f, -8.0f), orange);
            bare.uvs = uvs;
            s.backend.meshUpdate(noUv, bare);                         // mesh, ktery UV nemel, je dostane
            s.draw(noUv, Mtx4::Translation(0.0f, 2.2f, -9.0f), orange);
        });
    }

    // tytez pocty jako DIB, i na hranicich zaberu a se zakrivenim
    template <typename Backend>
    std::vector<uint64_t> triangleCounts()
    {
        SceneStage<Backend> s;
        s.backend.frameStatsEnable(true);
        const auto terrain = s.add(MeshFactory::CreateGridHeightmap(65, 2.0f, 5.0f, 7u, 16.0f));   // 8192 trojuhelniku
        const auto cube = s.add(MeshFactory::CreateCube(2.0f));
        std::vector<uint64_t> counts;
        const auto take = [&]
        {
            const Render::FrameStats f = s.backend.frameStatsTake();
            counts.push_back(f.trianglesSubmitted);
            counts.push_back(f.trianglesDrawn);
        };
        const Mtx4 ground = Mtx4::Translation(-64.3f, -4.0f, 20.7f) * Mtx4::RotationX(-1.5707963f);
        for (const bool wired : { false, true })
        {
            s.draw(terrain, ground, Core::Color(1, 2, 3), wired);
            take();
        }
        useEarth(s, 0.01f);
        s.draw(terrain, ground, Core::Color(1, 2, 3));
        take();
        useWind(s);
        Geometry::MeshData swaying = MeshFactory::CreateGridHeightmap(65, 2.0f, 5.0f, 7u, 16.0f);
        addCustom(swaying, 3, 1.0f);
        s.draw(s.add(std::move(swaying)), ground, Core::Color(1, 2, 3));
        take();
        s.drawingState.vertexShader = &Assets::kVertexProgram<Assets::VertexTransform>;
        std::vector<Render::MeshDrawItem> items;
        for (int i = 0; i < 300; ++i)   // vlevo i vpravo venku, za kamerou, za far rovinou
        {
            items.push_back({ Mtx4::Translation(-30.0f + 0.21f * float(i), 0.13f, 9.0f - 0.37f * float(i % 200)), Core::Color(1, 2, 3) });
        }
        s.backend.drawMeshBatch(s.drawingState, cube, items.data(), 300);
        take();
        s.draw(cube, Mtx4::Translation(0.0f, 0.0f, -6.0f), Core::Color(1, 2, 3));
        s.draw(cube, Mtx4::Translation(0.0f, 0.0f, -6.0f), Core::Color(1, 2, 3), true);
        take();
        take();                                    // nic noveho
        s.draw(cube, Mtx4::Translation(0.0f, 0.0f, -6.0f), Core::Color(1, 2, 3));
        s.backend.frameStatsEnable(false);
        s.backend.frameStatsEnable(true);           // nevyzvednute se zahodi
        s.draw(cube, Mtx4::Translation(0.0f, 0.0f, -6.0f), Core::Color(1, 2, 3));
        take();
        check(!s.backend.finishFrame(s.color).empty(), "statistika trojuhelniku: snimek je bez chyby");
        return counts;
    }

    template <typename Hardware>
    void compareTriangleCounts()
    {
        const std::vector<uint64_t> card = triangleCounts<Hardware>(), dib = triangleCounts<Render::GuardedBackendDIB>();
        std::string text;
        for (size_t i = 0; i < card.size() && i < dib.size(); ++i)
        {
            text += " " + std::to_string(card[i]) + "/" + std::to_string(dib[i]);
        }
        check(card == dib && dib[1] > 0 && dib[1] < dib[0] && dib[3] < dib[1], "statistika trojuhelniku: stejna cisla jako DIB (" + text + " )");
    }

    template <typename Hardware>
    void compareTextures()
    {
        const Core::Color orange(200, 120, 40), blue(40, 90, 220), green(60, 170, 80), white(235, 235, 235);
        const Mtx4 lying = Mtx4::RotationX(-1.5707963f);
        const Mtx4 tilted = Mtx4::Translation(0.0f, 0.0f, -5.0f) * Mtx4::RotationY(0.8f) * Mtx4::RotationX(-0.4f);

        // rozmer jiny nez mocnina dvou a jiny v obou osach; UV az do 2.5 a zaporne (opakovani)
        const auto repeated = [](float from, float to)
        {
            Geometry::MeshData quad = MeshFactory::CreateQuad(4.0f);
            for (float& uv : quad.uvs)
            {
                uv = from + uv * (to - from);
            }
            return quad;
        };

        compareWithDib<Hardware>("textura bez filtru", 200, [&](auto& s)
        {
            const auto quad = s.add(repeated(-1.2f, 1.3f));
            s.texture(5, 3, noise);
            s.drawingState.fragmentShader = FragmentShaderId::Textured;
            s.draw(quad, tilted, orange);
        });
        compareWithDib<Hardware>("textura bilinearni", 60, [&](auto& s)
        {
            const auto quad = s.add(repeated(-1.2f, 1.3f));
            s.texture(5, 3, noise, true);
            s.drawingState.fragmentShader = FragmentShaderId::TexturedBilinear;
            s.draw(quad, tilted, orange);
        }, 1, 4);
        compareWithDib<Hardware>("textura bilinearni se zmensenymi urovnemi", 60, [&](auto& s)
        {
            const auto quad = s.add(repeated(-1.2f, 1.3f));
            s.texture(5, 3, noise);
            s.drawingState.fragmentShader = FragmentShaderId::TexturedBilinear;
            s.draw(quad, tilted, orange);
        }, 1, 4);
        // zvetsena textura: uroven 0 na obou backendech
        compareWithDib<Hardware>("textura s filtrem a svetlem", 60, [&](auto& s)
        {
            const auto quad = s.add(repeated(0.0f, 1.0f));
            s.texture(9, 6, noise);
            s.drawingState.lightX = 0.4f;
            s.drawingState.lightY = 0.3f;
            s.drawingState.lightZ = 0.8f;
            s.drawingState.lightAmbient = Render::lightGray(0.3f);
            s.drawingState.lightDiffuse = Render::lightGray(1.0f - 0.3f);
            s.drawingState.fragmentShader = FragmentShaderId::TexturedAniso;
            s.draw(quad, Mtx4::Translation(-1.6f, 1.0f, -7.0f) * Mtx4::RotationY(0.3f), orange);
            s.drawingState.fragmentShader = FragmentShaderId::TexturedLit;
            s.draw(quad, Mtx4::Translation(2.4f, 1.0f, -8.0f) * Mtx4::RotationY(-0.7f), orange);
            s.drawingState.textureTint = 0xFF80FF20u;
            s.draw(quad, Mtx4::Translation(0.0f, -2.6f, -8.0f) * Mtx4::RotationX(-0.6f), orange);
        }, 1, 4);
        compareWithDib<Hardware>("mlha na texture", 60, [&](auto& s)
        {
            const auto quad = s.add(MeshFactory::CreateQuad(3.0f));
            s.texture(5, 3, noise);
            s.drawingState.fogColor = Core::Color(180, 190, 210);
            s.drawingState.fogDensity = 0.06f;
            s.drawingState.fragmentShader = FragmentShaderId::Textured;
            s.draw(quad, Mtx4::Translation(-0.5f, 1.0f, -9.0f), orange);
        });
        compareWithDib<Hardware>("mesh bez UV", 60, [&](auto& s)
        {
            Geometry::MeshData bare = MeshFactory::CreateQuad(2.0f);
            bare.uvs.clear();
            const auto noUv = s.add(std::move(bare));
            s.texture(4, 4, noise);
            s.drawingState.fragmentShader = FragmentShaderId::Textured;
            s.draw(noUv, Mtx4::Translation(0.0f, -1.2f, -6.0f), green);
        });
    }

    // Vyhlazovani hran (Funkce-40). Sceny maji jen dve ciste barvy, takze
    // kazda jina muze vzniknout jen sloucenim vzorku na hrane.
    template <typename Hardware>
    void testAntialiasing()
    {
        const std::string who = std::string(Hardware::kBackendName) + ", vyhlazovani: ";
        const Core::Color white(255, 255, 255), black(0, 0, 0);
        const auto between = [](const GLibppTests::Image& image)
        {
            int n = 0;
            for (const uint32_t p : image.pixels)
            {
                if (((p >> 8) & 0xFF) != 0 && ((p >> 8) & 0xFF) != 255)
                {
                    ++n;
                }
            }
            return n;
        };
        // pixely, kolem kterych je v obrazu bez vyhlazeni jedina barva, musi zustat;
        // dva smi byt jine: skvira uzsi nez pixel je videt az s vyhlazenim
        const auto inside = [](const GLibppTests::Image& plain, const GLibppTests::Image& smooth, int levels)
        {
            int wrong = 0, compared = 0;
            for (int y = 1; y + 1 < int(plain.height); ++y)
            {
                for (int x = 1; x + 1 < int(plain.width); ++x)
                {
                    bool same = true;
                    for (int i = 0; i < 9; ++i)
                    {
                        same = same && similar(plain.at(x + i % 3 - 1, y + i / 3 - 1), plain.at(x, y), levels);
                    }
                    if (!same)
                    {
                        continue;
                    }
                    ++compared;
                    if (!similar(plain.at(x, y), smooth.at(x, y), levels))
                    {
                        ++wrong;
                    }
                }
            }
            return wrong <= 2 && compared > int(kSceneW * kSceneH / 2);
        };
        const auto start = [&](auto& s)
        {
            s.drawingState.clearColor = black;
            s.backend.clear(s.drawingState);
            s.drawingState.fragmentShader = FragmentShaderId::Solid;
        };

        // sikme hrany a prunik dvou teles (o tom rozhoduje hloubka)
        const auto edges = [&](auto& s)
        {
            start(s);
            const auto cube = s.add(MeshFactory::CreateCube(2.0f));
            s.draw(cube, Mtx4::Translation(-0.6f, 0.3f, -6.0f) * Mtx4::RotationY(0.6f) * Mtx4::RotationX(0.4f), white);
            s.draw(cube, Mtx4::Translation(0.5f, -0.2f, -6.3f) * Mtx4::RotationY(0.2f) * Mtx4::RotationX(0.9f), black);
        };
        const GLibppTests::Image plain = pictureOf<Hardware>(edges), smooth = pictureOf<Hardware>(edges, 4);
        check(plain.sameSize(smooth) && between(plain) == 0 && between(smooth) > 150, who + "hrany maji mezistupne, bez nej zadny ("
              + std::to_string(between(smooth)) + ")");
        check(plain.sameSize(smooth) && inside(plain, smooth, 0), who + "plochy a prekryti jsou stejne jako bez nej");

        // tvar z alfa testu: ctverec z peti pruhu, kazdy druhy je dira
        const auto cutout = [&](auto& s)
        {
            start(s);
            s.drawingState.fragmentShader = FragmentShaderId::Textured;
            s.drawingState.alphaTest = true;
            s.texture(4, 4, [](uint32_t x, uint32_t) { return x < 2 ? 0x00FFFFFFu : 0xFFFFFFFFu; });
            s.draw(s.add(MeshFactory::CreateQuad(4.0f)), Mtx4::Translation(0.0f, 0.0f, -5.0f) * Mtx4::RotationZ(0.3f), white);
            // za dirou: zahozeny vzorek nesmel zapsat hloubku
            s.drawingState.texture = Assets::TEXTURE_HANDLE_INVALID;
            s.drawingState.fragmentShader = FragmentShaderId::Solid;
            s.draw(s.add(MeshFactory::CreateQuad(1.5f)), Mtx4::Translation(-1.0f, -0.4f, -5.5f), white);
        };
        const GLibppTests::Image cut = pictureOf<Hardware>(cutout), cutSmooth = pictureOf<Hardware>(cutout, 4);
        const auto alphaEdge = [&](const GLibppTests::Image& image)   // jen okraj diry uprostred ctverce
        {
            int n = 0;
            for (int y = 60; y < 180; ++y)
            {
                for (int x = 130; x < 190; ++x)
                {
                    const uint32_t g = (image.at(x, y) >> 8) & 0xFF;
                    n += g != 0 && g != 255;
                }
            }
            return n;
        };
        check(cut.sameSize(cutSmooth) && alphaEdge(cut) == 0 && alphaEdge(cutSmooth) > 40, who + "okraj alfa testu ma mezistupne ("
              + std::to_string(cutSmooth.width ? alphaEdge(cutSmooth) : 0) + ")");
        check(cut.sameSize(cutSmooth) && inside(cut, cutSmooth, 0), who + "alfa test necha tvar, kde byl");

        // zachycena barva = hotovy obraz; hloubka jako bez vyhlazeni
        const auto captured = [&](auto& s)
        {
            const auto capture = captureTexture(s);
            const auto texture = s.drawingState.texture;
            s.drawingState.texture = Assets::TEXTURE_HANDLE_INVALID;
            edges(s);
            s.backend.targetCopyColor(s.color, capture);
            s.drawingState.texture = texture;
            showTexture(s);
        };
        const GLibppTests::Image shown = pictureOf<Hardware>(captured, 4);
        check(shown.sameSize(smooth) && shown.pixels == smooth.pixels, who + "zachycena barva je slouceny obraz");
        const auto capturedDepth = [&](auto& s)
        {
            const auto capture = captureTexture(s);
            const auto quad = s.add(MeshFactory::CreateQuad(3.0f));
            s.draw(quad, Mtx4::Translation(-0.5f, 0.0f, -5.0f), white);
            s.draw(quad, Mtx4::Translation(0.5f, 0.5f, -9.0f), white);
            s.backend.targetCopyDepthGray(s.depth, capture);
            showTexture(s);
        };
        const GLibppTests::Image gray = pictureOf<Hardware>(capturedDepth), graySmooth = pictureOf<Hardware>(capturedDepth, 4);
        check(gray.sameSize(graySmooth) && gray.pixels[0] != gray.at(kSceneW / 2, kSceneH / 2) && inside(gray, graySmooth, 1),
              who + "zachycena hloubka je jako bez nej");

        // osy a dratovy model se do vic vzorku nakresli taky
        const GLibppTests::Image lines = pictureOf<Hardware>([&](auto& s)
        {
            start(s);
            s.backend.drawAxis(s.drawingState, Mtx4::Translation(0.3f, 0.2f, -4.0f) * Mtx4::RotationY(0.5f));
            s.draw(s.add(MeshFactory::CreateCube(2.0f)), Mtx4::Translation(-1.0f, 0.0f, -6.0f), white, true);
        }, 4);
        int red = 0, whites = 0;
        for (const uint32_t p : lines.pixels)
        {
            red += ((p >> 16) & 0xFF) > 100 && ((p >> 8) & 0xFF) < 30;
            whites += (p & 0xFF) > 100 && ((p >> 16) & 0xFF) > 100;
        }
        check(red > 10 && whites > 100, who + "osy i draty se kresli");

        // hloubka s jinym poctem vzorku se nepripoji: rozhoduje poradi, zadna chyba
        const GLibppTests::Image unmatched = pictureOf<Hardware>([&](auto& s)
        {
            start(s);
            s.drawingState.depthbufferHandle = s.backend.targetCreate(std::remove_reference_t<decltype(s)>::with(4, RenderTargetDescriptor::Depthbuffer32F(kSceneW, kSceneH)));
            s.backend.clear(s.drawingState);
            const auto quad = s.add(MeshFactory::CreateQuad(2.0f));
            s.draw(quad, Mtx4::Translation(0.0f, 0.0f, -4.0f), black);
            s.draw(quad, Mtx4::Translation(0.0f, 0.0f, -6.0f), white);   // dal, ale pozdeji
        });
        check(unmatched.width && unmatched.at(kSceneW / 2, kSceneH / 2) == white.toRGBA(), who + "hloubka s jinym poctem vzorku se nepouzije");

        // pocet vzorku: skutecny v popisu, drzi pres zmenu rozmeru, textura ma jeden
        {
            SceneStage<Hardware> s(4);
            const auto samplesOf = [&](Render::TargetHandle h) { return s.backend.targetGet(h).descriptor.samples; };
            check(samplesOf(s.color) == 4 && samplesOf(s.depth) == 4, who + "4 vzorky karta umi");
            check(s.backend.targetResize(s.color, 100, 80) != Render::TARGET_INVALID && samplesOf(s.color) == 4, who + "zmena rozmeru pocet vzorku necha");
            const auto many = s.backend.targetCreate(SceneStage<Hardware>::with(1000, RenderTargetDescriptor::FramebufferRGBA32bit(8, 8)));
            const auto three = s.backend.targetCreate(SceneStage<Hardware>::with(3, RenderTargetDescriptor::Depthbuffer32F(8, 8)));
            const auto none = s.backend.targetCreate(SceneStage<Hardware>::with(0, RenderTargetDescriptor::FramebufferRGBA32bit(8, 8)));
            const auto texture = s.backend.targetCreate(SceneStage<Hardware>::with(4, RenderTargetDescriptor::Texture(8, 8)));
            check(samplesOf(many) >= 4 && samplesOf(many) <= 16 && samplesOf(three) <= 3 && samplesOf(none) == 1 && samplesOf(texture) == 1,
                  who + "neumi-li karta pozadovany pocet, snizi se; textura ma vzdy jeden");
        }
    }

    // Rub (Material::cullBack, Funkce-51): ctverec na cernem pozadi licem nebo
    // rubem ke kamere, ve vsech zpusobech kresleni.
    template <typename Hardware>
    void testCullBack()
    {
        const std::string who = std::string(Hardware::kBackendName) + ", rub: ";
        const Mtx4 ahead = Mtx4::Translation(0.0f, 0.0f, -5.0f), around = Mtx4::RotationY(3.1415927f);
        // naklonena plocha, ktera prochazi blizkou rovinou
        const Mtx4 near0 = Mtx4::Translation(0.0f, -0.6f, -1.0f) * Mtx4::RotationX(-1.3f);
        const auto drawn = [&](const Mtx4& model, bool cull, bool blend = false, bool depth = true, bool wired = false, uint32_t samples = 1)
        {
            const GLibppTests::Image image = pictureOf<Hardware>([&](auto& s)
            {
                s.drawingState.clearColor = Core::Color(0, 0, 0);
                s.backend.clear(s.drawingState);
                s.drawingState.fragmentShader = FragmentShaderId::Solid;
                if (!depth)
                {
                    s.drawingState.depthbufferHandle = Render::TARGET_INVALID;
                }
                s.drawingState.cullBack = cull;
                s.drawingState.blend = blend;
                s.draw(s.add(MeshFactory::CreateQuad(4.0f)), model, Core::Color(255, 255, 255), wired);
            }, samples);
            int n = 0;
            for (const uint32_t p : image.pixels)
            {
                n += (p & 0xFF) != 0;
            }
            return image.width ? n : -1;
        };
        for (const uint32_t samples : { 1u, 4u })
        {
            for (const bool blend : { false, true })
            {
                for (const bool depth : { true, false })
                {
                    const std::string how = std::string(blend ? "michani, " : "") + (depth ? "" : "bez hloubky, ") + std::to_string(samples) + " vz.: ";
                    const int face = drawn(ahead, false, blend, depth, false, samples);
                    check(face > 1000 && drawn(ahead, true, blend, depth, false, samples) == face, who + how + "lic se kresli cely");
                    check(drawn(ahead * around, false, blend, depth, false, samples) > 1000 && drawn(ahead * around, true, blend, depth, false, samples) == 0,
                          who + how + "rub jen bez cullBack");
                }
            }
        }
        check(drawn(near0, true) > 1000 && drawn(near0, true) == drawn(near0, false), who + "lic protinajici blizkou rovinu se kresli cely");
        check(drawn(near0 * around, false) > 1000 && drawn(near0 * around, true) == 0, who + "rub protinajici blizkou rovinu se vynecha");
        check(drawn(ahead * around, true, false, true, true) > 100, who + "drateny model kresli obe strany");
        const Mtx4 mirror = Mtx4::Scaling(-1.0f, 1.0f, 1.0f);
        check(drawn(ahead * mirror, true) == 0 && drawn(ahead * around * mirror, true) > 1000, who + "zrcadlici transformace strany prohodi");
        // dalsi kresleni uz rub zase ma
        const GLibppTests::Image after = pictureOf<Hardware>([&](auto& s)
        {
            s.drawingState.clearColor = Core::Color(0, 0, 0);
            s.backend.clear(s.drawingState);
            s.drawingState.fragmentShader = FragmentShaderId::Solid;
            const auto quad = s.add(MeshFactory::CreateQuad(4.0f));
            s.drawingState.cullBack = true;
            s.draw(quad, ahead * around, Core::Color(255, 0, 0));
            s.drawingState.cullBack = false;
            s.draw(quad, ahead * around, Core::Color(0, 255, 0));
        });
        check(after.width && (after.at(kSceneW / 2, kSceneH / 2) & 0xFFFFFF) == 0x00FF00, who + "plati jen pro sve kresleni");
    }

    // Mapa stinu dostane posunuty povrch a dosah se v ni meri od kamery, ne od svetla.
    template <typename Hardware>
    void testDisplacedShadow(const std::string& who)
    {
        // prumerna hloubka desky v mape stinu, deska je 8 pred kamerou a svetlo sviti shora
        const auto plateDepth = [](uint8_t height, float reach)
        {
            Render::TargetCopy map;
            pictureOf<Hardware>([&](auto& s)
            {
                s.texture(4, 4, [&](uint32_t, uint32_t) { return (uint32_t(height) << 24) | 0x00FFFFFFu; });
                Geometry::MeshData quad = MeshFactory::CreateQuad(4.0f);
                quad.customCount = 3;
                for (size_t i = 0; i < quad.positions.size(); ++i)
                {
                    quad.custom.insert(quad.custom.end(), { 0.0f, 0.0f, 1.0f });
                }
                Assets::MeshInstance plate;
                plate.mesh = s.add(std::move(quad));
                plate.localTransform = Mtx4::Translation(0.0f, 0.0f, -8.0f) * Mtx4::RotationX(-1.5707963f);
                plate.material = s.resources.materialRegister({ .shader = FragmentShaderId::Lambert,
                    .displacement = 2.0f, .displacementMap = s.drawingState.texture });
                Render::DrawList list(4);
                list.setView(Mtx4::Translation(-30.0f, 0.0f, 0.0f));   // stred sveta neni v kamere
                plate.localTransform = Mtx4::Translation(30.0f, 0.0f, 0.0f) * plate.localTransform;
                list.setDisplacement({ .reach = reach, .finest = 0.5f });
                list.setLight(Vec4(0.0f, 1.0f, 0.0f, 0.0f), 0.3f);
                list.castShadows(s.resources.staticSetRegister({ plate }), 40.0f);
                Render::SubmitState state;
                state.shadowMap = s.backend.shadowMapCreate(1024, 1024);
                state.shadowMapSize = 1024;
                Render::MeshDrawItem arena[4];
                Render::submitDrawList(s.backend, s.drawingState, list.begin(), list.end(), s.resources, arena, 4, state);
                s.backend.targetRead(state.shadowMap, map);
            });
            double sum = 0.0;
            int count = 0;
            for (const float d : map.depth)
            {
                if (d > 0.0f && d < 1.0f)
                {
                    sum += d;
                    ++count;
                }
            }
            return count ? float(sum / count) : -1.0f;
        };
        const float plain = plateDepth(255, 2.0f);   // mimo dosah
        const float raised = plateDepth(255, 1000.0f);
        const float lowered = plateDepth(0, 1000.0f);
        const float step = plain - raised;
        check(plain > 0.0f && raised > 0.0f && step > 0.001f && std::fabs((lowered - plain) - step) < 0.1f * step,
            who + "mapa stinu dostane posunuty povrch (" + std::to_string(raised) + ", " + std::to_string(plain) + ", " + std::to_string(lowered) + ")");

        Render::DrawingState state;
        state.displacement = 0.5f;
        state.displacementTile = 4.0f;
        state.displacementReach = 30.0f;
        state.displacementFinest = 0.125f;
        const auto rowsFor = [&]
        {
            return Render::meshConstants(state, kSceneW, kSceneH, false, false, 0, true, true, false, 1);
        };
        state.setView(Mtx4::RotationX(0.3f) * Mtx4::RotationY(0.7f) * Mtx4::Translation(-3.0f, -4.0f, -5.0f));
        const Render::MeshConstants seen = rowsFor();
        const float* const settings = seen.u[Render::kDisplacementRow];
        const float* const origin = seen.u[Render::kDisplacementRow + 1];
        check(settings[0] == 0.5f && settings[1] == 0.25f && settings[2] == 30.0f && settings[3] == 0.125f
              && origin[0] == 0.0f && origin[1] == 0.0f && origin[2] == 0.0f,
            who + "shader dostane nastaveni a pri kresleni obrazu meri od kamery");
        state.beginShadowPass();
        const Mtx4 light = Mtx4::Translation(1.0f, 2.0f, 3.0f) * Mtx4::RotationX(1.1f);
        state.setView(light);
        const Render::MeshConstants shaded = rowsFor();
        const float* const viewer = shaded.u[Render::kDisplacementRow + 1];
        const Vec4 expected = light * Vec4(3.0f, 4.0f, 5.0f, 1.0f);
        check(GLibppTests::nearlyEqual(viewer[0], expected.x, 1e-3f) && GLibppTests::nearlyEqual(viewer[1], expected.y, 1e-3f)
              && GLibppTests::nearlyEqual(viewer[2], expected.z, 1e-3f), who + "ve stinovem pruchodu se dosah meri od kamery");
    }

    // Posunuti povrchu (Material::displacement): ctverec 4 x 4 pred kamerou, kazdy
    // vrchol se posouva stejne. Co je videt, rika sirka ctverce v radku stredem obrazu.
    struct DisplacedScene
    {
        int axis = 2;                       // ktera osa meshe miri ke kamere: 0 = X, 1 = Y, 2 = Z
        float amount = 2.0f;                // DrawingState::displacement
        int low = 255;                      // vyska v leve pulce mapy 0..255
        int high = 255;                     // a v prave
        bool ramp = false;                  // misto toho roste plynule od 0 do 255
        bool ridge = false;                 // misto toho 255 jen kolem y = 0, jinde 128
        bool cullBack = false;
        float tile = 5.0f;
        float push = 1.0f;                  // sila posunu ve vrcholech
        bool leftFixed = false;             // vrcholy vlevo maji nulu
        uint32_t customCount = 3;
        bool area = false;                  // misto toho namerena mapa pres obdelnik areaWidth x 16 kolem stredu meshe (Material::measured)
        float areaWidth = 8.0f;
        bool areaLost = false;              // jeji mapa chybi
        float side = 0.0f;                  // o kolik je ctverec vpravo od stredu obrazu
        float rough = 0.0f;                 // a na ni displacement s vyskou 255
        uint32_t normal = 0x808080u;        // jeji barva
        float shift = 0.0f;                 // o kolik je mesh ve svych souradnicich posunuty
        float away = 6.0f;
        float scale = 1.0f;                 // meritko modelu
        float turn = 0.0f;                  // natoceni kolem svisle osy
        float reach = 1.0e5f;
        uint32_t samples = 1;
        FragmentShaderId shader = FragmentShaderId::Solid;
        float bend = 0.0f;                  // ne 0 = vertex shader klienta, ktery posun dovoli (VertexEarthCurvature)
        bool foreignShader = false;         // vertex shader, ktery ho nedovoli (VertexWind)
    };

    // krajni pixely kresleneho v radku stredem obrazu, od stredu doleva a doprava
    struct Extent
    {
        int left = 0;
        int right = 0;
    };

    inline Extent extentOf(const GLibppTests::Image& image)
    {
        Extent extent;
        if (!image.width)
        {
            return extent;
        }
        const uint32_t background = image.at(0, 0);
        const int center = int(kSceneW) / 2;
        for (int x = 0; x < int(kSceneW); ++x)
        {
            if (image.at(x, kSceneH / 2) != background)
            {
                extent.left = std::max(extent.left, center - x);
                extent.right = std::max(extent.right, x + 1 - center);
            }
        }
        return extent;
    }

    template <typename Hardware>
    GLibppTests::Image displacedPicture(const DisplacedScene& want)
    {
        return pictureOf<Hardware>([&](auto& s)
        {
            Geometry::MeshData quad = MeshFactory::CreateQuad(4.0f);
            quad.customCount = want.customCount;
            Mtx4 facing = Mtx4::Identity();
            for (Vec4& p : quad.positions)
            {
                const bool fixed = want.leftFixed && p.x < 0.0f;
                float custom[4] = {};
                custom[want.axis] = fixed ? 0.0f : want.push;
                quad.custom.insert(quad.custom.end(), custom, custom + want.customCount);
                p.x += want.shift;
                if (want.axis == 0)
                {
                    p = Vec4(0.0f, p.y, -p.x, 1.0f);
                    facing = Mtx4::RotationY(-1.5707963f);
                }
                else if (want.axis == 1)
                {
                    p = Vec4(p.x, 0.0f, -p.y, 1.0f);
                    facing = Mtx4::RotationX(1.5707963f);
                }
            }
            s.texture(64, 64, [&](uint32_t x, uint32_t y)
            {
                uint32_t height = want.ramp ? 4u * x + 2u : uint32_t(x < 32 ? want.low : want.high);
                if (want.ridge)
                {
                    // stred ctverce je v namerene mape uprostred, v opakovane na okraji
                    const bool onRidge = want.area ? y >= 26 && y < 38 : y < 6 || y >= 58;
                    height = onRidge ? 255u : 128u;
                }
                return (height << 24) | (want.area ? want.normal : 0x00FFFFFFu);
            });
            if (want.area)
            {
                s.drawingState.measured = { .map = want.areaLost ? Assets::TEXTURE_HANDLE_INVALID : s.drawingState.texture, .heightRange = want.amount,
                    .x = want.shift - 0.5f * want.areaWidth, .z = -8.0f, .width = want.areaWidth, .depth = 16.0f };
                s.texture(4, 4, [](uint32_t, uint32_t) { return 0xFFFFFFFFu; });
            }
            s.drawingState.displacementMap = s.drawingState.texture;
            s.drawingState.texture = Assets::TEXTURE_HANDLE_INVALID;
            s.drawingState.displacement = want.area ? want.rough : want.amount;
            s.drawingState.displacementTile = want.tile;
            s.drawingState.displacementReach = want.reach;
            s.drawingState.displacementFinest = 0.25f;
            s.drawingState.cullBack = want.cullBack;
            s.drawingState.fragmentShader = want.shader;
            s.drawingState.lightX = 0.8f;
            s.drawingState.lightZ = 0.6f;
            const Assets::MeshHandle mesh = s.add(std::move(quad));
            if (want.bend != 0.0f)
            {
                useEarth(s, want.bend);   // az po meshi: pipeline se pripravi i pro pozdeji ohlaseny shader
            }
            if (want.foreignShader)
            {
                s.drawingState.vertexShader = &Assets::kVertexProgram<VertexWind>;
                s.backend.vertexShaderRegister(*s.drawingState.vertexShader);
            }
            s.draw(mesh, Mtx4::Translation(want.side, 0.0f, -want.away) * Mtx4::RotationY(want.turn)
                       * Mtx4::Translation(-want.shift * want.scale, 0.0f, 0.0f) * Mtx4::Scaling(want.scale) * facing,
                   Core::Color(250, 200, 100));
        }, want.samples);
    }

    template <typename Hardware>
    void testDisplacement()
    {
        const std::string who = std::string(Hardware::kBackendName) + ", posunuti povrchu: ";
        // pulka sirky v pixelech, kdyz je okraj ctverce v dane vzdalenosti
        const auto halfAt = [](float distance, float half = 2.0f)
        {
            return half / distance * float(kSceneH) * 0.5f / std::tan(0.45f);
        };
        const auto drawn = [&](const DisplacedScene& want, float left, float right, const std::string& what)
        {
            const Extent extent = extentOf(displacedPicture<Hardware>(want));
            check(std::fabs(float(extent.left) - left) <= 1.5f && std::fabs(float(extent.right) - right) <= 1.5f,
                who + what + " (" + std::to_string(extent.left) + ", " + std::to_string(extent.right) + "; ma byt "
                + std::to_string(int(left)) + ", " + std::to_string(int(right)) + ")");
        };
        const auto both = [&](const DisplacedScene& want, float distance, const std::string& what)
        {
            drawn(want, halfAt(distance), halfAt(distance), what);
        };
        both({ .amount = 0.0f }, 6.0f, "bez nej zustane povrch, kde je");
        both({}, 5.0f, "nejvyssi misto se zvedne o pulku rozdilu");
        both({ .low = 0, .high = 0 }, 7.0f, "nejnizsi o pulku klesne");
        both({ .low = 128, .high = 128 }, 6.0f, "prostredni vyska je puvodni povrch");
        both({ .push = 0.5f }, 5.5f, "vrchol s polovicni silou se posune o polovinu");
        both({ .samples = 4 }, 5.0f, "s vyhlazovanim hran");
        both({ .cullBack = true }, 5.0f, "lic zustane licem");
        both({ .ridge = true, .tile = 8.0f }, 5.0f, "trojuhelniky se deli: hreben je i mezi vrcholy");
        both({ .customCount = 0 }, 6.0f, "mesh bez posunu ve vrcholech se neposouva");
        both({ .customCount = 4 }, 6.0f, "ani mesh s jinym poctem hodnot");
        both({ .away = 12.0f, .scale = 2.0f }, 5.0f, "posun roste s meritkem modelu");
        both({ .reach = 5.0f }, 6.0f, "za dosahem zustane puvodni povrch");
        const float edge = std::sqrt(6.0f * 6.0f + 2.0f * 2.0f);
        both({ .reach = 9.0f }, 6.0f - (2.0f - 2.0f * edge / 9.0f), "od pulky dosahu posun slabne");

        // mapa se opakuje po 5: x = 2 je v 0.4 (leva pulka), x = -2 v 0.6 (prava)
        drawn({ .low = 0, .high = 255 }, halfAt(5.0f), halfAt(7.0f), "vysku urcuje misto v meshi, povrch miri po Z");
        drawn({ .axis = 1, .low = 0, .high = 255 }, halfAt(5.0f), halfAt(7.0f), "povrch miri po Y");
        drawn({ .axis = 0, .low = 0, .high = 255 }, halfAt(7.0f), halfAt(5.0f), "povrch miri po X");
        drawn({ .leftFixed = true }, halfAt(6.0f), halfAt(5.0f), "vrcholy s nulou drzi");

        // namereny povrch: x = -2 lezi v jeji leve pulce, x = 2 v prave; ctverec lezi a miri ke kamere osou Y
        const DisplacedScene survey{ .axis = 1, .low = 0, .high = 255, .push = 0.0f, .area = true, .shift = 100.0f };
        drawn(survey, halfAt(7.0f), halfAt(5.0f), "namereny povrch se posouva po Y i bez smeru ve vrcholech");
        DisplacedScene bordered = survey;
        bordered.areaWidth = 4.0f;
        drawn(bordered, halfAt(7.0f), halfAt(5.0f), "na okraji mapy plati krajni hodnota, ne protejsi");
        DisplacedScene upright = survey;
        upright.axis = 2;
        both(upright, 6.0f, "a nikam jinam, at povrch miri kamkoli");
        DisplacedScene beyond = survey;
        beyond.low = 255;
        beyond.high = 255;
        both(beyond, 5.0f, "namereny povrch cely zvednuty");
        DisplacedScene combined = beyond;
        combined.amount = 1.0f;
        combined.push = 1.0f;
        combined.rough = 3.0f;
        both(combined, 4.0f, "hrubost se polozi na namereny povrch");
        DisplacedScene ridge = beyond;
        ridge.ridge = true;
        both(ridge, 5.0f, "trojuhelniky namereneho povrchu se deli i bez smeru ve vrcholech");
        DisplacedScene lost = combined;
        lost.areaLost = true;
        both(lost, 4.5f, "bez namerene mapy zustane jen hrubost");
        DisplacedScene sunken = survey;
        sunken.high = 0;
        sunken.amount = 6.0f;
        sunken.side = 7.0f;
        check(extentOf(displacedPicture<Hardware>(sunken)).right > 0, who + "co se do zaberu teprve posune, se neodrizne");
        DisplacedScene distant = beyond;
        distant.reach = 5.0f;
        both(distant, 6.0f, "namereny povrch za dosahem zustane puvodni");

        // vertex shader klienta se pocita az z posunuteho bodu: ctverec posunuty ke
        // kamere klesne tolik co obycejny ctverec na tomtez miste
        both({ .foreignShader = true }, 6.0f, "s vertex shaderem, ktery posun nedovoli, zustane povrch puvodni");
        const auto lowestRow = [](const GLibppTests::Image& image)
        {
            int lowest = -1;
            for (uint32_t i = 0; i < image.width * image.height; ++i)
            {
                if (image.at(i % image.width, i / image.width) != image.at(0, 0))
                {
                    lowest = int(i / image.width);
                }
            }
            return lowest;
        };
        const float bend = 0.01f;
        const int displacedRow = lowestRow(displacedPicture<Hardware>({ .bend = bend }));
        const int expectedRow = lowestRow(displacedPicture<Hardware>({ .amount = 0.0f, .away = 5.0f, .bend = bend }));
        const int straightRow = lowestRow(displacedPicture<Hardware>({ .amount = 0.0f, .away = 5.0f }));
        check(std::abs(displacedRow - expectedRow) <= 1 && expectedRow - straightRow >= 4, who + "s vertex shaderem klienta ("
            + std::to_string(displacedRow) + "; ma byt " + std::to_string(expectedRow) + ", bez nej " + std::to_string(straightRow) + ")");

        // vyska roste rovnomerne: povrch je nakloneny a sviti jako opravdu naklonena plocha
        const auto center = [](const GLibppTests::Image& image)
        {
            return image.width ? int((image.at(kSceneW / 2, kSceneH / 2) >> 16) & 255u) : -1000;
        };
        const DisplacedScene slope{ .amount = 4.0f, .ramp = true, .tile = 8.0f, .shift = 2.0f, .shader = FragmentShaderId::Lambert };
        const auto lit = [&](DisplacedScene want, float angle, const std::string& what)
        {
            const int got = center(displacedPicture<Hardware>(want));
            want.amount = 0.0f;
            const int flat = center(displacedPicture<Hardware>(want));
            want.turn = -std::atan(angle);
            const int expected = center(displacedPicture<Hardware>(want));
            check(std::abs(got - expected) <= 4 && std::abs(got - flat) > 20,
                who + what + " (" + std::to_string(got) + "; ma byt " + std::to_string(expected) + ", rovna plocha " + std::to_string(flat) + ")");
        };
        lit(slope, 0.5f, "svetlo dopada na sklon posunuteho povrchu");
        DisplacedScene larger = slope;
        larger.scale = 2.0f;
        larger.away = 12.0f;
        lit(larger, 0.5f, "sklon nezavisi na meritku modelu");
        DisplacedScene weaker = slope;
        weaker.amount = 8.0f;
        weaker.push = 0.5f;
        lit(weaker, 0.5f, "sklon pocita se silou posunu");

        // normala z namerene mapy: (0.6, 0.8, 0) v osach meshe; ctverec miri osou Y ke kamere
        DisplacedScene measured{ .axis = 1, .low = 128, .high = 128, .area = true, .shader = FragmentShaderId::Lambert };
        const int kept = center(displacedPicture<Hardware>(measured));
        measured.amount = 0.0f;
        const int original = center(displacedPicture<Hardware>(measured));
        check(std::abs(kept - original) <= 2, who + "seda v mape necha puvodni normalu (" + std::to_string(kept) + ", " + std::to_string(original) + ")");
        measured.turn = std::atan(0.75f);
        const int turned = center(displacedPicture<Hardware>(measured));
        measured.turn = 0.0f;
        measured.amount = 2.0f;
        measured.normal = 0xCCE680u;
        const int fromMap = center(displacedPicture<Hardware>(measured));
        check(std::abs(fromMap - turned) <= 4 && std::abs(fromMap - original) > 20, who + "normalu nese namerena mapa ("
            + std::to_string(fromMap) + "; ma byt " + std::to_string(turned) + ", puvodni " + std::to_string(original) + ")");

        // dva sousedni kusy s ruznym delenim na trojuhelniky, i s opacnym poradim vrcholu
        enum class Pieces { Neighbours, Layered, PlainNeighbour };
        const auto holes = [&](Pieces pieces)
        {
            const bool layered = pieces == Pieces::Layered;
            const GLibppTests::Image image = pictureOf<Hardware>([&](auto& s)
            {
                s.texture(64, 64, [](uint32_t x, uint32_t y) { return (noise(x / 4u, y / 4u) << 24) | 0x00FFFFFFu; });
                s.drawingState.displacementMap = s.drawingState.texture;
                s.texture(1, 1, [](uint32_t, uint32_t) { return 0xFFFFFFFFu; });
                s.drawingState.displacement = 1.0f;
                s.drawingState.displacementTile = 3.0f;
                s.drawingState.displacementReach = 20.0f;
                s.drawingState.displacementFinest = 0.07f;
                const auto piece = [&](float from, float to, std::vector<uint32_t> indices, float normalX)
                {
                    Geometry::MeshData mesh;
                    mesh.positions = { Vec4(from, -3.0f, 0.3f, 1.0f), Vec4(to, -3.0f, 0.1f, 1.0f), Vec4(to, 3.0f, 0.2f, 1.0f), Vec4(from, 3.0f, 0.4f, 1.0f) };
                    mesh.positions[from < 0.0f ? 0 : 1].z = 0.1f;
                    mesh.positions[from < 0.0f ? 3 : 2].z = 0.2f;
                    mesh.positions[from < 0.0f ? 1 : 0].z = 0.3f;
                    mesh.positions[from < 0.0f ? 2 : 3].z = 0.4f;
                    mesh.indices = std::move(indices);
                    const bool plainNeighbour = pieces == Pieces::PlainNeighbour;
                    mesh.customCount = plainNeighbour && from > 0.0f ? 0 : 3;
                    for (const Vec4& p : mesh.positions)
                    {
                        mesh.normals.insert(mesh.normals.end(), { normalX, 0.0f, 1.0f });
                        const float strength = plainNeighbour && p.x > 0.0f ? 0.0f : 1.0f;
                        const float custom[3] = { 0.1f * strength, p.y * 0.1f * strength, 0.9f * strength };
                        mesh.custom.insert(mesh.custom.end(), custom, custom + mesh.customCount);
                        mesh.uvs.push_back(p.x * normalX);
                        mesh.uvs.push_back(p.y);
                    }
                    return s.add(std::move(mesh));
                };
                const Mtx4 model = Mtx4::Translation(0.0f, 0.0f, -4.5f) * Mtx4::RotationY(0.35f) * Mtx4::RotationX(-0.2f);
                const Assets::MeshHandle left = piece(-4.0f, 0.3f, { 0, 1, 2, 0, 2, 3 }, 0.0f);
                const Assets::MeshHandle right = piece(0.3f, 4.0f, { 0, 3, 1, 1, 3, 2 }, 0.0f);
                s.drawingState.fragmentShader = FragmentShaderId::Solid;
                s.draw(left, model, Core::Color(255, 0, 0));
                s.draw(right, model, Core::Color(255, 0, 0));
                if (layered)
                {
                    s.drawingState.fragmentShader = FragmentShaderId::Textured;
                    s.drawingState.blend = true;
                    s.draw(piece(-4.0f, 0.3f, { 0, 1, 2, 0, 2, 3 }, 0.7f), model, Core::Color(255, 255, 255));
                    s.draw(piece(0.3f, 4.0f, { 0, 3, 1, 1, 3, 2 }, 0.7f), model, Core::Color(255, 255, 255));
                }
            });
            const uint32_t wanted = layered ? 0xFFFFFFu : 0xFF0000u;
            int wrong = image.width ? 0 : 1;
            for (int y = 20; image.width && y < int(kSceneH) - 20; ++y)
            {
                for (int x = 40; x < int(kSceneW) - 40; ++x)
                {
                    wrong += (image.at(x, y) & 0xFFFFFFu) != wanted;
                }
            }
            return wrong;
        };
        const int cracks = holes(Pieces::Neighbours);
        check(cracks == 0, who + "mezi sousednimi kusy neni prasklina (" + std::to_string(cracks) + " pixelu)");
        const int through = holes(Pieces::Layered);
        check(through == 0, who + "vrstva na stejnem miste povrch zakryje, i kdyz ma jine UV a normaly (" + std::to_string(through) + " pixelu)");

        const int joints = holes(Pieces::PlainNeighbour);
        check(joints == 0, who + "hrana s nulou na obou koncich navazuje i na obycejny povrch (" + std::to_string(joints) + " pixelu)");

        testDisplacedShadow<Hardware>(who);
    }

    // Normalova mapa (Funkce-54): plocha s jednou hodnotou v cele mape, jas ve
    // stredu se spocita z definice (R doprava, G nahoru v obrazku, B z povrchu).
    // Hloubka povrchu (Material::parallaxDepth): ctverec 4 x 4 pres jednu texturu,
    // jejiz cervena roste zleva doprava, zelena shora dolu. Barva tak rika, ktere misto textury je videt.
    struct ParallaxScene
    {
        float depth = 0.2f;
        float tilt = 0.6f;                  // natoceni kolem svisle osy
        float turn = 0.0f;                  // a predtim v rovine plochy
        int low = 0;                        // vyska v mape 0..255 vlevo od stredu
        int high = 0;                       // a vpravo
        bool ramp = false;                  // misto toho plynule od 0 vlevo do 255 vpravo
        float repeats = 1.0f;               // kolikrat se textura na plose opakuje
        float denserV = 1.0f;               // a kolikrat casteji ve smeru v
        bool orthographic = false;
        int besides = 0;                    // o kolik pixelu vpravo od stredu se merilo
        bool mirroredU = false;
        float away = 6.0f;
        uint32_t samples = 1;
        bool alphaTest = false;
        float normalStrength = 1.0f;
        FragmentShaderId shader = FragmentShaderId::TexturedLit;
    };

    template <typename Hardware>
    void testParallax()
    {
        const std::string who = std::string(Hardware::kBackendName) + ", hloubka povrchu: ";
        const auto render = [](const ParallaxScene& want)
        {
            return pictureOf<Hardware>([&](auto& s)
            {
                Geometry::MeshData quad = MeshFactory::CreateQuad(4.0f);
                quad.uvs.clear();
                for (const Vec4& p : quad.positions)
                {
                    quad.uvs.push_back((want.mirroredU ? -p.x : p.x) * 0.25f * want.repeats + 0.5f);
                    quad.uvs.push_back(0.5f - p.y * 0.25f * want.repeats * want.denserV);
                }
                s.texture(64, 64, [](uint32_t x, uint32_t y) { return 0xFF000000u | (4u * x << 16) | (4u * y << 8); });
                const Assets::TextureHandle places = s.drawingState.texture;
                s.texture(64, 64, [&](uint32_t x, uint32_t)
                {
                    const uint32_t height = want.ramp ? 4u * x + 2u : uint32_t(x < 32 ? want.low : want.high);
                    return (height << 24) | 0x008080FFu;
                });
                s.drawingState.normalMap = s.drawingState.texture;
                s.drawingState.texture = places;
                s.drawingState.normalStrength = want.normalStrength;
                s.drawingState.parallaxDepth = want.depth;
                if (want.orthographic)
                {
                    s.drawingState.setProjection(Mtx4::Orthographic(5.0f, 4.0f / 3.0f, 0.5f, 60.0f));
                }
                s.drawingState.alphaTest = want.alphaTest;
                s.drawingState.fragmentShader = want.shader;
                s.drawingState.lightAmbient = Render::lightGray(1.0f);
                s.drawingState.lightDiffuse = Render::lightGray(0.0f);
                s.draw(s.add(std::move(quad)), Mtx4::Translation(0.0f, 0.0f, -want.away) * Mtx4::RotationY(want.tilt) * Mtx4::RotationZ(want.turn),
                       Core::Color(255, 255, 255));
            }, want.samples);
        };
        struct Place
        {
            int u = -1000;   // v barve, 256 = cela textura
            int v = -1000;
        };
        const auto at = [&](const ParallaxScene& want, int x)
        {
            const GLibppTests::Image image = render(want);
            if (!image.width)
            {
                return Place{};
            }
            const uint32_t argb = image.at(x, kSceneH / 2);
            return Place{ .u = int((argb >> 16) & 255u), .v = int((argb >> 8) & 255u) };
        };
        // paprsek klesne o hloubku h a po plose pritom ujede h * tan(tilt)
        const auto moved = [&](ParallaxScene want, float expectedU, float expectedV, const std::string& what)
        {
            const int x = int(kSceneW) / 2 + want.besides;
            const Place deep = at(want, x);
            want.depth = 0.0f;
            const Place flat = at(want, x);
            const int halfPixel = int(6.0f * want.repeats);   // stred obrazu lezi mezi pixely
            const bool drawn = std::abs(flat.v - 128) <= halfPixel && (want.besides != 0 || std::abs(flat.u - 128) <= halfPixel);
            check(drawn, who + what + ": bez hloubky je ve stredu obrazu stred textury (" + std::to_string(flat.u) + ", " + std::to_string(flat.v) + ")");
            const int u = deep.u - flat.u;
            const int v = deep.v - flat.v;
            check(std::fabs(float(u) - expectedU) < 2.5f && std::fabs(float(v) - expectedV) < 2.5f,
                who + what + " (" + std::to_string(u) + ", " + std::to_string(v) + "; ma byt "
                + std::to_string(int(expectedU)) + ", " + std::to_string(int(expectedV)) + ")");
        };
        const float whole = 256.0f * 0.2f * std::tan(0.6f);
        moved({}, whole, 0.0f, "dno je videt posunute ve smeru pohledu");
        moved({ .tilt = -0.6f }, -whole, 0.0f, "z druhe strany na druhou stranu");
        moved({ .low = 128, .high = 128 }, whole * 127.0f / 255.0f, 0.0f, "polovicni hloubka posune o polovinu");
        moved({ .low = 255, .high = 255 }, 0.0f, 0.0f, "co je na povrchu, zustane");
        moved({ .tilt = 0.0f }, 0.0f, 0.0f, "kolmy pohled nic neposune");
        moved({ .mirroredU = true }, -whole, 0.0f, "zrcadlena textura");
        moved({ .turn = 1.5707963f }, 0.0f, whole, "textura otocena o ctvrt kruhu");
        moved({ .samples = 4 }, whole, 0.0f, "s vyhlazovanim hran");
        moved({ .shader = FragmentShaderId::TexturedLitColored }, whole, 0.0f, "shader s barvami vrcholu");
        moved({ .alphaTest = true }, 0.0f, 0.0f, "s alfa testem neplati");
        moved({ .normalStrength = 0.0f }, 0.0f, 0.0f, "bez normalove mapy neplati");
        moved({ .repeats = 8.0f, .away = 30.0f }, 0.0f, 0.0f, "hloubka mensi nez pixel zmizi");
        moved({ .denserV = 2.0f }, whole, 0.0f, "jednotkou je sirka textury, i kdyz je v jednom smeru hustsi");
        moved({ .orthographic = true, .besides = 20 }, whole, 0.0f, "bez perspektivy je posun vsude stejny");
        // vyska roste s u: paprsek klesajici o t narazi, kde 1 - u = t
        const float reach = 0.6f * std::tan(0.6f);
        moved({ .depth = 0.6f, .ramp = true }, 256.0f * reach * 0.5f / (1.0f + reach), 0.0f, "sikmy povrch se najde i mezi kroky");

        const auto depthFor = [](Render::DrawingState state)
        {
            state.fragmentShader = FragmentShaderId::TexturedLit;
            state.setProjection(Mtx4::Perspective(0.9f, 4.0f / 3.0f, 0.5f, 60.0f));
            const Render::MeshConstants constants = Render::meshConstants(state, kSceneW, kSceneH, false, false, 0, true, true, false, 1);
            return constants.u[Render::kSecondNormalRow][3];
        };
        Render::DrawingState state;
        state.parallaxDepth = 0.25f;
        check(depthFor(state) == 0.25f, who + "shader dostane hloubku z materialu");
        state.distortion = 1.0f;
        state.blend = true;
        check(depthFor(state) == 0.0f, who + "se zkreslenim neplati");
        state.blend = false;
        state.parallaxDepth = INFINITY;
        check(depthFor(state) == 1.0f, who + "prilis velke cislo plati za sirku textury");

        // vlevo dno, vpravo povrch: paprsek jdouci doprava narazi na svislou stenu uprostred
        const ParallaxScene step{ .low = 0, .high = 255 };
        const int before = at(step, kSceneW / 2 - 3).u;
        const int earlier = at(step, kSceneW / 2 - 6).u;
        check(std::abs(before - 128) <= 6 && std::abs(earlier - 128) <= 6,
            who + "co zakryva vyssi misto, videt neni (" + std::to_string(before) + ", " + std::to_string(earlier) + "; ma byt 128)");
    }

    struct BumpScene
    {
        int right = 0, up = 0;              // sklon v mape v setinach, B doplni jednotkovou delku
        bool map = true;
        float strength = 1.0f;
        FragmentShaderId shader = FragmentShaderId::Lambert;
        float turn = 0.0f, tilt = 0.0f;     // natoceni plochy v rovine obrazu a kolem svisle osy
        bool mirroredU = false;             // textura zrcadlove
        Vec4 sun{ 0.5f, 0.3f, 0.8f, 0.0f };
        float lamp = 0.0f;                  // misto slunce bodove svetlo ve vysce lamp nad stredem, posunute doprava
        Vec4 own{ 0.0f, 0.0f, 0.0f, 0.0f };   // normala vrcholu, 0 = mesh bez normal
        uint32_t samples = 1;
        bool dynamic = false;
        bool shared = false;                // barvou je sama mapa
    };

    template <typename Hardware>
    void testNormalMap()
    {
        const std::string who = std::string(Hardware::kBackendName) + ", normalova mapa: ";
        const auto turned = [](const BumpScene& want)
        {
            return Mtx4::RotationY(want.tilt) * Mtx4::RotationZ(want.turn);
        };
        const auto slopeOf = [](const BumpScene& want, float (&n)[3])
        {
            const float x = float(want.right) * 0.01f, y = float(want.up) * 0.01f;
            n[0] = x;
            n[1] = y;
            n[2] = std::sqrt(1.0f - x * x - y * y);
        };
        const auto render = [&](const BumpScene& want)
        {
            return pictureOf<Hardware>([&](auto& s)
            {
                Geometry::MeshData quad = MeshFactory::CreateQuad(4.0f);
                quad.uvs.clear();
                for (const Vec4& p : quad.positions)
                {
                    quad.uvs.push_back((want.mirroredU ? -p.x : p.x) * 0.25f + 0.5f);
                    quad.uvs.push_back(0.5f - p.y * 0.25f);
                    if (want.own.z != 0.0f)
                    {
                        quad.normals.insert(quad.normals.end(), { want.own.x, want.own.y, want.own.z });
                    }
                }
                float n[3];
                slopeOf(want, n);
                const auto byte = [](float v)
                {
                    return uint32_t(std::lround(128.0f + 127.0f * v));
                };
                s.texture(8, 8, [](uint32_t, uint32_t) { return 0xFFFFFFFFu; });
                const Assets::TextureHandle white = s.drawingState.texture;
                s.texture(8, 8, [&](uint32_t, uint32_t) { return 0xFF000000u | (byte(n[0]) << 16) | (byte(n[1]) << 8) | byte(n[2]); }, want.dynamic);
                s.drawingState.normalMap = want.map ? s.drawingState.texture : Assets::TEXTURE_HANDLE_INVALID;
                s.drawingState.texture = want.shared ? s.drawingState.texture : white;
                s.drawingState.normalStrength = want.strength;
                s.drawingState.fragmentShader = want.shader;
                s.drawingState.lightX = want.sun.x;
                s.drawingState.lightY = want.sun.y;
                s.drawingState.lightZ = want.sun.z;
                s.drawingState.lightAmbient = Render::lightGray(0.1f);
                s.drawingState.lightDiffuse = Render::lightGray(want.lamp > 0.0f ? 0.0f : 0.8f);
                if (want.lamp > 0.0f)
                {
                    s.backend.pointLightsReserve(1);
                    s.backend.pointLightSet(0, { 1.0f, 0.0f, -6.0f + want.lamp, 10.0f, 0.8f, 0.8f, 0.8f, -1.0f });
                    s.drawingState.pointLights.count = 1;
                }
                s.draw(s.add(std::move(quad)), Mtx4::Translation(0.0f, 0.0f, -6.0f) * turned(want), Core::Color(255, 255, 255));
            }, want.samples);
        };
        const auto middle = [](const GLibppTests::Image& i)
        {
            return i.width ? int(i.at(kSceneW / 2, kSceneH / 2) & 0xFF) : -1;
        };
        const auto wanted = [&](const BumpScene& want)
        {
            float n[3];
            slopeOf(want, n);
            const Mtx4 m = turned(want);
            const float side = (want.mirroredU ? -1.0f : 1.0f) * n[0] * want.strength, up = n[1] * want.strength;
            const Vec4 v = m * Vec4(side, up, n[2], 0.0f);
            Vec4 toward = want.lamp > 0.0f ? Vec4(1.0f, 0.0f, want.lamp, 0.0f) : want.sun;
            const float far2 = toward.x * toward.x + toward.y * toward.y + toward.z * toward.z;
            const float cosine = (v.x * toward.x + v.y * toward.y + v.z * toward.z) / std::sqrt(far2 * (v.x * v.x + v.y * v.y + v.z * v.z));
            Render::PointLight lamp;
            lamp.range = 10.0f;
            return 255.0f * (0.1f + 0.8f * std::max(cosine, 0.0f) * (want.lamp > 0.0f ? lamp.falloff(std::sqrt(far2)) : 1.0f));
        };
        const auto test = [&](const BumpScene& want, const std::string& what)
        {
            const int got = middle(render(want));
            const float right = wanted(want);
            check(std::fabs(float(got) - right) < 3.0f, who + what + " (" + std::to_string(got) + ", ma byt " + std::to_string(int(right + 0.5f)) + ")");
        };
        for (const auto shader : { FragmentShaderId::Lambert, FragmentShaderId::SmoothLambert, FragmentShaderId::TexturedLit, FragmentShaderId::TexturedLitColored })
        {
            test({ .right = 50, .shader = shader }, "sklon doprava, shader " + std::to_string(int(shader)));
            test({ .right = -50, .shader = shader }, "sklon doleva, shader " + std::to_string(int(shader)));
        }
        test({ .up = 50 }, "sklon nahoru");
        test({ .up = -50 }, "sklon dolu");
        test({ .right = 40, .up = 30, .turn = 1.5707963f }, "plocha otocena o ctvrt kruhu");
        test({ .right = 40, .up = 30, .turn = 2.5f, .tilt = 0.5f }, "plocha natocena sikmo");
        test({ .right = 50, .tilt = -0.6f }, "plocha natocena od svetla");
        test({ .right = 50, .mirroredU = true }, "zrcadlena textura");
        test({ .right = 40, .up = -30, .turn = 1.0f, .mirroredU = true }, "zrcadlena textura na otocene plose");
        test({ .right = 40, .strength = 2.0f }, "dvojnasobna sila");
        test({ .right = 40, .strength = -1.0f }, "zaporna sila prohodi strany");
        test({ .right = 50, .samples = 4 }, "s vyhlazovanim hran");
        test({ .right = 50, .dynamic = true }, "mapa v texture, do ktere se kresli");
        test({ .right = 50, .lamp = 2.0f }, "bodove svetlo, sklon k nemu");
        test({ .right = -50, .lamp = 2.0f }, "bodove svetlo, sklon od nej");
        test({ .up = 50, .turn = -1.5707963f, .lamp = 2.0f }, "bodove svetlo na otocene plose");

        for (const auto shader : { FragmentShaderId::Lambert, FragmentShaderId::TexturedLit })
        {
            for (const float lamp : { 0.0f, 2.0f })
            {
                // i se svetlem tesne nad plochou
                for (const bool low : { false, true })
                {
                    BumpScene want{ .shader = shader, .lamp = low ? lamp * 0.05f : lamp };
                    want.sun = low ? Vec4(1.0f, 0.0f, 0.06f, 0.0f) : want.sun;
                    const GLibppTests::Image with = render(want);
                    want.map = false;
                    const GLibppTests::Image without = render(want);
                    bool same = with.width != 0 && with.sameSize(without);
                    for (size_t p = 0; same && p < with.pixels.size(); ++p)
                    {
                        same = similar(with.pixels[p], without.pixels[p], 1);
                    }
                    check(same, who + "rovna mapa nic nezmeni, shader " + std::to_string(int(shader)) + (lamp > 0.0f ? ", bodove svetlo" : "") + (low ? ", nizko" : ""));
                }
            }
        }
        // svetlo za plochou: nerovnost k nemu natocena se nerozsviti
        check(middle(render({ .right = 90, .sun = Vec4(1.0f, 0.0f, -0.05f, 0.0f) })) < 28, who + "plocha odvracena od svetla zustane tmava");
        const int raked = middle(render({ .right = 90, .lamp = 0.02f }));
        check(raked >= 24 && raked < 70, who + "bodove svetlo tesne nad plochou nerovnost nerozsviti naplno (" + std::to_string(raked) + ")");
        const int both = middle(render({ .right = 50, .shader = FragmentShaderId::TexturedLit, .dynamic = true, .shared = true }));
        check(std::fabs(float(both) - wanted({ .right = 50 }) * 238.0f / 255.0f) < 4.0f, who + "tataz textura jako barva i mapa (" + std::to_string(both) + ")");
        const int rounded = middle(render({ .own = Vec4(0.6f, 0.0f, 0.8f, 0.0f) }));
        check(std::abs(rounded - int(wanted({ .right = 60 }) + 0.5f)) < 3, who + "Lambert bere s mapou normaly vrcholu (" + std::to_string(rounded) + ")");
        check(middle(render({ .right = 50, .shader = FragmentShaderId::Textured })) == 255, who + "shader bez svetla mapu necte");
        // normaly vrcholu: TexturedLit je bere jen s mapou
        const Vec4 own(0.6f, 0.0f, 0.8f, 0.0f);
        const int smooth = middle(render({ .shader = FragmentShaderId::TexturedLit, .own = own })), flat = middle(render({ .map = false, .shader = FragmentShaderId::TexturedLit, .own = own }));
        check(std::abs(smooth - int(wanted({ .right = 60 }) + 0.5f)) < 3 && std::abs(flat - int(wanted({}) + 0.5f)) < 3,
              who + "s mapou plati i normaly vrcholu (" + std::to_string(smooth) + ", " + std::to_string(flat) + ")");

        // z dalky se protichudne sklony zprumeruji na rovnou plochu, bez zrna
        const auto distant = [&](bool map)
        {
            return pictureOf<Hardware>([&](auto& s)
            {
                Geometry::MeshData quad = MeshFactory::CreateQuad(4.0f);
                quad.uvs.clear();
                for (const Vec4& p : quad.positions)
                {
                    quad.uvs.push_back(p.x * 20.0f);
                    quad.uvs.push_back(p.y * 20.0f);
                }
                s.texture(32, 32, [](uint32_t x, uint32_t y) { return (x + y) % 2 ? 0xFFCC80E6u : 0xFF3480E6u; });
                s.drawingState.normalMap = map ? s.drawingState.texture : Assets::TEXTURE_HANDLE_INVALID;
                s.drawingState.texture = Assets::TEXTURE_HANDLE_INVALID;
                s.drawingState.fragmentShader = FragmentShaderId::Lambert;
                s.drawingState.lightX = 0.8f;
                s.drawingState.lightZ = 0.6f;
                s.draw(s.add(std::move(quad)), Mtx4::Translation(0.0f, 0.0f, -8.0f), Core::Color(255, 255, 255));
            });
        };
        const GLibppTests::Image grain = distant(true), plain = distant(false);
        bool calm = grain.width != 0 && grain.sameSize(plain);
        for (size_t p = 0; calm && p < grain.pixels.size(); ++p)
        {
            calm = similar(grain.pixels[p], plain.pixels[p], 4);
        }
        check(calm, who + "z dalky se nerovnosti zprumeruji");
    }

    // Odlesky (Funkce-55): na cerne plose je videt jen odlesk, jas ve stredu
    // se spocita z definice (Blinn-Phong s Fresnelem, viz Material::specular).
    struct GlossScene
    {
        float specular = 0.4f, shininess = 20.0f;
        Vec4 sun{ 0.0f, 0.0f, 1.0f, 0.0f };
        float tilt = 0.0f;                  // natoceni plochy kolem svisle osy
        FragmentShaderId shader = FragmentShaderId::Lambert;
        float lamp = 0.0f;                  // misto slunce bodove svetlo tak daleko ve smeru sun
        bool moved = false;                 // kamera jinde a natocena, scena pred ni stejna
        int right = 0;                      // sklon v normalove mape v setinach
        Vec4 own{ 0.0f, 0.0f, 0.0f, 0.0f };   // normala vrcholu, 0 = mesh bez normal
        bool textured = false;
        uint32_t samples = 1;
    };

    template <typename Hardware>
    void testSpecular()
    {
        const std::string who = std::string(Hardware::kBackendName) + ", odlesk: ";
        const Render::LightColor sunlight{ 0.8f, 0.6f, 0.4f };
        const auto light = [&](auto& s, const GlossScene& want)
        {
            s.drawingState.lightX = want.sun.x;
            s.drawingState.lightY = want.sun.y;
            s.drawingState.lightZ = want.sun.z;
            s.drawingState.lightAmbient = Render::lightGray(0.1f);
            s.drawingState.lightDiffuse = want.lamp > 0.0f ? Render::lightGray(0.0f) : sunlight;
            if (want.lamp > 0.0f)
            {
                const Mtx4 world = want.moved ? Mtx4::RotationY(-0.7f) * Mtx4::Translation(-3.0f, 2.0f, -4.0f) : Mtx4::Identity();
                const float far1 = want.lamp / std::sqrt(want.sun.x * want.sun.x + want.sun.y * want.sun.y + want.sun.z * want.sun.z);
                s.backend.pointLightsReserve(1);
                const Vec4 at = world * Vec4(want.sun.x * far1, want.sun.y * far1, -6.0f + want.sun.z * far1, 1.0f);
                s.backend.pointLightSet(0, { at.x, at.y, at.z, 10.0f, sunlight.r, sunlight.g, sunlight.b, -1.0f });
                s.drawingState.pointLights.count = 1;
            }
            s.drawingState.specular = want.specular;
            s.drawingState.shininess = want.shininess;
        };
        const auto render = [&](const GlossScene& want)
        {
            return pictureOf<Hardware>([&](auto& s)
            {
                Geometry::MeshData quad = MeshFactory::CreateQuad(4.0f);
                quad.uvs.clear();
                for (const Vec4& p : quad.positions)
                {
                    quad.uvs.push_back(p.x * 0.25f + 0.5f);
                    quad.uvs.push_back(0.5f - p.y * 0.25f);
                    if (want.own.z != 0.0f)
                    {
                        quad.normals.insert(quad.normals.end(), { want.own.x, want.own.y, want.own.z });
                    }
                }
                if (want.right)
                {
                    const float x = float(want.right) * 0.01f;
                    const uint32_t texel = 0xFF008000u | (uint32_t(std::lround(128.0f + 127.0f * x)) << 16) | uint32_t(std::lround(128.0f + 127.0f * std::sqrt(1.0f - x * x)));
                    s.texture(8, 8, [&](uint32_t, uint32_t) { return texel; });
                    s.drawingState.normalMap = s.drawingState.texture;
                    s.drawingState.texture = Assets::TEXTURE_HANDLE_INVALID;
                }
                if (want.textured)
                {
                    s.texture(8, 8, [](uint32_t, uint32_t) { return 0xFFFFFFFFu; });
                    s.drawingState.textureTint = 0xFF000000u;
                }
                s.drawingState.fragmentShader = want.shader;
                light(s, want);
                Mtx4 world = Mtx4::Identity();
                if (want.moved)
                {
                    s.drawingState.setView(Mtx4::Translation(3.0f, -2.0f, 4.0f) * Mtx4::RotationY(0.7f));
                    world = Mtx4::RotationY(-0.7f) * Mtx4::Translation(-3.0f, 2.0f, -4.0f);
                }
                s.draw(s.add(std::move(quad)), world * Mtx4::Translation(0.0f, 0.0f, -6.0f) * Mtx4::RotationY(want.tilt), Core::Color(0, 0, 0));
            }, want.samples);
        };
        const auto middle = [](const GLibppTests::Image& i)
        {
            return i.width ? i.at(kSceneW / 2, kSceneH / 2) & 0xFFFFFFu : 0xFF00FFu;
        };
        // podil svetla, ktery odejde do kamery (ta je presne ve smeru +Z od stredu)
        const auto share = [&](const GlossScene& want)
        {
            const float x = float(want.right) * 0.01f;
            const Vec4 n = Mtx4::RotationY(want.tilt) * (want.own.z != 0.0f ? want.own : Vec4(x, 0.0f, std::sqrt(1.0f - x * x), 0.0f));
            const float size = std::sqrt(want.sun.x * want.sun.x + want.sun.y * want.sun.y + want.sun.z * want.sun.z);
            const Vec4 l(want.sun.x / size, want.sun.y / size, want.sun.z / size, 0.0f);
            const float half = std::sqrt(l.x * l.x + l.y * l.y + (l.z + 1.0f) * (l.z + 1.0f));
            const float nl = n.x * l.x + n.y * l.y + n.z * l.z, nh = (nl + n.z) / half, vh = (l.z + 1.0f) / half;
            const float mirror = want.specular + (1.0f - want.specular) * std::pow(1.0f - vh, 5.0f);
            Render::PointLight lamp;
            lamp.range = 10.0f;
            return std::max(nl, 0.0f) * mirror * (want.shininess + 8.0f) / 8.0f * std::pow(std::max(nh, 0.0f), want.shininess) * (want.lamp > 0.0f ? lamp.falloff(want.lamp) : 1.0f);
        };
        const auto test = [&](const GlossScene& want, const std::string& what)
        {
            const uint32_t got = middle(render(want));
            const float part = share(want);
            const float right[3] = { 255.0f * part * sunlight.r, 255.0f * part * sunlight.g, 255.0f * part * sunlight.b };
            bool same = right[0] > 12.0f;   // at se neporovnava cerna s cernou
            for (int c = 0; c < 3; ++c)
            {
                same = same && std::fabs(float((got >> (16 - 8 * c)) & 0xFF) - std::min(right[c], 255.0f)) < 4.0f;
            }
            char text[96];
            std::snprintf(text, sizeof(text), " (%06X, ma byt %.0f %.0f %.0f)", got, right[0], right[1], right[2]);
            check(same, who + what + text);
        };
        const Vec4 aside(0.5f, 0.2f, 0.8f, 0.0f);
        test({ .specular = 0.2f }, "slunce za kamerou, barva svetla");
        for (const auto shader : { FragmentShaderId::Lambert, FragmentShaderId::SmoothLambert, FragmentShaderId::TexturedLit, FragmentShaderId::TexturedLitColored })
        {
            test({ .sun = aside, .shader = shader }, "slunce ze strany, shader " + std::to_string(int(shader)));
        }
        test({ .sun = aside, .shader = FragmentShaderId::TexturedLit, .textured = true }, "na texture");
        test({ .sun = aside, .shader = FragmentShaderId::TexturedLitColored, .textured = true }, "na texture s barvou vrcholu");
        test({ .sun = Vec4(0.2f, 0.0f, 1.0f, 0.0f), .samples = 4 }, "s vyhlazovanim hran");
        test({ .specular = 0.05f, .shininess = 100.0f }, "ostry odlesk je jasnejsi");
        test({ .specular = 0.02f, .shininess = 60.0f, .sun = Vec4(0.93f, 0.0f, -0.35f, 0.0f), .tilt = 0.96f }, "pod ostrym uhlem se odrazi vic");
        test({ .sun = Vec4(0.6f, 0.0f, 0.8f, 0.0f), .right = 30 }, "podle normalove mapy");
        test({ .sun = Vec4(0.6f, 0.0f, 0.8f, 0.0f), .own = Vec4(0.6f, 0.0f, 0.8f, 0.0f) }, "podle normaly vrcholu");
        test({ .sun = aside, .lamp = 2.0f }, "bodove svetlo");
        test({ .sun = Vec4(0.6f, 0.0f, 0.8f, 0.0f), .lamp = 2.0f, .right = 30 }, "bodove svetlo a normalova mapa");
        test({ .sun = aside, .lamp = 2.0f, .moved = true }, "bodove svetlo, kamera jinde");
        test({ .sun = Vec4(0.6f, 0.0f, 0.8f, 0.0f), .lamp = 2.0f, .moved = true, .right = 30 }, "bodove svetlo a normalova mapa, kamera jinde");

        check(middle(render({ .specular = 0.0f })) == 0, who + "matny povrch zadny nema");
        check(middle(render({ .shininess = 400.0f, .sun = Vec4(0.5f, 0.0f, 0.8f, 0.0f) })) == 0, who + "ostry odlesk mimo zrcadlovy smer neni");
        // kamera vidi rub, svetlo dopada na lic
        check(middle(render({ .shininess = 1.0f, .sun = Vec4(1.0f, 0.0f, 0.0f, 0.0f), .tilt = 1.75f })) == 0, who + "rub se neleskne");
        check(middle(render({ .shininess = 1.0f, .sun = Vec4(1.0f, 0.0f, 0.0f, 0.0f), .tilt = -0.2f })) == 0, who + "odvracena plocha se neleskne");

        // ve stinu desky, ktera streda obrazu nezakryva
        for (const bool lamp : { false, true })
        {
            const auto shadowed = [&](bool plate)
            {
                return int(middle(pictureOf<Hardware>([&](auto& s)
                {
                    Assets::MeshInstance wall, lid;
                    wall.mesh = s.add(MeshFactory::CreateQuad(30.0f));
                    wall.localTransform = Mtx4::Translation(0.0f, 0.0f, -10.0f);
                    wall.material = s.resources.materialRegister({ .shader = FragmentShaderId::Lambert, .specular = 0.5f, .shininess = 4.0f });
                    wall.color = Core::Color(0, 0, 0);
                    lid.mesh = s.add(MeshFactory::CreateQuad(2.0f));
                    lid.localTransform = Mtx4::Translation(plate ? 3.0f : -9.0f, 0.0f, -7.0f) * Mtx4::RotationY(0.785f);
                    const auto set = s.resources.staticSetRegister({ wall, lid });
                    Render::DrawList list(8);
                    list.setView(Mtx4::Identity());
                    list.setLight(Vec4(1.0f, 0.0f, 1.0f, 0.0f), Render::lightGray(lamp ? 0.0f : 0.8f), Render::lightGray(0.1f));
                    if (lamp)
                    {
                        list.addPointLight({ Vec4(5.0f, 0.0f, -5.0f, 1.0f), { 0.8f, 0.8f, 0.8f }, 20.0f }, set);
                    }
                    else
                    {
                        list.castShadows(set, 40.0f);
                    }
                    list.drawStatic(set);
                    Render::SubmitState state;
                    state.pointLights = 1;
                    s.backend.pointLightsReserve(1);
                    state.pointShadowTile = 512;
                    state.pointShadowLights = 1;
                    state.pointShadowMap = s.backend.shadowMapCreate(6 * 512, 512);
                    state.shadowMap = s.backend.shadowMapCreate(1024, 1024);
                    state.shadowMapSize = 1024;
                    Render::MeshDrawItem arena[4];
                    Render::submitDrawList(s.backend, s.drawingState, list.begin(), list.end(), s.resources, arena, 4, state);
                })) & 0xFF);
            };
            const int open = shadowed(false), hidden = shadowed(true);
            // podle vzorce: slunce 79, bodove svetlo na sedm metru 24
            check(std::abs(open - (lamp ? 24 : 79)) < 4 && hidden == 0, who + (lamp ? "ve stinu bodoveho svetla neni (" : "ve stinu slunce neni (") + std::to_string(open) + ", " + std::to_string(hidden) + ")");
        }

        // pruhledny povrch: odlesk zeslabi alfa, kde vrstva neni, neni ani on
        for (const uint32_t alpha : { 0u, 128u, 255u })
        {
            const uint32_t got = middle(pictureOf<Hardware>([&](auto& s)
            {
                const auto quad = s.add(MeshFactory::CreateQuad(4.0f));
                s.drawingState.fragmentShader = FragmentShaderId::Solid;
                s.draw(quad, Mtx4::Translation(0.0f, 0.0f, -7.0f), Core::Color(100, 100, 100));
                s.texture(4, 4, [&](uint32_t, uint32_t) { return alpha << 24; });
                s.drawingState.fragmentShader = FragmentShaderId::TexturedLitColored;
                s.drawingState.blend = true;
                light(s, { .specular = 0.2f });
                s.draw(quad, Mtx4::Translation(0.0f, 0.0f, -6.0f), Core::Color(0, 0, 0));
            })) >> 16;
            const float own = float(alpha) / 255.0f, right = own * 255.0f * share({ .specular = 0.2f }) * sunlight.r + 100.0f * (1.0f - own);
            check(std::fabs(float(got) - right) < 4.0f, who + "na pruhlednem povrchu, alfa " + std::to_string(alpha) + " (" + std::to_string(got) + ", ma byt " + std::to_string(right) + ")");
        }

        // meze ze smlouvy; dratenemu modelu a shaderu bez svetla se nepricita nic
        const auto same = [&](const GlossScene& a, const GlossScene& b)
        {
            const uint32_t x = middle(render(a)), y = middle(render(b));
            return x == y;
        };
        check(same({ .specular = -1.0f }, { .specular = 0.0f }) && same({ .specular = 3.0f, .sun = aside }, { .specular = 1.0f, .sun = aside }), who + "sila mimo 0..1 plati krajni");
        check(same({ .specular = 0.2f, .shininess = 0.0f, .sun = aside }, { .specular = 0.2f, .shininess = 1.0f, .sun = aside }), who + "ostrost pod 1 plati 1");
        const auto lit = [&](bool wired, bool own, float specular)
        {
            return pictureOf<Hardware>([&](auto& s)
            {
                Geometry::MeshData quad = MeshFactory::CreateQuad(4.0f);
                for (size_t p = 0; own && p < quad.positions.size(); ++p)
                {
                    quad.normals.insert(quad.normals.end(), { 0.8f, 0.0f, 0.6f });
                }
                s.drawingState.fragmentShader = FragmentShaderId::Lambert;
                light(s, { .specular = specular });
                s.draw(s.add(std::move(quad)), Mtx4::Translation(0.0f, 0.0f, -6.0f), Core::Color(200, 200, 200), wired);
            });
        };
        check(lit(true, false, 0.5f).pixels == lit(true, false, 0.0f).pixels, who + "drateny model se neleskne");
        check(lit(false, true, 0.0f).pixels == lit(false, false, 0.0f).pixels, who + "bez odlesku se normaly vrcholu neberou");

        // nerovnosti mensi nez pixel: ostry odlesk se rozsiri, misto aby zmizel
        const auto distant = [&](bool map, float strength = 1.0f)
        {
            return int(middle(pictureOf<Hardware>([&](auto& s)
            {
                Geometry::MeshData quad = MeshFactory::CreateQuad(4.0f);
                quad.uvs.clear();
                for (const Vec4& p : quad.positions)
                {
                    quad.uvs.push_back(p.x * 20.0f);
                    quad.uvs.push_back(p.y * 20.0f);
                }
                s.texture(32, 32, [](uint32_t x, uint32_t y) { return (x + y) % 2 ? 0xFFCC80E6u : 0xFF3480E6u; });
                s.drawingState.normalMap = map ? s.drawingState.texture : Assets::TEXTURE_HANDLE_INVALID;
                s.drawingState.texture = Assets::TEXTURE_HANDLE_INVALID;
                s.drawingState.fragmentShader = FragmentShaderId::Lambert;
                s.drawingState.normalStrength = strength;
                light(s, { .specular = 0.5f, .shininess = 300.0f, .sun = Vec4(0.6f, 0.0f, 0.8f, 0.0f) });
                s.draw(s.add(std::move(quad)), Mtx4::Translation(0.0f, 0.0f, -8.0f), Core::Color(0, 0, 0));
            })) >> 16);
        };
        const int wide = distant(true), sharp = distant(false);
        check(distant(true, 0.1f) < 3, who + "slaba mapa ho nerozsiri");
        check(wide > 15 && sharp < 3, who + "nerovnosti mensi nez pixel ho rozsiri (" + std::to_string(wide) + ", " + std::to_string(sharp) + ")");
    }

    // Stiny (Funkce-41): deska nad podlahou, slunce presne shora, kamera sikmo.
    // Stin desky je na podlaze primo pod ni; kde presne, spocita test sam.
    enum class Caster { Solid, Cutout, Foliage, Blended, Moving, Swaying, Resting };
    struct ShadowScene
    {
        bool shadows = true, lightAgain = false;
        Caster caster = Caster::Solid;
        uint32_t samples = 1;
        FragmentShaderId floor = FragmentShaderId::Lambert;
        Render::LightColor diffuse{ 0.6f, 0.6f, 0.6f };
        float distance = 40.0f;
        float opacity = 1.0f;       // Material::shadowOpacity desky
        int layers = 1;             // desek nad sebou jako samostatne objekty
        bool doubled = false;       // druha deska v temze meshi
        float height = 3.0f;        // desky nad podlahou
        float lightSize = 0.0f, softLimit = 2.0f;   // ShadowSettings
        uint32_t cascades = 4;
        Vec4 sun{ 0.0f, 1.0f, 0.0f, 0.0f };
        uint32_t interval = 1;      // ShadowSettings::farInterval
        int before = 0;             // kolikrat se tyz snimek nakresli predtim, s touz mapou
        bool wiped = false;         // a pak se mapa po pasmech smaze
        bool away = false;          // deska rubem ke slunci i kamere a rub se nekresli
    };

    template <typename Hardware>
    GLibppTests::Image shadowPicture(const ShadowScene& want, const Mtx4& view, bool castTwice = false)
    {
        return pictureOf<Hardware>([&](auto& s)
        {
            // cernobila textura: prava pulka dira
            Assets::TextureData data;
            // listi: diry mensi nez texel mapy
            const bool fine = want.caster == Caster::Foliage;
            data.width = data.height = fine ? 512 : 8;
            for (uint32_t i = 0; i < data.width * data.height; ++i)
            {
                data.pixels.push_back((fine ? (i + i / 512) % 2 == 0 : i % 8 < 4) ? 0xFFFFFFFFu : 0x00FFFFFFu);
            }
            const auto texture = s.resources.textureRegister(std::move(data));
            s.backend.textureRegister(texture, s.resources.textureGet(texture));

            Assets::Material material{ .shader = FragmentShaderId::Lambert, .cullBack = want.away, .shadowOpacity = want.opacity };
            if (want.caster == Caster::Cutout || want.caster == Caster::Foliage)
            {
                material.texture = texture;
                material.shader = FragmentShaderId::TexturedLit;
                material.alphaTest = true;
            }
            if (want.caster == Caster::Blended)
            {
                material.blend = true;
            }
            if (want.caster == Caster::Moving)
            {
                material.vertexShader = &Assets::kVertexProgram<VertexEarthCurvature>;
                s.backend.vertexShaderRegister(*material.vertexShader);
            }
            // deska 4 x 4 jako vetsi model zmenseny desetkrat: posun je ve svete, ne v modelu
            const bool swaying = want.caster == Caster::Swaying || want.caster == Caster::Resting;
            if (want.caster == Caster::Swaying)
            {
                material.vertexShader = &Assets::kVertexProgram<VertexWind>;
                s.backend.vertexShaderRegister(*material.vertexShader);
            }
            Assets::MeshInstance plate, floor;
            Geometry::MeshData quad = MeshFactory::CreateQuad(swaying ? 40.0f : 4.0f);
            if (swaying)
            {
                // vzdalena hrana desky (horni v modelu) se nakloni o 1,4, bliz stoji
                quad.customCount = 3;
                for (const Vec4& p : quad.positions)
                {
                    quad.custom.insert(quad.custom.end(), { p.y > 0.0f ? 1.4f : 0.0f, 0.0f, 0.5f });
                }
            }
            if (want.doubled)
            {
                const Geometry::MeshData one = quad;
                for (const Vec4& p : one.positions)
                {
                    quad.positions.push_back(Vec4(p.x, p.y, p.z - 0.5f, 1.0f));
                }
                for (const uint32_t i : one.indices)
                {
                    quad.indices.push_back(i + uint32_t(one.positions.size()));
                }
                quad.uvs.insert(quad.uvs.end(), one.uvs.begin(), one.uvs.end());
                quad.normals.insert(quad.normals.end(), one.normals.begin(), one.normals.end());
                quad.custom.insert(quad.custom.end(), one.custom.begin(), one.custom.end());
            }
            plate.mesh = s.add(std::move(quad));
            plate.localTransform = Mtx4::Translation(0.0f, want.height, -12.0f) * Mtx4::RotationX(want.away ? 1.5707963f : -1.5707963f)
                * Mtx4::Scaling(swaying ? 0.1f : 1.0f, swaying ? 0.1f : 1.0f, swaying ? 0.1f : 1.0f);
            plate.material = s.resources.materialRegister(material);
            floor.mesh = s.add(MeshFactory::CreateQuad(60.0f));
            floor.localTransform = Mtx4::RotationX(-1.5707963f);
            floor.material = s.resources.materialRegister({ .shader = want.floor });
            floor.color = Core::Color(200, 200, 200);
            std::vector<Assets::MeshInstance> objects{ plate, floor };
            for (int i = 1; i < want.layers; ++i)
            {
                objects.push_back(plate);
                objects.back().localTransform = Mtx4::Translation(0.0f, -0.5f * float(i), 0.0f) * plate.localTransform;
            }
            const auto set = s.resources.staticSetRegister(objects);

            Render::DrawList list(8);
            list.setView(view);
            list.setLight(want.sun, want.diffuse, Render::lightGray(0.3f));
            // plny naraz podel +x: vzdalena hrana desky se posune asi o 1,5
            list.setVertexParams<VertexWind>({ .directionX = 1.0f, .directionZ = 0.0f, .strength = 1.0f, .gust = 1.5707963f, .sway = 1.5707963f });
            if (castTwice)   // jina deska vedle; v mape po ni nesmi nic zustat
            {
                plate.localTransform = Mtx4::Translation(4.0f, 0.0f, 0.0f) * plate.localTransform;
                list.castShadows(s.resources.staticSetRegister({ plate, floor }), want.distance);
            }
            if (want.shadows)
            {
                list.castShadows(set, { .distance = want.distance, .lightSize = want.lightSize, .softLimit = want.softLimit, .cascades = want.cascades, .farInterval = want.interval });
            }
            if (want.lightAgain)
            {
                list.setLight(Vec4(0.0f, 1.0f, 0.0f, 0.0f), want.diffuse, Render::lightGray(0.3f));
            }
            list.drawStatic(set);
            Render::SubmitState state;
            state.shadowMap = s.backend.shadowMapCreate(1024, 1024);
            state.shadowMapSize = 1024;
            Render::MeshDrawItem arena[4];
            for (int i = 0; i <= want.before; ++i)
            {
                s.backend.clear(s.drawingState);   // jinak by na obraze zustal prvni snimek
                if (want.wiped && i == want.before)
                {
                    s.backend.shadowMapBegin(state.shadowMap, false);
                    for (uint32_t tile = 0; tile < 4; ++tile)
                    {
                        s.backend.shadowMapClear(state.shadowMap, { (tile % 2) * 512, (tile / 2) * 512, 512, 512 });
                    }
                    s.backend.shadowMapEnd(state.shadowMap);
                }
                Render::submitDrawList(s.backend, s.drawingState, list.begin(), list.end(), s.resources, arena, 4, state);
            }
        }, want.samples);
    }

    template <typename Hardware>
    void testShadows()
    {
        const std::string who = std::string(Hardware::kBackendName) + ", stiny: ";
        const Mtx4 view = Mtx4::LookAt(Vec4(0.0f, 5.0f, 0.0f, 1.0f), Vec4(0.0f, 0.0f, -12.0f, 1.0f), Vec4(0.0f, 1.0f, 0.0f, 0.0f));
        const Mtx4 clip = Mtx4::Perspective(0.9f, 4.0f / 3.0f, 0.5f, 60.0f) * view;
        // jas podlahy ve svetovem bode (x, 0, z)
        const auto floorAt = [&](const GLibppTests::Image& image, float x, float z)
        {
            const Vec4 p = clip * Vec4(x, 0.0f, z, 1.0f);
            return int(image.at(uint32_t((p.x / p.w * 0.5f + 0.5f) * kSceneW), uint32_t((0.5f - p.y / p.w * 0.5f) * kSceneH)) & 0xFF);
        };
        const auto is = [](int value, int expected) { return std::abs(value - expected) <= 2; };
        const int lit = 180, dark = 60;   // 200 * (0,3 + 0,6) a 200 * 0,3
        // body pod deskou (x -2..2, z -14..-10), ktere deska kamere nezakryva, a mimo ni
        const auto expected = [&](const GLibppTests::Image& i, int under)
        {
            return i.width && is(floorAt(i, -1.0f, -10.8f), under) && is(floorAt(i, 1.0f, -10.8f), under)
                && is(floorAt(i, -3.0f, -11.0f), lit) && is(floorAt(i, 3.0f, -11.0f), lit) && is(floorAt(i, 0.0f, -9.0f), lit);
        };
        const auto render = [&](const ShadowScene& scene) { return shadowPicture<Hardware>(scene, view); };

        const GLibppTests::Image without = render({ .shadows = false });
        const GLibppTests::Image with = render({});
        check(expected(without, lit), who + "bez commandu zadny stin");
        check(expected(with, dark), who + "pod deskou jen svetlo odevsad, vedle plne svetlo");
        const GLibppTests::Image once = render({ .interval = 8 });
        bool kept = expected(once, dark);
        for (const int before : { 1, 2, 3 })   // pasmo se stinem se jednou kresli, jednou zustane
        {
            const GLibppTests::Image again = render({ .interval = 8, .before = before });
            kept = kept && again.sameSize(once) && again.pixels == once.pixels;
        }
        check(kept, who + "pasmo, ktere se neprekreslilo, v mape zustane");
        // stin lezi ve druhem pasmu: ve druhem snimku je na rade a nakresli se do
        // smazaneho mista znovu, ve tretim ne, takze tam nic stin nevrha
        check(expected(render({ .interval = 8, .before = 1, .wiped = true }), dark)
              && expected(render({ .interval = 8, .before = 2, .wiped = true }), lit), who + "shadowMapClear misto pasma opravdu smaze");
        // osvetlena podlaha a deska nesmi stinit samy sebe: krome okoli stinu beze zmeny
        int changed = 0, darker = 0;
        for (size_t i = 0; i < with.pixels.size() && with.sameSize(without); ++i)
        {
            if (with.pixels[i] != without.pixels[i])
            {
                ++changed;
                darker += (with.pixels[i] & 0xFF) < (without.pixels[i] & 0xFF);
            }
        }
        int outside = 0;
        for (float x = -12.0f; x <= 12.0f; x += 0.5f)
        {
            for (float z = -30.0f; z <= -7.0f; z += 0.5f)
            {
                const Vec4 p = clip * Vec4(x, 0.0f, z, 1.0f);
                if (std::fabs(p.x) >= p.w || std::fabs(p.y) >= p.w || (std::fabs(x) < 3.0f && z < -9.0f && z > -15.0f))
                {
                    continue;
                }
                outside += floorAt(with, x, z) != floorAt(without, x, z);
            }
        }
        check(changed > 300 && changed == darker && outside == 0, who + "mimo stin se nezmeni nic (" + std::to_string(outside) + ")");

        const GLibppTests::Image cutout = render({ .caster = Caster::Cutout });
        const int left = floorAt(cutout, -1.0f, -10.8f), right = floorAt(cutout, 1.0f, -10.8f);
        check((is(left, dark) && is(right, lit)) || (is(left, lit) && is(right, dark)), who + "dirou z alfa testu svetlo projde");
        const GLibppTests::Image foliage = render({ .caster = Caster::Foliage });
        bool even = foliage.width != 0;
        for (float x = -1.5f; x <= 1.5f; x += 0.1f)
        {
            for (float z = -11.2f; z <= -10.6f; z += 0.1f)
            {
                even = even && is(floorAt(foliage, x, z), dark);
            }
        }
        check(even, who + "listi drobnejsi nez texel mapy vrha souvisly stin");
        // sito (Funkce-50): cela plocha stinu je stejne svetla, zadny vzorek
        const auto under = [&](const ShadowScene& scene)
        {
            const GLibppTests::Image i = render(scene);
            int low = 255, high = 0;
            for (float x = -1.5f; x <= 1.5f && i.width; x += 0.05f)
            {
                for (float z = -11.2f; z <= -10.6f; z += 0.05f)
                {
                    low = std::min(low, floorAt(i, x, z));
                    high = std::max(high, floorAt(i, x, z));
                }
            }
            return high - low <= 2 ? low : -1;   // -1 = nerovnomerne
        };
        for (const auto& [opacity, ninths] : { std::pair{ 0.33f, 3 }, std::pair{ 0.67f, 6 }, std::pair{ 0.9f, 8 }, std::pair{ 1.0f, 9 }, std::pair{ 0.0f, 0 } })
        {
            const int level = under({ .opacity = opacity });
            check(is(level, 180 - 120 * ninths / 9), who + "zastavi " + std::to_string(ninths) + "/9 svetla, stejne po cele plose (" + std::to_string(level) + ")");
        }
        check(is(under({ .caster = Caster::Foliage, .opacity = 0.67f }), 100), who + "sito i s alfa testem");
        const int behind = under({ .opacity = 0.33f, .layers = 2 }), same = under({ .opacity = 0.33f, .doubled = true });
        check(behind > 60 && behind < 135, who + "dva objekty za sebou stini vic nez jeden (" + std::to_string(behind) + ")");
        check(same > 60 && same < 135, who + "dve plochy jednoho meshe za sebou stini vic nez jedna (" + std::to_string(same) + ")");
        // mekky okraj (Funkce-52): sirka roste s vyskou desky, jinde se nezmeni nic
        const auto along = [&](const GLibppTests::Image& i, float x)   // prumer obou okraju desky (x = +-2)
        {
            int sum = 0, n = 0;
            for (float z = -11.2f; z <= -10.8f; z += 0.04f)
            {
                for (float dx = -0.03f; dx <= 0.03f; dx += 0.03f)
                {
                    sum += i.width ? floorAt(i, x + dx, z) + floorAt(i, -x + dx, z) : 0;
                    n += 2;
                }
            }
            return sum / n;
        };
        const auto border = [&](const ShadowScene& scene, float half, const std::string& what)
        {
            const GLibppTests::Image i = render(scene);
            const int inside = along(i, 1.9f - half), middle = along(i, 2.0f), outer = along(i, 2.1f + half), in = along(i, 2.0f - 0.5f * half), out = along(i, 2.0f + 0.5f * half);
            check(is(inside, dark) && is(outer, lit) && std::abs(middle - 120) < 22 && in > dark + 6 && in < middle - 8 && out < lit - 6 && out > middle + 8,
                  who + what + " (" + std::to_string(inside) + " " + std::to_string(in) + " " + std::to_string(middle) + " " + std::to_string(out) + " " + std::to_string(outer) + ")");
        };
        border({ .height = 3.0f, .lightSize = 0.4f }, 0.6f, "mekky okraj podle vzdalenosti desky");
        border({ .height = 1.5f, .lightSize = 0.4f }, 0.3f, "nizsi deska ma okraj uzsi");
        border({ .lightSize = 0.4f, .softLimit = 0.3f }, 0.3f, "okraj neni sirsi nez softLimit");
        border({ .samples = 4, .lightSize = 0.4f }, 0.6f, "mekky okraj i s vyhlazovanim hran");
        border({ .lightSize = 0.4f, .cascades = 1 }, 0.6f, "mekky okraj s jedinym pasmem");
        border({ .lightSize = 0.4f, .cascades = 3 }, 0.6f, "mekky okraj se tremi pasmy");
        for (const uint32_t bands : { 1u, 2u, 3u })
        {
            const GLibppTests::Image i = render({ .cascades = bands });
            check(is(along(i, 1.7f), dark) && is(along(i, 2.3f), lit), who + "stin sedi i s poctem pasem " + std::to_string(bands));
        }
        const GLibppTests::Image thin = render({ .opacity = 0.67f, .lightSize = 0.4f });
        bool plain = thin.width != 0;
        for (float x = -1.2f; x <= 1.2f; x += 0.05f)
        {
            for (float z = -11.2f; z <= -10.9f; z += 0.05f)
            {
                plain = plain && is(floorAt(thin, x, z), 100);
            }
        }
        check(plain, who + "polostin pod poloprusvitnou deskou je i s mekkym okrajem bez zrna");
        // sikme svetlo: naklonena plocha se siroko ctenou mapou nestini sama
        const ShadowScene slanted{ .lightSize = 0.4f, .sun = Vec4(1.5f, 1.0f, 0.0f, 0.0f) };
        ShadowScene bare = slanted;
        bare.shadows = false;
        const GLibppTests::Image tilted = render(slanted), open = render(bare);
        int self = 0, seen = 0;
        for (float x = 0.0f; x <= 5.0f; x += 0.1f)   // polostin sikmo pod deskou konci u -0.55
        {
            for (float z = -11.0f; z <= -8.0f; z += 0.1f)
            {
                ++seen;
                self += !tilted.width || !open.width || floorAt(tilted, x, z) != floorAt(open, x, z);
            }
        }
        check(self == 0 && seen > 100 && floorAt(tilted, -4.5f, -11.0f) < floorAt(open, -4.5f, -11.0f) - 60, who + "plocha sikmo ke svetlu se mekkym stinem nezaspini (" + std::to_string(self) + ")");
        check(expected(render({ .away = true }), dark), who + "stin vrha i plocha, jejiz rub se nekresli");
        check(expected(render({ .caster = Caster::Blended }), lit), who + "pruhledny objekt stin nevrha");
        check(expected(render({ .caster = Caster::Moving }), lit), who + "objekt s hybajicim vertex shaderem stin nevrha");
        // deska s vertex shaderem VertexWind: u vzdalene hrany je stin posunuty po vetru
        const auto shifted = [&](const GLibppTests::Image& i, int left, int right)
        {
            return i.width && is(floorAt(i, -1.5f, -13.6f), left) && is(floorAt(i, 0.8f, -13.6f), dark) && is(floorAt(i, 2.6f, -13.6f), right);
        };
        check(shifted(render({ .caster = Caster::Resting }), dark, lit), who + "deska v klidu ma stin pod sebou");
        check(shifted(render({ .caster = Caster::Swaying }), lit, dark), who + "kCastsShadow: stin se hybe s objektem");
        check(shifted(render({ .caster = Caster::Swaying, .interval = 8 }), dark, lit), who + "kCastsShadow: v pasmu, ktere v mape zustava, je objekt v klidu");
        check(expected(render({ .lightAgain = true }), lit), who + "dalsi setLight stiny zrusi");
        check(expected(render({ .distance = 6.0f }), lit), who + "za dosahem stiny nejsou");
        check(expected(render({ .samples = 4 }), dark), who + "i s vyhlazovanim hran");
        check(expected(render({ .floor = FragmentShaderId::SmoothLambert }), dark) && expected(render({ .floor = FragmentShaderId::TexturedLit }), dark),
              who + "prijimaji je vsechny osvetlene shadery");
        const GLibppTests::Image solid = render({ .floor = FragmentShaderId::Solid });
        check(solid.width && floorAt(solid, 1.0f, -10.8f) == 200, who + "neosvetleny shader je neprijima");
        const GLibppTests::Image unlit = render({ .diffuse = {} });
        check(unlit.width && floorAt(unlit, 1.0f, -10.8f) == floorAt(unlit, 3.0f, -11.0f), who + "bez svetla ze smeru nic");
        check(shadowPicture<Hardware>({}, view, true).pixels == with.pixels, who + "druhy command mapu nakresli znovu");

        const GLibppTests::Image dib = shadowPicture<Render::GuardedBackendDIB>({}, view);
        check(expected(dib, lit), who + "DIB command preskoci");
    }

    // Pocatek kresleni (Streaming-11): svet 95 km od nuly s pocatkem u sebe vyjde bod po
    // bodu jako tentyz svet u nuly, se stiny, mlhou podle vysky, bodovym svetlem i sadou.
    template <typename Hardware>
    GLibppTests::Image originPicture(const WorldPosition& base)
    {
        return pictureOf<Hardware>([&base](auto& s)
        {
            const Assets::MeshHandle floor = s.add(Geometry::MeshFactory::CreateCube(1.0f));
            const auto placed = [&base](float x, float y, float z)
            {
                const Vec4 place = (base + Vec4(x, y, z, 0.0f)).rounded();
                return Mtx4::Translation(place.x, place.y, place.z);
            };
            std::vector<Assets::MeshInstance> objects;
            objects.push_back({ .mesh = floor, .localTransform = placed(0.0f, -0.5f, -10.0f) * Mtx4::Scaling(24.0f, 1.0f, 24.0f), .color = Core::Color(200, 200, 200) });
            for (int x = -6; x <= 6; x += 3)
            {
                objects.push_back({ .mesh = floor, .localTransform = placed(float(x), 1.0f, -10.0f), .color = Core::Color(200, 120, 60) });
            }
            const Assets::StaticSetHandle set = s.resources.staticSetRegister(objects);

            const Geometry::Camera camera(base + Vec4(0.0f, 5.0f, 0.0f, 0.0f), base + Vec4(0.0f, 0.0f, -12.0f, 0.0f), Vec4(0.0f, 1.0f, 0.0f, 0.0f),
                0.9f, 0.5f, 60.0f);
            Render::DrawList list(16);
            list.setOrigin(base);
            list.setCamera(camera, { 0, 0, kSceneW, kSceneH });
            list.clear(Core::Color(16, 24, 64));
            list.setLight(Vec4(0.5f, 1.0f, 0.25f, 0.0f), Render::lightGray(0.6f), Render::lightGray(0.3f));
            list.setHeightFog(Core::Color(90, 110, 130), 0.05f, static_cast<float>(base.y) + 1.0f, 2.0f);
            list.castShadows(set, Render::ShadowSettings{ .distance = 40.0f });
            list.addPointLight({ .position = (base + Vec4(-4.0f, 2.0f, -7.0f, 0.0f)).rounded(), .color = { 1.0f, 0.5f, 0.25f }, .range = 8.0f });
            list.drawStatic(set);
            list.drawMesh(placed(1.5f, 2.5f, -8.0f), { .mesh = floor, .color = Core::Color(60, 200, 90) });
            Render::SubmitState state;
            state.shadowMap = s.backend.shadowMapCreate(1024, 1024);
            state.shadowMapSize = 1024;
            state.pointLights = 1;
            s.backend.pointLightsReserve(1);
            Render::MeshDrawItem arena[16];
            Render::submitDrawList(s.backend, s.drawingState, list.begin(), list.end(), s.resources, arena, 16, state);
        });
    }

    template <typename Hardware>
    void testOrigin()
    {
        const GLibppTests::Image home = originPicture<Hardware>({});
        const GLibppTests::Image remote = originPicture<Hardware>({ 81920.0, 2048.0, -49152.0 });
        const std::set<uint32_t> colors(home.pixels.begin(), home.pixels.end());
        check(colors.size() > 50 && remote.sameSize(home) && remote.pixels == home.pixels,
            std::string(Hardware::kBackendName) + ": svet 95 km od nuly s pocatkem u sebe je stejny jako u nuly");
    }

    // Bodova svetla (Funkce-41): dve lampy nad podlahou, mezi nimi a podlahou
    // deska. Jas podlahy spocita test sam. Cela scena se otaci do vsech smeru,
    // at se vystridaji vsechny steny mapy stinu i jejich rohy.
    template <typename Hardware>
    void testPointLights()
    {
        const std::string who = std::string(Hardware::kBackendName) + ", bodove svetlo: ";
        const Mtx4 straight = Mtx4::LookAt(Vec4(0.0f, 5.0f, 0.0f, 1.0f), Vec4(0.0f, 0.0f, -12.0f, 1.0f), Vec4(0.0f, 1.0f, 0.0f, 0.0f));
        const Mtx4 clip = Mtx4::Perspective(0.9f, 4.0f / 3.0f, 0.5f, 60.0f) * straight;
        const Render::PointLight lamps[2] = { { Vec4(0.0f, 3.0f, -12.0f, 1.0f), { 0.8f, 0.8f, 0.8f }, 12.0f }, { Vec4(6.0f, 3.0f, -12.0f, 1.0f), { 0.6f, 0.6f, 0.6f }, 12.0f } };
        struct Want
        {
            float turnX = 0.0f, turnZ = 0.0f;
            int lamps = 2;
            uint32_t shadows = 2, samples = 1;
            FragmentShaderId floor = FragmentShaderId::Lambert;
            bool below = false;
            bool capture = false;   // mezi svetly a kreslenim zachyceni do textury jineho rozmeru
            float opacity = 1.0f;   // Material::shadowOpacity desky
            float size = 0.0f;      // PointLight::size
            Render::LightColor second{ 0.6f, 0.6f, 0.6f };
        };
        const auto render = [&]<typename B>(const Want& want)
        {
            return pictureOf<B>([&](auto& s)
            {
                const Mtx4 turn = Mtx4::RotationX(want.turnX) * Mtx4::RotationZ(want.turnZ), back = Mtx4::RotationZ(-want.turnZ) * Mtx4::RotationX(-want.turnX);
                Assets::MeshInstance plate, floor;
                plate.mesh = s.add(MeshFactory::CreateQuad(2.0f));
                plate.localTransform = turn * Mtx4::Translation(0.0f, 1.5f, -12.0f) * Mtx4::RotationX(-1.5707963f);
                plate.material = s.resources.materialRegister({ .shader = FragmentShaderId::Lambert, .shadowOpacity = want.opacity });
                floor.mesh = s.add(MeshFactory::CreateQuad(60.0f));
                floor.localTransform = turn * Mtx4::RotationX(-1.5707963f);
                floor.material = s.resources.materialRegister({ .shader = want.floor });
                floor.color = Core::Color(200, 200, 200);
                const auto set = s.resources.staticSetRegister({ plate, floor });
                Render::DrawList list(8);
                list.setView(straight * back);
                list.setLight(Vec4(0.0f, 1.0f, 0.0f, 0.0f), Render::LightColor{}, Render::lightGray(0.1f));
                for (int i = 0; i < want.lamps; ++i)
                {
                    Render::PointLight lamp = lamps[i];
                    lamp.position.y *= want.below ? -1.0f : 1.0f;
                    lamp.position = turn * lamp.position;
                    lamp.size = want.size;
                    lamp.softLimit = 2.0f;
                    lamp.color = i == 1 ? want.second : lamp.color;
                    list.addPointLight(lamp, set);
                }
                if (want.capture)
                {
                    Assets::TextureData t;
                    t.width = t.height = 4;
                    t.pixels.assign(16, 0xFF000000u);
                    t.dynamic = true;
                    const auto texture = s.resources.textureRegister(std::move(t));
                    s.backend.textureRegister(texture, s.resources.textureGet(texture));
                    list.copyColor(texture);
                }
                list.drawStatic(set);
                Render::SubmitState state;
                state.pointLights = 2;
                s.backend.pointLightsReserve(2);
                state.pointShadowTile = 512;
                state.pointShadowLights = want.shadows;
                state.pointShadowMap = s.backend.shadowMapCreate(6 * 512, 2 * 512);
                Render::MeshDrawItem arena[4];
                Render::submitDrawList(s.backend, s.drawingState, list.begin(), list.end(), s.resources, arena, 4, state);
            }, want.samples);
        };
        // spatne body podlahy: osvetleni podle vzorce, pod deskou bez zakryte lampy; okraj stinu se vynecha
        const auto wrong = [&](const GLibppTests::Image& image, const Want& want)
        {
            int bad = image.width ? 0 : 1, shaded = 0, between = 0;
            for (float x = -9.0f; x <= 9.0f; x += 0.25f)
            {
                for (float z = -20.0f; z <= -8.0f; z += 0.25f)
                {
                    const Vec4 p = clip * Vec4(x, 0.0f, z, 1.0f), seen = Vec4(x * 0.7f, 0.0f, z * 0.7f, 1.0f);   // kde pohled protne vysku desky
                    if (!image.width || std::fabs(p.x) >= 0.98f * p.w || std::fabs(p.y) >= 0.98f * p.w || (std::fabs(seen.x) < 1.2f && std::fabs(seen.z + 12.0f) < 1.2f))
                    {
                        continue;
                    }
                    float light = 0.1f;
                    bool edge = false, middle = false;
                    for (int i = 0; i < want.lamps; ++i)
                    {
                        const Vec4 l = lamps[i].position;
                        const float outside = std::fmax(std::fabs(0.5f * (x + l.x)), std::fabs(0.5f * (z + l.z) + 12.0f)) - 1.0f;   // od okraje desky
                        const float d = std::sqrt((x - l.x) * (x - l.x) + 9.0f + (z - l.z) * (z - l.z));
                        edge = edge || (want.shadows > uint32_t(i) && std::fabs(outside) < 0.1f + 0.25f * want.size * d / 3.0f);   // deska je v pulce vysky, polostin na ni ma polovinu
                        middle = middle || (i == 0 && want.shadows > 0 && std::fabs(outside) < 0.05f * want.size);
                        const bool hidden = outside < 0.0f && want.shadows > uint32_t(i);
                        shaded += hidden;
                        if (!want.below)
                        {
                            light += (hidden ? 1.0f - std::round(want.opacity * 9.0f) / 9.0f : 1.0f) * lamps[i].color.r * lamps[i].falloff(d) * 3.0f / d;
                        }
                    }
                    const int value = int(image.at(uint32_t((p.x / p.w * 0.5f + 0.5f) * kSceneW), uint32_t((0.5f - p.y / p.w * 0.5f) * kSceneH)) & 0xFF);
                    between += middle && value < int(200.0f * light) - 6;
                    bad += !edge && std::abs(value - int(200.0f * std::fmin(light, 1.0f))) > 3;
                }
            }
            return want.shadows && (!shaded || (want.size > 0.0f && !between)) ? 9999 : bad;
        };
        const auto test = [&](const Want& want, const std::string& what)
        {
            const int bad = wrong(render.template operator()<Hardware>(want), want);
            check(bad == 0, who + what + " (spatne " + std::to_string(bad) + ")");
        };
        test({ .lamps = 1, .shadows = 0 }, "slabne se vzdalenosti a uhlem");
        test({ .lamps = 1 }, "deska vrha stin od lampy");
        test({}, "dve lampy maji kazda svuj stin a scitaji se");
        test({ .shadows = 0, .capture = true }, "sviti i po zachyceni obrazu, bez stinu");
        test({ .capture = true }, "sviti i po zachyceni obrazu");
        test({ .opacity = 0.67f }, "poloprusvitna deska zastavi dve tretiny kazde lampy");
        test({ .lamps = 1, .size = 0.8f }, "mekky okraj ma vypoctenou sirku");
        test({ .size = 0.8f }, "mekky okraj u obou lamp");
        test({ .opacity = 0.67f, .size = 0.8f }, "mekky okraj poloprusvitne desky");
        {
            // siroky okraj je opravdu sirsi nez ostry
            const auto grays = [&](float size)
            {
                const GLibppTests::Image i = render.template operator()<Hardware>({ .lamps = 1, .size = size }), none = render.template operator()<Hardware>({ .lamps = 1, .shadows = 0 }),
                    full = render.template operator()<Hardware>({ .lamps = 1 });
                int n = 0;
                for (size_t p = 0; p < i.pixels.size() && i.sameSize(none) && i.sameSize(full); ++p)
                {
                    const int v = int(i.pixels[p] & 0xFF), top = int(none.pixels[p] & 0xFF);
                    n += v < top - 5 && v > 26;
                }
                return n;
            };
            const int sharp = grays(0.0f), wide = grays(0.8f), wider = grays(1.6f);
            check(wide > 3 * sharp && wider > wide * 5 / 4, who + "vetsi svetlo ma sirsi polostin (" + std::to_string(sharp) + ", " + std::to_string(wide) + ", " + std::to_string(wider) + ")");
        }
        test({ .samples = 4 }, "i s vyhlazovanim hran");
        test({ .floor = FragmentShaderId::SmoothLambert }, "SmoothLambert");
        test({ .floor = FragmentShaderId::TexturedLit }, "TexturedLit");
        test({ .shadows = 0, .below = true }, "zezadu plochu neosvetli");
        {
            // pod druhou lampou svetla dvakrat vic, nez se do barvy vejde: odstin (2 : 1) zustane
            const GLibppTests::Image strong = render.template operator()<Hardware>({ .shadows = 0, .second = { 4.0f, 2.0f, 4.0f } });
            const Vec4 p = clip * Vec4(6.0f, 0.0f, -12.0f, 1.0f);
            const uint32_t value = strong.width ? strong.at(uint32_t((p.x / p.w * 0.5f + 0.5f) * kSceneW), uint32_t((0.5f - p.y / p.w * 0.5f) * kSceneH)) : 0;
            check((value & 0xFF) >= 198 && (value >> 8 & 0xFF) > 95 && (value >> 8 & 0xFF) < 130, who + "prilis silne svetlo nezmeni odstin (" + std::to_string(value & 0xFFFFFF) + ")");
        }
        const float right = 1.5707963f;
        for (const auto& [x, z] : { std::pair{ right, 0.0f }, std::pair{ -right, 0.0f }, std::pair{ 2.0f * right, 0.0f }, std::pair{ 0.0f, right }, std::pair{ 0.0f, -right }, std::pair{ 0.7f, 0.5f } })
        {
            test({ .turnX = x, .turnZ = z }, "scena otocena o " + std::to_string(x) + ", " + std::to_string(z));
            test({ .turnX = x, .turnZ = z, .size = 0.8f }, "totez s mekkym okrajem");
        }
        const GLibppTests::Image dib = render.template operator()<Render::GuardedBackendDIB>({});
        check(dib.width && (dib.at(kSceneW / 4, kSceneH - 20) & 0xFF) == 20, who + "DIB svetlo preskoci");
    }

    // Cteni targetu do pameti (Funkce-48): barva jako obraz snimku, hloubka
    // ve stejnem rozsahu na vsech backendech, i s vic vzorky a z mapy stinu.
    template <typename Hardware>
    void testTargetRead()
    {
        const std::string who = std::string(Hardware::kBackendName) + ", cteni targetu: ";
        for (const uint32_t samples : { 1u, 4u })
        {
            const std::string how = who + std::to_string(samples) + " vz.: ";
            Render::TargetCopy color, depth, texture, none;
            bool ok = false, refused = false;
            float expected = 0.0f;
            const GLibppTests::Image picture = pictureOf<Hardware>([&](auto& s)
            {
                Assets::MeshInstance quad;
                quad.mesh = s.add(MeshFactory::CreateQuad(2.0f));
                quad.material = s.resources.materialRegister({ .shader = FragmentShaderId::Solid });
                quad.color = Core::Color(200, 100, 50);
                Render::DrawList list(4);
                list.setView(Mtx4::Identity());
                list.drawMesh(Mtx4::Translation(1.0f, 0.5f, -5.0f), quad);
                Render::SubmitState state;
                Render::MeshDrawItem arena[4];
                Render::submitDrawList(s.backend, s.drawingState, list.begin(), list.end(), s.resources, arena, 4, state);

                ok = s.backend.targetRead(s.drawingState.framebufferHandle, color) && s.backend.targetRead(s.drawingState.depthbufferHandle, depth);
                refused = !s.backend.targetRead(Render::TARGET_INVALID, none) && none.empty();
                const Vec4 p = s.drawingState.getProjection() * Vec4(0.0f, 0.0f, -5.0f, 1.0f);
                expected = p.z / p.w * 0.5f + 0.5f;
            }, samples);
            check(ok && refused, how + "precte barvu i hloubku, neplatny handle odmitne");
            check(color.width == kSceneW && color.height == kSceneH && color.depth.empty(), how + "barva ma rozmer obrazu");
            int different = 0, near1 = 0, empty = 0, mixed = 0;
            for (size_t i = 0; i < color.color.size() && color.color.size() == picture.pixels.size(); ++i)
            {
                different += (color.color[i] & 0xFFFFFFu) != (picture.pixels[i] & 0xFFFFFFu);
            }
            check(picture.width && color.color.size() == picture.pixels.size() && different == 0, how + "barva je presne obraz snimku");
            // hloubka sedi pixel po pixelu na nakresleny ctverec
            const uint32_t background = picture.width ? picture.at(0, 0) : 0;
            for (size_t i = 0; i < depth.depth.size() && depth.depth.size() == picture.pixels.size(); ++i)
            {
                const bool object = std::fabs(depth.depth[i] - expected) < 1e-4f, nothing = depth.depth[i] == 1.0f;
                near1 += object;
                empty += nothing;
                mixed += !(object || nothing) || (samples == 1 && object == (picture.pixels[i] == background));
            }
            check(near1 > 100 && empty > 100 && mixed == 0, how + "hloubka 0..1: ctverec ma svou, jinde 1");
        }
    }

    // Panely rozdeleneho pohledu (Funkce-49): hloubka v odstinu podle
    // vzdalenosti, prazdno a okraj cerne, hlavni pohled beze zmeny.
    template <typename Hardware>
    void testDepthPanel()
    {
        const std::string who = std::string(Hardware::kBackendName) + ", panel hloubky: ";
        for (const uint32_t samples : { 1u, 4u })
        {
            const auto split = Render::SplitView::layout(kSceneW, kSceneH, 0);
            int expected = 0;
            const auto draw = [&](bool panel, bool again = false)
            {
                return pictureOf<Hardware>([&](auto& s)
                {
                    Assets::MeshInstance quad;
                    quad.mesh = s.add(MeshFactory::CreateQuad(2.0f));
                    quad.material = s.resources.materialRegister({ .shader = FragmentShaderId::Solid });
                    quad.color = Core::Color(200, 100, 50);
                    Render::DrawList list(4);
                    list.setViewport(split.main);
                    list.setView(Mtx4::Identity());
                    list.drawMesh(Mtx4::Translation(0.0f, 0.0f, -5.0f), quad);
                    Render::SubmitState state;
                    Render::MeshDrawItem arena[4];
                    Render::submitDrawList(s.backend, s.drawingState, list.begin(), list.end(), s.resources, arena, 4, state);
                    if (panel)
                    {
                        Render::DepthPanel depth = split.depth;
                        depth.range = Render::depthRangeOf(s.drawingState.getProjection());
                        const Vec4 p = s.drawingState.getProjection() * Vec4(0.0f, 0.0f, -5.0f, 1.0f);
                        expected = int(Render::DistanceGray(depth.range)(p.z / p.w * 0.5f + 0.5f) * 255.0f + 0.5f);
                        s.backend.drawDepthPanel(s.color, s.depth, depth);
                        s.backend.drawDepthPanel(s.color, Render::TARGET_INVALID, split.shadows);   // nic
                        depth.source.width = kSceneW + 1;
                        depth.area = { 0, 0, kSceneW, kSceneH };
                        s.backend.drawDepthPanel(s.color, s.depth, depth);   // mimo hloubku: nic
                    }
                    if (again)   // panel nesmi pokazit mazani ani dalsi kresleni
                    {
                        s.backend.clear(s.drawingState);
                        Render::submitDrawList(s.backend, s.drawingState, list.begin(), list.end(), s.resources, arena, 4, state);
                    }
                }, samples);
            };
            const GLibppTests::Image plain = draw(false), with = draw(true), after = draw(true, true);
            const std::string how = who + std::to_string(samples) + " vz.: ";
            if (!plain.width || !with.sameSize(plain))
            {
                check(false, how + "obraz vznikl");
                continue;
            }
            check(after.pixels == plain.pixels, how + "dalsi mazani a kresleni je jako bez panelu");
            int changed = 0, colored = 0;
            const Render::Viewport& area = split.depth.area;
            for (uint32_t y = 0; y < with.height; ++y)
            {
                for (uint32_t x = 0; x < with.width; ++x)
                {
                    const bool inside = x >= area.x && y < area.height;
                    const uint32_t p = with.at(x, y);
                    changed += !inside && p != plain.at(x, y);
                    colored += inside && ((p & 0xFF) != (p >> 8 & 0xFF) || (p & 0xFF) != (p >> 16 & 0xFF));
                }
            }
            const Render::Viewport& image = split.depth.image;
            const auto level = [&](uint32_t x, uint32_t y) { return int(with.at(x, y) & 0xFF); };
            check(changed == 0 && colored == 0, how + "mimo panel se nezmeni nic, v nem je jen seda");
            check(expected > 20 && std::abs(level(image.x + image.width / 2, image.y + image.height / 2) - expected) <= 2,
                  how + "uprostred je odstin podle vzdalenosti (" + std::to_string(expected) + ")");
            check(level(image.x + 1, image.y + 1) == 0 && level(image.x + image.width - 2, image.y + image.height - 2) == 0 && level(area.x, 0) == 0,
                  how + "prazdno a okraj jsou cerne");
        }
    }

    // Panel mapy stinu: deska nad podlahou je blizsi svetlu, tedy svetlejsi; prazdno cerne.
    template <typename Hardware>
    void testShadowPanel()
    {
        const std::string who = std::string(Hardware::kBackendName) + ", panel stinu: ";
        for (const uint32_t samples : { 1u, 4u })
        {
            const auto split = Render::SplitView::layout(kSceneW, kSceneH, 1024);
            Render::TargetCopy map;
            const GLibppTests::Image picture = pictureOf<Hardware>([&](auto& s)
            {
                Assets::MeshInstance plate, floor;
                plate.mesh = s.add(MeshFactory::CreateQuad(4.0f));
                plate.localTransform = Mtx4::Translation(0.0f, 0.0f, -8.0f) * Mtx4::RotationX(-1.5707963f);
                plate.material = s.resources.materialRegister({ .shader = FragmentShaderId::Lambert });
                floor = plate;
                floor.mesh = s.add(MeshFactory::CreateQuad(12.0f));
                floor.localTransform = Mtx4::Translation(0.0f, -4.0f, -8.0f) * Mtx4::RotationX(-1.5707963f);
                Render::DrawList list(4);
                list.setView(Mtx4::Identity());
                list.setLight(Vec4(0.0f, 1.0f, 0.0f, 0.0f), 0.3f);
                list.castShadows(s.resources.staticSetRegister({ plate, floor }), 40.0f);
                Render::SubmitState state;
                state.shadowMap = s.backend.shadowMapCreate(1024, 1024);
                state.shadowMapSize = 1024;
                Render::MeshDrawItem arena[4];
                Render::submitDrawList(s.backend, s.drawingState, list.begin(), list.end(), s.resources, arena, 4, state);
                s.backend.drawDepthPanel(s.color, state.shadowMap, split.shadows);
                s.backend.targetRead(state.shadowMap, map);
            }, samples);
            const std::string how = who + std::to_string(samples) + " vz.: ";
            if (!picture.width || map.depth.empty())
            {
                check(false, how + "obraz vznikl");
                continue;
            }
            // skutecny rozsah kazdeho pasma
            float tileLow[4] = { 1.0f, 1.0f, 1.0f, 1.0f }, tileHigh[4] = {};
            for (size_t i = 0; i < map.depth.size(); ++i)
            {
                const size_t tile = i % 1024 / 512 + i / 1024 / 512 * 2;
                if (map.depth[i] < 1.0f)
                {
                    tileLow[tile] = std::min(tileLow[tile], map.depth[i]);
                    tileHigh[tile] = std::max(tileHigh[tile], map.depth[i]);
                }
            }
            // porovnani s mapou prectenou do pameti; jen tam, kde je cele okoli bodu stejne
            const Render::Viewport& image = split.shadows.image;
            int wrong = 0, plates = 0, floors = 0, empties = 0;
            for (uint32_t y = 0; y < image.height; ++y)
            {
                for (uint32_t x = 0; x < image.width; ++x)
                {
                    const uint32_t cell = 1024 / image.width + 1;
                    const uint32_t mapX = x * 1024 / image.width, mapY = y * 1024 / image.height;
                    float low = 1.0f, high = 0.0f;
                    const uint32_t tile = mapX / 512 + mapY / 512 * 2;
                    for (uint32_t j = mapY; j < std::min(mapY + cell, 1024u); ++j)
                    {
                        for (uint32_t i = mapX; i < std::min(mapX + cell, 1024u); ++i)
                        {
                            low = std::min(low, map.depth[size_t(j) * 1024 + i]);
                            high = std::max(high, map.depth[size_t(j) * 1024 + i]);
                        }
                    }
                    if (high - low > 1e-5f)
                    {
                        continue;
                    }
                    const int level = int(picture.at(image.x + x, image.y + y) & 0xFF);
                    const bool empty = low == 1.0f, near1 = low - tileLow[tile] < 1e-5f;
                    const int want = empty ? 0 : near1 ? 255 : int(255.0f * (1.0f - 0.9f * (low - tileLow[tile]) / (tileHigh[tile] - tileLow[tile])));
                    empties += empty;
                    plates += !empty && near1;
                    floors += !empty && !near1;
                    wrong += std::abs(level - want) > 3;
                }
            }
            check(plates > 10 && floors > 10 && empties > 10 && wrong == 0, how + "deska bila, podlaha tmava, prazdno cerne (spatne "
                  + std::to_string(wrong) + " z " + std::to_string(plates) + ", " + std::to_string(floors) + ", " + std::to_string(empties) + ")");
        }
    }

    // Panel stinu bodovych svetel: odstin podle vzdalenosti od svetla, prazdno cerne.
    template <typename Hardware>
    void testPointShadowPanel()
    {
        const std::string who = std::string(Hardware::kBackendName) + ", panel stinu bodovych svetel: ";
        const uint32_t mapWidth = 6 * 256, mapHeight = 256;
        Render::DepthPanel panel = Render::SplitView::layout(kSceneW, kSceneH, 0, { 0, 0, mapWidth, mapHeight }).pointShadows;
        panel.range = Render::PointShadowFace::depthRange(10.0f);
        Render::TargetCopy map;
        float range = 0.0f;
        const GLibppTests::Image picture = pictureOf<Hardware>([&](auto& s)
        {
            Assets::MeshInstance floor;
            floor.mesh = s.add(MeshFactory::CreateQuad(12.0f));
            floor.localTransform = Mtx4::Translation(0.0f, -2.0f, -8.0f) * Mtx4::RotationX(-1.5707963f);
            floor.material = s.resources.materialRegister({ .shader = FragmentShaderId::Lambert });
            Render::DrawList list(4);
            list.setView(Mtx4::Identity());
            list.addPointLight({ .position = Vec4(0.0f, 1.0f, -8.0f, 1.0f), .range = 10.0f }, s.resources.staticSetRegister({ floor }));
            Render::SubmitState state;
            state.pointLights = state.pointShadowLights = 1;
            state.pointShadowTile = 256;
            state.pointShadowMap = s.backend.shadowMapCreate(mapWidth, mapHeight);
            Render::MeshDrawItem arena[4];
            Render::submitDrawList(s.backend, s.drawingState, list.begin(), list.end(), s.resources, arena, 4, state);
            range = state.pointShadowRange;
            s.backend.drawDepthPanel(s.color, state.pointShadowMap, panel);
            s.backend.targetRead(state.pointShadowMap, map);
        });
        int wrong = 0, floors = 0, empties = 0;
        for (uint32_t y = 0; y < panel.image.height && picture.width && !map.depth.empty(); ++y)
        {
            for (uint32_t x = 0; x < panel.image.width; ++x)
            {
                const uint32_t cellX = mapWidth / panel.image.width + 2, cellY = mapHeight / panel.image.height + 2, mapX = x * mapWidth / panel.image.width, mapY = y * mapHeight / panel.image.height;
                float low = 1.0f, high = 0.0f;
                for (uint32_t j = mapY; j < std::min(mapY + cellY, mapHeight); ++j)
                {
                    for (uint32_t i = mapX; i < std::min(mapX + cellX, mapWidth); ++i)
                    {
                        low = std::min(low, map.depth[size_t(j) * mapWidth + i]);
                        high = std::max(high, map.depth[size_t(j) * mapWidth + i]);
                    }
                }
                const bool empty = low == 1.0f;
                if (!empty && high == 1.0f)
                {
                    continue;   // okraj
                }
                const auto level = [&](float d) { return empty ? 0 : int(255.0f * (1.0f - 0.09f * panel.range.distance(d))); };
                const int value = int(picture.at(panel.image.x + x, panel.image.y + y) & 0xFF);
                empties += empty;
                floors += !empty;
                wrong += value > level(low) + 3 || value < level(high) - 3;
            }
        }
        check(range == 10.0f && floors > 10 && empties > 10 && wrong == 0, who + "odstin podle vzdalenosti od svetla (spatne " + std::to_string(wrong) + " z "
              + std::to_string(floors) + ", " + std::to_string(empties) + ")");
    }

    // Mapa stinu: deska 4 x 4 m a kolem ni nic. Jen backendy se stiny.
    template <typename Hardware>
    void testShadowMapRead()
    {
        const std::string who = std::string(Hardware::kBackendName) + ", cteni targetu: ";
        Render::TargetCopy map;
        bool read = false, drawn = false;
        pictureOf<Hardware>([&](auto& s)
        {
            Assets::MeshInstance plate;
            plate.mesh = s.add(MeshFactory::CreateQuad(4.0f));
            plate.localTransform = Mtx4::Translation(0.0f, 0.0f, -8.0f) * Mtx4::RotationX(-1.5707963f);
            plate.material = s.resources.materialRegister({ .shader = FragmentShaderId::Lambert });
            Render::DrawList list(4);
            list.setView(Mtx4::Identity());
            list.setLight(Vec4(0.0f, 1.0f, 0.0f, 0.0f), 0.3f);
            list.castShadows(s.resources.staticSetRegister({ plate }), 40.0f);
            Render::SubmitState state;
            state.shadowMap = s.backend.shadowMapCreate(1024, 1024);
            state.shadowMapSize = 1024;
            Render::MeshDrawItem arena[4];
            Render::submitDrawList(s.backend, s.drawingState, list.begin(), list.end(), s.resources, arena, 4, state);
            drawn = state.shadowMapDrawn;
            read = s.backend.targetRead(state.shadowMap, map);
        });
        int filled = 0, nothing = 0;
        for (const float d : map.depth)
        {
            filled += d > 0.0f && d < 1.0f;
            nothing += d == 1.0f;
        }
        check(read && drawn && map.width == 1024 && map.height == 1024, who + "precte mapu stinu");
        check(filled > 1000 && nothing > 1000 && filled + nothing == 1024 * 1024, who + "v mape stinu je deska a kolem prazdno");
    }

    // Mekky okraj (Material::softDistance, Funkce-61): bily pruhledny zavoj pred
    // cernou stenou, ktera je jen v horni pulce obrazu. Kolik ze zavoje zbude, je mezera od steny / softDistance.
    struct SoftScene
    {
        float gap = 0.5f;             // o kolik je zavoj pred stenou, zaporne = za ni
        float softDistance = 2.0f;
        uint32_t samples = 1;
        bool blend = true;
        bool wired = false;
        bool depth = true;            // je hloubkovy target
        bool rightHalf = false;       // kresli se do prave pulky obrazu
        bool orthographic = false;
        bool laterDraws = false;      // po zavoji jeste nepruhledne ctverce
    };

    template <typename Hardware>
    void testSoftEdge()
    {
        const std::string who = std::string(Hardware::kBackendName) + ", mekky okraj: ";
        constexpr float kWallDistance = 10.0f;
        const auto render = [&](const SoftScene& want)
        {
            return pictureOf<Hardware>([&](auto& s)
            {
                const auto quad = s.add(MeshFactory::CreateQuad(40.0f));
                const auto unitSquare = s.add(MeshFactory::CreateQuad(1.0f));
                if (want.rightHalf)
                {
                    s.drawingState.setViewport({ kSceneW / 2, 0, kSceneW / 2, kSceneH });
                }
                if (want.orthographic)
                {
                    // zaber 20 x 20, hloubka 0,5 az 60
                    s.drawingState.setProjection(Mtx4(
                        0.1f, 0.0f, 0.0f, 0.0f,
                        0.0f, 0.1f, 0.0f, 0.0f,
                        0.0f, 0.0f, -2.0f / 59.5f, -60.5f / 59.5f,
                        0.0f, 0.0f, 0.0f, 1.0f));
                }
                if (!want.depth)
                {
                    s.drawingState.depthbufferHandle = Render::TARGET_INVALID;
                }
                s.drawingState.fragmentShader = FragmentShaderId::Solid;
                s.draw(quad, Mtx4::Translation(0.0f, 20.0f, -kWallDistance), Core::Color(0, 0, 0));
                s.drawingState.blend = want.blend;
                s.drawingState.softDistance = want.softDistance;
                s.draw(quad, Mtx4::Translation(0.0f, 0.0f, -kWallDistance + want.gap), Core::Color(255, 255, 255), want.wired);
                s.drawingState.blend = false;
                s.drawingState.softDistance = 0.0f;
                if (want.laterDraws)
                {
                    // zelena mezi zavojem a stenou, modra za ni: hloubka se zase zapisuje i testuje
                    s.draw(unitSquare, Mtx4::Translation(0.0f, 0.9f, -kWallDistance + 0.5f * want.gap), Core::Color(0, 200, 0));
                    s.draw(unitSquare, Mtx4::Translation(0.0f, 0.9f, -kWallDistance + 0.25f * want.gap), Core::Color(0, 0, 200));
                }
            }, want.samples);
        };
        // jas kousek nad stredem (pred stenou) a kousek pod nim (za zavojem nic neni)
        const auto levelAt = [](const GLibppTests::Image& image, int down, uint32_t x = kSceneW / 2)
        {
            return image.width ? int(image.at(x, uint32_t(int(kSceneH / 2) + down)) & 0xFF) : -1;
        };

        for (const uint32_t samples : { 1u, 4u })
        {
            const std::string how = who + std::to_string(samples) + " vz.: ";
            for (const float gap : { 0.2f, 0.5f, 1.0f, 1.5f, 2.5f })
            {
                const GLibppTests::Image image = render({ .gap = gap, .samples = samples });
                const int expected = int(255.0f * std::min(gap / 2.0f, 1.0f) + 0.5f);
                const int got = levelAt(image, -15);
                check(std::abs(got - expected) <= 3,
                      how + "mezera " + std::to_string(gap) + " z 2 (" + std::to_string(got) + ", ma byt " + std::to_string(expected) + ")");
                check(levelAt(image, 15) >= 254, how + "kde za povrchem nic neni, zustane cely");
            }
            check(levelAt(render({ .softDistance = 0.0f, .samples = samples }), -15) >= 254, how + "nula = vypnuto");
            check(levelAt(render({ .gap = -0.5f, .samples = samples }), -15) == 0, how + "za stenou se povrch nekresli");
            check(levelAt(render({ .samples = samples, .blend = false }), -15) == 255, how + "bez michani neplati");
            check(levelAt(render({ .samples = samples, .depth = false }), -15) >= 254, how + "bez hloubky povrch nezmizi");
            check(levelAt(render({ .samples = samples, .orthographic = true }), -15) >= 254, how + "bez perspektivy neplati");

            // hloubka se cte v bode obrazu, ne v bode viewportu
            const GLibppTests::Image right = render({ .samples = samples, .rightHalf = true });
            check(std::abs(levelAt(right, -15, kSceneW * 3 / 4) - 64) <= 3 && levelAt(right, 15, kSceneW * 3 / 4) >= 254,
                  how + "i ve viewportu mensim nez obraz");

            const GLibppTests::Image later = render({ .gap = 1.0f, .samples = samples, .laterDraws = true });
            const uint32_t square = later.width ? later.at(kSceneW / 2, kSceneH / 2 - 22) & 0xFFFFFFu : 0;
            check(square == 0x00C800u, how + "dalsi kresleni hloubku zase testuje i zapisuje, povrch ji nezapsal");
        }

        // drateny model se nemicha, okraj u nej neplati: obraz je stejny
        const GLibppTests::Image wiredSoft = render({ .wired = true });
        check(wiredSoft.width && wiredSoft.pixels == render({ .softDistance = 0.0f, .wired = true }).pixels, who + "drateneho modelu se netyka");
    }

    // Ztraceni u kamery (Material::nearFadeStart, Funkce-69): bila deska kolmo na
    // pohled pred cernou stenou. Kolik z ni zbude, rika vzdalenost od kamery.
    struct FadeScene
    {
        float distance = 1.0f;        // deska pred kamerou
        float start = 2.0f;
        float end = 0.5f;
        uint32_t samples = 1;
        bool blend = false;
        bool alphaTest = false;       // s neprusvitnou texturou
        bool hole = false;            // textura alfa testu je cela pruhledna
        bool wired = false;
    };

    template <typename Hardware>
    void testNearFade()
    {
        const std::string who = std::string(Hardware::kBackendName) + ", ztraceni u kamery: ";
        Mtx4 projection = Mtx4::Identity();
        const auto render = [&](const FadeScene& want)
        {
            return pictureOf<Hardware>([&](auto& s)
            {
                projection = s.drawingState.getProjection();
                const auto quad = s.add(MeshFactory::CreateQuad(60.0f));
                const Render::DrawingState plain = s.drawingState;
                const auto drawWall = [&]()
                {
                    s.drawingState.fragmentShader = FragmentShaderId::Solid;
                    s.draw(quad, Mtx4::Translation(0.0f, 0.0f, -10.0f), Core::Color(0, 0, 0));
                };
                const auto drawPanel = [&]()
                {
                    s.drawingState.fragmentShader = FragmentShaderId::Solid;
                    if (want.alphaTest)
                    {
                        s.drawingState.fragmentShader = FragmentShaderId::TexturedAniso;
                        const uint32_t texel = want.hole ? 0x00FFFFFFu : 0xFFFFFFFFu;
                        s.texture(4, 4, [texel](uint32_t, uint32_t) { return texel; });
                    }
                    s.drawingState.alphaTest = want.alphaTest;
                    s.drawingState.blend = want.blend;
                    s.drawingState.nearFadeStart = want.start;
                    s.drawingState.nearFadeEnd = want.end;
                    s.draw(quad, Mtx4::Translation(0.0f, 0.0f, -want.distance), Core::Color(255, 255, 255), want.wired);
                    s.drawingState.texture = plain.texture;
                    s.drawingState.alphaTest = false;
                    s.drawingState.blend = false;
                    s.drawingState.nearFadeStart = 0.0f;
                    s.drawingState.nearFadeEnd = 0.0f;
                };
                // nepruhledna deska driv: kde z ni nic nezbylo, nesmi zustat ani hloubka
                if (want.blend)
                {
                    drawWall();
                    drawPanel();
                }
                else
                {
                    drawPanel();
                    drawWall();
                }
            }, want.samples);
        };
        // prumerny jas ctverce 8 x 8 a jaky ma byt podle vzdalenosti jeho pixelu od kamery
        const auto levelAt = [](const GLibppTests::Image& image, uint32_t left, uint32_t top)
        {
            float sum = 0.0f;
            for (uint32_t i = 0; image.width && i < 64; ++i)
            {
                sum += float(image.at(left + i % 8, top + i / 8) & 0xFF) / 255.0f;
            }
            return image.width ? sum / 64.0f : -1.0f;
        };
        const auto expectedAt = [&](const FadeScene& scene, uint32_t left, uint32_t top)
        {
            float sum = 0.0f;
            for (uint32_t i = 0; i < 64; ++i)
            {
                const float ndcX = 2.0f * (float(left + i % 8) + 0.5f) / float(kSceneW) - 1.0f;
                const float ndcY = 1.0f - 2.0f * (float(top + i / 8) + 0.5f) / float(kSceneH);
                const float x = ndcX / projection.at(0, 0);
                const float y = ndcY / projection.at(1, 1);
                const float away = scene.distance * std::sqrt(1.0f + x * x + y * y);
                sum += std::clamp((away - scene.end) / (scene.start - scene.end), 0.0f, 1.0f);
            }
            return sum / 64.0f;
        };
        const uint32_t middleX = kSceneW / 2 - 4;
        const uint32_t middleY = kSceneH / 2 - 4;

        for (const uint32_t samples : { 1u, 4u })
        {
            for (int kind = 0; kind < 3; ++kind)
            {
                const std::string how = who + std::to_string(samples) + " vz., "
                    + (kind == 0 ? "nepruhledny: " : kind == 1 ? "alfa test: " : "michani: ");
                for (const float distance : { 0.6f, 0.9f, 1.25f, 1.7f })
                {
                    const FadeScene scene{ .distance = distance, .samples = samples, .blend = kind == 2,
                        .alphaTest = kind == 1 };
                    const GLibppTests::Image image = render(scene);
                    const float middle = levelAt(image, middleX, middleY);
                    const float expected = expectedAt(scene, middleX, middleY);
                    check(std::fabs(middle - expected) < 0.05f, how + "ve vzdalenosti " + std::to_string(distance)
                        + " zbude " + std::to_string(middle) + ", ma " + std::to_string(expected));
                    const float side = levelAt(image, 0, middleY);
                    check(std::fabs(side - expectedAt(scene, 0, middleY)) < 0.05f,
                        how + "u kraje obrazu rozhoduje skutecna vzdalenost, ne hloubka");
                }
                const FadeScene close{ .distance = 0.6f, .start = 3.0f, .end = 1.5f, .samples = samples,
                    .blend = kind == 2, .alphaTest = kind == 1 };
                check(levelAt(render(close), middleX, middleY) == 0.0f, how + "bliz nez nearFadeEnd neni nic, ani hloubka");
                FadeScene off = close;
                off.start = 0.0f;
                off.end = 0.0f;
                check(levelAt(render(off), middleX, middleY) > 0.99f, how + "nula = vypnuto");
                FadeScene away = close;
                away.distance = 3.1f;
                check(levelAt(render(away), middleX, middleY) > 0.99f, how + "od nearFadeStart je povrch cely");
            }
        }

        for (const uint32_t samples : { 1u, 4u })
        {
            const FadeScene hole{ .distance = 1.25f, .samples = samples, .alphaTest = true, .hole = true };
            check(levelAt(render(hole), middleX, middleY) == 0.0f,
                who + std::to_string(samples) + " vz.: co zahodil alfa test, se nevrati");
        }

        const GLibppTests::Image wired = render({ .distance = 3.0f, .start = 9.0f, .end = 8.0f, .wired = true });
        const GLibppTests::Image plain = render({ .distance = 3.0f, .start = 0.0f, .end = 0.0f, .wired = true });
        check(wired.width && wired.pixels == plain.pixels, who + "drateneho modelu se netyka");
    }

    // Zkresleni obrazu za povrchem (Material::distortion, Funkce-70): zavoj pred
    // stenou, ktera je vlevo a nahore cerna, vpravo a dole bila. Mapa ma vsude tentyz sklon,
    // takze se hranice posune o presny pocet pixelu.
    struct DistortionScene
    {
        float right = 0.6f;           // normala mapy; delka 1
        float up = 0.0f;
        float distortion = 0.25f;     // jednotky sveta
        float distance = 5.0f;        // zavoj pred kamerou, stena je 10
        float alpha = 1.0f;
        uint32_t samples = 1;
        bool vertical = true;         // hranice steny svisla, jinak vodorovna
        bool blend = true;
        bool map = true;
        bool depth = true;
        bool wired = false;
        int layers = 1;               // kolik stejnych zavoju po sobe
        enum class Between { Nothing, Mesh, Axis, Clear };
        Between between = Between::Nothing;   // co se stane mezi zavoji
        bool litShader = true;
        bool resized = false;         // targety mely driv jiny rozmer, i se zavojem
        bool rightViewport = false;   // vsechno se kresli do prave pulky obrazu
        Core::Color wall{ 255, 255, 255 };   // misto bile
        bool inFront = false;         // cerveny ctverec pred zavojem
        int half = 0;                 // 1 = zavoj jen v prave pulce obrazu, leva je zelena; -1 opacne
        // Funkce-71: s halves ma mapa sklon jen v pulce od 0.5 do 1 a jinak je rovna;
        // zavoj je velky, ve stredu obrazu je UV skoro presne 0.5
        bool halves = false;
        bool alongV = false;          // pulky podle V, jinak podle U
        float firstOffset = 0.0f;     // posun UV vrstev v tom smeru
        float secondScale = 0.0f;
        float secondOffset = 0.0f;
    };

    template <typename Hardware>
    void testDistortion()
    {
        const std::string who = std::string(Hardware::kBackendName) + ", zkresleni za povrchem: ";
        constexpr uint32_t kRed = 0xFF0000u;
        constexpr uint32_t kGreen = 0x00FF00u;
        float pixelsPerUnit = 0.0f;   // ve vzdalenosti 1
        const auto sceneOf = [&](const DistortionScene& want)
        {
            return [&](auto& s)
            {
                const Mtx4 projection = s.drawingState.getProjection();
                pixelsPerUnit = 0.5f * float(kSceneW) * projection.at(0, 0);
                const auto quad = s.add(MeshFactory::CreateQuad(80.0f));
                const auto patch = s.add(MeshFactory::CreateQuad(0.4f));
                const auto byte = [](float value)
                {
                    return uint32_t(std::lround(128.0f + 127.0f * value));
                };
                const float outward = std::sqrt(1.0f - want.right * want.right - want.up * want.up);
                const uint32_t texel = 0xFF000000u | byte(want.right) << 16 | byte(want.up) << 8 | byte(outward);
                s.texture(8, 8, [&](uint32_t x, uint32_t y)
                {
                    const bool tilted = !want.halves || (want.alongV ? y : x) >= 4;
                    return tilted ? texel : 0xFF8080FFu;
                });
                const Assets::TextureHandle map = s.drawingState.texture;
                s.drawingState.texture = Assets::TEXTURE_HANDLE_INVALID;
                if (!want.depth)
                {
                    s.drawingState.depthbufferHandle = Render::TARGET_INVALID;
                }

                if (want.rightViewport)
                {
                    s.drawingState.setViewport({ kSceneW / 2, 0, kSceneW / 2, kSceneH });
                }
                if (want.resized)
                {
                    s.color = s.backend.targetResize(s.color, kSceneW / 2, kSceneH / 2);
                    s.depth = s.backend.targetResize(s.depth, kSceneW / 2, kSceneH / 2);
                    s.drawingState.fragmentShader = FragmentShaderId::TexturedLitColored;
                    s.drawingState.blend = true;
                    s.drawingState.distortion = want.distortion;
                    s.drawingState.normalMap = map;
                    s.draw(quad, Mtx4::Translation(0.0f, 0.0f, -want.distance), Core::Color(0, 0, 255));
                    s.drawingState.blend = false;
                    s.drawingState.distortion = 0.0f;
                    s.color = s.backend.targetResize(s.color, kSceneW, kSceneH);
                    s.depth = s.backend.targetResize(s.depth, kSceneW, kSceneH);
                    s.backend.clear(s.drawingState);
                }
                s.drawingState.fragmentShader = FragmentShaderId::Solid;
                s.draw(quad, Mtx4::Translation(0.0f, 0.0f, -10.0f), Core::Color(0, 0, 0));
                const Mtx4 aside = want.vertical ? Mtx4::Translation(40.0f, 0.0f, -9.99f) : Mtx4::Translation(0.0f, -40.0f, -9.99f);
                s.draw(quad, aside, want.wall);
                if (want.inFront)
                {
                    s.draw(patch, Mtx4::Translation(0.0f, 0.0f, -2.0f), Core::Color(255, 0, 0));
                }
                if (want.half != 0)
                {
                    const bool right = want.half > 0;
                    s.draw(quad, Mtx4::Translation(right ? -40.0f : 40.0f, 0.0f, -9.9f), Core::Color(0, 255, 0));
                    s.drawingState.setViewport({ right ? kSceneW / 2 : 0, 0, kSceneW / 2, kSceneH });
                }
                for (int layer = 0; layer < want.layers; ++layer)
                {
                    s.drawingState.fragmentShader = want.litShader ? FragmentShaderId::TexturedLitColored : FragmentShaderId::TexturedAniso;
                    s.drawingState.blend = want.blend;
                    s.drawingState.distortion = want.distortion;
                    s.drawingState.normalMap = want.map ? map : Assets::TEXTURE_HANDLE_INVALID;
                    s.drawingState.normalStrength = 1.0f;
                    s.drawingState.uvOffset = want.alongV ? Assets::UvOffset{ 0.0f, want.firstOffset } : Assets::UvOffset{ want.firstOffset, 0.0f };
                    s.drawingState.secondNormalScale = want.secondScale;
                    s.drawingState.secondNormalOffset = want.alongV
                        ? Assets::UvOffset{ 0.0f, want.secondOffset }
                        : Assets::UvOffset{ want.secondOffset, 0.0f };
                    const Core::Color blue(0, 0, 255, uint8_t(std::lround(255.0f * want.alpha)));
                    s.draw(quad, Mtx4::Translation(0.0f, 0.0f, -want.distance), blue, want.wired);
                    s.drawingState.blend = false;
                    s.drawingState.distortion = 0.0f;
                    s.drawingState.normalMap = Assets::TEXTURE_HANDLE_INVALID;
                    s.drawingState.uvOffset = {};
                    s.drawingState.secondNormalScale = 0.0f;
                    s.drawingState.fragmentShader = FragmentShaderId::Solid;
                    const Mtx4 outside = Mtx4::Translation(50.0f, 0.0f, -2.0f);
                    if (layer + 1 < want.layers && want.between == DistortionScene::Between::Mesh)
                    {
                        s.draw(patch, outside, Core::Color(0, 0, 0));
                    }
                    if (layer + 1 < want.layers && want.between == DistortionScene::Between::Axis)
                    {
                        s.backend.drawAxis(s.drawingState, outside);
                    }
                    if (layer + 1 < want.layers && want.between == DistortionScene::Between::Clear)
                    {
                        s.drawingState.clearColor = Core::Color(0, 255, 0);
                        s.backend.clear(s.drawingState);
                    }
                }
            };
        };
        const auto render = [&](const DistortionScene& want)
        {
            return pictureOf<Hardware>(sceneOf(want), want.samples);
        };
        // kde zacina bila; -1 = na radku (sloupci) neni nebo je tam jina barva
        const auto edgeOf = [](const GLibppTests::Image& image, bool vertical)
        {
            const uint32_t length = vertical ? kSceneW : kSceneH;
            for (uint32_t i = 0; image.width && i < length; ++i)
            {
                const uint32_t pixel = (vertical ? image.at(i, 40) : image.at(60, i)) & 0xFFFFFFu;
                if ((pixel & 0xFFu) != (pixel >> 16) || (pixel & 0xFFu) != ((pixel >> 8) & 0xFFu))
                {
                    return -1;
                }
                if ((pixel & 0xFFu) > 127u)
                {
                    return int(i);
                }
            }
            return -1;
        };
        const auto countOf = [](const GLibppTests::Image& image, uint32_t color)
        {
            return std::count_if(image.pixels.begin(), image.pixels.end(), [color](uint32_t p) { return (p & 0xFFFFFFu) == color; });
        };
        // o kolik pixelu zavoj hranici posune
        const auto shiftOf = [&](const DistortionScene& want, float slope)
        {
            return want.distortion * slope * want.alpha * pixelsPerUnit / want.distance;
        };
        const auto moved = [&](const DistortionScene& want, float expected, const std::string& what)
        {
            const int middle = want.rightViewport ? int(kSceneW) * 3 / 4 : int(want.vertical ? kSceneW : kSceneH) / 2;
            const int edge = edgeOf(render(want), want.vertical);
            const bool right = edge >= 0 && std::fabs(float(edge - middle) - expected) <= 1.5f;
            check(right, who + std::to_string(want.samples) + " vz.: " + what + " (hranice o " + std::to_string(edge - middle)
                + ", ma byt o " + std::to_string(expected) + ")");
        };

        for (const uint32_t samples : { 1u, 4u })
        {
            const std::string how = who + std::to_string(samples) + " vz.: ";
            const DistortionScene plain{ .samples = samples };
            render(plain);   // zmeri pixelsPerUnit
            moved(plain, -shiftOf(plain, 0.6f), "sklon doprava ukaze, co je vpravo");
            DistortionScene scene = plain;
            scene.right = -0.6f;
            moved(scene, shiftOf(scene, 0.6f), "sklon doleva opacne");
            scene = plain;
            scene.right = 0.0f;
            scene.up = 0.6f;
            scene.vertical = false;
            moved(scene, shiftOf(scene, 0.6f), "sklon nahoru ukaze, co je nahore");
            scene = plain;
            scene.distance = 8.0f;
            moved(scene, -shiftOf(scene, 0.6f), "dal od kamery je posun mensi");
            scene = plain;
            scene.alpha = 0.5f;
            moved(scene, -shiftOf(scene, 0.6f), "alfa posun zmensi, vlastni barva neni videt");
            scene.alpha = 0.0f;
            moved(scene, 0.0f, "s nulovou alfou se nezmeni nic");
            scene = plain;
            scene.depth = false;
            moved(scene, -shiftOf(scene, 0.6f), "bez hloubky plati taky");
            scene = plain;
            scene.map = false;
            moved(scene, 0.0f, "bez normalove mapy se nekresli");
            scene = plain;
            scene.layers = 2;
            moved(scene, -shiftOf(scene, 0.6f), "dva po sobe sdili kopii obrazu");
            scene.between = DistortionScene::Between::Mesh;
            moved(scene, -2.0f * shiftOf(scene, 0.6f), "po jinem kresleni se kopie obnovi");
            scene.between = DistortionScene::Between::Axis;
            moved(scene, -2.0f * shiftOf(scene, 0.6f), "po nakresleni os se kopie obnovi");
            scene.between = DistortionScene::Between::Clear;
            check(countOf(render(scene), kGreen) == int64_t(kSceneW) * kSceneH, how + "po smazani se kopie obnovi");
            scene = plain;
            scene.litShader = false;
            moved(scene, 0.0f, "se shaderem bez svetla se nekresli");
            scene = plain;
            scene.resized = true;
            moved(scene, -shiftOf(scene, 0.6f), "po zmene rozmeru targetu plati dal");
            scene = plain;
            scene.rightViewport = true;
            moved(scene, -0.5f * shiftOf(scene, 0.6f), "posun odpovida sirce viewportu");
            scene = plain;
            scene.wall = Core::Color(200, 100, 50);
            const GLibppTests::Image colored = render(scene);
            check(colored.width && (colored.at(kSceneW - 20, 40) & 0xFFFFFFu) == 0xC86432u, how + "barva za povrchem se nezmeni");

            // druha vrstva: sklony se sectou (1.2 ku 0.64), rovna nemeni nic
            for (const bool alongV : { false, true })
            {
                const std::string axis = alongV ? " (V)" : " (U)";
                scene = plain;
                scene.halves = true;
                scene.alongV = alongV;
                scene.firstOffset = 0.25f;
                moved(scene, -shiftOf(scene, 0.6f), "jedna vrstva v sikme pulce mapy" + axis);
                scene.secondScale = 2.0f;
                scene.secondOffset = 0.25f;
                moved(scene, -shiftOf(scene, 0.6f), "rovna druha vrstva nemeni nic" + axis);
                scene.secondOffset = 0.75f;
                moved(scene, -shiftOf(scene, 0.8824f), "sklony obou vrstev se sectou" + axis);
                scene.firstOffset = 0.75f;
                moved(scene, -shiftOf(scene, 0.6f), "druha vrstva nezavisi na posunu prvni" + axis);
            }

            scene = plain;
            scene.inFront = true;
            const auto redWith = countOf(render(scene), kRed);
            scene.distortion = 0.0f;
            scene.alpha = 0.0f;
            const auto redWithout = countOf(render(scene), kRed);
            const bool sameRed = redWithout > 500 && std::abs(redWith - redWithout) <= 150;
            check(sameRed, how + "co je pred povrchem, se do nej neposune (" + std::to_string(redWith) + " a " + std::to_string(redWithout) + ")");

            // viewport povrch neorezava, proto se hlida jen jeho vnitrek
            for (const int side : { 1, -1 })
            {
                scene = plain;
                scene.half = side;
                scene.right = -0.6f * float(side);
                const GLibppTests::Image half = render(scene);
                const uint32_t first = side > 0 ? kSceneW / 2 + 1 : 0;
                uint32_t leaked = 0;
                for (uint32_t x = first; half.width && x < first + kSceneW / 2 - 1; ++x)
                {
                    leaked += (half.at(x, 40) & 0xFFFFFFu) == kGreen ? 1u : 0u;
                }
                check(half.width && leaked == 0, how + "obraz mimo viewport do nej nepronikne " + (side > 0 ? "zleva" : "zprava"));
            }

            scene = plain;
            scene.blend = false;
            const GLibppTests::Image opaque = render(scene);
            scene.distortion = 0.0f;
            check(opaque.width && opaque.pixels == render(scene).pixels, how + "bez michani neplati");
        }

        // backend, ktery to neumi, povrch vynecha (GuardedBackend)
        DistortionScene veil;
        const GLibppTests::Image skipped = pictureOf<Render::GuardedBackendDIB>(sceneOf(veil));
        veil.layers = 0;
        check(skipped.width && skipped.pixels == pictureOf<Render::GuardedBackendDIB>(sceneOf(veil)).pixels, who + "DIB povrch vynecha");

        DistortionScene wired{ .wired = true };
        const GLibppTests::Image wiredWith = render(wired);
        wired.distortion = 0.0f;
        check(wiredWith.width && wiredWith.pixels == render(wired).pixels, who + "drateneho modelu se netyka");
    }

    // Vertex::opacity z vertex shaderu nasobi alfu shaderu TexturedLitColored
    // (Funkce-61). VertexParticles ji od poloviny zivota castice dava
    // 2 * (1 - stari); castice tu jen stoji.
    template <typename Hardware>
    void testVertexOpacity()
    {
        const std::string who = std::string(Hardware::kBackendName) + ", pruhlednost z vertex shaderu: ";
        const auto level = [&](float age, uint32_t vertexAlpha, FragmentShaderId shader, uint32_t samples)
        {
            const GLibppTests::Image image = pictureOf<Hardware>([&](auto& s)
            {
                Geometry::MeshData particle = MeshFactory::CreateQuad(4.0f);
                particle.customCount = 4;
                for (Vec4& p : particle.positions)
                {
                    particle.custom.insert(particle.custom.end(), { p.x, p.y, 0.0f, 0.5f });
                    particle.colors.push_back((vertexAlpha << 24) | 0xFFFFFFu);
                    p = Vec4(0.0f, 0.0f, 0.0f, 1.0f);
                }
                const auto wall = s.add(MeshFactory::CreateQuad(40.0f));
                s.drawingState.fragmentShader = FragmentShaderId::Solid;
                s.draw(wall, Mtx4::Translation(0.0f, 0.0f, -20.0f), Core::Color(0, 0, 0));

                s.backend.vertexShaderRegister(Assets::kVertexProgram<VertexParticles>);
                s.drawingState.vertexShader = &Assets::kVertexProgram<VertexParticles>;
                const VertexParticles::Params still{ .turn = age, .reach = 1000.0f };
                unsigned char params[Assets::kMaxVertexParams] = {};
                std::memcpy(params, &still, sizeof(still));
                s.drawingState.setVertexParams(s.drawingState.vertexShader, params);
                s.drawingState.fragmentShader = shader;
                s.drawingState.lightAmbient = Render::lightGray(1.0f);
                s.drawingState.blend = true;
                s.draw(s.add(std::move(particle)), Mtx4::Translation(0.0f, 0.0f, -10.0f), Core::Color(255, 255, 255));
            }, samples);
            return image.width ? int(image.at(kSceneW / 2, kSceneH / 2) & 0xFF) : -1;
        };
        for (const uint32_t samples : { 1u, 4u })
        {
            const std::string how = who + std::to_string(samples) + " vz.: ";
            const auto fits = [&](float age, uint32_t vertexAlpha, float expected)
            {
                const int got = level(age, vertexAlpha, FragmentShaderId::TexturedLitColored, samples);
                check(std::fabs(float(got) - expected) <= 3.0f,
                      how + "stari " + std::to_string(age) + ", alfa " + std::to_string(vertexAlpha) + " (" + std::to_string(got) + ", ma byt " + std::to_string(expected) + ")");
            };
            fits(0.5f, 255, 255.0f);
            fits(0.75f, 255, 127.5f);
            fits(0.875f, 255, 63.75f);
            fits(0.75f, 128, 64.0f);   // nasobi se i alfou vrcholu
            check(level(0.75f, 255, FragmentShaderId::Solid, samples) >= 254, how + "jinych shaderu se netyka");
        }
    }

    // alfa test, barvy vrcholu a pruhledne michani (Funkce-32 az Funkce-34)
    template <typename Hardware>
    void compareMaterials()
    {
        const Core::Color orange(200, 120, 40), blue(40, 90, 220), green(60, 170, 80);
        const Mtx4 tilted = Mtx4::Translation(0.0f, 0.0f, -5.0f) * Mtx4::RotationY(0.8f) * Mtx4::RotationX(-0.4f);
        // alfa texelu od 0 do 255, i tesne kolem prahu alfa testu
        const auto holes = [](uint32_t x, uint32_t y)
        {
            constexpr uint32_t alpha[] = { 0, 127, 128, 255, 60 };
            return (noise(x, y) & 0x00FFFFFFu) | (alpha[(x + 2 * y) % 5] << 24);
        };
        const auto colored = [](float size)
        {
            Geometry::MeshData quad = MeshFactory::CreateQuad(size);
            quad.colors = { 0xFFFF4020u, 0x40FFFFFFu, 0x0020FF80u, 0xC08060FFu };
            return quad;
        };

        compareWithDib<Hardware>("alfa test", 200, [&](auto& s)
        {
            const auto quad = s.add(MeshFactory::CreateQuad(4.0f));
            s.drawingState.fogColor = Core::Color(180, 190, 210);
            s.drawingState.fogDensity = 0.03f;
            s.drawingState.fragmentShader = FragmentShaderId::Textured;
            s.texture(5, 3, holes);
            s.drawingState.alphaTest = true;
            s.draw(quad, tilted, orange);
            s.drawingState.alphaTest = false;   // za dirami: hloubka v nich zustala volna
            s.drawingState.texture = Assets::TEXTURE_HANDLE_INVALID;
            s.draw(quad, Mtx4::Translation(0.5f, 0.5f, -9.0f), blue);
            s.drawingState.alphaTest = true;    // bez textury nic nezahodi
            s.draw(quad, Mtx4::Translation(-2.5f, -2.0f, -10.0f), green);
        });
        compareWithDib<Hardware>("barvy vrcholu", 60, [&](auto& s)
        {
            const auto quad = s.add(colored(4.0f)), plain = s.add(MeshFactory::CreateQuad(2.0f));
            s.drawingState.fragmentShader = FragmentShaderId::TexturedLitColored;
            s.draw(quad, Mtx4::Translation(-2.5f, 1.0f, -9.0f), orange);   // bez textury
            s.texture(9, 6, holes);
            s.draw(quad, tilted, orange);
            s.draw(plain, Mtx4::Translation(2.4f, 1.4f, -7.0f), orange);
            s.draw(quad, Mtx4::Translation(1.0f, -1.6f, -1.8f) * Mtx4::RotationX(-1.2f), orange);   // protina near rovinu
        }, 1, 4);
        compareWithDib<Hardware>("michani", 60, [&](auto& s)
        {
            const auto quad = s.add(colored(4.0f)), base = s.add(MeshFactory::CreateQuad(4.0f));
            s.drawingState.fogColor = Core::Color(180, 190, 210);
            s.drawingState.fogDensity = 0.03f;
            s.drawingState.fragmentShader = FragmentShaderId::Solid;
            s.draw(base, tilted, blue);
            s.draw(base, Mtx4::Translation(1.8f, 0.0f, -3.5f) * Mtx4::Scaling(0.3f, 0.3f, 1.0f), green);
            s.drawingState.fragmentShader = FragmentShaderId::TexturedLitColored;
            s.texture(2, 2, [](uint32_t x, uint32_t y) { return x == y ? 0xFFF0C080u : x ? 0xB0F0C080u : 0x50F0C080u; });
            s.drawingState.blend = true;
            s.drawingState.alphaTest = true;   // michani ma prednost: alfa 0x50 se smicha, nezahodi
            s.draw(quad, tilted, orange);      // presne na plose pod ni, zakryta zelenou
            s.draw(quad, Mtx4::Translation(-1.2f, -0.8f, -4.0f), orange);
            s.drawingState.blend = false;
            s.drawingState.alphaTest = false;
            s.drawingState.fragmentShader = FragmentShaderId::Solid;
            s.draw(base, Mtx4::Translation(-2.0f, -1.5f, -8.0f), green);   // michani hloubku nezapsalo
            // stav po michani: stejna hloubka neprojde a barva se uz nemicha
            s.draw(base, tilted, Core::Color(255, 0, 0));
            s.draw(base, Mtx4::Translation(2.6f, -2.0f, -6.5f), Core::Color(60, 170, 80, 90));
        }, 1, 4);
        // barevne svetlo ze smeru i odevsad (Funkce-39) ve vsech osvetlenych
        // shaderech; soucet na zelene presahuje 1 a orizne se
        compareWithDib<Hardware>("barevne svetlo", 200, [&](auto& s)
        {
            const auto quad = s.add(MeshFactory::CreateQuad(4.0f));
            s.drawingState.lightX = 0.3f;
            s.drawingState.lightY = 0.2f;
            s.drawingState.lightZ = 0.8f;
            s.drawingState.lightDiffuse = { 0.9f, 0.7f, 0.1f };
            s.drawingState.lightAmbient = { 0.05f, 0.5f, 0.4f };
            s.drawingState.fragmentShader = FragmentShaderId::Lambert;
            s.draw(quad, Mtx4::Translation(-2.6f, 1.6f, -8.0f), Core::Color(230, 220, 210));
            s.drawingState.fragmentShader = FragmentShaderId::SmoothLambert;
            s.draw(quad, Mtx4::Translation(2.6f, 1.6f, -8.0f), Core::Color(230, 220, 210));
            s.drawingState.fragmentShader = FragmentShaderId::TexturedLit;
            s.texture(7, 5, [](uint32_t x, uint32_t y) { return 0xFF000000u | noise(x, y); });
            s.draw(quad, Mtx4::Translation(0.0f, -2.2f, -7.0f), orange);
        }, 1, 4);   // filtr karty, jako "textura s filtrem a svetlem"
        // posun textury v case (Funkce-37), i na plose orezane blizkou rovinou a s mlhou
        compareWithDib<Hardware>("posun textury", 200, [&](auto& s)
        {
            const auto quad = s.add(MeshFactory::CreateQuad(4.0f));
            s.drawingState.fragmentShader = FragmentShaderId::Textured;
            s.texture(7, 5, [](uint32_t x, uint32_t y) { return 0xFF000000u | noise(x, y); });
            s.drawingState.uvOffset = { 0.3f, 0.0f };
            s.draw(quad, tilted, orange);
            s.drawingState.uvOffset = { 0.0f, 0.45f };
            s.draw(quad, Mtx4::Translation(1.0f, -1.6f, -1.8f) * Mtx4::RotationX(-1.2f), orange);
            s.drawingState.fogColor = Core::Color(180, 190, 210);
            s.drawingState.fogDensity = 0.03f;
            s.drawingState.uvOffset = { 0.6f, 0.2f };
            s.draw(quad, Mtx4::Translation(-2.5f, 2.0f, -9.0f), blue);
        });
        compareWithDib<Hardware>("michani bez hloubky", 60, [&](auto& s)
        {
            const auto quad = s.add(colored(4.0f));
            s.drawingState.depthbufferHandle = Render::TARGET_INVALID;
            s.drawingState.fragmentShader = FragmentShaderId::TexturedLitColored;
            s.drawingState.blend = true;
            s.draw(quad, Mtx4::Translation(0.0f, 0.0f, -5.0f), orange);
            s.draw(quad, Mtx4::Translation(1.0f, 0.5f, -6.0f), blue);
        }, 1, 4);
    }

    // materialy bez textury, mlha a davky
    template <typename Hardware>
    void compareShading()
    {
        const Core::Color orange(200, 120, 40), blue(40, 90, 220), green(60, 170, 80), white(235, 235, 235);
        const Mtx4 lying = Mtx4::RotationX(-1.5707963f);

        compareWithDib<Hardware>("hladke osvetleni", 60, [&](auto& s)
        {
            Geometry::MeshData ball = MeshFactory::CreateIcosphere(1.0f, 1);
            const auto flat = s.add(ball);
            Geometry::MeshModifier::SmoothNormals(ball, 180.0f);
            Geometry::MeshData partial = ball;
            const auto smooth = s.add(ball);
            for (size_t i = 0; i < partial.normals.size() / 2; ++i)
            {
                partial.normals[i] = 0.0f;   // pulka vrcholu bez normaly
            }
            const auto some = s.add(std::move(partial));
            s.drawingState.setView(Mtx4::RotationX(0.2f));
            s.drawingState.lightX = 0.6f;
            s.drawingState.lightY = 0.7f;
            s.drawingState.lightZ = 0.4f;
            s.drawingState.lightAmbient = Render::lightGray(0.15f);
            s.drawingState.lightDiffuse = Render::lightGray(1.0f - 0.15f);
            s.drawingState.fragmentShader = FragmentShaderId::SmoothLambert;
            const Mtx4 squeezed = Mtx4::RotationY(0.7f) * Mtx4::Scaling(1.8f, 0.7f, 1.0f);   // normala neni jen otocena
            s.draw(smooth, Mtx4::Translation(-1.5f, 1.2f, -6.0f) * squeezed, orange);
            s.draw(flat, Mtx4::Translation(2.0f, 1.2f, -6.0f), blue);
            s.draw(some, Mtx4::Translation(0.0f, -1.6f, -6.0f) * Mtx4::RotationX(0.9f), green);
            s.draw(smooth, Mtx4::Translation(-2.6f, -1.4f, -7.0f) * Mtx4::Scaling(-1.0f, 1.2f, 0.8f), Core::Color(90, 200, 210, 70));   // zrcadlo, pruhledna barva
            Mtx4 skewed = Mtx4::Identity();
            skewed.at(3, 0) = 0.3f;   // neafinni model: w vrcholu neni 1
            s.draw(smooth, Mtx4::Translation(2.6f, -1.0f, -8.0f) * skewed, orange);
            s.draw(smooth, Mtx4::Translation(1.7f, -1.4f, -1.6f), white);   // protina near rovinu
        });

        compareWithDib<Hardware>("mlha", 60, [&](auto& s)
        {
            const auto floor = s.add(MeshFactory::CreateQuad(80.0f));
            const auto cube = s.add(MeshFactory::CreateCube(2.0f));
            s.drawingState.setView(Mtx4::RotationX(0.15f));
            s.drawingState.fogColor = Core::Color(180, 190, 210);
            s.drawingState.fogDensity = 0.06f;
            s.draw(floor, Mtx4::Translation(0.0f, -1.5f, 0.0f) * lying, green);
            s.draw(cube, Mtx4::Translation(-2.0f, 0.0f, -9.0f), orange);
            s.draw(cube, Mtx4::Translation(-5.0f, 1.0f, -14.0f), Core::Color(200, 40, 90, 60));   // alfa povrchu zustava
            s.drawingState.fogDensity = 0.0f;
            s.draw(cube, Mtx4::Translation(2.0f, 0.5f, -9.0f), blue);   // bez mlhy
        });

        compareWithDib<Hardware>("mlha podle vysky, zakriveni a viewport", 60, [&](auto& s)
        {
            const auto terrain = s.add(MeshFactory::CreateGridHeightmap(33, 2.0f, 6.0f, 7u, 16.0f));
            const auto wall = s.add(MeshFactory::CreateQuad(30.0f));
            s.drawingState.setViewport({ 30, 20, 260, 200 });
            s.drawingState.setView(Mtx4::RotationX(0.2f) * Mtx4::Translation(0.0f, -1.0f, 0.0f));
            s.drawingState.fogColor = Core::Color(220, 200, 170);
            s.drawingState.fogDensity = 0.12f;
            s.drawingState.fogBase = -3.0f;
            s.drawingState.fogFalloff = 2.5f;
            s.drawingState.fogGroundBend = 0.004f;
            s.draw(wall, Mtx4::Translation(0.0f, 4.0f, -40.0f), blue);
            useEarth(s, 0.004f);
            s.draw(terrain, Mtx4::Translation(-32.0f, -4.0f, 8.0f) * lying, green);
        });

        compareWithDib<Hardware>("shadery s texturou bez textury", 60, [&](auto& s)
        {
            const auto quad = s.add(MeshFactory::CreateQuad(2.0f));
            const FragmentShaderId ids[] = { FragmentShaderId::Textured, FragmentShaderId::TexturedBilinear,
                                             FragmentShaderId::TexturedAniso, FragmentShaderId::TexturedLit };
            for (int i = 0; i < 4; ++i)
            {
                s.drawingState.fragmentShader = ids[i];
                s.draw(quad, Mtx4::Translation(-3.3f + 2.2f * float(i), 1.2f, -8.0f) * Mtx4::RotationY(0.9f), i % 2 ? blue : orange);
            }
        });

        compareWithDib<Hardware>("UvDebug", 20, [&](auto& s)
        {
            const auto cube = s.add(MeshFactory::CreateCube(2.0f));
            s.drawingState.setViewport({ 40, 30, 200, 150 });
            s.drawingState.fragmentShader = FragmentShaderId::UvDebug;
            s.draw(cube, Mtx4::Translation(0.0f, 0.0f, -5.0f) * Mtx4::RotationY(0.6f), orange);
        });

        compareWithDib<Hardware>("davka", 150, [&](auto& s)
        {
            const auto cube = s.add(MeshFactory::CreateCube(0.3f));
            std::vector<Render::MeshDrawItem> items;   // vic nez jedno kresleni
            for (int i = 0; i < 300; ++i)
            {
                items.push_back({ Mtx4::Translation(-3.8f + 0.4f * float(i % 20), -2.8f + 0.4f * float(i / 20), -8.0f) * Mtx4::RotationY(0.1f * float(i)),
                                  Core::Color(uint8_t(i * 7), uint8_t(255 - i % 200), uint8_t(i * 3)) });
            }
            s.backend.drawMeshBatch(s.drawingState, cube, items.data(), uint32_t(items.size()));
        });
    }

    // Zmensena textura: karta filtruje jinak nez RIP-mapy, proto se srovnavaji
    // jen prumery bloku. Bez zmensenych urovni by v dalce zbyl sum.
    template <typename Hardware>
    void compareMinified()
    {
        const auto scene = [](auto& s)
        {
            Geometry::MeshData floor = MeshFactory::CreateQuad(60.0f);
            for (float& uv : floor.uvs)
            {
                uv *= 40.0f;
            }
            const auto h = s.add(std::move(floor));
            s.texture(64, 64, [](uint32_t x, uint32_t y) { return ((x / 2 + y / 2) & 1u) ? 0xFFF0C020u : 0xFF102060u; });
            s.drawingState.fragmentShader = FragmentShaderId::TexturedAniso;
            s.draw(h, Mtx4::Translation(0.0f, -2.0f, -20.0f) * Mtx4::RotationX(-1.5707963f), Core::Color(1, 2, 3));
        };
        const GLibppTests::Image card = pictureOf<Hardware>(scene), dib = pictureOf<Render::GuardedBackendDIB>(scene);
        if (!card.width || !card.sameSize(dib))
        {
            check(false, "zmensena textura: obraz vznikl");
            return;
        }
        double worst = 0.0;
        for (uint32_t by = 0; by + 16 <= card.height; by += 16)
        {
            for (uint32_t bx = 0; bx + 16 <= card.width; bx += 16)
            {
                for (int shift = 0; shift <= 16; shift += 8)
                {
                    double difference = 0.0;
                    for (uint32_t y = by; y < by + 16; ++y)
                    {
                        for (uint32_t x = bx; x < bx + 16; ++x)
                        {
                            difference += double((card.at(int(x), int(y)) >> shift) & 0xFF) - double((dib.at(int(x), int(y)) >> shift) & 0xFF);
                        }
                    }
                    worst = std::fmax(worst, std::fabs(difference) / 256.0);
                }
            }
        }
        // v dalce maji sousedni pixely skoro stejnou barvu (prumer textury)
        int noisy = 0;
        for (int y = 130; y < 145; ++y)
        {
            for (int x = 100; x < 220; ++x)
            {
                if (!similar(card.at(x, y), card.at(x + 1, y), 12))
                {
                    ++noisy;
                }
            }
        }
        const bool ok = worst < 12.0 && noisy == 0;
        if (!ok)
        {
            GLibppTests::savePng(GLibppTests::failureDir() / (std::string(Hardware::kBackendName) + "-zmensena.png"), card);
            GLibppTests::savePng(GLibppTests::failureDir() / (std::string(Hardware::kBackendName) + "-zmensena-dib.png"), dib);
        }
        check(ok, "zmensena textura: prumer bloku je jako na DIB (nejvic o " + std::to_string(worst) + ") a v dalce neni sum (" + std::to_string(noisy) + ")");
    }

    template <typename Hardware>
    void compareMeshes()
    {
        const Core::Color orange(200, 120, 40), blue(40, 90, 220), green(60, 170, 80), white(235, 235, 235);
        const Mtx4 lying = Mtx4::RotationX(-1.5707963f);   // lic k +Z -> lic nahoru

        compareWithDib<Hardware>("osvetleni", 20, [&](auto& s)
        {
            const auto cube = s.add(MeshFactory::CreateCube(2.0f));
            const auto ball = s.add(MeshFactory::CreateIcosphere(1.0f, 2));
            s.drawingState.setView(Mtx4::RotationY(0.3f) * Mtx4::RotationX(0.4f));
            s.draw(cube, Mtx4::Translation(-2.5f, 1.5f, -7.0f) * Mtx4::RotationY(0.7f), orange);   // svetlo od kamery
            s.drawingState.lightX = 0.3f;
            s.drawingState.lightY = 0.9f;
            s.drawingState.lightZ = 0.2f;
            s.drawingState.lightAmbient = Render::lightGray(0.35f);
            s.drawingState.lightDiffuse = Render::lightGray(1.0f - 0.35f);
            s.draw(ball, Mtx4::Translation(1.0f, 0.5f, -6.0f) * Mtx4::Scaling(1.3f), blue);
            s.drawingState.fragmentShader = FragmentShaderId::Solid;
            s.draw(cube, Mtx4::Translation(1.5f, -2.0f, -8.0f) * Mtx4::RotationX(0.5f), green);
        });

        compareWithDib<Hardware>("hloubka", 20, [&](auto& s)
        {
            const auto cube = s.add(MeshFactory::CreateCube(2.0f));
            // pronikajici se telesa; blizsi se kresli driv
            s.draw(cube, Mtx4::Translation(0.0f, 0.0f, -5.0f) * Mtx4::RotationY(0.6f), orange);
            s.draw(cube, Mtx4::Translation(0.7f, 0.4f, -5.6f) * Mtx4::RotationX(0.8f), blue);
            s.draw(cube, Mtx4::Translation(-0.5f, 0.6f, -9.0f), green);
        });

        compareWithDib<Hardware>("bez hloubky", 20, [&](auto& s)
        {
            const auto cube = s.add(MeshFactory::CreateCube(2.0f));
            s.drawingState.fragmentShader = FragmentShaderId::Solid;
            s.draw(cube, Mtx4::Translation(-1.0f, 0.0f, -6.0f), orange);
            s.drawingState.depthbufferHandle = Hardware::TARGET_INVALID;
            s.draw(cube, Mtx4::Translation(0.0f, 0.0f, -8.0f), blue);   // dal, a presto pres
            // hloubka jineho rozmeru se nepouzije a obraz nezmensi
            s.drawingState.depthbufferHandle = s.backend.targetCreate(RenderTargetDescriptor::Depthbuffer32F(64, 48));
            s.draw(cube, Mtx4::Translation(1.0f, 1.0f, -9.0f), green);
            s.drawingState.depthbufferHandle = s.depth;
            s.draw(cube, Mtx4::Translation(0.0f, -1.0f, -7.0f), white);
        });

        compareWithDib<Hardware>("podlaha pres near rovinu", 20, [&](auto& s)
        {
            const auto floor = s.add(MeshFactory::CreateQuad(80.0f));
            s.draw(floor, Mtx4::Translation(0.0f, -1.0f, 0.0f) * lying, orange);
            s.draw(floor, Mtx4::Translation(3.0f, 0.0f, 0.0f) * Mtx4::RotationY(-1.3f), blue);   // stena vedle kamery
        });

        // bez vlastnich hodnot, pak s 1 az 4 na vrchol, prepsane za behu a orezane near rovinou
        compareWithDib<Hardware>("vlastni hodnoty vrcholu", 60, [&](auto& s)
        {
            useWind(s);
            for (uint32_t count = 0; count <= 4; ++count)
            {
                Geometry::MeshData grid = MeshFactory::CreateGridHeightmap(5, 0.5f, 0.3f, 3u, 4.0f);
                addCustom(grid, count, 1.0f);
                s.draw(s.add(std::move(grid)), Mtx4::Translation(-5.0f + 2.3f * float(count), 1.6f, -9.0f) * lying, count % 2 ? blue : orange);
            }
            Geometry::MeshData changed = MeshFactory::CreateGridHeightmap(5, 0.5f, 0.3f, 3u, 4.0f);
            addCustom(changed, 3, 0.0f);
            const auto h = s.add(Geometry::MeshData(changed));
            addCustom(changed, 3, 1.5f);
            s.backend.meshUpdate(h, changed);
            s.draw(h, Mtx4::Translation(-4.0f, -0.6f, -9.0f) * lying, green);
            addCustom(changed, 2, 0.2f);
            s.backend.meshUpdate(h, changed);                         // jiny pocet hodnot: zustanou puvodni
            s.draw(h, Mtx4::Translation(-1.0f, -0.6f, -9.0f) * lying, white);
            Geometry::MeshData floor = MeshFactory::CreateQuad(80.0f);
            addCustom(floor, 3, 1.0f);
            s.draw(s.add(std::move(floor)), Mtx4::Translation(0.0f, -2.0f, 0.0f) * lying, orange);
            // nerovny, pres 256 vrcholu (dalsi usek na DIB) a protaty near rovinou
            Geometry::MeshData rough = MeshFactory::CreateGridHeightmap(33, 0.4f, 0.5f, 5u, 3.0f);
            addCustom(rough, 3, 1.0f);
            s.draw(s.add(std::move(rough)), Mtx4::Translation(-6.4f, -1.5f, 2.0f) * lying, blue);
        });

        compareWithDib<Hardware>("teren se zakrivenim", 60, [&](auto& s)
        {
            const auto terrain = s.add(MeshFactory::CreateGridHeightmap(33, 2.0f, 3.0f, 7u, 16.0f));
            s.drawingState.setView(Mtx4::RotationX(0.2f));
            s.drawingState.lightX = 0.5f;
            s.drawingState.lightY = 0.6f;
            s.drawingState.lightZ = 0.3f;
            useEarth(s, 0.004f);
            s.draw(terrain, Mtx4::Translation(-32.0f, -4.0f, 8.0f) * lying, green);
        });

        compareWithDib<Hardware>("viewport", 60, [&](auto& s)
        {
            const auto cube = s.add(MeshFactory::CreateCube(2.0f));
            s.drawingState.setViewport({ 150, 20, 120, 90 });
            s.draw(cube, Mtx4::Translation(2.3f, 0.5f, -5.0f) * Mtx4::RotationY(0.4f), orange);   // presahuje viewport
            s.draw(cube, Mtx4::Translation(-6.0f, 0.0f, -5.0f), blue);                          // cela vedle: nekresli se
            s.backend.drawAxis(s.drawingState, Mtx4::Translation(-0.5f, -0.5f, -4.0f) * Mtx4::Scaling(9.0f));   // orizne se viewportem
            s.drawingState.setViewport({ 0, 0, kSceneW, kSceneH });
            s.draw(cube, Mtx4::Translation(-2.5f, -1.5f, -7.0f), green);
        });

        compareWithDib<Hardware>("draty a osy", 1300, [&](auto& s)
        {
            const auto cube = s.add(MeshFactory::CreateCube(2.0f));
            const auto ball = s.add(MeshFactory::CreateIcosphere(1.0f, 1));
            const Mtx4 model = Mtx4::Translation(0.0f, 0.0f, -6.0f) * Mtx4::RotationY(0.5f) * Mtx4::RotationX(0.3f);
            s.draw(cube, model, orange);
            s.drawingState.fragmentShader = FragmentShaderId::Solid;
            s.draw(ball, model * Mtx4::Scaling(0.8f), white, true);          // uvnitr krychle, a presto je videt
            s.backend.drawAxis(s.drawingState, model * Mtx4::Scaling(2.4f));
            s.draw(cube, Mtx4::Translation(4.0f, 0.0f, -6.0f), blue, true);  // trci ze zaberu
            s.draw(cube, Mtx4::Translation(-3.0f, 1.0f, -8.0f), green);      // po dratech se zase plni
        }, 2);

        compareWithDib<Hardware>("osa pres near rovinu", 60, [&](auto& s)
        {
            s.backend.drawAxis(s.drawingState, Mtx4::Translation(0.1f, -0.1f, -1.5f) * Mtx4::Scaling(1.4f));
        }, 2);

        compareWithDib<Hardware>("po zmene rozmeru", 20, [&](auto& s)
        {
            const auto cube = s.add(MeshFactory::CreateCube(2.0f));
            s.draw(cube, Mtx4::Translation(0.0f, 0.0f, -5.0f), orange);
            s.backend.targetResize(s.color, 200, 160);
            s.backend.targetResize(s.depth, 200, 160);
            s.drawingState.setViewport({ 0, 0, 200, 160 });
            s.backend.clear(s.drawingState);
            s.draw(cube, Mtx4::Translation(1.0f, 0.5f, -6.0f), blue);
            s.draw(Assets::MeshHandle{ 77, 0 }, Mtx4::Identity(), white);    // neznamy mesh se preskoci
        });
    }

    // Vsechny sceny pro jeden backend, na dve priblizne stejne dlouhe poloviny:
    // skupiny testu pak jdou pustit soubezne. filterLevels = o kolik urovni se smi
    // lisit obrazek zmenseny filtrem karty (compareCapture).
    template <typename Hardware>
    void runDrawingScenes(int filterLevels)
    {
        compareMeshes<Hardware>();
        compareShading<Hardware>();
        compareTextures<Hardware>();
        compareMaterials<Hardware>();
        compareMinified<Hardware>();
        compareCapture<Hardware>(filterLevels);
        testAntialiasing<Hardware>();
        testCullBack<Hardware>();
        testSoftEdge<Hardware>();
        testNearFade<Hardware>();
        testDistortion<Hardware>();
        testVertexOpacity<Hardware>();
        testTargetRead<Hardware>();
        testDepthPanel<Hardware>();
        compareTriangleCounts<Hardware>();
    }

    template <typename Hardware>
    void runLightScenes()
    {
        testNormalMap<Hardware>();
        if constexpr (Hardware::kFeatures.parallax)
        {
            testParallax<Hardware>();
        }
        if constexpr (Hardware::kFeatures.displacement)
        {
            testDisplacement<Hardware>();
        }
        testSpecular<Hardware>();
        testShadows<Hardware>();
        testOrigin<Hardware>();
        testPointLights<Hardware>();
        testShadowMapRead<Hardware>();
        testShadowPanel<Hardware>();
        testPointShadowPanel<Hardware>();
    }

}
