#pragma once

#include "RasterizerDIB.h"
#include "RipMap.h"
#include "Color.h"
#include "ClipTriangle.h"
#include "DeviceBase.h"
#include "WindowWin32.h"
#include "Win32DC.h"

#include <vector>
#include <algorithm>
#include <bit>
#include <cstring>     // memcpy (targetCopyColor)
#include <immintrin.h> // AVX2

namespace GLibpp::Render {

    // range zaregistrovaneho meshe v residency polich backendu
    // offsety urcuje VYHRADNE backend (jiny backend = jiny layout); ResourceManager zna jen identitu = handle
    struct MeshRangeDIB {
        uint32_t vertexOffset = 0;
        uint32_t vertexCount = 0;
        uint32_t indexOffset = 0;
        uint32_t indexCount = 0;
        uint32_t generation = 0;   // validace stale handlu
        bool valid = false;
    };

    template<typename Device>
    struct RegistryDIB
    {
        // privatni residency DIB backendu: kopie geometrie vsech meshu v jednom velkem poli
        // (stejny flow jako GL backend: upload pri startu, re-upload po mutaci; substrat pro budouci SoA/SIMD)
        // pozn.: zisk cache lokality je dnes marginalni - primarni duvod je referencni GL-shaped architektura
        std::vector<Vec4> meshPositions;
        std::vector<float> meshUVs;           // texturovaci UV, 2 floaty na vrchol (nuly u meshu bez UV)
        std::vector<uint32_t> meshIndices;    // indexy lokalni vuci meshi (rasterizace jde pres scratch buffer)
        std::vector<MeshRangeDIB> meshRanges; // indexovano handle.index -> O(1) lookup bez hashovani

        // rezidence textur: handle.index -> ShaderResource target (+ validace generace)
        struct TextureRef {
            typename Device::TargetHandle target = Device::TARGET_INVALID;
            uint32_t generation = 0;
            bool valid = false;

            // filtracni urovne (RIP-map) - prazdne u dynamickych textur,
            // ktere plni rendering; sampler pak jede jen na urovni 0
            RipLevels rip;

            // streamovane misto (textureStream): jen RIP prevzaty z
            // PreparedTexture, zadny target - zapojeni nic nealokuje ani
            // nekopiruje (Chyba-23); rozmer je tady
            bool streamed = false;
            uint32_t width = 0, height = 0;
        };
        std::vector<TextureRef> textureRefs;

        typename Device::TargetRegistry targets;
    };


    enum class ClearMode {
        Scalar,
        SSE2,
        AVX2
    };

    struct CpuFeatures {
        bool sse2 = false;
        bool avx2 = false;
    };

    inline CpuFeatures detectCpuFeatures() {
        CpuFeatures f;

        int cpuInfo[4];

        __cpuid(cpuInfo, 1);
        f.sse2 = (cpuInfo[3] & (1 << 26)) != 0; // SSE2

        // AVX2 je v extended leaf 7
        __cpuid(cpuInfo, 7);
        f.avx2 = (cpuInfo[1] & (1 << 5)) != 0; // AVX2

        return f;
    }



    // forward - kvuli pouziti friend
    template<typename D, typename T> class DeviceBase;

    // forward
    class DeviceDIB;
    class DeviceTargetDIB;

    // Device traits
    template<>
    struct DeviceTraits<DeviceDIB>
    {
        template<typename T>
        using GpuBuffer = std::vector<T>;

        using GpuBuffer3D = GpuBuffer<float>;
        using GpuBuffer2D = GpuBuffer<float>;
        using GpuIndexBuffer = GpuBuffer<uint32_t>;
    };

    // alias - schovame pred svetem - pouze pro interni zjednoduseni
    namespace internal {
        using DeviceDIBBase = DeviceBase<DeviceDIB, DeviceTargetDIB>;
    };

    class DeviceDIB : public internal::DeviceDIBBase
    {
        template<typename D, typename T>
        friend class DeviceBase;   // Base má přístup do private Derived ...Impl(), ktere nemaji byt videt zvenci

    private:

        using Self = DeviceDIB;
        using Base = internal::DeviceDIBBase;

        RegistryDIB<Self> registry;


		ClearMode clearMode = ClearMode::SSE2;
		CpuFeatures cpuFeatures = detectCpuFeatures();

        std::vector<float> floatBuffer;
        std::vector<float> viewPosBuffer; // view-space pozice (pro vypocet normal)
        std::vector<float> invWBuffer;    // 1/w per vrchol (perspektivni korekce atributu)
        std::vector<uint32_t> vertexOutcodeBuffer; // poloha vrcholu vuci frustumu (viz clipOutcode)

        // Hloubka se cisti na nejvzdalenejsi hodnotu. Po perspektivnim deleni je
        // NDC z v [-1, 1] (GL konvence, -1 = near rovina), takze far = +1
        // a depth test je "mensi vyhrava" (viz RasterizerDIB::drawTriangle).
        static constexpr float kDepthFar = 1.0f;

    public:

        /* problem s nenapovidanim IDE to nevyresilo
        // --- explicitní přepublikování aliasů z Base pro lepší viditelnost v IDE ---
        using Context = typename Base::Context;
        using Target = typename Base::Target;
        using TargetHandle = typename Base::TargetHandle;
        using TargetRegistry = typename Base::TargetRegistry;
        static constexpr TargetHandle TARGET_INVALID = Base::TARGET_INVALID;
        // ------------------------------------------------------------------------
        */
    public:

        // jmeno backendu do titulku okna - jediny zpusob, jak z beziciho
        // programu poznat, ktery backend opravdu bezi (volba pri startu,
        // Host::runWithBackend; musi souhlasit s Host::backendName)
        static constexpr const char* kBackendName = "DIB";

        // Zarizeni pro okno, ktere ho musi prezit; zadne targety jeste nema
        // (vytvari je FramePipeline pres targetCreate). Okno nemusi byt
        // postavene (build) - present pak nema kam kreslit a nic neudela;
        // testy tak kresli obrazky bez aplikace. Ve hostiteli ho vytvari
        // render vlakno; nic neoveruje a neselze.
        DeviceDIB(Platform::WindowWin32& window)
            : Base(window)
        {
        }

    private:

        using GpuBuffer3D = DeviceTraits<Self>::GpuBuffer3D;
        using GpuBuffer2D = DeviceTraits<Self>::GpuBuffer2D;
        using GpuIndexBuffer = DeviceTraits<Self>::GpuIndexBuffer;

        // Bez noexcept: konstruktor targetu hazi (nulovy rozmer, dosla pamet,
        // DIB sekce). Pri startu vyjimka projde ven, za behu ji chyti
        // DeviceBase::targetResize (nebo captureTargetResize); StableRegistry pri ni registr ani stary
        // target nezmeni (Chyba-4).
        TargetHandle targetCreateImpl(const RenderTargetDescriptor& descriptor)
        {
            return registry.targets.add(descriptor);
        }

        TargetHandle targetResizeImpl(TargetHandle target_h, uint32_t width, uint32_t height)
        {
			if (!registry.targets.isValid(target_h)) return TARGET_INVALID;
			if (width == 0 || height == 0) return TARGET_INVALID;
            
            auto descriptor = registry.targets.get(target_h).descriptor;
            descriptor.width = width;
            descriptor.height = height;
            registry.targets.reset(target_h, descriptor);
            return target_h;
		}

        Target& targetGetImpl(TargetHandle targetHandle)
        {
            if (!registry.targets.isValid(targetHandle)) throw std::runtime_error("Invalid TargetHandle: " + std::to_string(targetHandle.index) + ", " + std::to_string(targetHandle.generation));
            return registry.targets.get(targetHandle);
		}

        bool targetIsValidImpl(TargetHandle targetHandle) const noexcept
        {
            return registry.targets.isValid(targetHandle);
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



        // handle-based kresleni z vlastni residency - po uploadu je backend sobestacny,
        // na kanonicka data v ResourceManageru uz nesaha.
        // Bez noexcept: rasterizeMesh zvetsuje pracovni pole a muze dojit
        // pamet - vyjimku chyti DeviceBase::drawMesh / drawMeshBatch.
        void drawMeshImpl(const Context& ctx, Assets::MeshHandle h, const Mtx4& transform, const Color& color, bool wiredFlag)
        {
            if (h.index >= registry.meshRanges.size()) return;
            const MeshRangeDIB& range = registry.meshRanges[h.index];
            if (!range.valid || range.generation != h.generation) return;

            rasterizeMesh(ctx,
                registry.meshPositions.data() + range.vertexOffset, range.vertexCount,
                registry.meshUVs.data() + size_t(range.vertexOffset) * 2,
                registry.meshIndices.data() + range.indexOffset, range.indexCount,
                transform, color, wiredFlag);
        }

        // spolecne rasterizacni jadro - geometrie prichazi jako pointer + pocet
        // (bud primo kanonicky Mesh, nebo range z residency poli);
        // uvs = 2 floaty na vrchol (nuly u meshu bez UV)
        void rasterizeMesh(const Context& ctx, const Vec4* positions, size_t vertexCount,
                           const float* uvs,
                           const uint32_t* indices, size_t indexCount,
                           const Mtx4& transform, const Color& color, bool wiredFlag)
        {
            // hloubkovy target navazany jako framebuffer se preskoci stejne jako
            // neplatny handle (Chyba-17) - nema kam zapsat barvu
            if (!registry.targets.isValid(ctx.framebufferHandle)) return;
            Target& target = registry.targets.get(ctx.framebufferHandle);
            if (!target.isColorUsable()) return;

            // --- 1) Matice ---
            Mtx4 mv = ctx.getModelView(transform);
			Mtx4 mvp = ctx.getModelViewProjection(transform);

            uint32_t x = ctx.getViewport().x;
            uint32_t y = ctx.getViewport().y;
            uint32_t width = ctx.getViewport().width;
            uint32_t height = ctx.getViewport().height;

            auto viewportTransform = [&](Vec4& v) {
                v.x = (v.x * 0.5f + 0.5f) * width + x;
                v.y = (-v.y * 0.5f + 0.5f) * height + y;
                };

            // --- 2) Buffery ---
            if (floatBuffer.size() < 3 * vertexCount)
                floatBuffer.resize(3 * vertexCount);

            // view-space pozice pro výpočet normál
            if (viewPosBuffer.size() < 3 * vertexCount)
                viewPosBuffer.resize(3 * vertexCount);

            if (invWBuffer.size() < vertexCount)
                invWBuffer.resize(vertexCount);

            if (vertexOutcodeBuffer.size() < vertexCount)
                vertexOutcodeBuffer.resize(vertexCount);

            // --- 3) Transformace vrcholů ---
            int offset = 0;
            int offsetView = 0;

            for (size_t vi = 0; vi < vertexCount; ++vi)
            {
                const Vec4& vertex = positions[vi];
                // projekce + viewport
                Vec4 v = mvp * vertex;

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
                invWBuffer[vi] = projectable ? 1.0f / v.w : 0.0f;

                if (projectable) {
                    v.divideW();
                    viewportTransform(v);
                }

                vertexOutcodeBuffer[vi] = oc;

                floatBuffer[offset++] = v.x;
                floatBuffer[offset++] = v.y;
                floatBuffer[offset++] = v.z; // NDC z v [-1, 1] pro platne vrcholy

                // view-space pozice (pro normály)
                Vec4 vView = mv * vertex;
                vView.divideW();

                viewPosBuffer[offsetView++] = vView.x;
                viewPosBuffer[offsetView++] = vView.y;
                viewPosBuffer[offsetView++] = vView.z;
            }

            // depth target je volitelny: kdyz neni bindnuty (nebo nesedi rozliseni
            // s framebufferem), kresli se jako dosud bez Z-testu v poradi commandu
            Target* depth = nullptr;
            if (registry.targets.isValid(ctx.depthbufferHandle))
            {
                Target& d = registry.targets.get(ctx.depthbufferHandle);
                if (d.isDepthUsable() && d.pixelCount() == target.pixelCount()
                    && d.descriptor.width == target.descriptor.width)
                {
                    depth = &d;
                }
            }

            // --- 4) Rasterizace trojúhelníků ---
            // Vyber fragment shaderu: JEDEN fetch z LUT na cely draw (stinovani
            // se odstehovalo do Backend/DIB/Shaders - viz ShaderLambert); shade()
            // uvnitr rasterizacni smycky uz je inlinovany, zadny per-pixel dispatch
            const RasterizerDIB::RasterizeFn rasterize = RasterizerDIB::fragmentFunction(ctx.fragmentShader);

            // bindnuta textura pruchodu (command SetTexture) -> pointer + rozmery
            // do uniformu; nevalidni/nezaregistrovany handle = zadna textura
            const uint32_t* texturePixels = nullptr;
            uint32_t textureW = 0;
            uint32_t textureH = 0;

            // filtracni urovne; textura bez nich se tvari jako jednourovnova,
            // takze sampler nemusi vetvit (viz invariant u ShaderUniforms)
            static constexpr uint32_t kSingleLevelOffset[1] = { 0u };
            const uint32_t* levelOffsets = nullptr;
            uint32_t levelsU = 1;
            uint32_t levelsV = 1;

            if (ctx.texture.index < registry.textureRefs.size())
            {
                const auto& ref = registry.textureRefs[ctx.texture.index];
                if (ref.valid && ref.generation == ctx.texture.generation && ref.streamed)
                {
                    // streamovane misto: jen RIP (Chyba-23)
                    textureW = ref.width;
                    textureH = ref.height;
                    texturePixels = ref.rip.texels.data();
                    levelOffsets = ref.rip.offsets.data();
                    levelsU = ref.rip.levelsU;
                    levelsV = ref.rip.levelsV;
                }
                else if (ref.valid && ref.generation == ctx.texture.generation
                    && registry.targets.isValid(ref.target))
                {
                    Target& tex = registry.targets.get(ref.target);
                    textureW = tex.descriptor.width;
                    textureH = tex.descriptor.height;

                    if (!ref.rip.empty())
                    {
                        // souvisla tabulka urovni (uroven 0 je jeji zacatek)
                        texturePixels = ref.rip.texels.data();
                        levelOffsets = ref.rip.offsets.data();
                        levelsU = ref.rip.levelsU;
                        levelsV = ref.rip.levelsV;
                    }
                    else
                    {
                        // dynamicka textura: samplujeme primo target (zadna kopie)
                        texturePixels = tex.framebuffer;
                        levelOffsets = kSingleLevelOffset;
                    }
                }
            }

            // per-draw konstanty pro shadery (obdoba GPU uniformu) - napr. pro
            // odvozeni normalizovanych souradnic obrazovky ze stredu pixelu
            ShaderUniforms uniforms{
                1.0f / float(width),
                1.0f / float(height),
                texturePixels,
                textureW,
                textureH,
                levelOffsets,
                levelsU,
                levelsV
            };
            // smer ke svetlu ve view space (SetLight; jinak od kamery)
            ctx.lightDirectionView(uniforms.lightX, uniforms.lightY, uniforms.lightZ);
            uniforms.tint = ctx.textureTint;
            uniforms.ambient = ctx.lightAmbient;

            // statistika trojuhelniku (FrameStats.h): lokalne, do clenu jednou za draw
            uint64_t statSubmitted = 0;
            uint64_t statDrawn = 0;

            for (size_t i = 0; i + 2 < indexCount; i += 3)
            {
                uint32_t ia = indices[i];
                uint32_t ibb = indices[i + 1];
                uint32_t ic = indices[i + 2];

                // ochrana proti vadnym indexum (napr. z pokazeneho .obj):
                // scratch buffery jen rostou, takze index mimo rozsah by cetl
                // stale hodnoty drive kresleneho meshe = ticha vizualni korupce
                if (ia >= vertexCount || ibb >= vertexCount || ic >= vertexCount)
                    continue;

                ++statSubmitted;

                // Cohen-Sutherland trivialni zamitnuti: vsechny tri vrcholy za
                // TOUTEZ rovinou znamena cely trojuhelnik venku (frustum je
                // konvexni). U terenu takhle odpadne drtiva vetsina prace.
                const uint32_t ocA = vertexOutcodeBuffer[ia];
                const uint32_t ocB = vertexOutcodeBuffer[ibb];
                const uint32_t ocC = vertexOutcodeBuffer[ic];

                if ((ocA & ocB & ocC) != 0)
                    continue;

                // drateny obrys se kresli jen cely uvnitr (viz orezavaci cesta)
                if (!wiredFlag || (ocA | ocB | ocC) == 0)
                    ++statDrawn;

                // --- view-space pozice pro normálu ---
                float axv = viewPosBuffer[3 * ia];
                float ayv = viewPosBuffer[3 * ia + 1];
                float azv = viewPosBuffer[3 * ia + 2];

                float bxv = viewPosBuffer[3 * ibb];
                float byv = viewPosBuffer[3 * ibb + 1];
                float bzv = viewPosBuffer[3 * ibb + 2];

                float cxv = viewPosBuffer[3 * ic];
                float cyv = viewPosBuffer[3 * ic + 1];
                float czv = viewPosBuffer[3 * ic + 2];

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
                    float ax = floatBuffer[3 * ia];
                    float ay = floatBuffer[3 * ia + 1];
                    float az = floatBuffer[3 * ia + 2];

                    float bx = floatBuffer[3 * ibb];
                    float by = floatBuffer[3 * ibb + 1];
                    float bz = floatBuffer[3 * ibb + 2];

                    float cx = floatBuffer[3 * ic];
                    float cy = floatBuffer[3 * ic + 1];
                    float cz = floatBuffer[3 * ic + 2];

                    // vstup shaderu: geometrie + atributy (UV + 1/w pro perspektivni
                    // korekci, plocha normala, zakladni barva)
                    const TriangleInput tri{
                        ax, ay, az,
                        bx, by, bz,
                        cx, cy, cz,
                        uvs[2 * ia],  uvs[2 * ia + 1],  invWBuffer[ia],
                        uvs[2 * ibb], uvs[2 * ibb + 1], invWBuffer[ibb],
                        uvs[2 * ic],  uvs[2 * ic + 1],  invWBuffer[ic],
                        Nx, Ny, Nz,
                        color,
                        wiredFlag
                    };

                    rasterize(target, depth, tri, uniforms);
                    continue;
                }

                // --- orezavaci cesta ---
                // Drateny model si nechava stare chovani (trojuhelnik trcici
                // z frustumu se zahodi): vejir sub-trojuhelniku by nakreslil
                // i vnitrni hrany rezu, coz obrys nechce. Clipping je zatim
                // jen pro vyplnenou/texturovanou geometrii.
                if (wiredFlag)
                    continue;

                ClipVertex clipIn[3];
                {
                    const uint32_t idx[3] = { ia, ibb, ic };
                    for (uint32_t k = 0; k < 3; ++k)
                    {
                        // Clip-space pozice se PREPOCITA. Jsou to 3 mat-vec na
                        // vzacny trojuhelnik, zatimco vlastni buffer pro cely mesh
                        // by stal megabajty - rychla cesta tak neplati ani bajt.
                        const Vec4 cp = mvp * positions[idx[k]];
                        clipIn[k] = ClipVertex{ cp.x, cp.y, cp.z, cp.w,
                                                uvs[2 * idx[k]], uvs[2 * idx[k] + 1],
                                                idx[k] };
                    }
                }

                ClipVertex poly[kClipMaxVerts];
                const uint32_t polyCount = clipTriangle(clipIn, poly);
                if (polyCount < 3)
                    continue;

                // Projekce vrcholu polygonu. Puvodni vrcholy se ctou z vrcholove
                // faze (viz komentar u clipProjectable - bitova shoda se sousedem
                // brani prasklinam), generovane se projektuji az ted.
                float sx[kClipMaxVerts], sy[kClipMaxVerts], sz[kClipMaxVerts], siw[kClipMaxVerts];
                for (uint32_t k = 0; k < polyCount; ++k)
                {
                    if (poly[k].key != kClipKeyGenerated)
                    {
                        const uint32_t vi = poly[k].key;
                        sx[k] = floatBuffer[3 * vi];
                        sy[k] = floatBuffer[3 * vi + 1];
                        sz[k] = floatBuffer[3 * vi + 2];
                        siw[k] = invWBuffer[vi];
                    }
                    else
                    {
                        Vec4 p(poly[k].x, poly[k].y, poly[k].z, poly[k].w);
                        siw[k] = 1.0f / p.w;   // clipper garantuje w > kClipMinW
                        p.divideW();
                        viewportTransform(p);
                        sx[k] = p.x; sy[k] = p.y; sz[k] = p.z;
                    }
                }

                // vejir kolem vrcholu 0; vinuti resit nemusime, rasterizer si
                // obraceny smysl srovna sam pres znamenko area2
                for (uint32_t k = 0; k + 2 < polyCount; ++k)
                {
                    const uint32_t i1 = k + 1;
                    const uint32_t i2 = k + 2;

                    const TriangleInput tri{
                        sx[0],  sy[0],  sz[0],
                        sx[i1], sy[i1], sz[i1],
                        sx[i2], sy[i2], sz[i2],
                        poly[0].u,  poly[0].v,  siw[0],
                        poly[i1].u, poly[i1].v, siw[i1],
                        poly[i2].u, poly[i2].v, siw[i2],
                        Nx, Ny, Nz,
                        color,
                        wiredFlag
                    };

                    rasterize(target, depth, tri, uniforms);
                }
            }

            if (frameStatsOn)
            {
                frameStats.trianglesSubmitted += statSubmitted;
                frameStats.trianglesDrawn += statDrawn;
            }
        }



        void drawAxisImpl(const Context& ctx, const Mtx4& transform)
        {
            if (!registry.targets.isValid(ctx.framebufferHandle))
                return;
            Target& target = registry.targets.get(ctx.framebufferHandle);
            if (!target.isColorUsable()) return;   // hloubkovy target (Chyba-17)

            Mtx4 mvp = ctx.getModelViewProjection(transform);

            uint32_t x = ctx.getViewport().x;
            uint32_t y = ctx.getViewport().y;
            uint32_t width = ctx.getViewport().width;
            uint32_t height = ctx.getViewport().height;

            auto viewportTransform = [&](Vec4& v) {
                v.x = (v.x * 0.5f + 0.5f) * width + x;
                v.y = (-v.y * 0.5f + 0.5f) * height + y;
                };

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
            //    -w <= x,y,z <= w; stejny test jako per-vertex "inside" v rasterizeMesh).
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
                viewportTransform(A);
                viewportTransform(B);

                RasterizerDIB::drawLine(
                    target,
                    (int)A.x, (int)A.y,
                    (int)B.x, (int)B.y,
                    axisColors[seg]
                );
            }
        }


        inline void clearScalar(uint32_t* dst, size_t size, uint32_t color) noexcept
        {
            std::fill_n(dst, size, color);
        }

        inline void clearSSE2(uint32_t* dst, size_t size, uint32_t color) noexcept
        {
            __m128i fill = _mm_set1_epi32(color);

            size_t i = 0;
            size_t simdCount = size / 4;

            for (size_t n = 0; n < simdCount; ++n) {
                _mm_storeu_si128((__m128i*)(dst + i), fill);
                i += 4;
            }

            for (; i < size; ++i)
                dst[i] = color;
        }

        inline void clearAVX2(uint32_t* dst, size_t size, uint32_t color) noexcept
        {
            __m256i fill = _mm256_set1_epi32(color);

            size_t i = 0;
            size_t simdCount = size / 8;

            for (size_t n = 0; n < simdCount; ++n) {
                _mm256_storeu_si256((__m256i*)(dst + i), fill);
                i += 8;
            }

            for (; i < size; ++i)
                dst[i] = color;
        }

        void clearImpl(const Context& ctx) noexcept
        {
            // hloubka (kdyz je bindnuta) - vsechny pixely na far.
            // Jede pres tentyz SIMD fill jako barva: je to jen vypln 32bitovym
            // vzorem, takze se posila bitova reprezentace floatu. V Debugu je to
            // podstatne - std::fill_n nad pul milionem floatu je tam skalarni
            // smycka a stalo to ~10 FPS na 1% Low.
            if (registry.targets.isValid(ctx.depthbufferHandle))
            {
                Target& d = registry.targets.get(ctx.depthbufferHandle);
                if (d.isDepthUsable())
                {
                    clearFill(reinterpret_cast<uint32_t*>(d.depthbuffer.data()),
                        d.depthbuffer.size(), std::bit_cast<uint32_t>(kDepthFar));
                }
            }

            if (!registry.targets.isValid(ctx.framebufferHandle)) return;

            Target& target = registry.targets.get(ctx.framebufferHandle);
            if (!target.isColorUsable()) return;   // hloubkovy target (Chyba-17)
            clearFill(target.framebuffer, target.pixelCount(), ctx.clearColor.toRGBA());
        }

        // vypln souvisleho pole 32bitovym vzorem podle zvoleneho clearMode
        // (barva i hloubka - hloubka posila bitovou reprezentaci floatu)
        void clearFill(uint32_t* dst, size_t size, uint32_t pattern) noexcept
        {
            switch (clearMode)
            {
            case ClearMode::AVX2:
                if (cpuFeatures.avx2) {
                    clearAVX2(dst, size, pattern);
                    return;
                }
                [[fallthrough]];

            case ClearMode::SSE2:
                if (cpuFeatures.sse2) {
                    clearSSE2(dst, size, pattern);
                    return;
                }
                [[fallthrough]];

            case ClearMode::Scalar:
            default:
                clearScalar(dst, size, pattern);
                return;
            }
        }

        void presentImpl(TargetHandle targetHandle) noexcept
        {
            if (!registry.targets.isValid(targetHandle)) return;

            Target& target = registry.targets.get(targetHandle);
            // depth target ani textura nemaji DIB sekci/DC, neni co blitovat
            if (target.isDepth() || target.isShaderResource()) return;

            HDC targetDC = window.getHDC();
            HDC sourceDC = target.getDC();
            uint32_t width = target.descriptor.width;
            uint32_t height = target.descriptor.height;
            BitBlt(targetDC, 0, 0, width, height, sourceDC, 0, 0, SRCCOPY);
        }

        // upload geometrie do residency poli - vola se z upload walku na zacatku runLoop
        // (pri startu; kdyz dojde pamet, vyjimka projde ven)
        void meshRegisterImpl(Assets::MeshHandle h, const Geometry::Mesh& mesh)
        {
            const auto& vb = mesh.getVertexBuffer();
            const auto& ib = mesh.getIndexBuffer();

            if (registry.meshRanges.size() <= h.index)
                registry.meshRanges.resize(h.index + 1);

            MeshRangeDIB range;
            range.vertexOffset = static_cast<uint32_t>(registry.meshPositions.size());
            range.vertexCount = static_cast<uint32_t>(vb.size());
            range.indexOffset = static_cast<uint32_t>(registry.meshIndices.size());
            range.indexCount = static_cast<uint32_t>(ib.size());
            range.generation = h.generation;
            range.valid = true;

            registry.meshPositions.insert(registry.meshPositions.end(), vb.begin(), vb.end());
            registry.meshIndices.insert(registry.meshIndices.end(), ib.begin(), ib.end());

            // UV residency drzi stejne offsety jako pozice (2 floaty na vrchol);
            // mesh bez UV dostane nuly, aby rasterizace nemusela vetvit
            const auto& uv = mesh.getUVBuffer();
            if (uv.size() == vb.size() * 2)
                registry.meshUVs.insert(registry.meshUVs.end(), uv.begin(), uv.end());
            else
                registry.meshUVs.insert(registry.meshUVs.end(), vb.size() * 2, 0.0f);

            registry.meshRanges[h.index] = range;
        }

        // re-upload dat po mutaci kanonickeho meshe (dynamicke meshe - GridWave)
        // velikosti se menit nesmi - range je v polich pevne dany
        void meshUpdateImpl(Assets::MeshHandle h, const Geometry::Mesh& mesh) noexcept
        {
            if (h.index >= registry.meshRanges.size()) return;
            const MeshRangeDIB& range = registry.meshRanges[h.index];
            if (!range.valid || range.generation != h.generation) return;

            const auto& vb = mesh.getVertexBuffer();
            const auto& ib = mesh.getIndexBuffer();
            if (vb.size() != range.vertexCount || ib.size() != range.indexCount) return;

            std::copy(vb.begin(), vb.end(), registry.meshPositions.begin() + range.vertexOffset);
            std::copy(ib.begin(), ib.end(), registry.meshIndices.begin() + range.indexOffset);

            const auto& uv = mesh.getUVBuffer();
            if (uv.size() == vb.size() * 2)
                std::copy(uv.begin(), uv.end(), registry.meshUVs.begin() + size_t(range.vertexOffset) * 2);
        }

        // vytvori ShaderResource target a nahraje do nej kanonicke texely
        // (vola se z upload walku na zacatku runLoop, stejne jako meshRegisterImpl,
        // a stejne jako on pri neuspechu vyhodi vyjimku)
        void textureRegisterImpl(Assets::TextureHandle h, const Assets::TextureData& texture)
        {
            if (!texture.isValid()) return;

            if (registry.textureRefs.size() <= h.index)
                registry.textureRefs.resize(h.index + 1);

            TargetHandle t = targetCreateImpl(RenderTargetDescriptor::Texture(texture.width, texture.height));
            Target& target = registry.targets.get(t);
            std::copy(texture.pixels.begin(), texture.pixels.end(), target.framebuffer);

            auto& ref = registry.textureRefs[h.index];
            ref.target = t;
            ref.generation = h.generation;
            ref.valid = true;

            // filtracni urovne pro staticke assety; dynamicke textury (capture,
            // render-to-texture) je nemaji - po prvnim framu by lhaly.
            // Pamet: cela tabulka je ~4x zdrojovy obrazek (viz RipMap.h)
            if (!texture.dynamic)
                ref.rip = buildRipMap(texture.pixels.data(), texture.width, texture.height);
        }

        // ---- streamovane textury (DeviceBase::textureStream, Streaming-12) ----
        // Obsah mista: jen uz postavene urovne z PreparedTexture, prevzate
        // presunem (uroven 0 je obraz sam) - zadny target, kopie ani alokace;
        // stary obsah jde do retired (bez nej se uvolni). Bez noexcept:
        // misto neohlasene textureReserve zvetsi tabulku a to muze hodit
        // (chyti obal v DeviceBase).
        bool textureStreamImpl(Assets::TextureHandle h, PreparedTexture&& texture, PreparedTexture* retired)
        {
            if (!texture.data.isValid() || texture.levels.empty()) return false;

            // misto ohlasene textureReserve ma radek uz pripraveny; jinak
            // (misto bez uploadResources, testy) se tabulka zvetsi tady
            if (registry.textureRefs.size() <= h.index)
                registry.textureRefs.resize(h.index + 1);

            textureEvictImpl(h, retired);   // stary obsah do retired (nebo se uvolni)

            auto& ref = registry.textureRefs[h.index];
            ref.target = TARGET_INVALID;
            ref.generation = h.generation;
            ref.valid = true;
            ref.streamed = true;
            ref.width = texture.data.width;
            ref.height = texture.data.height;
            ref.rip = std::move(texture.levels);   // presun - zadna alokace ani kopie
            return true;
        }

        void textureReserveImpl(Assets::TextureHandle h)
        {
            if (registry.textureRefs.size() <= h.index)
                registry.textureRefs.resize(h.index + 1);
        }

        void textureEvictImpl(Assets::TextureHandle h, PreparedTexture* retired = nullptr) noexcept
        {
            if (!textureResidentImpl(h)) return;
            auto& ref = registry.textureRefs[h.index];
            if (ref.streamed) {
                if (retired) retired->levels = std::move(ref.rip);   // uvolni volajici jinde
                else ref.rip = RipLevels{};
            }
            else {
                registry.targets.remove(ref.target);
                ref.rip = RipLevels{};
            }
            // po polozkach, ne `ref = {}`: docasny TextureRef by v Debugu
            // alokoval pomocne objekty svych vektoru (Chyba-23)
            ref.target = TARGET_INVALID;
            ref.generation = 0;
            ref.valid = false;
            ref.streamed = false;
            ref.width = ref.height = 0;
            ref.rip.levelsU = ref.rip.levelsV = 0;
        }

        bool textureResidentImpl(Assets::TextureHandle h) const noexcept
        {
            if (h.index >= registry.textureRefs.size()) return false;
            const auto& ref = registry.textureRefs[h.index];
            return ref.valid && ref.generation == h.generation
                && (ref.streamed || registry.targets.isValid(ref.target));
        }

        // resolvuje TextureHandle na residency target (stejna validace jako
        // sampling v rasterizeMesh); render-to-texture: vraceny target lze
        // bindnout commandem SetFramebuffer a kreslit do nej - framebuffer
        // ShaderResource targetu ukazuje primo do texelStorage, takze dalsi
        // pruchod texturu ihned sampluje bez jakehokoli kopirovani
        TargetHandle textureTargetGetImpl(Assets::TextureHandle h) noexcept
        {
            if (h.index >= registry.textureRefs.size()) return TARGET_INVALID;
            const auto& ref = registry.textureRefs[h.index];
            if (!ref.valid || ref.generation != h.generation) return TARGET_INVALID;
            return ref.target;
        }

        // kopie barvy target -> target (konec framu: framebuffer -> capture
        // textura, panel ji sampluje pristi frame); soulad rozmeru po resize
        // okna zajistuje prehrani commandu CopyColor (DrawListSubmit.h),
        // mismatch se tise preskoci
        void targetCopyColorImpl(TargetHandle src_h, TargetHandle dst_h) noexcept
        {
            if (!registry.targets.isValid(src_h) || !registry.targets.isValid(dst_h)) return;
            Target& src = registry.targets.get(src_h);
            Target& dst = registry.targets.get(dst_h);
            if (src.isDepth() || dst.isDepth()) return;
            if (!src.framebuffer || !dst.framebuffer) return;
            if (src.descriptor.width != dst.descriptor.width
                || src.descriptor.height != dst.descriptor.height) return;

            std::memcpy(dst.framebuffer, src.framebuffer, src.pixelCount() * sizeof(uint32_t));
        }

        // vizualizace hloubky: float NDC z -> grayscale ARGB (near svetla,
        // far cerna); kernely convertDepthToGray* zijou v DeviceTargetDIB.h
        // (free funkce - testovatelne bez okna), tady jen vyber podle CPU
        void targetCopyDepthGrayImpl(TargetHandle src_h, TargetHandle dst_h) noexcept
        {
            if (!registry.targets.isValid(src_h) || !registry.targets.isValid(dst_h)) return;
            Target& src = registry.targets.get(src_h);
            Target& dst = registry.targets.get(dst_h);
            if (!src.isDepthUsable() || dst.isDepth()) return;
            if (!dst.framebuffer) return;
            if (src.pixelCount() != dst.pixelCount()
                || src.descriptor.width != dst.descriptor.width) return;

            const float* s = src.depthbuffer.data();
            uint32_t* d = dst.framebuffer;
            const size_t n = src.pixelCount();

            if (cpuFeatures.avx2)      convertDepthToGrayAVX2(s, d, n);
            else if (cpuFeatures.sse2) convertDepthToGraySSE2(s, d, n);
            else                       convertDepthToGrayScalar(s, d, n);
        }

        Context createContextImpl() noexcept {
            Context ctx;
            return ctx;
        }

        // pocitadla od posledniho frameStatsTake (pricita rasterizeMesh)
        FrameStats frameStats;

        FrameStats frameStatsTakeImpl() noexcept
        {
            const FrameStats taken = frameStats;
            frameStats = {};
            return taken;
        }

        void frameStatsResetImpl() noexcept { frameStats = FrameStats{}; }

    };

}

