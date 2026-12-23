#pragma once

#include "ClipTriangle.h"
#include "Color.h"
#include "DeviceContext.h"
#include "DeviceTargetDIB.h"
#include "GeometryInputDIB.h"
#include "Mtx4.h"
#include "RasterizerDIB.h"
#include "Vec4.h"
#include "VertexEarthCurvature.h"
#include "VertexShaderId.h"
#include "VertexTransform.h"
#include "Viewport.h"

#include <cassert>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <iterator>
#include <vector>

namespace GLibpp::Render {

    // Geometricka cast backendu DIB: vrcholy meshe -> trojuhelniky na obrazovce,
    // ktere vybarvi RasterizerDIB. Vertex shader materialu, orez zornym jehlanem, plocha
    // normala a sestaveni vstupu shaderu; k tomu ladici osy.
    //
    // Nezna handly, registry ani okno - dostane hotove pohledy a targety.
    // Drzi jen pracovni pole vrcholu, ktera se mezi kreslenimi znovu pouziji
    // (rostou, nezmensuji se). Zarizeni je pripravi pri nahrani meshu
    // (reserveVertices), takze kresleni samo nealokuje. Jen render vlakno.
    class GeometryPipelineDIB
    {
    public:

        // trojuhelniky jednoho kresleni (vyznam viz FrameStats)
        struct TriangleCounts {
            uint64_t submitted = 0;
            uint64_t drawn = 0;
        };

        // Pripravi pracovni pole pro mesh s tolika vrcholy; mensi pocet nic
        // nezmeni. Kdyz dojde pamet, vyjimka projde ven.
        void reserveVertices(size_t count)
        {
            if (outcodeBuffer.size() >= count) return;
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
        TriangleCounts drawMesh(const DeviceContext& ctx, DeviceTargetDIB& color, DeviceTargetDIB* depth,
                                const MeshView& mesh, const TextureView& texture,
                                const Mtx4& transform, const Core::Color& tint, bool wiredFlag)
        {
            assert(color.isColorUsable());
            assert(!depth || (depth->isDepthUsable() && depth->pixelCount() == color.pixelCount()
                              && depth->descriptor.width == color.descriptor.width));

            const Mtx4 mvp = ctx.getModelViewProjection(transform);
            const ViewportTransform viewport{ ctx.getViewport() };

            const Mtx4 mv = ctx.getModelView(transform);
            const Geometry::EarthCurvature earth = ctx.earthCurvature();
            const VertexUniforms vertexUniforms{ mvp.getRawData(), mv.getRawData(), &earth };

            // vertex shader: taky jeden fetch na kresleni, ve smycce je inlinovany
            const VertexStage& stage = vertexStage(ctx.vertexShader);
            reserveVertices(mesh.vertexCount);
            (this->*stage.transform)(mesh, vertexUniforms, viewport);
            const bool smooth = mesh.normals && Assets::usesVertexNormals(ctx.fragmentShader);
            if (smooth) (this->*stage.normals)(mesh, vertexUniforms);

            // Vyber fragment shaderu: JEDEN fetch z LUT na cely draw (stinovani
            // je v Backend/Common/Shaders - viz ShaderLambert); shade() uvnitr
            // rasterizacni smycky uz je inlinovany, zadny per-pixel dispatch
            const ShaderUniforms uniforms = makeUniforms(ctx, texture);
            const Output out{ color, depth, RasterizerDIB::fragmentFunction(ctx.fragmentShader, fogEnabled(uniforms.fog)),
                              uniforms, stage.position, vertexUniforms,
                              smooth ? viewNormalBuffer.data() : nullptr };

            return drawTriangles(mesh, viewport, tint, wiredFlag, out);
        }

        // Osy X, Y, Z (cervena, zelena, modra) delky 1 v prostoru transform;
        // hloubku ignoruji (ladici pomucka). color musi mit barvu.
        static void drawAxis(const DeviceContext& ctx, DeviceTargetDIB& color, const Mtx4& transform) noexcept
        {
            const Mtx4 mvp = ctx.getModelViewProjection(transform);
            const ViewportTransform viewport{ ctx.getViewport() };

            // 3 osy: každá má dva body
            Vec4 axisVerts[6] = {
                // X axis
                {0,0,0,1}, {1,0,0,1},
                // Y axis
                {0,0,0,1}, {0,1,0,1},
                // Z axis
                {0,0,0,1}, {0,0,1,1}
            };

            // 1) MVP transform
            for (int i = 0; i < 6; i++)
            {
                axisVerts[i] = mvp * axisVerts[i];
            }

            // 2) Clipping proti vsem 6 rovinam frustumu v clip space (GL konvence
            //    -w <= x,y,z <= w; stejny test jako outcode vrcholu).
            //    Dela dve veci najednou:
            //    - near rovina {0,0,1,1} zaruci w >= nearZ > 0 pro vse, co prezije
            //      -> divideW nikdy nedeli nulou (drivejsi cesta k NaN -> (int)NaN = UB)
            //    - x/y roviny omezi NDC na [-1,1] -> Bresenham dostane souradnice
            //      uvnitr viewportu (drive dostaval garbage a stalloval na obrich usecich)
            const Vec4 frustumPlanes[6] = {
                { 1.0f,  0.0f,  0.0f, 1.0f },  // x >= -w (leva)
                {-1.0f,  0.0f,  0.0f, 1.0f },  // x <=  w (prava)
                { 0.0f,  1.0f,  0.0f, 1.0f },  // y >= -w (spodni)
                { 0.0f, -1.0f,  0.0f, 1.0f },  // y <=  w (horni)
                { 0.0f,  0.0f,  1.0f, 1.0f },  // z >= -w (near)
                { 0.0f,  0.0f, -1.0f, 1.0f },  // z <=  w (far)
            };

            const uint32_t axisColors[3] = { 0xFFFF0000, 0xFF00FF00, 0xFF0000FF }; // X, Y, Z

            for (int seg = 0; seg < 3; ++seg)
            {
                Vec4 A = axisVerts[2 * seg];
                Vec4 B = axisVerts[2 * seg + 1];

                bool visible = true;
                for (const Vec4& plane : frustumPlanes)
                {
                    if (!clipSegmentWithPlane(A, B, plane)) { visible = false; break; }
                }
                if (!visible) continue;

                // 3) Divide W + viewport - po oriznuti je w >= nearZ a NDC v [-1,1]
                A.divideW();
                B.divideW();
                viewport.apply(A);
                viewport.apply(B);

                RasterizerDIB::drawLine(
                    color,
                    (int)A.x, (int)A.y,
                    (int)B.x, (int)B.y,
                    axisColors[seg]
                );
            }
        }

    private:

        // NDC [-1, 1] -> pixely viewportu (y dolu)
        struct ViewportTransform {
            Viewport area;

            void apply(Vec4& v) const noexcept
            {
                v.x = (v.x * 0.5f + 0.5f) * area.width + area.x;
                v.y = (-v.y * 0.5f + 0.5f) * area.height + area.y;
            }
        };

        // Vertex shader rozlozeny na smycky, ktere ho obsahuji (tabulka vertexStage).
        using PositionFn = VertexPosition (*)(const VertexInput&, const VertexUniforms&) noexcept;
        struct VertexStage {
            void (GeometryPipelineDIB::*transform)(const MeshView&, const VertexUniforms&, const ViewportTransform&) noexcept;
            void (GeometryPipelineDIB::*normals)(const MeshView&, const VertexUniforms&) noexcept;
            PositionFn position;   // jeden vrchol znovu (orezavani)
        };

        template <VertexShader Shader>
        static constexpr VertexStage stageOf() noexcept
        {
            return { &GeometryPipelineDIB::transformVertices<Shader>, &GeometryPipelineDIB::transformNormals<Shader>, &Shader::position };
        }

        // Index = VertexShaderId, poradi radku = poradi vyctu. Id overila
        // registrace materialu.
        static const VertexStage& vertexStage(Assets::VertexShaderId id) noexcept
        {
            static constexpr VertexStage kStages[] = {
                stageOf<VertexTransform>(),
                stageOf<VertexEarthCurvature>(),
            };
            static_assert(std::size(kStages) == static_cast<size_t>(Assets::VertexShaderId::Count),
                "tabulka musi pokryvat vsechny vertex shadery");
            return kStages[static_cast<size_t>(id)];
        }

        // kam a cim se kresli - stejne pro vsechny trojuhelniky jednoho kresleni
        struct Output {
            DeviceTargetDIB& color;
            DeviceTargetDIB* depth;
            RasterizerDIB::RasterizeFn rasterize;
            ShaderUniforms uniforms;
            PositionFn position;
            VertexUniforms vertexUniforms;
            const float* viewNormals;   // 3 floaty na vrchol; nullptr = shader je nechce nebo mesh nema
        };

        // per-draw konstanty pro shadery (obdoba GPU uniformu) - napr. pro
        // odvozeni normalizovanych souradnic obrazovky ze stredu pixelu
        static ShaderUniforms makeUniforms(const DeviceContext& ctx, const TextureView& texture) noexcept
        {
            ShaderUniforms uniforms{
                1.0f / float(ctx.getViewport().width),
                1.0f / float(ctx.getViewport().height),
                texture.pixels,
                texture.width,
                texture.height,
                texture.levelOffsets,
                texture.levelsU,
                texture.levelsV
            };
            // smer ke svetlu ve view space (SetLight; jinak od kamery)
            ctx.lightDirectionView(uniforms.lightX, uniforms.lightY, uniforms.lightZ);
            uniforms.tint = ctx.textureTint;
            uniforms.ambient = ctx.lightAmbient;
            uniforms.fog = ctx.fog();
            return uniforms;
        }

        // Vrcholova faze: naplni pracovni pole pro vsechny vrcholy meshe
        // (musi byt pripravena, reserveVertices).
        template <VertexShader Shader>
        void transformVertices(const MeshView& mesh, const VertexUniforms& uniforms,
                               const ViewportTransform& viewport) noexcept
        {
            // ukazatele misto vector[]: v Debugu je kazde [] volani s kontrolou
            float* screen = screenBuffer.data();
            float* view = viewPosBuffer.data();
            float* invW = invWBuffer.data();
            uint32_t* outcodes = outcodeBuffer.data();

            for (size_t vi = 0; vi < mesh.vertexCount; ++vi)
            {
                const Vec4& vertex = mesh.positions[vi];
                const VertexPosition out = Shader::position({ vertex.x, vertex.y, vertex.z, vertex.w }, uniforms);
                Vec4 v(out.clipX, out.clipY, out.clipZ, out.clipW);

                // Poloha vrcholu vuci frustumu jako outcode (vlastni pole: drive se
                // neplatnost signalizovala pres v.z = 0, coz kolidovalo s legitimni
                // NDC hloubkou 0 - a depth buffer takovy sentinel neunese vubec).
                // Trojuhelnikova smycka z nej urci rychlou cestu (oc == 0 u vsech
                // tri), trivialni zamitnuti (AND != 0) a jinak orezani.
                const uint32_t oc = clipOutcode(v.x, v.y, v.z, v.w);

                // PROJEKTUJEME VZDY, kdyz to jde - ne jen pro vrcholy uvnitr
                // frustumu. Orezavaci cesta si tyto souradnice cte pro PUVODNI
                // vrcholy polygonu, takze jsou bitove shodne s tim, co pro tyz
                // vrchol spocital sousedni NEorezany trojuhelnik. Kdyby si je
                // prepocitala sama, lisily by se v poslednim bitu a po snapnuti
                // na mrizku 1/256 px by mezi trojuhelniky obcas zustala prasklina.
                const bool projectable = clipProjectable(v.z, v.w);

                // 1/w pro perspektivni korekci atributu - projektovatelny vrchol
                // ma w > 0 (garantuje near rovina), takze invW je vzdy kladne
                invW[vi] = projectable ? 1.0f / v.w : 0.0f;

                if (projectable) {
                    v.divideW();
                    viewport.apply(v);
                }

                outcodes[vi] = oc;

                *screen++ = v.x;
                *screen++ = v.y;
                *screen++ = v.z; // NDC z v [-1, 1] pro platne vrcholy

                // view-space pozice (pro normály)
                *view++ = out.viewX;
                *view++ = out.viewY;
                *view++ = out.viewZ;
            }
        }

        // Normaly vrcholu do view space; jen kdyz je mesh ma a shader je cte.
        template <VertexShader Shader>
        void transformNormals(const MeshView& mesh, const VertexUniforms& uniforms) noexcept
        {
            const float* in = mesh.normals;
            float* out = viewNormalBuffer.data();
            for (size_t vi = 0; vi < mesh.vertexCount; ++vi, in += 3, out += 3)
            {
                const VertexNormal n = Shader::normal({ in[0], in[1], in[2] }, uniforms);
                out[0] = n.x; out[1] = n.y; out[2] = n.z;
            }
        }

        // Trojuhelnikova smycka nad pracovnimi poli z transformVertices.
        TriangleCounts drawTriangles(const MeshView& mesh, const ViewportTransform& viewport,
                                     const Core::Color& color, bool wiredFlag, const Output& out) const noexcept
        {
            const float* screen = screenBuffer.data();
            const float* view = viewPosBuffer.data();
            const float* invW = invWBuffer.data();
            const uint32_t* outcodes = outcodeBuffer.data();

            TriangleCounts counts;

            // indexy jsou platne: overene pri nahrani (DeviceBase::meshRegister)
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
                    continue;

                // drateny obrys se kresli jen cely uvnitr (viz orezavaci cesta)
                if (!wiredFlag || (ocA | ocB | ocC) == 0)
                    ++counts.drawn;

                // --- view-space pozice pro normálu ---
                float axv = view[3 * ia];
                float ayv = view[3 * ia + 1];
                float azv = view[3 * ia + 2];

                float bxv = view[3 * ibb];
                float byv = view[3 * ibb + 1];
                float bzv = view[3 * ibb + 2];

                float cxv = view[3 * ic];
                float cyv = view[3 * ic + 1];
                float czv = view[3 * ic + 2];

                // --- normála ve view space ---
                float ABx = bxv - axv;
                float ABy = byv - ayv;
                float ABz = bzv - azv;

                float ACx = cxv - axv;
                float ACy = cyv - ayv;
                float ACz = czv - azv;

                float Nx = ABy * ACz - ABz * ACy;
                float Ny = ABz * ACx - ABx * ACz;
                float Nz = ABx * ACy - ABy * ACx;

                float lenN = std::sqrt(Nx * Nx + Ny * Ny + Nz * Nz);
                if (lenN > 0.00001f) {
                    Nx /= lenN; Ny /= lenN; Nz /= lenN;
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
                    if (out.viewNormals) {
                        const uint32_t corner[3] = { ia, ibb, ic };
                        for (int k = 0; k < 9; ++k) corners[k] = out.viewNormals[3 * corner[k / 3] + k % 3];
                        normals = corners;
                    }

                    // vstup shaderu: geometrie + atributy (UV + 1/w pro perspektivni
                    // korekci, plocha normala, zakladni barva)
                    const TriangleInput tri{
                        ax, ay, az,
                        bx, by, bz,
                        cx, cy, cz,
                        mesh.uvs[2 * ia],  mesh.uvs[2 * ia + 1],  invW[ia],
                        mesh.uvs[2 * ibb], mesh.uvs[2 * ibb + 1], invW[ibb],
                        mesh.uvs[2 * ic],  mesh.uvs[2 * ic + 1],  invW[ic],
                        Nx, Ny, Nz,
                        color,
                        wiredFlag,
                        normals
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
                    continue;

                const float normal[3] = { Nx, Ny, Nz };
                drawClipped(mesh, viewport, color, ia, ibb, ic, normal, out);
            }

            return counts;
        }

        // Trojuhelnik protinajici zorny jehlan: orizne ho a nakresli vejir.
        void drawClipped(const MeshView& mesh, const ViewportTransform& viewport,
                         const Core::Color& color, uint32_t ia, uint32_t ib, uint32_t ic,
                         const float (&normal)[3], const Output& out) const noexcept
        {
            ClipVertex clipIn[3];
            {
                const uint32_t idx[3] = { ia, ib, ic };
                for (uint32_t k = 0; k < 3; ++k)
                {
                    // Clip-space pozice se PREPOCITA (vertex shaderem) - 3 vrcholy na
                    // vzacny trojuhelnik, zatimco vlastni buffer pro cely mesh
                    // by stal megabajty - rychla cesta tak neplati ani bajt.
                    const Vec4& p = mesh.positions[idx[k]];
                    const VertexPosition cp = out.position({ p.x, p.y, p.z, p.w }, out.vertexUniforms);
                    const float* n = out.viewNormals ? out.viewNormals + 3 * size_t(idx[k]) : nullptr;
                    clipIn[k] = ClipVertex{ cp.clipX, cp.clipY, cp.clipZ, cp.clipW,
                                            mesh.uvs[2 * idx[k]], mesh.uvs[2 * idx[k] + 1],
                                            idx[k],
                                            n ? n[0] : 0.0f, n ? n[1] : 0.0f, n ? n[2] : 0.0f };
                }
            }

            ClipVertex poly[kClipMaxVerts];
            const uint32_t polyCount = clipTriangle(clipIn, poly);
            if (polyCount < 3)
                return;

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
                    Vec4 p(poly[k].x, poly[k].y, poly[k].z, poly[k].w);
                    siw[k] = 1.0f / p.w;   // clipper garantuje w > kClipMinW
                    p.divideW();
                    viewport.apply(p);
                    sx[k] = p.x; sy[k] = p.y; sz[k] = p.z;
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

                const TriangleInput tri{
                    sx[0],  sy[0],  sz[0],
                    sx[i1], sy[i1], sz[i1],
                    sx[i2], sy[i2], sz[i2],
                    poly[0].u,  poly[0].v,  siw[0],
                    poly[i1].u, poly[i1].v, siw[i1],
                    poly[i2].u, poly[i2].v, siw[i2],
                    normal[0], normal[1], normal[2],
                    color,
                    false,
                    out.viewNormals ? corners : nullptr
                };

                out.rasterize(out.color, out.depth, tri, out.uniforms);
            }
        }

        // orizne homogenni usecku AB rovinou v clip space (uvnitr = dot(plane, P) >= 0);
        // vraci false, kdyz je usecka cela venku - volajici ji pak nesmi kreslit.
        // Deleni je bezpecne: do vypoctu t se jde jen kdyz maji ra/rb opacna znamenka,
        // takze jmenovatel neni nikdy nula (zadna NaN cesta jako u drivejsi verze,
        // ktera pri "cela venku" vracela degenerovany bod {0,0,0,0}).
        static bool clipSegmentWithPlane(Vec4& A, Vec4& B, const Vec4& plane) noexcept
        {
            float ra = plane.x * A.x + plane.y * A.y + plane.z * A.z + plane.w * A.w;
            float rb = plane.x * B.x + plane.y * B.y + plane.z * B.z + plane.w * B.w;

            if (ra < 0.0f && rb < 0.0f) return false; // cela venku
            if (ra >= 0.0f && rb >= 0.0f) return true; // cela uvnitr

            float t = ra / (ra - rb); // parametr pruseciku s rovinou
            Vec4 P = A + (B - A) * t;
            if (ra < 0.0f) A = P; else B = P;
            return true;
        }

        std::vector<float> screenBuffer;      // x, y na obrazovce, NDC z
        std::vector<float> viewPosBuffer;     // view-space pozice (pro vypocet normal)
        std::vector<float> viewNormalBuffer;  // view-space normaly vrcholu (jen hladke osvetleni)
        std::vector<float> invWBuffer;        // 1/w na vrchol (perspektivni korekce atributu)
        std::vector<uint32_t> outcodeBuffer;  // poloha vrcholu vuci frustumu (viz clipOutcode)
    };

}
