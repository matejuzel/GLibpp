#pragma once

#include "ClipTriangle.h"
#include "Color.h"
#include "DrawingState.h"
#include "RenderTargetDIB.h"
#include "GeometryInputDIB.h"
#include "Mtx4.h"
#include "ProjectAxes.h"
#include "ProjectVertex.h"
#include "RasterizerDIB.h"
#include "Vec4.h"
#include "VertexNormal.h"
#include "VertexProgram.h"
#include "Viewport.h"

#include <algorithm>
#include <cassert>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace GLibpp::Render
{

    // Geometricka cast backendu DIB: vrcholy meshe -> trojuhelniky na obrazovce,
    // ktere vybarvi RasterizerDIB. Vertex shader materialu, orez zornym jehlanem, plocha
    // normala a sestaveni vstupu shaderu; k tomu ladici osy.
    //
    // Nezna handly, registry ani okno - dostane hotove pohledy a targety.
    // Drzi jen pracovni pole vrcholu, ktera se mezi kreslenimi znovu pouziji
    // (rostou, nezmensuji se). Backend je pripravi pri nahrani meshu
    // (reserveVertices), takze kresleni samo nealokuje. Jen render vlakno.
    class GeometryPipelineDIB
    {
    public:

        // trojuhelniky jednoho kresleni (vyznam viz FrameStats)
        struct TriangleCounts
        {
            uint64_t submitted = 0;
            uint64_t drawn = 0;
        };

        // Pripravi pracovni pole pro mesh s tolika vrcholy; mensi pocet nic
        // nezmeni. Kdyz dojde pamet, vyjimka projde ven.
        void reserveVertices(size_t count)
        {
            if (outcodeBuffer.size() >= count)
            {
                return;
            }
            screenBuffer.resize(3 * count);
            viewPosBuffer.resize(3 * count);
            invWBuffer.resize(count);
            viewNormalBuffer.resize(3 * count);
            outcodeBuffer.resize(count);   // posledni: podle nej se pozna, ze jsou pripravena vsechna
        }

        // Nakresli mesh do color (musi mit barvu, isColorUsable). depth muze byt
        // nullptr = bez testu hloubky, v poradi prikazu; jinak musi mit rozmer
        // color. Bez noexcept: na mesh, pro ktery nikdo nezavolal reserveVertices,
        // pracovni pole zvetsi az tady a muze dojit pamet - pak
        // se nenakreslilo nic a pristi volani je v poradku.
        TriangleCounts drawMesh(const DrawingState& drawingState, RenderTargetDIB& color, RenderTargetDIB* depth,
                                const MeshView& mesh, const TextureView& texture,
                                const Mtx4& transform, const Core::Color& tint, bool wiredFlag)
        {
            assert(color.isColorUsable());
            assert(!depth || (depth->isDepthUsable() && depth->pixelCount() == color.pixelCount()
                              && depth->descriptor.width == color.descriptor.width));

            const Mtx4 mvp = drawingState.getModelViewProjection(transform);
            const ScreenArea area = screenArea(drawingState.getViewport());

            const Mtx4 mv = drawingState.getModelView(transform);
            const VertexStage vertex{ *drawingState.vertexShader, { mvp.getRawData(), mv.getRawData() }, drawingState.vertexBlock(*drawingState.vertexShader) };

            reserveVertices(mesh.vertexCount);
            transformVertices(mesh, vertex, area);
            const bool smooth = mesh.normals && Assets::usesVertexNormals(drawingState.fragmentShader);
            if (smooth)
            {
                transformNormals(mesh, mv);
            }

            // Vyber fragment shaderu: JEDEN fetch z LUT na cely draw (stinovani
            // je v Backend/Common/Shaders - viz ShaderLambert); shade() uvnitr
            // rasterizacni smycky uz je inlinovany, zadny per-pixel dispatch
            const ShaderUniforms uniforms = makeUniforms(drawingState, texture);
            const Output out{ color, depth, RasterizerDIB::fragmentFunction(drawingState.fragmentShader, fogEnabled(uniforms.fog),
                                                                         drawingState.alphaTest, drawingState.blend),
                              uniforms, vertex,
                              smooth ? viewNormalBuffer.data() : nullptr,
                              Assets::usesVertexColors(drawingState.fragmentShader) ? mesh.colors : nullptr,
                              drawingState.uvOffset,
                              drawingState.cullBack && !wiredFlag,
                              drawingState.getProjection().at(3, 2) == 0.0f };

            return drawTriangles(mesh, area, tint, wiredFlag, out);
        }

        // Osy X, Y, Z (cervena, zelena, modra) delky 1 v prostoru transform;
        // hloubku ignoruji (ladici pomucka). color musi mit barvu.
        static void drawAxis(const DrawingState& drawingState, RenderTargetDIB& color, const Mtx4& transform) noexcept
        {
            AxisLine lines[kMaxAxisLines];
            const uint32_t count = projectAxes(drawingState, transform, lines);
            for (uint32_t i = 0; i < count; ++i)
            {
                RasterizerDIB::drawLine(color, lines[i].x0, lines[i].y0, lines[i].x1, lines[i].y1, lines[i].color);
            }
        }

    private:

        // vertex shader jednoho kresleni s jeho konstantami
        struct VertexStage
        {
            const Assets::VertexProgram& shader;
            Assets::VertexUniforms uniforms;
            Assets::VertexBlock block;

            void positions(const Assets::VertexStream& in, size_t count, Assets::VertexPosition* out) const noexcept
            {
                shader.positions(in, count, uniforms, block, out);
            }
        };

        // kam a cim se kresli - stejne pro vsechny trojuhelniky jednoho kresleni
        struct Output
        {
            RenderTargetDIB& color;
            RenderTargetDIB* depth;
            RasterizerDIB::RasterizeFn rasterize;
            ShaderUniforms uniforms;
            const VertexStage& vertex;
            const float* viewNormals;   // 3 floaty na vrchol; nullptr = shader je nechce nebo mesh nema
            const uint32_t* colors;     // barvy vrcholu ARGB; nullptr = shader je nechce nebo mesh nema
            Assets::UvOffset uvOffset;  // pricte se k UV kazdeho vrcholu (pohyb textury)
            bool cullBack;              // nekreslit rub
            bool orthographic;          // rovnobezna projekce: vsechny paprsky miri po -Z
        };

        // per-draw konstanty pro shadery (obdoba GPU uniformu) - napr. pro
        // odvozeni normalizovanych souradnic obrazovky ze stredu pixelu
        static ShaderUniforms makeUniforms(const DrawingState& drawingState, const TextureView& texture) noexcept
        {
            ShaderUniforms uniforms{
                1.0f / float(drawingState.getViewport().width),
                1.0f / float(drawingState.getViewport().height),
                texture.pixels,
                texture.width,
                texture.height,
                texture.levelOffsets,
                texture.levelsU,
                texture.levelsV
            };
            // smer ke svetlu ve view space (SetLight; jinak od kamery)
            drawingState.lightDirectionView(uniforms.lightX, uniforms.lightY, uniforms.lightZ);
            uniforms.tint = drawingState.textureTint;
            uniforms.diffuse = drawingState.lightDiffuse;
            uniforms.ambient = drawingState.lightAmbient;
            uniforms.fog = drawingState.fog();
            uniforms.alphaTestLevel = drawingState.alphaTestLevel;
            return uniforms;
        }

        // Vrcholova faze: naplni pracovni pole pro vsechny vrcholy meshe
        // (musi byt pripravena, reserveVertices). Shader se vola po usecich:
        // jeden neprimy skok na usek, ne na vrchol, a vysledky zustanou v cache.
        void transformVertices(const MeshView& mesh, const VertexStage& vertex,
                               const ScreenArea& area) noexcept
        {
            // ukazatele misto vector[]: v Debugu je kazde [] volani s kontrolou
            float* screen = screenBuffer.data();
            float* view = viewPosBuffer.data();
            float* invW = invWBuffer.data();
            uint32_t* outcodes = outcodeBuffer.data();

            constexpr size_t kChunk = 256;
            Assets::VertexPosition chunk[kChunk];

            const Assets::VertexStream in{ mesh.positions, mesh.custom, mesh.customCount };
            for (size_t vi = 0; vi < mesh.vertexCount; ++vi)
            {
                if (vi % kChunk == 0)
                {
                    vertex.positions(in.from(vi), (std::min)(kChunk, mesh.vertexCount - vi), chunk);
                }
                const Assets::VertexPosition& out = chunk[vi % kChunk];
                const ScreenVertex v = projectVertex(out, area, outcodes[vi]);

                *screen++ = v.x;
                *screen++ = v.y;
                *screen++ = v.z;
                invW[vi] = v.invW;

                // view-space pozice (pro normály)
                *view++ = out.viewX;
                *view++ = out.viewY;
                *view++ = out.viewZ;
            }
        }

        // Normaly vrcholu do view space; jen kdyz je mesh ma a shader je cte.
        void transformNormals(const MeshView& mesh, const Mtx4& modelView) noexcept
        {
            const float* matrix = modelView.getRawData();
            const float* in = mesh.normals;
            float* out = viewNormalBuffer.data();
            for (size_t vi = 0; vi < mesh.vertexCount; ++vi, in += 3, out += 3)
            {
                const VertexNormal n = transformNormal(matrix, { in[0], in[1], in[2] });
                out[0] = n.x;
                out[1] = n.y;
                out[2] = n.z;
            }
        }

        // Trojuhelnikova smycka nad pracovnimi poli z transformVertices.
        TriangleCounts drawTriangles(const MeshView& mesh, const ScreenArea& area,
                                     const Core::Color& color, bool wiredFlag, const Output& out) const noexcept
        {
            const float* screen = screenBuffer.data();
            const float* view = viewPosBuffer.data();
            const float* invW = invWBuffer.data();
            const uint32_t* outcodes = outcodeBuffer.data();

            TriangleCounts counts;

            // indexy jsou platne: overene pri nahrani (GuardedBackend::meshRegister)
            for (size_t i = 0; i + 2 < mesh.indexCount; i += 3)
            {
                uint32_t ia = mesh.indices[i];
                uint32_t ibb = mesh.indices[i + 1];
                uint32_t ic = mesh.indices[i + 2];

                ++counts.submitted;

                // Cohen-Sutherland trivialni zamitnuti: vsechny tri vrcholy za
                // TOUTEZ rovinou znamena cely trojuhelnik venku (frustum je
                // konvexni). U terenu takhle odpadne drtiva vetsina prace.
                const uint32_t ocA = outcodes[ia];
                const uint32_t ocB = outcodes[ibb];
                const uint32_t ocC = outcodes[ic];

                if ((ocA & ocB & ocC) != 0)
                {
                    continue;
                }

                // drateny obrys se kresli jen cely uvnitr (viz orezavaci cesta)
                if (!wiredFlag || (ocA | ocB | ocC) == 0)
                {
                    ++counts.drawn;
                }

                // plocha normala ve view space
                const VertexNormal normal = flatNormal(view + 3 * size_t(ia), view + 3 * size_t(ibb), view + 3 * size_t(ic));

                // kamera je v pocatku: rub ma plocha, jejiz normala miri od ni
                if (out.cullBack)
                {
                    const float* point = view + 3 * size_t(ia);
                    const float alongRay = out.orthographic
                        ? -normal.z
                        : normal.x * point[0] + normal.y * point[1] + normal.z * point[2];
                    if (alongRay >= 0.0f)
                    {
                        continue;
                    }
                }

                // --- rychla cesta: cely trojuhelnik uvnitr frustumu ---
                // Bez jedine zmeny oproti stavu pred clippingem - screen
                // souradnice se ctou primo z vrcholove faze.
                if ((ocA | ocB | ocC) == 0)
                {
                    float ax = screen[3 * ia];
                    float ay = screen[3 * ia + 1];
                    float az = screen[3 * ia + 2];

                    float bx = screen[3 * ibb];
                    float by = screen[3 * ibb + 1];
                    float bz = screen[3 * ibb + 2];

                    float cx = screen[3 * ic];
                    float cy = screen[3 * ic + 1];
                    float cz = screen[3 * ic + 2];

                    float corners[9];
                    const float* normals = nullptr;
                    if (out.viewNormals)
                    {
                        const uint32_t corner[3] = { ia, ibb, ic };
                        for (int k = 0; k < 9; ++k)
                        {
                            corners[k] = out.viewNormals[3 * corner[k / 3] + k % 3];
                        }
                        normals = corners;
                    }
                    float cornerColors[12];
                    if (out.colors)
                    {
                        unpackVertexColor(out.colors[ia], cornerColors);
                        unpackVertexColor(out.colors[ibb], cornerColors + 4);
                        unpackVertexColor(out.colors[ic], cornerColors + 8);
                    }

                    // vstup shaderu: geometrie + atributy (UV + 1/w pro perspektivni
                    // korekci, plocha normala, zakladni barva)
                    const TriangleInput tri{
                        ax, ay, az,
                        bx, by, bz,
                        cx, cy, cz,
                        mesh.uvs[2 * ia] + out.uvOffset.u,  mesh.uvs[2 * ia + 1] + out.uvOffset.v,  invW[ia],
                        mesh.uvs[2 * ibb] + out.uvOffset.u, mesh.uvs[2 * ibb + 1] + out.uvOffset.v, invW[ibb],
                        mesh.uvs[2 * ic] + out.uvOffset.u,  mesh.uvs[2 * ic + 1] + out.uvOffset.v,  invW[ic],
                        normal.x, normal.y, normal.z,
                        color,
                        wiredFlag,
                        normals,
                        out.colors ? cornerColors : nullptr
                    };

                    out.rasterize(out.color, out.depth, tri, out.uniforms);
                    continue;
                }

                // --- orezavaci cesta ---
                // Drateny model si nechava stare chovani (trojuhelnik trcici
                // z frustumu se zahodi): vejir sub-trojuhelniku by nakreslil
                // i vnitrni hrany rezu, coz obrys nechce. Clipping je zatim
                // jen pro vyplnenou/texturovanou geometrii.
                if (wiredFlag)
                {
                    continue;
                }

                drawClipped(mesh, area, color, ia, ibb, ic, normal, out);
            }

            return counts;
        }

        // Trojuhelnik protinajici zorny jehlan: orizne ho a nakresli vejir.
        void drawClipped(const MeshView& mesh, const ScreenArea& area,
                         const Core::Color& color, uint32_t ia, uint32_t ib, uint32_t ic,
                         const VertexNormal& normal, const Output& out) const noexcept
        {
            ClipVertex clipIn[3];
            {
                const uint32_t idx[3] = { ia, ib, ic };
                for (uint32_t k = 0; k < 3; ++k)
                {
                    // Clip-space pozice se PREPOCITA (vertex shaderem) - 3 vrcholy na
                    // vzacny trojuhelnik, zatimco vlastni buffer pro cely mesh
                    // by stal megabajty - rychla cesta tak neplati ani bajt.
                    const Assets::VertexStream in{ mesh.positions, mesh.custom, mesh.customCount };
                    Assets::VertexPosition cp;
                    out.vertex.positions(in.from(idx[k]), 1, &cp);
                    const float* n = out.viewNormals ? out.viewNormals + 3 * size_t(idx[k]) : nullptr;
                    float c[4] = { 0.0f, 0.0f, 0.0f, 0.0f };
                    if (out.colors)
                    {
                        unpackVertexColor(out.colors[idx[k]], c);
                    }
                    clipIn[k] = ClipVertex{ cp.clipX, cp.clipY, cp.clipZ, cp.clipW,
                                            mesh.uvs[2 * idx[k]] + out.uvOffset.u, mesh.uvs[2 * idx[k] + 1] + out.uvOffset.v,
                                            idx[k],
                                            n ? n[0] : 0.0f, n ? n[1] : 0.0f, n ? n[2] : 0.0f,
                                            c[0], c[1], c[2], c[3] };
                }
            }

            ClipVertex poly[kClipMaxVerts];
            const uint32_t polyCount = clipTriangle(clipIn, poly);
            if (polyCount < 3)
            {
                return;
            }

            // Projekce vrcholu polygonu. Puvodni vrcholy se ctou z vrcholove
            // faze (viz komentar u clipProjectable - bitova shoda se sousedem
            // brani prasklinam), generovane se projektuji az ted.
            float sx[kClipMaxVerts], sy[kClipMaxVerts], sz[kClipMaxVerts], siw[kClipMaxVerts];
            for (uint32_t k = 0; k < polyCount; ++k)
            {
                if (poly[k].key != kClipKeyGenerated)
                {
                    const uint32_t vi = poly[k].key;
                    sx[k] = screenBuffer[3 * vi];
                    sy[k] = screenBuffer[3 * vi + 1];
                    sz[k] = screenBuffer[3 * vi + 2];
                    siw[k] = invWBuffer[vi];
                }
                else
                {
                    // orezavani zarucuje w > kClipMinW
                    const ScreenVertex v = projectToScreen(poly[k].x, poly[k].y, poly[k].z, poly[k].w, area);
                    sx[k] = v.x;
                    sy[k] = v.y;
                    sz[k] = v.z;
                    siw[k] = v.invW;
                }
            }

            // vejir kolem vrcholu 0; vinuti resit nemusime, rasterizer si
            // obraceny smysl srovna sam pres znamenko area2
            for (uint32_t k = 0; k + 2 < polyCount; ++k)
            {
                const uint32_t i1 = k + 1;
                const uint32_t i2 = k + 2;
                const float corners[9] = { poly[0].nx,  poly[0].ny,  poly[0].nz,
                                           poly[i1].nx, poly[i1].ny, poly[i1].nz,
                                           poly[i2].nx, poly[i2].ny, poly[i2].nz };
                const float cornerColors[12] = { poly[0].r,  poly[0].g,  poly[0].b,  poly[0].a,
                                                 poly[i1].r, poly[i1].g, poly[i1].b, poly[i1].a,
                                                 poly[i2].r, poly[i2].g, poly[i2].b, poly[i2].a };

                const TriangleInput tri{
                    sx[0],  sy[0],  sz[0],
                    sx[i1], sy[i1], sz[i1],
                    sx[i2], sy[i2], sz[i2],
                    poly[0].u,  poly[0].v,  siw[0],
                    poly[i1].u, poly[i1].v, siw[i1],
                    poly[i2].u, poly[i2].v, siw[i2],
                    normal.x, normal.y, normal.z,
                    color,
                    false,
                    out.viewNormals ? corners : nullptr,
                    out.colors ? cornerColors : nullptr
                };

                out.rasterize(out.color, out.depth, tri, out.uniforms);
            }
        }

        std::vector<float> screenBuffer;      // x, y na obrazovce, NDC z
        std::vector<float> viewPosBuffer;     // view-space pozice (pro vypocet normal)
        std::vector<float> viewNormalBuffer;  // view-space normaly vrcholu (jen hladke osvetleni)
        std::vector<float> invWBuffer;        // 1/w na vrchol (perspektivni korekce atributu)
        std::vector<uint32_t> outcodeBuffer;  // poloha vrcholu vuci frustumu (viz clipOutcode)
    };

}
