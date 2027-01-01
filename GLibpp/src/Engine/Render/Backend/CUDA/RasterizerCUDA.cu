// CUDA kernely backendu + launchery. Jedina nvcc TU rasterizace - nikdy sem
// neincludovat windows.h ani DIB-specificke hlavicky (immintrin.h).
// Shadery a jejich pomocna matematika jsou SDILENE s DIB backendem pres
// GLIB_HD anotace (FragmentShader.h a spol.) - jeden zdroj pravdy, ktery
// nadale pinuji stavajici host testy.
//
// Rasterizace je GPU-idiomaticka, NE bit-parita s DIB: snap vrcholu na mrizku
// 1/256 px (jako HW GPU - bez celociselneho snapu neplati E_AB == -E_BA a
// mezi trojuhelniky vznikaji diry), ale jine zaokrouhleni (__float2int_rn) a
// prime vyhodnoceni hran per pixel misto inkrementalniho krokovani.
//
// Hloubka: dvoufazove. Prepass dela atomicMinFloat nad plain float bufferem,
// shade pass zapisuje barvu jen kdyz jeho z BITOVE rovna ulozene hloubce
// (vlastnictvi pixelu = vitezstvi v prepassu). Obe faze proto MUSI spocitat
// z identicky - sdili funkci evalPlane s explicitnim __fmaf_rn a TU se
// neprelozi s --use_fast_math (viz vcxproj).

#include "RasterizerCUDA.h"

#include "FragmentShaderId.h"
#include "FragmentShader.h"
#include "AlphaTested.h"
#include "Blended.h"
#include "Fogged.h"
#include "ClipTriangle.h"
#include "ProjectVertex.h"
#include "VertexNormal.h"
#include "ShaderSolid.h"
#include "ShaderLambert.h"
#include "ShaderUvDebug.h"
#include "ShaderTextured.h"
#include "ShaderTexturedBilinear.h"
#include "ShaderTexturedAniso.h"
#include "ShaderTexturedLit.h"
#include "ShaderTexturedLitColored.h"
#include "ShaderSmoothLambert.h"
#include "VertexKernelCUDA.h"

#include <cuda_runtime.h>
#include <device_launch_parameters.h>
#include <iterator>
#include <vector>
#include <type_traits>

namespace GLibpp::Render
{

    namespace
    {

        // ---- spolecne pomocne funkce ----

        // grid-stride vypln 32bitovym vzorem (protejsek clearFill z DIB backendu)
        __global__ void kFill32(uint32_t* dst, size_t count, uint32_t pattern)
        {
            const size_t stride = size_t(gridDim.x) * blockDim.x;
            for (size_t i = size_t(blockIdx.x) * blockDim.x + threadIdx.x; i < count; i += stride)
            {
                dst[i] = pattern;
            }
        }

        // atomicke minimum nad floatem se zachovanim IEEE ulozeni: pro kladne
        // hodnoty je poradi int == poradi float, pro zaporne je v uint obracene
        // -> atomicMax; funguje i pri smisenych znamenkach (kazde zaporne z
        // vyhraje nad kazdym kladnym, protoze sign bit dela int zaporny)
        __device__ __forceinline__ void atomicMinFloat(float* addr, float v)
        {
            if (v >= 0.0f)
            {
                atomicMin(reinterpret_cast<int*>(addr), __float_as_int(v));
            }
            else
            {
                atomicMax(reinterpret_cast<unsigned int*>(addr), __float_as_uint(v));
            }
        }

        // vyhodnoceni roviny atributu v bode (dx, dy od vrcholu 0). JEDINA
        // formulace pro prepass i shade - explicitni __fmaf_rn zarucuje
        // identicky vysledek nezavisle na kontextu inliningu (deterministicka
        // bitova rovnost z mezi obema pruchody na ni stoji)
        __device__ __forceinline__ float evalPlane(float a0, float dadx, float dady, float dx, float dy)
        {
            return __fmaf_rn(dady, dy, __fmaf_rn(dadx, dx, a0));
        }

        // 1) vertex transform je v VertexKernelCUDA.h

        // ---- 2) spolecny setup trojuhelniku (prepass i shade) ----

        // subpixelova mrizka 1/256 px - stejna presnost jako HW GPU i DIB
        constexpr int kSubBits = 8;
        constexpr int kSubScale = 1 << kSubBits;

        struct RasterParams
        {
            const float* scrPos;
            const float* viewPos;
            const float* invW;
            const float* clipPos;     // clip space (vstup clipperu)
            const float* viewNormal;  // normaly vrcholu; plati jen pro radky s normals
            const uint8_t* outcode;   // poloha vuci frustumu (viz clipOutcode)

            // tabulka vykresleni davky; vlakno "na trojuhelnik" = trojuhelnik
            // davky (prefix triBase), polozky seznamu velkych nesou cislo radku
            const DrawEntryCUDA* __restrict__ entries;
            uint32_t entryCount;
            uint32_t totalTris;

            // viewport - potrebuje ho projekce vrcholu VZNIKLYCH orezanim
            // (puvodni uz projektovala vrcholova faze)
            int32_t vpX, vpY;
            uint32_t vpW, vpH;

            uint32_t* colorPixels;
            uint32_t colorW, colorH;
            float* depth;             // nullptr => painter (bez Z)

            // 1 / rozmer viewportu (uniform shaderu; textura, svetlo a barva
            // jsou udaje radku, viz uniformsOf)
            float invVpW, invVpH;
            Fog fog;                  // cte jen Fogged

            // Seznamy trojuhelniku pro blokovy kernel (velke a orezavane), viz
            // largeAppend: hlavni (kapacita largeCap polozek) a zalozni (misto
            // pro kazdy trojuhelnik davky). Pocty jsou v device pameti
            // (largeCount[0] hlavni, [1] zalozni), hostitel je nemusi cist zpet.
            uint32_t* largeCount;
            uint32_t* largeItems;
            uint32_t* fallbackItems;
            uint32_t largeCap;
        };

        // per-triangle data spocitana jednou (thread 0 bloku -> __shared__)
        struct TriSetup
        {
            // hranove funkce E_i(p) = A_i*px + B_i*py + C_i nad mrizkou 1/256 px
            // (px, py = stred pixelu v jednotkach mrizky); >= 0 pro vsechny tri
            // znamena uvnitr, top-left bias uz je zapecen v C
            long long A[3], B[3], C[3];

            // obalka v pixelech (clampnuta na target)
            int bxMin, bxMax, byMin, byMax;

            // roviny atributu vztazene k vrcholu 0 (po pripadnem winding swapu)
            float px0, py0;
            float z0, dzdx, dzdy;
            float uw0, duwdx, duwdy;
            float vw0, dvwdx, dvwdy;
            float iw0, diwdx, diwdy;

            // surova data pro slozeni TriangleInput (jen shade pass) - primo
            // TriangleInput tu byt nemuze: __shared__ vyzaduje trivialni
            // konstrukci a Color nema default ctor
            float sx[3], sy[3], sz[3];   // screen souradnice (nesnapnute)
            float u[3], v[3], iw[3];     // raw UV + 1/w per vrchol
            float nx, ny, nz;            // plocha view-space normala
            float normals[9];            // normaly vrcholu (hladke osvetleni), kdyz smooth
            bool smooth;
            float colors[12];            // barvy vrcholu RGBA 0..1, kdyz colored
            bool colored;

            bool ok;
        };

        // Trojuhelnik po orezani: konvexni polygon uz v OBRAZOVKOVEM prostoru.
        // Pocita se JEDNOU na blok (thread 0 -> __shared__) a pak se z nej bere
        // vejir sub-trojuhelniku. Rozdeleni na "orizni" a "priprav sub-trojuhelnik"
        // je tu i kvuli determinismu hloubky: prepass i shade volaji obe funkce
        // se stejnymi vstupy, takze z vychazi bitove stejne (na te rovnosti stoji
        // vlastnictvi pixelu - viz komentar u kRasterShade).
        struct ClipPolyCUDA
        {
            float sx[kClipMaxVerts], sy[kClipMaxVerts], sz[kClipMaxVerts];
            float u[kClipMaxVerts], v[kClipMaxVerts], iw[kClipMaxVerts];
            float nx, ny, nz;      // plocha normala je pro cely polygon spolecna
            float normals[3 * kClipMaxVerts];   // normaly vrcholu, kdyz smooth
            bool smooth;           // radek ma normaly vrcholu
            float colors[4 * kClipMaxVerts];    // barvy vrcholu, kdyz colored
            bool colored;          // radek ma barvy vrcholu
            uint32_t subCount;     // 0 = nic k vykresleni, jinak vertCount - 2
        };

        // Pracovni pamet clipperu - patri do __shared__, ne na zasobnik vlakna.
        // Pole indexovana bezovou promennou skonci v local memory, ktera se
        // alokuje na VLAKNO: pri bloku 16x8 to bylo 792 B/vlakno = ~100 kB na
        // blok a stalo to desetinasobek vykonu (zmereno 200 -> 20 FPS).
        // Clipuje jen vedouci vlakno, takze jedna kopie na blok staci.
        struct ClipWorkCUDA
        {
            ClipVertex in[3];
            ClipVertex out[kClipMaxVerts];
            ClipScratch scratch;
        };

        // uniformy shaderu pro radek tabulky (textura a svetlo jsou udaje radku)
        __device__ __forceinline__ ShaderUniforms uniformsOf(const RasterParams& p, const DrawEntryCUDA& e)
        {
            return ShaderUniforms{
                p.invVpW, p.invVpH,
                e.texture, e.textureW, e.textureH,
                e.levelOffsets, e.levelsU, e.levelsV,
                e.lightX, e.lightY, e.lightZ,
                e.tint, e.diffuse, e.ambient,
                p.fog, e.alphaTestLevel
            };
        }

        // plocha normala z PUVODNIHO poradi indexu (pred srovnanim vinuti);
        // ga/gb/gc jsou indexy do scratche davky (per radek)
        __device__ __forceinline__ void flatViewNormal(const RasterParams& p,
            uint32_t ga, uint32_t gb, uint32_t gc, float& nx, float& ny, float& nz)
        {
            const VertexNormal n = flatNormal(p.viewPos + 3 * ga, p.viewPos + 3 * gb, p.viewPos + 3 * gc);
            nx = n.x;
            ny = n.y;
            nz = n.z;
        }

        // normala vrcholu gv (index do scratche davky) do out[0..2]
        __device__ __forceinline__ void copyNormal(const RasterParams& p, uint32_t gv, float* out)
        {
            out[0] = p.viewNormal[3 * gv];
            out[1] = p.viewNormal[3 * gv + 1];
            out[2] = p.viewNormal[3 * gv + 2];
        }

        // Orezani jednoho trojuhelniku (triIdx = mesh-lokalni trojuhelnik radku e).
        // POZOR na dve ruzne indexace: lokalni indexy plati pro e.indices a e.uvs
        // (mesh), zatimco scratch (scrPos/viewPos/invW/clipPos/outcode) je
        // PER-RADEK a adresuje se pres gv = e.vertexBase + lokalni index.
        // Zamena je klasicka chyba, proto jsou obe pojmenovane explicitne.
        __device__ void triangleClipCUDA(const RasterParams& p, const DrawEntryCUDA& e, uint32_t triIdx,
                                         ClipPolyCUDA& poly, ClipWorkCUDA& work)
        {
            poly.subCount = 0;
            poly.smooth = p.viewNormal && e.normals;
            poly.colored = e.colors != nullptr;
            const uint32_t vertexBase = e.vertexBase;

            const uint32_t lv[3] = { e.indices[3 * triIdx], e.indices[3 * triIdx + 1], e.indices[3 * triIdx + 2] };

            // indexy jsou platne: overene pri nahrani (GuardedBackend::meshRegister)
            const uint32_t ocA = p.outcode[vertexBase + lv[0]];
            const uint32_t ocB = p.outcode[vertexBase + lv[1]];
            const uint32_t ocC = p.outcode[vertexBase + lv[2]];

            // Cohen-Sutherland trivialni zamitnuti (vsechny tri za toutez rovinou)
            if ((ocA & ocB & ocC) != 0)
            {
                return;
            }

            flatViewNormal(p, vertexBase + lv[0], vertexBase + lv[1], vertexBase + lv[2],
                           poly.nx, poly.ny, poly.nz);

            // rychla cesta: cely uvnitr frustumu, geometrie beze zmeny
            if ((ocA | ocB | ocC) == 0)
            {
                for (uint32_t k = 0; k < 3; ++k)
                {
                    const uint32_t gv = vertexBase + lv[k];
                    poly.sx[k] = p.scrPos[3 * gv];
                    poly.sy[k] = p.scrPos[3 * gv + 1];
                    poly.sz[k] = p.scrPos[3 * gv + 2];
                    poly.iw[k] = p.invW[gv];
                    poly.u[k] = e.uvs[2 * lv[k]] + e.offsetU;
                    poly.v[k] = e.uvs[2 * lv[k] + 1] + e.offsetV;
                    if (poly.smooth)
                    {
                        copyNormal(p, gv, poly.normals + 3 * k);
                    }
                    if (poly.colored)
                    {
                        unpackVertexColor(e.colors[lv[k]], poly.colors + 4 * k);
                    }
                }
                poly.subCount = 1;
                return;
            }

            // orezavaci cesta (pracovni pamet je ve sdilene, viz ClipWorkCUDA)
            for (uint32_t k = 0; k < 3; ++k)
            {
                const uint32_t gv = vertexBase + lv[k];
                work.in[k] = ClipVertex{ p.clipPos[4 * gv], p.clipPos[4 * gv + 1],
                                         p.clipPos[4 * gv + 2], p.clipPos[4 * gv + 3],
                                         e.uvs[2 * lv[k]] + e.offsetU, e.uvs[2 * lv[k] + 1] + e.offsetV, lv[k],
                                         0.0f, 0.0f, 0.0f };
                if (poly.smooth)
                {
                    work.in[k].nx = p.viewNormal[3 * gv];
                    work.in[k].ny = p.viewNormal[3 * gv + 1];
                    work.in[k].nz = p.viewNormal[3 * gv + 2];
                }
                float c[4] = { 0.0f, 0.0f, 0.0f, 0.0f };
                if (poly.colored)
                {
                    unpackVertexColor(e.colors[lv[k]], c);
                }
                work.in[k].r = c[0];
                work.in[k].g = c[1];
                work.in[k].b = c[2];
                work.in[k].a = c[3];
            }

            ClipVertex* out = work.out;
            const uint32_t n = clipTriangle(work.in, out, work.scratch);
            if (n < 3)
            {
                return;
            }

            for (uint32_t k = 0; k < n; ++k)
            {
                poly.u[k] = out[k].u;
                poly.v[k] = out[k].v;
                if (poly.smooth)
                {
                    poly.normals[3 * k] = out[k].nx;
                    poly.normals[3 * k + 1] = out[k].ny;
                    poly.normals[3 * k + 2] = out[k].nz;
                }
                if (poly.colored)
                {
                    poly.colors[4 * k] = out[k].r;
                    poly.colors[4 * k + 1] = out[k].g;
                    poly.colors[4 * k + 2] = out[k].b;
                    poly.colors[4 * k + 3] = out[k].a;
                }

                if (out[k].key != kClipKeyGenerated)
                {
                    // puvodni vrchol: souradnice bere z vrcholove faze, aby byly
                    // bitove shodne se sousedem na rychle ceste (zadne praskliny)
                    const uint32_t gv = vertexBase + out[k].key;
                    poly.sx[k] = p.scrPos[3 * gv];
                    poly.sy[k] = p.scrPos[3 * gv + 1];
                    poly.sz[k] = p.scrPos[3 * gv + 2];
                    poly.iw[k] = p.invW[gv];
                }
                else
                {
                    // vrchol vzniknuty rezem; orezavani zarucuje w > kClipMinW
                    const ScreenVertex v = projectToScreen(out[k].x, out[k].y, out[k].z, out[k].w,
                        ScreenArea{ float(p.vpX), float(p.vpY), float(p.vpW), float(p.vpH) });
                    poly.sx[k] = v.x;
                    poly.sy[k] = v.y;
                    poly.sz[k] = v.z;
                    poly.iw[k] = v.invW;
                }
            }

            poly.subCount = n - 2;
        }

        // Priprava jednoho sub-trojuhelniku vejire (poly[0], poly[sub+1], poly[sub+2]) -
        // semantika zrcadli rasterizeTriangleT (winding, top-left rule, roviny
        // z tychze snapnutych souradnic).
        // Poly je ClipPolyCUDA (blokovy kernel) nebo TriVerts (maly trojuhelnik
        // v jednom vlakne) - obe cesty tak pocitaji roviny TYMZ kodem.
        template <typename Poly>
        __device__ bool triangleSetupFromPoly(const RasterParams& p, const Poly& poly,
                                              uint32_t sub, TriSetup& s)
        {
            uint32_t order[3] = { 0u, sub + 1u, sub + 2u };

            s.nx = poly.nx;
            s.ny = poly.ny;
            s.nz = poly.nz;
            s.smooth = poly.smooth;
            s.colored = poly.colored;

            // predbezny snap kvuli vinuti (guard band v clipperu drzi |souradnice|
            // hluboko pod mezi int32 i pod mezi soucinu v area2)
            int vx0 = __float2int_rn(poly.sx[order[0]] * float(kSubScale));
            int vy0 = __float2int_rn(poly.sy[order[0]] * float(kSubScale));
            int vx1 = __float2int_rn(poly.sx[order[1]] * float(kSubScale));
            int vy1 = __float2int_rn(poly.sy[order[1]] * float(kSubScale));
            int vx2 = __float2int_rn(poly.sx[order[2]] * float(kSubScale));
            int vy2 = __float2int_rn(poly.sy[order[2]] * float(kSubScale));

            // vinuti: chceme "uvnitr" == vsechny hranove funkce >= 0;
            // obracene vinuti resi prohozeni INDEXU 1 a 2 (atributy se pak
            // ctou uz ve spravnem poradi, zadne kopie po slozkach)
            const long long area2 = (long long)(vx1 - vx0) * (vy2 - vy0)
                                  - (long long)(vy1 - vy0) * (vx2 - vx0);
            if (area2 == 0)
            {
                return false;
            }

            if (area2 < 0)
            {
                const uint32_t t = order[1];
                order[1] = order[2];
                order[2] = t;
            }

            float uw[3], vw[3];
            int vx[3], vy[3];
            for (int i = 0; i < 3; ++i)
            {
                const uint32_t k = order[i];
                s.sx[i] = poly.sx[k];
                s.sy[i] = poly.sy[k];
                s.sz[i] = poly.sz[k];
                s.iw[i] = poly.iw[k];
                s.u[i] = poly.u[k];
                s.v[i] = poly.v[k];
                if (s.smooth)
                {
                    for (int c = 0; c < 3; ++c)
                    {
                        s.normals[3 * i + c] = poly.normals[3 * k + c];
                    }
                }
                if (s.colored)
                {
                    for (int c = 0; c < 4; ++c)
                    {
                        s.colors[4 * i + c] = poly.colors[4 * k + c];
                    }
                }
                uw[i] = s.u[i] * s.iw[i];
                vw[i] = s.v[i] * s.iw[i];
                vx[i] = __float2int_rn(s.sx[i] * float(kSubScale));
                vy[i] = __float2int_rn(s.sy[i] * float(kSubScale));
            }

            // hranove funkce + top-left fill rule (C -= 1 meni ">= 0" na "> 0")
            for (int i = 0; i < 3; ++i)
            {
                const int j = (i + 1) % 3;
                const int dx = vx[j] - vx[i];
                const int dy = vy[j] - vy[i];
                s.A[i] = -(long long)dy;
                s.B[i] = (long long)dx;
                s.C[i] = (long long)dy * vx[i] - (long long)dx * vy[i];
                const bool topLeft = (dy < 0) || (dy == 0 && dx > 0);
                if (!topLeft)
                {
                    s.C[i] -= 1;
                }
            }

            // roviny atributu ze SNAPNUTYCH souradnic (sousedni trojuhelniky
            // tak fituji identicke roviny - stejny duvod jako v DIB)
            const float px[3] = { float(vx[0]) / kSubScale, float(vx[1]) / kSubScale, float(vx[2]) / kSubScale };
            const float py[3] = { float(vy[0]) / kSubScale, float(vy[1]) / kSubScale, float(vy[2]) / kSubScale };

            const float e1x = px[1] - px[0], e1y = py[1] - py[0];
            const float e2x = px[2] - px[0], e2y = py[2] - py[0];
            const float denom = e1x * e2y - e2x * e1y;
            if (fabsf(denom) < 1e-6f)
            {
                return false;
            }
            const float inv = 1.0f / denom;

            const float vzp[3] = { s.sz[0], s.sz[1], s.sz[2] };
            auto planeGrad = [&](const float a[3], float& dadx, float& dady)
            {
                dadx = ((a[1] - a[0]) * e2y - (a[2] - a[0]) * e1y) * inv;
                dady = ((a[2] - a[0]) * e1x - (a[1] - a[0]) * e2x) * inv;
            };

            s.px0 = px[0];
            s.py0 = py[0];
            s.z0 = vzp[0];
            planeGrad(vzp, s.dzdx, s.dzdy);
            s.uw0 = uw[0];
            planeGrad(uw, s.duwdx, s.duwdy);
            s.vw0 = vw[0];
            planeGrad(vw, s.dvwdx, s.dvwdy);
            s.iw0 = s.iw[0];
            planeGrad(s.iw, s.diwdx, s.diwdy);

            // obalka (kandidati, jejichz stred muze byt uvnitr), clamp na target
            const float minX = fminf(px[0], fminf(px[1], px[2]));
            const float maxX = fmaxf(px[0], fmaxf(px[1], px[2]));
            const float minY = fminf(py[0], fminf(py[1], py[2]));
            const float maxY = fmaxf(py[0], fmaxf(py[1], py[2]));

            s.bxMin = max(0, __float2int_rd(minX - 0.5f));
            s.bxMax = min(int(p.colorW) - 1, __float2int_ru(maxX - 0.5f));
            s.byMin = max(0, __float2int_rd(minY - 0.5f));
            s.byMax = min(int(p.colorH) - 1, __float2int_ru(maxY - 0.5f));
            if (s.bxMin > s.bxMax || s.byMin > s.byMax)
            {
                return false;
            }

            // geometrie a atributy pro shader (sx/sy/sz, u/v/iw, normala) uz
            // jsou v s.* - TriangleInput se sklada az v shade kernelu (Color
            // nema default ctor, do __shared__ nesmi)
            return true;
        }

        // Bresenham s clampem na target (protejsek drawLine + putPixel z DIB);
        // cary nepisou hloubku ani ji netestuji - debug overlay semantika
        __device__ void deviceDrawLine(uint32_t* pixels, uint32_t w, uint32_t h,
            int x0, int y0, int x1, int y1, uint32_t color)
        {
            int dx = abs(x1 - x0);
            int sx = x0 < x1 ? 1 : -1;
            int dy = -abs(y1 - y0);
            int sy = y0 < y1 ? 1 : -1;
            int err = dx + dy;

            while (true)
            {
                if (uint32_t(x0) < w && uint32_t(y0) < h)
                {
                    pixels[size_t(y0) * w + x0] = color;
                }

                if (x0 == x1 && y0 == y1)
                {
                    break;
                }

                const int e2 = 2 * err;
                if (e2 >= dy)
                {
                    err += dy;
                    x0 += sx;
                }
                if (e2 <= dx)
                {
                    err += dx;
                    y0 += sy;
                }
            }
        }

        // test pokryti stredu pixelu (x, y) hranovymi funkcemi
        __device__ __forceinline__ bool insideEdges(const TriSetup& s, int x, int y)
        {
            const long long cx = (long long)x * kSubScale + kSubScale / 2;
            const long long cy = (long long)y * kSubScale + kSubScale / 2;
            const long long e0 = s.A[0] * cx + s.B[0] * cy + s.C[0];
            const long long e1 = s.A[1] * cx + s.B[1] * cy + s.C[1];
            const long long e2 = s.A[2] * cx + s.B[2] * cy + s.C[2];
            return (e0 | e1 | e2) >= 0;
        }

        // alfa test v prepassu: tytez roviny atributu jako shade (u/w, v/w, 1/w)
        __device__ __forceinline__ bool alphaCoversAt(const TriSetup& s, const ShaderUniforms& uni,
                                                      int x, int y, float z, float dx, float dy)
        {
            const float uwv = evalPlane(s.uw0, s.duwdx, s.duwdy, dx, dy);
            const float vwv = evalPlane(s.vw0, s.dvwdx, s.dvwdy, dx, dy);
            const float iwv = evalPlane(s.iw0, s.diwdx, s.diwdy, dx, dy);
            return alphaCovers(PixelInput{ x, y, z, uwv, vwv, iwv }, uni);
        }

        // ---- 3) rozdeleni trojuhelniku podle velikosti ----
        //
        // Blok 16x8 vlaken na kazdy trojuhelnik je plytvani tam, kde trojuhelnik
        // zabira par pixelu - a takovych je v rozlehle scene naprosta vetsina.
        // Zmereno (scale 8, 1920x1000): cas terenu byl umerny poctu viditelnych
        // trojuhelniku a kolisal se zaberem 0,95 - 3,3 ms, coz delalo propady.
        //
        // Proto dve cesty:
        //  - MALY trojuhelnik (cely uvnitr frustumu, obalka nejvys
        //    kSmallMaxSide x kSmallMaxSide pixelu) vykresli jedno vlakno
        //    smyckou pres svou obalku (kSmallPrepass / kSmallShade);
        //  - VELKY nebo OREZAVANY si totez vlakno zapise do seznamu a kresli ho
        //    blokovy kernel (kRasterPrepass / kRasterShade) jen nad seznamem.
        //    Do seznamu jde tolikrat, kolik bloku jeho plocha zaslouzi (dily):
        //    probuzeny blok je draha vec (orezani, priprava, synchronizace 128
        //    vlaken), takze trojuhelnik o par dlazdicich ma dostat jeden blok,
        //    ne ctyri, a trojuhelnik pres celou obrazovku jich ma dostat hodne.
        //
        // Trojuhelnik jde v prepassu i v shade VZDY stejnou cestou (rozdeleni
        // se pocita tymz kodem ze stejnych vstupu), takze jeho z vychazi v obou
        // pruchodech bitove stejne - na tom stoji vlastnictvi pixelu.

        // nejvetsi strana obalky maleho trojuhelniku v pixelech; smycka jednoho
        // vlakna tak ma nejvys kSmallMaxSide^2 kroku
        constexpr int kSmallMaxSide = 16;

        // vlaken v bloku u cesty "vlakno na trojuhelnik"
        constexpr int kSmallBlock = 128;

        // bloku blokoveho kernelu na jeden draw; delsi seznam se rozdeli mezi
        // ne (viz smycka pres polozky v kernelu)
        constexpr uint32_t kLargeGridMax = 4096;

        // Dily velkeho trojuhelniku: jeden blok (dil) na kazdych kTilesPerPart
        // dlazdic 16x8 jeho obalky, nejvys kMaxParts. Orezavany trojuhelnik
        // svou obalku pri zarazovani nezna (orezava az blokovy kernel) a byva
        // u kamery, tedy velky - dostane pevny pocet dilu.
        constexpr uint32_t kTilesPerPart = 16;
        constexpr uint32_t kMaxParts = 64;
        constexpr uint32_t kClippedParts = 16;

        // neorezany trojuhelnik ve tvaru, ktery cte triangleSetupFromPoly
        struct TriVerts
        {
            float sx[3], sy[3], sz[3];
            float u[3], v[3], iw[3];
            float nx, ny, nz;
            float normals[9];
            bool smooth;
            float colors[12];
            bool colored;
        };

        enum TriClass : int { kTriNone = 0, kTriSmall = 1, kTriLarge = 2 };

        // Zaradi mesh-lokalni trojuhelnik t radku e (scratch od e.vertexBase). Pro
        // kTriSmall je vyplneny setup s (a tv); normala jen kdyz withNormal.
        // Pro kTriLarge vraci v parts, na kolik dilu ho rozdelit.
        __device__ int classifyTriangle(const RasterParams& p, const DrawEntryCUDA& e, uint32_t t,
                                        bool withNormal, TriVerts& tv, TriSetup& s, uint32_t& parts)
        {
            parts = kClippedParts;
            const uint32_t vertexBase = e.vertexBase;

            const uint32_t lv[3] = { e.indices[3 * t], e.indices[3 * t + 1], e.indices[3 * t + 2] };

            const uint32_t ocA = p.outcode[vertexBase + lv[0]];
            const uint32_t ocB = p.outcode[vertexBase + lv[1]];
            const uint32_t ocC = p.outcode[vertexBase + lv[2]];

            if ((ocA & ocB & ocC) != 0)
            {
                return kTriNone;    // cely za jednou rovinou
            }
            if ((ocA | ocB | ocC) != 0)
            {
                return kTriLarge;   // orezava se - umi jen blokovy kernel
            }

            for (uint32_t k = 0; k < 3; ++k)
            {
                const uint32_t gv = vertexBase + lv[k];
                tv.sx[k] = p.scrPos[3 * gv];
                tv.sy[k] = p.scrPos[3 * gv + 1];
                tv.sz[k] = p.scrPos[3 * gv + 2];
                tv.iw[k] = p.invW[gv];
                tv.u[k] = e.uvs[2 * lv[k]] + e.offsetU;
                tv.v[k] = e.uvs[2 * lv[k] + 1] + e.offsetV;
            }
            tv.nx = 0.0f;
            tv.ny = 0.0f;
            tv.nz = 0.0f;
            tv.smooth = withNormal && p.viewNormal && e.normals;
            tv.colored = withNormal && e.colors != nullptr;   // barvy jen pro shade (withNormal)
            if (tv.colored)
            {
                for (uint32_t k = 0; k < 3; ++k)
                {
                    unpackVertexColor(e.colors[lv[k]], tv.colors + 4 * k);
                }
            }
            if (tv.smooth)
            {
                for (uint32_t k = 0; k < 3; ++k)
                {
                    copyNormal(p, vertexBase + lv[k], tv.normals + 3 * k);
                }
            }
            if (withNormal)
            {
                flatViewNormal(p, vertexBase + lv[0], vertexBase + lv[1], vertexBase + lv[2], tv.nx, tv.ny, tv.nz);
            }

            if (!triangleSetupFromPoly(p, tv, 0u, s))
            {
                return kTriNone;   // degenerovany nebo mimo target
            }

            if (s.bxMax - s.bxMin >= kSmallMaxSide || s.byMax - s.byMin >= kSmallMaxSide)
            {
                const uint32_t tiles = uint32_t((s.bxMax - s.bxMin + 16) / 16) * uint32_t((s.byMax - s.byMin + 8) / 8);
                parts = (tiles + kTilesPerPart - 1u) / kTilesPerPart;
                if (parts > kMaxParts)
                {
                    parts = kMaxParts;
                }
                return kTriLarge;
            }
            return kTriSmall;
        }

        // Zapis do seznamu velkych: `parts` polozek (inst, trojuhelnik, dil).
        // Hlavni seznam ma pevnou kapacitu; kdyz se do nej trojuhelnik se vsemi
        // dily nevejde, jde jednou polozkou (jeden dil = cely) do zalozniho
        // seznamu, ktery ma misto pro kazdy trojuhelnik davky. Nic se tedy
        // neztrati, jen se takovy trojuhelnik kresli pomaleji.
        // Polozka = 3x uint32: radek tabulky, mesh-lokalni trojuhelnik, (parts << 16) | dil;
        // parts == 0 je prazdna polozka (zbytek po nepovedene rezervaci).
        __device__ void largeAppend(const RasterParams& p, uint32_t inst, uint32_t t, uint32_t parts)
        {
            const uint32_t base = atomicAdd(&p.largeCount[0], parts);
            if (base + parts <= p.largeCap)
            {
                for (uint32_t k = 0; k < parts; ++k)
                {
                    p.largeItems[3 * (base + k)] = inst;
                    p.largeItems[3 * (base + k) + 1] = t;
                    p.largeItems[3 * (base + k) + 2] = (parts << 16) | k;
                }
                return;
            }

            // pocitadlo uz zustane za kapacitou, takze dalsi rezervace taky
            // neuspeji; co z teto zasahlo do seznamu, oznacit jako prazdne
            for (uint32_t i = base; i < p.largeCap; ++i)
            {
                p.largeItems[3 * i + 2] = 0u;
            }

            const uint32_t f = atomicAdd(&p.largeCount[1], 1u);
            p.fallbackItems[3 * f] = inst;
            p.fallbackItems[3 * f + 1] = t;
            p.fallbackItems[3 * f + 2] = (1u << 16);
        }

        // ---- statistika trojuhelniku (FrameStats.h) ----
        // Vlakno = trojuhelnik davky (radek binarnim vyhledanim). Spocita trojuhelniky,
        // ktere neodpadly trivialnim testem frustumu - tentyz test jako
        // classifyTriangle a obrysovy kernel, nad outcody z vrcholove faze.
        // Spousti se jen se zapnutou statistikou, takze rasterizacni kernely
        // zustavaji beze zmeny. Secte se po warpech: jedno atomicAdd na 32
        // vlaken. Vsechna vlakna bloku dojdou k __ballot_sync (zadny return
        // pred nim), blok je nasobek 32.
        // Drateny model se neorezava: obrys (kWireframe) se kresli jen cely
        // uvnitr jehlanu, proto se u nej pocita jen OR == 0.
        __global__ void kCountVisible(const DrawEntryCUDA* __restrict__ entries, uint32_t entryCount,
                                      uint32_t totalTris, const uint8_t* outcode, bool wireframe,
                                      unsigned long long* counter)
        {
            const uint32_t gt = blockIdx.x * blockDim.x + threadIdx.x;
            bool visible = false;
            if (gt < totalTris)
            {
                const DrawEntryCUDA& e = entries[findEntry<false>(entries, entryCount, gt)];
                const uint32_t t = gt - e.triBase;
                const uint32_t base = e.vertexBase;
                const uint32_t a = e.indices[3 * t];
                const uint32_t b = e.indices[3 * t + 1];
                const uint32_t c = e.indices[3 * t + 2];
                const uint32_t oa = outcode[base + a], ob = outcode[base + b], oc = outcode[base + c];
                visible = wireframe ? (oa | ob | oc) == 0 : (oa & ob & oc) == 0;
            }
            const unsigned mask = __ballot_sync(0xffffffffu, visible);
            if ((threadIdx.x & 31u) == 0u && mask != 0u)
            {
                atomicAdd(counter, static_cast<unsigned long long>(__popc(mask)));
            }
        }

        // ---- 3a) z-prepass malych trojuhelniku + stavba seznamu velkych ----
        // vlakno = trojuhelnik davky (blockIdx.x * blockDim.x + threadIdx.x)

        template <bool kAlpha>
        __global__ void kSmallPrepass(RasterParams p)
        {
            const uint32_t gt = blockIdx.x * blockDim.x + threadIdx.x;
            if (gt >= p.totalTris)
            {
                return;
            }
            const uint32_t ei = findEntry<false>(p.entries, p.entryCount, gt);
            const DrawEntryCUDA& e = p.entries[ei];
            const uint32_t t = gt - e.triBase;

            TriVerts tv;
            TriSetup s;
            uint32_t parts;
            const int cls = classifyTriangle(p, e, t, false, tv, s, parts);
            if (cls == kTriLarge)
            {
                largeAppend(p, ei, t, parts);
                return;
            }
            if (cls != kTriSmall)
            {
                return;
            }

            for (int y = s.byMin; y <= s.byMax; ++y)
            {
                for (int x = s.bxMin; x <= s.bxMax; ++x)
                {
                    if (!insideEdges(s, x, y))
                    {
                        continue;
                    }

                    const float dx = (float(x) + 0.5f) - s.px0;
                    const float dy = (float(y) + 0.5f) - s.py0;
                    const float z = evalPlane(s.z0, s.dzdx, s.dzdy, dx, dy);

                    if constexpr (kAlpha)
                    {
                        if (!alphaCoversAt(s, uniformsOf(p, e), x, y, z, dx, dy))
                        {
                            continue;
                        }
                    }

                    atomicMinFloat(&p.depth[size_t(y) * p.colorW + x], z);
                }
            }
        }

        // ---- 3b) z-prepass velkych: atomicke minimum hloubky pres pokryti ----
        // blok = 16x8 tile a zpracuje jeden DIL trojuhelniku: dlazdice obalky s
        // poradim dil, dil + parts, dil + 2 * parts... Polozky seznamu bere s
        // krokem gridDim.x, kdyz je seznam delsi nez grid. Projde hlavni i
        // zalozni seznam (viz largeAppend).

        template <bool kAlpha>
        __global__ void kRasterPrepass(RasterParams p)
        {
            __shared__ ClipPolyCUDA poly;
            __shared__ ClipWorkCUDA clipWork;
            __shared__ TriSetup s;

            const bool leader = (threadIdx.x == 0 && threadIdx.y == 0);

            for (int list = 0; list < 2; ++list)
            {
                // seznam dopsal predchozi kernel na streamu, pocet uz se nemeni
                const uint32_t* items = (list == 0) ? p.largeItems : p.fallbackItems;
                uint32_t count = p.largeCount[list];
                if (list == 0 && count > p.largeCap)
                {
                    count = p.largeCap;
                }

                for (uint32_t e = blockIdx.x; e < count; e += gridDim.x)
                {
                    const uint32_t parts = items[3 * e + 2] >> 16;
                    const uint32_t part = items[3 * e + 2] & 0xFFFFu;
                    if (parts == 0u)
                    {
                        continue;   // prazdna polozka; stejne pro cely blok
                    }

                    if (leader)
                    {
                        triangleClipCUDA(p, p.entries[items[3 * e]], items[3 * e + 1], poly, clipWork);
                    }
                    __syncthreads();

                    // Vejir sub-trojuhelniku bezi UVNITR bloku, ne jako sirsi grid:
                    // orezany je zhruba jeden trojuhelnik z tisice.
                    for (uint32_t sub = 0; sub < poly.subCount; ++sub)
                    {
                        if (leader)
                        {
                            s.ok = triangleSetupFromPoly(p, poly, sub, s);
                        }
                        __syncthreads();

                        if (s.ok)
                        {
                            const int tilesX = (s.bxMax - s.bxMin + 16) / 16;
                            const int tilesY = (s.byMax - s.byMin + 8) / 8;

                            const uint32_t tiles = uint32_t(tilesX) * uint32_t(tilesY);
                            for (uint32_t tile = part; tile < tiles; tile += parts)
                            {
                                const int ty = int(tile / uint32_t(tilesX));
                                const int tx = int(tile - uint32_t(ty) * uint32_t(tilesX));
                                const int y = s.byMin + ty * 8 + int(threadIdx.y);
                                if (y > s.byMax)
                                {
                                    continue;
                                }
                                {
                                    const int x = s.bxMin + tx * 16 + int(threadIdx.x);
                                    if (x > s.bxMax)
                                    {
                                        continue;
                                    }
                                    if (!insideEdges(s, x, y))
                                    {
                                        continue;
                                    }

                                    const float dx = (float(x) + 0.5f) - s.px0;
                                    const float dy = (float(y) + 0.5f) - s.py0;
                                    const float z = evalPlane(s.z0, s.dzdx, s.dzdy, dx, dy);

                                    if constexpr (kAlpha)
                                    {
                                        if (!alphaCoversAt(s, uniformsOf(p, p.entries[items[3 * e]]), x, y, z, dx, dy))
                                        {
                                            continue;
                                        }
                                    }

                                    atomicMinFloat(&p.depth[size_t(y) * p.colorW + x], z);
                                }
                            }
                        }

                        // az ted smi vedouci prepsat s pro dalsi sub-trojuhelnik
                        __syncthreads();
                    }

                    // vsichni uz docetli poly.subCount - vedouci smi poly prepsat
                    // dalsi polozkou seznamu
                    __syncthreads();
                }
            }
        }

        // ---- 4a) shade malych trojuhelniku ----
        // barva jen tam, kde z bitove rovna ulozene hloubce. Bez depth targetu
        // prepass nebezi, takze seznam velkych stavi tenhle kernel.

        template <FragmentShader Shader>
        __global__ void kSmallShade(RasterParams p)
        {
            const uint32_t gt = blockIdx.x * blockDim.x + threadIdx.x;
            if (gt >= p.totalTris)
            {
                return;
            }
            const uint32_t ei = findEntry<false>(p.entries, p.entryCount, gt);
            const DrawEntryCUDA& e = p.entries[ei];
            const uint32_t t = gt - e.triBase;

            TriVerts tv;
            TriSetup s;
            uint32_t parts;
            const int cls = classifyTriangle(p, e, t, true, tv, s, parts);
            // seznam velkych stavi prepass; bez hloubky a pri michani prepass nebezi
            if (cls == kTriLarge)
            {
                if (!p.depth || hasBlend<Shader>())
                {
                    largeAppend(p, ei, t, parts);
                }
                return;
            }
            if (cls != kTriSmall)
            {
                return;
            }

            const TriangleInput tri{
                s.sx[0], s.sy[0], s.sz[0],
                s.sx[1], s.sy[1], s.sz[1],
                s.sx[2], s.sy[2], s.sz[2],
                s.u[0], s.v[0], s.iw[0],
                s.u[1], s.v[1], s.iw[1],
                s.u[2], s.v[2], s.iw[2],
                s.nx, s.ny, s.nz,
                Core::Color(e.colorARGB),   // barva je udaj radku (instance)
                false,
                s.smooth ? s.normals : nullptr,
                s.colored ? s.colors : nullptr
            };
            const ShaderUniforms uni = uniformsOf(p, e);
            const auto triCtx = Shader::setup(tri, uni);

            for (int y = s.byMin; y <= s.byMax; ++y)
            {
                for (int x = s.bxMin; x <= s.bxMax; ++x)
                {
                    if (!insideEdges(s, x, y))
                    {
                        continue;
                    }

                    const float dx = (float(x) + 0.5f) - s.px0;
                    const float dy = (float(y) + 0.5f) - s.py0;
                    const float z = evalPlane(s.z0, s.dzdx, s.dzdy, dx, dy);

                    const size_t idx = size_t(y) * p.colorW + x;
                    if constexpr (hasBlend<Shader>())
                    {
                        if (p.depth && z > p.depth[idx])
                        {
                            continue;   // michani: mensi nebo rovno
                        }
                    }
                    else if (p.depth && __float_as_uint(z) != __float_as_uint(p.depth[idx]))
                    {
                        continue;
                    }

                    const float uwv = evalPlane(s.uw0, s.duwdx, s.duwdy, dx, dy);
                    const float vwv = evalPlane(s.vw0, s.dvwdx, s.dvwdy, dx, dy);
                    const float iwv = evalPlane(s.iw0, s.diwdx, s.diwdy, dx, dy);
                    const PixelInput px{ x, y, z, uwv, vwv, iwv };

                    // alfa test i tady: bez hloubky prepass nebezi a se shodnou
                    // hloubkou jineho fragmentu by zahozeny pixel jinak vyhral
                    if constexpr (hasAlphaTest<Shader>())
                    {
                        if (!Shader::covers(px, uni))
                        {
                            continue;
                        }
                    }

                    if constexpr (hasBlend<Shader>())
                    {
                        p.colorPixels[idx] = blendOver(p.colorPixels[idx], Shader::shade(triCtx, px, uni));
                    }
                    else
                    {
                        p.colorPixels[idx] = Shader::shade(triCtx, px, uni);
                    }
                }
            }
        }

        // ---- 4b) shade velkych: barva jen tam, kde z bitove rovna ulozene hloubce ----

        template <FragmentShader Shader>
        __global__ void kRasterShade(RasterParams p)
        {
            __shared__ ClipPolyCUDA poly;
            __shared__ ClipWorkCUDA clipWork;
            __shared__ TriSetup s;
            __shared__ typename Shader::TriCtx triCtx;

            const bool leader = (threadIdx.x == 0 && threadIdx.y == 0);

            for (int list = 0; list < 2; ++list)
            {
                const uint32_t* items = (list == 0) ? p.largeItems : p.fallbackItems;
                uint32_t count = p.largeCount[list];
                if (list == 0 && count > p.largeCap)
                {
                    count = p.largeCap;
                }

                for (uint32_t e = blockIdx.x; e < count; e += gridDim.x)
                {
                    const uint32_t parts = items[3 * e + 2] >> 16;
                    const uint32_t part = items[3 * e + 2] & 0xFFFFu;
                    if (parts == 0u)
                    {
                        continue;   // prazdna polozka; stejne pro cely blok
                    }

                    const DrawEntryCUDA& entry = p.entries[items[3 * e]];   // radek tabulky
                    const ShaderUniforms uni = uniformsOf(p, entry);

                    // Orezani se pocita ZNOVU (nezavisle na prepassu) a to je zamer:
                    // obe faze volaji tytez funkce se stejnymi vstupy, takze z vychazi
                    // bitove stejne. Na te rovnosti stoji vlastnictvi pixelu nize.
                    if (leader)
                    {
                        triangleClipCUDA(p, entry, items[3 * e + 1], poly, clipWork);
                    }
                    __syncthreads();

                    for (uint32_t sub = 0; sub < poly.subCount; ++sub)
                    {
                        if (leader)
                        {
                            s.ok = triangleSetupFromPoly(p, poly, sub, s);
                            if (s.ok)
                            {
                                const TriangleInput tri{
                                    s.sx[0], s.sy[0], s.sz[0],
                                    s.sx[1], s.sy[1], s.sz[1],
                                    s.sx[2], s.sy[2], s.sz[2],
                                    s.u[0], s.v[0], s.iw[0],
                                    s.u[1], s.v[1], s.iw[1],
                                    s.u[2], s.v[2], s.iw[2],
                                    s.nx, s.ny, s.nz,
                                    Core::Color(entry.colorARGB),   // barva je udaj radku (instance)
                                    false,
                                    s.smooth ? s.normals : nullptr,
                                    s.colored ? s.colors : nullptr
                                };
                                triCtx = Shader::setup(tri, uni);
                            }
                        }
                        __syncthreads();

                        if (s.ok)
                        {
                            const int tilesX = (s.bxMax - s.bxMin + 16) / 16;
                            const int tilesY = (s.byMax - s.byMin + 8) / 8;

                            const uint32_t tiles = uint32_t(tilesX) * uint32_t(tilesY);
                            for (uint32_t tile = part; tile < tiles; tile += parts)
                            {
                                const int ty = int(tile / uint32_t(tilesX));
                                const int tx = int(tile - uint32_t(ty) * uint32_t(tilesX));
                                const int y = s.byMin + ty * 8 + int(threadIdx.y);
                                if (y > s.byMax)
                                {
                                    continue;
                                }
                                {
                                    const int x = s.bxMin + tx * 16 + int(threadIdx.x);
                                    if (x > s.bxMax)
                                    {
                                        continue;
                                    }
                                    if (!insideEdges(s, x, y))
                                    {
                                        continue;
                                    }

                                    const float dx = (float(x) + 0.5f) - s.px0;
                                    const float dy = (float(y) + 0.5f) - s.py0;
                                    const float z = evalPlane(s.z0, s.dzdx, s.dzdy, dx, dy);

                                    const size_t idx = size_t(y) * p.colorW + x;

                                    // vlastnictvi pixelu = bitova rovnost s vysledkem prepassu;
                                    // bez depth targetu painter's order (poradi mezi draw cally
                                    // drzi stream, uvnitr jednoho draw je zavod - akceptovano)
                                    if constexpr (hasBlend<Shader>())
                                    {
                                        if (p.depth && z > p.depth[idx])
                                        {
                                            continue;   // michani: mensi nebo rovno
                                        }
                                    }
                                    else if (p.depth && __float_as_uint(z) != __float_as_uint(p.depth[idx]))
                                    {
                                        continue;
                                    }

                                    const float uwv = evalPlane(s.uw0, s.duwdx, s.duwdy, dx, dy);
                                    const float vwv = evalPlane(s.vw0, s.dvwdx, s.dvwdy, dx, dy);
                                    const float iwv = evalPlane(s.iw0, s.diwdx, s.diwdy, dx, dy);
                                    const PixelInput px{ x, y, z, uwv, vwv, iwv };

                                    if constexpr (hasAlphaTest<Shader>())
                                    {
                                        if (!Shader::covers(px, uni))
                                        {
                                            continue;
                                        }
                                    }

                                    if constexpr (hasBlend<Shader>())
                                    {
                                        p.colorPixels[idx] = blendOver(p.colorPixels[idx], Shader::shade(triCtx, px, uni));
                                    }
                                    else
                                    {
                                        p.colorPixels[idx] = Shader::shade(triCtx, px, uni);
                                    }
                                }
                            }
                        }

                        // az ted smi vedouci prepsat s/triCtx pro dalsi sub-trojuhelnik
                        __syncthreads();
                    }

                    // vsichni uz docetli poly.subCount - vedouci smi poly prepsat
                    __syncthreads();
                }
            }
        }

        // ---- 5) wireframe: shade v centroidu + 3x Bresenham (bez hloubky) ----
        // thread na trojuhelnik (grid-stride); prekryvy car v ramci jednoho draw
        // zavodi o barvu - akceptovana odchylka (DIB: posledni emit vyhrava)

        template <FragmentShader Shader>
        __global__ void kWireframe(RasterParams p)
        {
            // grid-stride pres trojuhelniky davky; radek tabulky binarnim vyhledanim
            const uint32_t stride = gridDim.x * blockDim.x;
            for (uint32_t gt = blockIdx.x * blockDim.x + threadIdx.x; gt < p.totalTris; gt += stride)
            {
                const DrawEntryCUDA& e = p.entries[findEntry<false>(p.entries, p.entryCount, gt)];
                const uint32_t t = gt - e.triBase;
                const uint32_t vertexBase = e.vertexBase;
                const uint32_t drawColor = e.colorARGB;

                // mesh-lokalni indexy (indexy a UV) vs. per-radek scratch (ga/gb/gc)
                const uint32_t ia = e.indices[3 * t];
                const uint32_t ib = e.indices[3 * t + 1];
                const uint32_t ic = e.indices[3 * t + 2];

                const uint32_t ga = vertexBase + ia;
                const uint32_t gb = vertexBase + ib;
                const uint32_t gc = vertexBase + ic;
                // obrys si nechava stare chovani: trojuhelnik trcici z frustumu
                // se cely zahodi. Vejir sub-trojuhelniku by nakreslil i vnitrni
                // hrany rezu, coz drateny model nechce - clipping je zatim jen
                // pro vyplnenou/texturovanou geometrii (stejne jako v DIB).
                if (p.outcode[ga] != 0 || p.outcode[gb] != 0 || p.outcode[gc] != 0)
                {
                    continue;
                }

                // plocha normala ve view space (jako fill path)
                float Nx, Ny, Nz;
                flatViewNormal(p, ga, gb, gc, Nx, Ny, Nz);

                float normals[9];
                const bool smooth = p.viewNormal && e.normals;
                if (smooth)
                {
                    copyNormal(p, ga, normals);
                    copyNormal(p, gb, normals + 3);
                    copyNormal(p, gc, normals + 6);
                }

                const TriangleInput tri{
                    p.scrPos[3 * ga], p.scrPos[3 * ga + 1], p.scrPos[3 * ga + 2],
                    p.scrPos[3 * gb], p.scrPos[3 * gb + 1], p.scrPos[3 * gb + 2],
                    p.scrPos[3 * gc], p.scrPos[3 * gc + 1], p.scrPos[3 * gc + 2],
                    e.uvs[2 * ia] + e.offsetU, e.uvs[2 * ia + 1] + e.offsetV, p.invW[ga],
                    e.uvs[2 * ib] + e.offsetU, e.uvs[2 * ib + 1] + e.offsetV, p.invW[gb],
                    e.uvs[2 * ic] + e.offsetU, e.uvs[2 * ic + 1] + e.offsetV, p.invW[gc],
                    Nx, Ny, Nz,
                    Core::Color(drawColor),
                    true,
                    smooth ? normals : nullptr
                };

                const ShaderUniforms uni = uniformsOf(p, e);
                const auto triCtx = Shader::setup(tri, uni);

                // atributy centroidu = prumery (stejne jako wireframe vetev DIB)
                const PixelInput centroid{
                    int(floorf((tri.x0 + tri.x1 + tri.x2) / 3.0f)),
                    int(floorf((tri.y0 + tri.y1 + tri.y2) / 3.0f)),
                    (tri.z0 + tri.z1 + tri.z2) / 3.0f,
                    (tri.u0 * tri.invW0 + tri.u1 * tri.invW1 + tri.u2 * tri.invW2) / 3.0f,
                    (tri.v0 * tri.invW0 + tri.v1 * tri.invW1 + tri.v2 * tri.invW2) / 3.0f,
                    (tri.invW0 + tri.invW1 + tri.invW2) / 3.0f
                };
                const uint32_t color = Shader::shade(triCtx, centroid, uni);

                const int lx0 = int(floorf(tri.x0)), ly0 = int(floorf(tri.y0));
                const int lx1 = int(floorf(tri.x1)), ly1 = int(floorf(tri.y1));
                const int lx2 = int(floorf(tri.x2)), ly2 = int(floorf(tri.y2));

                deviceDrawLine(p.colorPixels, p.colorW, p.colorH, lx0, ly0, lx1, ly1, color);
                deviceDrawLine(p.colorPixels, p.colorW, p.colorH, lx1, ly1, lx2, ly2, color);
                deviceDrawLine(p.colorPixels, p.colorW, p.colorH, lx2, ly2, lx0, ly0, color);
            }
        }

        // ---- depth -> grayscale (capture panel hloubky) ----
        // presny vzorec convertDepthToGrayScalar z DIB: t = clamp((1-z)*0.5),
        // g = trunc(sqrt(sqrt(t)) * 255) - trunc pres uint cast, jako CPU verze

        __global__ void kDepthToGray(const float* src, uint32_t* dst, size_t count)
        {
            const size_t stride = size_t(gridDim.x) * blockDim.x;
            for (size_t i = size_t(blockIdx.x) * blockDim.x + threadIdx.x; i < count; i += stride)
            {
                float t = (1.0f - src[i]) * 0.5f;
                if (t < 0.0f)
                {
                    t = 0.0f; // clamp pred sqrt - zaporny vstup by dal NaN
                }
                if (t > 1.0f)
                {
                    t = 1.0f;
                }
                const float g = sqrtf(sqrtf(t)) * 255.0f;
                const uint32_t v = uint32_t(g);
                dst[i] = 0xFF000000u | v | (v << 8) | (v << 16);
            }
        }

        // ---- 6) davka usecek (drawAxis) - thread na segment ----

        __global__ void kLines(LinesParamsCUDA p)
        {
            const uint32_t i = threadIdx.x;
            if (i >= p.count)
            {
                return;
            }
            const AxisLine& s = p.segs[i];
            deviceDrawLine(p.colorPixels, p.w, p.h, s.x0, s.y0, s.x1, s.y1, s.color);
        }

        // ---- 7) 2D pres obraz - vlakno na pixel ----

        constexpr uint32_t kOverlayBlockSide = 16;

        __global__ void kOverlay(OverlayParamsCUDA p)
        {
            const uint32_t insideX = blockIdx.x * kOverlayBlockSide + threadIdx.x;
            const uint32_t insideY = blockIdx.y * kOverlayBlockSide + threadIdx.y;
            if (insideX >= p.view.grid.width || insideY >= p.view.grid.height)
            {
                return;
            }
            const uint32_t x = p.view.grid.x + insideX;
            const uint32_t y = p.view.grid.y + insideY;
            uint32_t* const pixel = p.pixels + size_t(y) * p.stride + x;
            *pixel = overlayPixelColor(p.view, x, y, *pixel);
        }

        // ---- dispatch: LUT launcheru dle FragmentShaderId (zrcadlo kFragmentDispatch) ----

        // Kazdy shader je v tabulkach dvakrat, bez mlhy a s ni; radek se pise jednou.
        template <bool kFog, FragmentShader Shader>
        using MaybeFogged = std::conditional_t<kFog, Fogged<Shader>, Shader>;

        // a jeste s alfa testem (kMode 1) nebo s michanim (kMode 2) - vypln;
        // obrys oboji ignoruje
        template <bool kFog, int kMode, FragmentShader Shader>
        using MaybeWrapped = std::conditional_t<kMode == 2, Blended<MaybeFogged<kFog, Shader>>,
            std::conditional_t<kMode == 1, AlphaTested<MaybeFogged<kFog, Shader>>, MaybeFogged<kFog, Shader>>>;

        // shade = dva launche: male trojuhelniky (vlakno na trojuhelnik) a po nich
        // blokovy kernel nad seznamem velkych
        using ShadeLaunchFn = void (*)(cudaStream_t, dim3, dim3, dim3, const RasterParams&);

        template <FragmentShader Shader>
        void launchShadeT(cudaStream_t stream, dim3 smallGrid, dim3 largeGrid, dim3 largeBlock, const RasterParams& p)
        {
            kSmallShade<Shader><<<smallGrid, kSmallBlock, 0, stream>>>(p);
            kRasterShade<Shader><<<largeGrid, largeBlock, 0, stream>>>(p);
        }

        template <bool kFog, int kMode>
        constexpr ShadeLaunchFn kShadeDispatch[] = {
            &launchShadeT<MaybeWrapped<kFog, kMode, ShaderSolid>>,
            &launchShadeT<MaybeWrapped<kFog, kMode, ShaderLambert>>,
            &launchShadeT<MaybeWrapped<kFog, kMode, ShaderUvDebug>>,
            &launchShadeT<MaybeWrapped<kFog, kMode, ShaderTextured>>,
            &launchShadeT<MaybeWrapped<kFog, kMode, ShaderTexturedBilinear>>,
            &launchShadeT<MaybeWrapped<kFog, kMode, ShaderTexturedAniso>>,
            &launchShadeT<MaybeWrapped<kFog, kMode, ShaderTexturedLit>>,
            &launchShadeT<MaybeWrapped<kFog, kMode, ShaderSmoothLambert>>,
            &launchShadeT<MaybeWrapped<kFog, kMode, ShaderTexturedLitColored>>,
        };
        static_assert(std::size(kShadeDispatch<false, 0>) == size_t(Assets::FragmentShaderId::Count),
            "dispatch tabulka musi pokryvat vsechny druhy shaderu");

        // dim3 - stejny tvar jako ShadeLaunchFn
        using WireLaunchFn = void (*)(cudaStream_t, dim3, dim3, const RasterParams&);

        template <FragmentShader Shader>
        void launchWireT(cudaStream_t stream, dim3 grid, dim3 block, const RasterParams& p)
        {
            kWireframe<Shader><<<grid, block, 0, stream>>>(p);
        }

        template <bool kFog>
        constexpr WireLaunchFn kWireDispatch[] = {
            &launchWireT<MaybeFogged<kFog, ShaderSolid>>,
            &launchWireT<MaybeFogged<kFog, ShaderLambert>>,
            &launchWireT<MaybeFogged<kFog, ShaderUvDebug>>,
            &launchWireT<MaybeFogged<kFog, ShaderTextured>>,
            &launchWireT<MaybeFogged<kFog, ShaderTexturedBilinear>>,
            &launchWireT<MaybeFogged<kFog, ShaderTexturedAniso>>,
            &launchWireT<MaybeFogged<kFog, ShaderTexturedLit>>,
            &launchWireT<MaybeFogged<kFog, ShaderSmoothLambert>>,
            &launchWireT<MaybeFogged<kFog, ShaderTexturedLitColored>>,
        };
        static_assert(std::size(kWireDispatch<false>) == size_t(Assets::FragmentShaderId::Count),
            "wireframe dispatch tabulka musi pokryvat vsechny druhy shaderu");

    }

    // ---- vertex shadery ----

    namespace
    {
        struct VertexKernelEntry
        {
            const Assets::VertexProgram* shader;
            VertexKernelFnCUDA launch;
        };

        // uvnitr funkce: prihlasuje se uz pri inicializaci globalnich promennych
        std::vector<VertexKernelEntry>& vertexKernels()
        {
            static std::vector<VertexKernelEntry> kernels;
            return kernels;
        }

        const VertexKernelCUDA<Assets::VertexTransform> kTransformKernel;
    }

    void cudaVertexKernelAdd(const Assets::VertexProgram& shader, VertexKernelFnCUDA launch)
    {
        vertexKernels().push_back({ &shader, launch });
    }

    VertexKernelFnCUDA cudaVertexKernel(const Assets::VertexProgram& shader) noexcept
    {
        for (const VertexKernelEntry& k : vertexKernels())
        {
            if (k.shader == &shader)
            {
                return k.launch;
            }
        }
        return nullptr;
    }

    // ---- host launchery (fasada) ----

    void cudaLaunchFill32(cudaStream_t stream, uint32_t* dst, size_t count, uint32_t pattern) noexcept
    {
        if (!dst || count == 0)
        {
            return;
        }
        constexpr int kBlock = 256;
        const int grid = int((count + kBlock - 1) / kBlock) > 4096 ? 4096 : int((count + kBlock - 1) / kBlock);
        kFill32<<<grid, kBlock, 0, stream>>>(dst, count, pattern);
    }

    void cudaLaunchDrawBatch(cudaStream_t stream, const DrawBatchParamsCUDA& p) noexcept
    {
        if (!p.colorPixels || !p.entries || p.entryCount == 0 || p.totalVertices == 0 || p.totalTris == 0)
        {
            return;
        }
        if (p.shaderId >= uint8_t(Assets::FragmentShaderId::Count))
        {
            return;
        }
        if (!p.vertexKernel)
        {
            return;
        }
        if (p.vpW == 0 || p.vpH == 0)
        {
            return;
        }

        // 1) vertex transform: vlakno = vrchol davky
        VertexParamsCUDA vp{};
        vp.entries = p.entries;
        vp.entryCount = p.entryCount;
        vp.totalVertices = p.totalVertices;
        vp.vpX = p.vpX;
        vp.vpY = p.vpY;
        vp.vpW = p.vpW;
        vp.vpH = p.vpH;
        vp.scrPos = p.scrPos;
        vp.viewPos = p.viewPos;
        vp.invW = p.invW;
        vp.clipPos = p.clipPos;
        vp.outcode = p.outcode;
        vp.viewNormal = p.viewNormal;
        p.vertexKernel(stream, vp);

        // statistika: jen kdyz ji volajici chce (outcody uz jsou spocitane)
        if (p.triDrawn)
        {
            constexpr int kCountBlock = 128;   // nasobek 32 (viz kCountVisible)
            kCountVisible<<<uint32_t((p.totalTris + kCountBlock - 1) / kCountBlock), kCountBlock, 0, stream>>>(
                p.entries, p.entryCount, p.totalTris, p.outcode, p.wireframe, p.triDrawn);
        }

        // 2) rasterizace
        RasterParams rp{};
        rp.scrPos = p.scrPos;
        rp.viewPos = p.viewPos;
        rp.invW = p.invW;
        rp.clipPos = p.clipPos;
        rp.outcode = p.outcode;
        rp.viewNormal = p.viewNormal;
        rp.fog = p.fog;
        const bool fogged = fogEnabled(p.fog);
        rp.entries = p.entries;
        rp.entryCount = p.entryCount;
        rp.totalTris = p.totalTris;
        rp.vpX = p.vpX;
        rp.vpY = p.vpY;
        rp.vpW = p.vpW;
        rp.vpH = p.vpH;
        rp.colorPixels = p.colorPixels;
        rp.colorW = p.colorW;
        rp.colorH = p.colorH;
        rp.depth = p.depth;
        rp.invVpW = 1.0f / float(p.vpW);
        rp.invVpH = 1.0f / float(p.vpH);

        if (p.wireframe)
        {
            // obrys: grid-stride pres trojuhelniky davky; hloubka se ignoruje
            constexpr int kWireBlock = 128;
            const uint32_t blocks = uint32_t((p.totalTris + kWireBlock - 1) / kWireBlock);
            (fogged ? kWireDispatch<true> : kWireDispatch<false>)[p.shaderId](stream, dim3(blocks < 65535u ? blocks : 65535u), dim3(kWireBlock), rp);
            return;
        }

        // Vypln ve dvou krocich (prepass i shade stejne):
        //  a) vlakno na trojuhelnik: maly neorezany trojuhelnik vykresli samo,
        //     velky nebo orezavany zapise do seznamu na GPU;
        //  b) blokovy kernel (16x8 tile) jen nad seznamem; blok = jeden dil
        //     trojuhelniku.
        // Grid kroku b je pevny (pocet polozek hostitel nezna a nechce na nej
        // cekat): blok projde polozky b, b + G, b + 2G..., takze seznam delsi
        // nez grid se jen zpomali, nic se neztrati.
        if (!p.largeCount || !p.largeItems)
        {
            return;
        }
        rp.largeCount = p.largeCount;
        rp.largeItems = p.largeItems;
        rp.largeCap = uint32_t(largeListPrimaryCap(p.totalTris));
        rp.fallbackItems = p.largeItems + size_t(3) * rp.largeCap;

        const dim3 smallGrid(uint32_t((p.totalTris + kSmallBlock - 1) / kSmallBlock));
        const uint64_t maxEntries = uint64_t(p.totalTris) * kMaxParts;
        const dim3 largeGrid(uint32_t(maxEntries < kLargeGridMax ? maxEntries : kLargeGridMax));
        const dim3 block(16, 8);

        if (cudaMemsetAsync(p.largeCount, 0, 2 * sizeof(uint32_t), stream) != cudaSuccess)
        {
            return;
        }

        if (p.depth && !p.blend)   // michani hloubku nezapisuje - prepass nema co delat
        {
            if (p.alphaTest)
            {
                kSmallPrepass<true><<<smallGrid, kSmallBlock, 0, stream>>>(rp);
                kRasterPrepass<true><<<largeGrid, block, 0, stream>>>(rp);
            }
            else
            {
                kSmallPrepass<false><<<smallGrid, kSmallBlock, 0, stream>>>(rp);
                kRasterPrepass<false><<<largeGrid, block, 0, stream>>>(rp);
            }
        }

        const ShadeLaunchFn* shade =
              p.blend     ? (fogged ? kShadeDispatch<true, 2> : kShadeDispatch<false, 2>)
            : p.alphaTest ? (fogged ? kShadeDispatch<true, 1> : kShadeDispatch<false, 1>)
                          : (fogged ? kShadeDispatch<true, 0> : kShadeDispatch<false, 0>);
        shade[p.shaderId](stream, smallGrid, largeGrid, block, rp);
    }

    void cudaLaunchLines(cudaStream_t stream, const LinesParamsCUDA& p) noexcept
    {
        if (!p.colorPixels || p.count == 0)
        {
            return;
        }
        kLines<<<1, LinesParamsCUDA::kMaxSegs, 0, stream>>>(p);
    }

    void cudaLaunchOverlay(cudaStream_t stream, const OverlayParamsCUDA& p) noexcept
    {
        if (!p.pixels || p.view.grid.width == 0 || p.view.grid.height == 0)
        {
            return;
        }
        const dim3 blocks((p.view.grid.width + kOverlayBlockSide - 1) / kOverlayBlockSide,
            (p.view.grid.height + kOverlayBlockSide - 1) / kOverlayBlockSide);
        kOverlay<<<blocks, dim3(kOverlayBlockSide, kOverlayBlockSide), 0, stream>>>(p);
    }

    void cudaLaunchDepthToGray(cudaStream_t stream, const float* src, uint32_t* dst, size_t count) noexcept
    {
        if (!src || !dst || count == 0)
        {
            return;
        }
        constexpr int kBlock = 256;
        const int grid = int((count + kBlock - 1) / kBlock) > 4096 ? 4096 : int((count + kBlock - 1) / kBlock);
        kDepthToGray<<<grid, kBlock, 0, stream>>>(src, dst, count);
    }

    bool cudaKernelsUsable(const char** reason) noexcept
    {
        int count = 0;
        cudaError_t e = cudaGetDeviceCount(&count);
        if (e == cudaSuccess && count == 0)
        {
            if (reason)
            {
                *reason = "zadne CUDA zarizeni";
            }
            return false;
        }
        if (e == cudaSuccess)
        {
            cudaFuncAttributes attributes{};
            e = cudaFuncGetAttributes(&attributes, kFill32);
            if (e == cudaSuccess)
            {
                return true;
            }
        }
        if (reason)
        {
            *reason = cudaGetErrorName(e);
        }
        (void)cudaGetLastError();   // chybu nenechat viset pro dalsi volani
        return false;
    }

}
