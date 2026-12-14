#pragma once

// CUDA backend - CRTP protejsek DeviceDIB. Rasterizace bezi na GPU pres kernely
// v RasterizerCUDA.cu (fasada RasterizerCUDA.h), present je D2H readback do pinned
// bufferu + SetDIBitsToDevice do okna. Vsechna prace backendu jede na jednom
// non-blocking streamu -> poradi kernelu = poradi draw commandu.
//
// Vlaknovy kontrakt (zrcadli DIB): zarizeni patri jednomu vlaknu - vznik, vsechny
// targetCreate/targetResize, kresleni i zanik bezi na render vlakne (od Engine-5;
// driv vznikalo a zanikalo na hlavnim). CUDA runtime primary context je per-proces.
//
// Chybova politika: ctor hazi (fail fast pri startu - chytne try/catch v main.cpp);
// za behu chyba launch/memcpy nastavi deviceBroken a vsechny ...Impl se tise
// preskakuji (okno zamrzne na poslednim dobrem framu, ESC funguje dal).

#include "Color.h"
#include "DeviceBase.h"
#include "DeviceTargetCUDA.h"
#include "RegistryCUDA.h"
#include "RasterizerCUDA.h"
#include "RipMapDIB.h"   // host buildRipMap - urovne se stavi na CPU a nahravaji
#include "CudaUtil.h"
#include "WindowWin32.h"

#include <cuda_runtime_api.h>
#include <algorithm>   // std::copy (meshUpdate do stagingu)
#include <bit>
#include <cstring>     // memcpy (matice do kernel parametru)
#include <stdexcept>

namespace GLibpp::Render {

    // forward - kvuli pouziti friend
    template<typename D, typename T> class DeviceBase;

    class DeviceCUDA;
    class DeviceTargetCUDA;

    // Device traits - RAII device buffery (protejsek std::vector v DIB)
    template<>
    struct DeviceTraits<DeviceCUDA>
    {
        using GpuBuffer3D = CudaBuffer<float>;
        using GpuBuffer2D = CudaBuffer<float>;
        using GpuIndexBuffer = CudaBuffer<uint32_t>;
    };

    namespace internal {
        using DeviceCUDABase = DeviceBase<DeviceCUDA, DeviceTargetCUDA>;
    };

    class DeviceCUDA : public internal::DeviceCUDABase
    {
        template<typename D, typename T>
        friend class DeviceBase;   // Base ma pristup do private ...Impl()

    private:

        using Self = DeviceCUDA;
        using Base = internal::DeviceCUDABase;

        RegistryCUDA<Self> registry;

        // jeden stream pro vsechnu praci backendu - same-stream launche bezi
        // v poradi vydani, coz samo o sobe zachovava poradi draw commandu
        cudaStream_t stream = nullptr;

        // sticky chybovy stav - true => vsechny ...Impl jsou tiche no-opy
        bool deviceBroken = false;

        // per-draw scratch na GPU (vystup vertex transformu) - roste, nezmensuje se
        CudaBuffer<float> dScrPos;      // 3 floaty/vrchol
        CudaBuffer<float> dViewPos;     // 3 floaty/vrchol
        CudaBuffer<float> dInvW;        // 1/w na vrchol
        CudaBuffer<float> dClipPos;     // 4 floaty/vrchol (clip space, vstup clipperu)
        CudaBuffer<uint8_t> dOutcode;   // poloha vrcholu vuci frustumu (viz clipOutcode)

        // seznamy velkych a orezavanych trojuhelniku jednoho draw (plni a ctou
        // je kernely, viz DrawMeshParamsCUDA::largeItems) a jejich pocitadla
        CudaBuffer<uint32_t> dLargeItems;
        uint32_t* dLargeCount = nullptr;

        // statistika trojuhelniku (FrameStats.h): pocitadlo na GPU, ktere
        // pricita kCountVisible, a pinned kopie, do ktere ho present precte
        unsigned long long* dTriDrawn = nullptr;
        unsigned long long* hTriDrawn = nullptr;
        FrameStats frameStats;
        // jediny nulovy offset na GPU - protejsek kSingleLevelOffset z DIB
        // (dynamicke textury bez urovni: sampler jede na urovni 0 bez vetveni)
        uint32_t* dSingleLevelOffset = nullptr;

        // ---- staging per-instance dat davky ----
        // Obe pole se alokuji JEDNOU v konstruktoru pevnou velikosti: kdyby
        // rostla za behu, CudaBuffer::ensure by udelal cudaFree pod bezicimi
        // kernely (growth je destruktivni, viz CudaUtil.h).
        //
        // Host strana je pinned (cudaMallocHost): kopie z pageable pameti je
        // vuci hostu synchronni, takze by kazda davka vlozila stall. Pinned
        // zdroj se ale nesmi prepsat, dokud kopie nedobehla - proto prstenec,
        // ktery se nuluje az ve presentImpl po cudaStreamSynchronize (frame
        // fence). Device strana prstenec nepotrebuje (same-stream operace se
        // serializuji), ale pouziva tentyz offset kvuli symetrii.
        // POZOR: kdyby nekdo v budoucnu ten sync z presentImpl odstranil kvuli
        // prekryvu present s dalsim framem, musi se hUniforms zdvojit!
        static constexpr uint32_t kInstanceArenaSlots = 2048;   // 288 kB device + 288 kB pinned
        static constexpr uint32_t kMaxInstancesPerLaunch = 1024; // strop chunku (gridDim.y/z je 65535)
        static constexpr uint32_t kMaxBatchVertices = 262144;    // vrcholovy rozpocet scratche

        InstanceCUDA* dInstances = nullptr;   // device kopie, ze ktere ctou kernely
        InstanceCUDA* hInstances = nullptr;   // pinned staging, ktery plni host
        uint32_t instanceArenaUsed = 0;

        // stejna konvence jako DIB: NDC z v [-1,1] (GL), far = +1, mensi vyhrava
        static constexpr float kDepthFar = 1.0f;

    public:

        // jmeno backendu do titulku okna - jediny zpusob, jak z beziciho
        // programu poznat, ktery backend opravdu bezi (volba pri startu,
        // Host::runWithBackend; musi souhlasit s Host::backendName)
        static constexpr const char* kBackendName = "CUDA";


        DeviceCUDA(Platform::WindowWin32& window)
            : Base(window)
        {
            // fail fast pri startu: bez zarizeni/driveru nema CUDA backend smysl
            if (cudaSetDevice(0) != cudaSuccess)
                throw std::runtime_error("DeviceCUDA: cudaSetDevice(0) selhalo - chybi CUDA zarizeni nebo driver");
            // vynuti inicializaci primary contextu hned pri vzniku zarizeni
            if (cudaFree(nullptr) != cudaSuccess)
                throw std::runtime_error("DeviceCUDA: inicializace CUDA runtime selhala");
            if (cudaStreamCreateWithFlags(&stream, cudaStreamNonBlocking) != cudaSuccess)
                throw std::runtime_error("DeviceCUDA: cudaStreamCreateWithFlags selhalo");

            // jediny nulovy offset pro dynamicke textury (viz dSingleLevelOffset)
            void* p = nullptr;
            if (cudaMalloc(&p, sizeof(uint32_t)) == cudaSuccess) {
                dSingleLevelOffset = static_cast<uint32_t*>(p);
                const uint32_t zero = 0;
                cudaMemcpy(dSingleLevelOffset, &zero, sizeof(uint32_t), cudaMemcpyHostToDevice);
            }

            void* lc = nullptr;
            if (cudaMalloc(&lc, 2 * sizeof(uint32_t)) != cudaSuccess)   // hlavni + zalozni seznam
                throw std::runtime_error("DeviceCUDA: alokace pocitadla velkych trojuhelniku selhala");
            dLargeCount = static_cast<uint32_t*>(lc);

            void* td = nullptr;
            // nulovani na pracovnim streamu (non-blocking stream se s legacy
            // default streamem nesynchronizuje) a pockat na nej
            if (cudaMalloc(&td, sizeof(unsigned long long)) != cudaSuccess
                || cudaMemsetAsync(td, 0, sizeof(unsigned long long), stream) != cudaSuccess
                || cudaStreamSynchronize(stream) != cudaSuccess)
                throw std::runtime_error("DeviceCUDA: alokace pocitadla statistiky trojuhelniku selhala");
            dTriDrawn = static_cast<unsigned long long*>(td);
            void* th = nullptr;
            if (cudaMallocHost(&th, sizeof(unsigned long long)) != cudaSuccess)
                throw std::runtime_error("DeviceCUDA: alokace pinned pocitadla statistiky selhala");
            hTriDrawn = static_cast<unsigned long long*>(th);
            *hTriDrawn = 0;

            // areny per-instance dat - pevna velikost, alokace jen tady
            void* di = nullptr;
            if (cudaMalloc(&di, size_t(kInstanceArenaSlots) * sizeof(InstanceCUDA)) != cudaSuccess)
                throw std::runtime_error("DeviceCUDA: alokace device areny instanci selhala");
            dInstances = static_cast<InstanceCUDA*>(di);

            void* hi = nullptr;
            if (cudaMallocHost(&hi, size_t(kInstanceArenaSlots) * sizeof(InstanceCUDA)) != cudaSuccess)
                throw std::runtime_error("DeviceCUDA: alokace pinned areny instanci selhala");
            hInstances = static_cast<InstanceCUDA*>(hi);
        }

        ~DeviceCUDA()
        {
            // bezi na render vlakne po skonceni vykreslovaci smycky; pred uvolnenim
            // bufferu (dtory targetu v registry) musi byt stream idle
            if (stream) {
                cudaStreamSynchronize(stream);
                cudaStreamDestroy(stream);
            }
            for (auto& ref : registry.textureRefs) {
                if (ref.dRipTexels) cudaFree(ref.dRipTexels);
                if (ref.dRipOffsets) cudaFree(ref.dRipOffsets);
            }
            if (dSingleLevelOffset) cudaFree(dSingleLevelOffset);
            if (dLargeCount) cudaFree(dLargeCount);
            if (dTriDrawn) cudaFree(dTriDrawn);
            if (hTriDrawn) cudaFreeHost(hTriDrawn);
            if (dInstances) cudaFree(dInstances);
            if (hInstances) cudaFreeHost(hInstances);
            // zadny cudaDeviceReset - primary context uvolni proces pri exitu
        }

        DeviceCUDA(const DeviceCUDA&) = delete;
        DeviceCUDA& operator=(const DeviceCUDA&) = delete;

    private:

        // Bez noexcept: konstruktor targetu hazi pri neplatnem rozmeru a registr
        // pri nedostatku pameti. Pri startu vyjimka projde ven, za behu ji
        // chyti DeviceBase::targetResize (nebo captureTargetResize). Nepovedena alokace na GPU vyjimku
        // nehazi, target se jen oznaci jako rozbity (backlog Chyba-14).
        TargetHandle targetCreateImpl(const RenderTargetDescriptor& descriptor)
        {
            return registry.targets.add(descriptor);
        }

        TargetHandle targetResizeImpl(TargetHandle target_h, uint32_t width, uint32_t height)
        {
            if (!registry.targets.isValid(target_h)) return TARGET_INVALID;
            if (width == 0 || height == 0) return TARGET_INVALID;

            // stary buffer muze byt jeste v letu (in-flight kernely/kopie) -
            // pred destrukci targetu (reset) musi byt stream idle
            cudaStreamSynchronize(stream);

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

        // flush host stagingu do device big arrays - vola se lazy pri prvnim
        // draw po registraci/updatu; jeden souvisly H2D memcpy na pole
        bool meshesFlush() noexcept
        {
            if (!registry.meshesDirty) return true;

            const size_t posFloats = registry.stagePositions.size() * 4;
            if (!registry.dPositions.ensure(posFloats)
                || !registry.dUVs.ensure(registry.stageUVs.size())
                || !registry.dIndices.ensure(registry.stageIndices.size()))
            {
                deviceBroken = true;
                return false;
            }

            // Vec4 je {x, y, z, w} - layout kompatibilni se 4 floaty za sebou
            const bool ok =
                cudaCheck(cudaMemcpyAsync(registry.dPositions.data(),
                    reinterpret_cast<const float*>(registry.stagePositions.data()),
                    posFloats * sizeof(float), cudaMemcpyHostToDevice, stream), "mesh flush pozice")
                && cudaCheck(cudaMemcpyAsync(registry.dUVs.data(), registry.stageUVs.data(),
                    registry.stageUVs.size() * sizeof(float), cudaMemcpyHostToDevice, stream), "mesh flush UV")
                && cudaCheck(cudaMemcpyAsync(registry.dIndices.data(), registry.stageIndices.data(),
                    registry.stageIndices.size() * sizeof(uint32_t), cudaMemcpyHostToDevice, stream), "mesh flush indexy");

            if (!ok) { deviceBroken = true; return false; }
            registry.meshesDirty = false;
            return true;
        }

        // Jediny draw je davka o jedne instanci -> JEDNA cesta kodu. Cely
        // resolve (mesh range, validace targetu, meshesFlush, scratch, depth
        // compat check, bind textury) tim existuje jednou misto N-krat.
        void drawMeshImpl(const Context& ctx, Assets::MeshHandle h, const Mtx4& transform, const Color& color, bool wiredFlag) noexcept
        {
            const MeshDrawItem item{ transform, color };
            drawMeshBatchImpl(ctx, h, &item, 1u, wiredFlag);
        }

        // rezervace souvisleho useku prstence per-instance dat; kInvalidSlot
        // pri chybe. Pri preteceni v jednom framu se vynuti fence a zacne se
        // od zacatku - korektnost pred rychlosti, v praxi nenastava
        static constexpr uint32_t kInvalidSlot = 0xFFFFFFFFu;
        uint32_t instanceArenaTake(uint32_t n) noexcept
        {
            if (n > kInstanceArenaSlots) return kInvalidSlot;
            if (instanceArenaUsed + n > kInstanceArenaSlots) {
                if (!cudaCheck(cudaStreamSynchronize(stream), "fence stagingu instanci")) {
                    deviceBroken = true;
                    return kInvalidSlot;
                }
                instanceArenaUsed = 0;
            }
            const uint32_t slot = instanceArenaUsed;
            instanceArenaUsed += n;
            return slot;
        }

        // davkove kresleni z vlastni residency: N instanci tehoz meshe jednim
        // setem launchu (protejsek DIB drawMeshImpl, jen s instancni dimenzi)
        void drawMeshBatchImpl(const Context& ctx, Assets::MeshHandle h,
                               const MeshDrawItem* items, uint32_t count, bool wiredFlag) noexcept
        {
            if (deviceBroken || !items || count == 0) return;

            if (h.index >= registry.meshRanges.size()) return;
            const MeshRangeCUDA& range = registry.meshRanges[h.index];
            if (!range.valid || range.generation != h.generation) return;

            if (!registry.targets.isValid(ctx.framebufferHandle)) return;
            Target& target = registry.targets.get(ctx.framebufferHandle);
            if (target.broken || !target.d_pixels) return;

            if (!meshesFlush()) return;

            // Chunkovani: scratch je per (instance, vrchol), takze velky mesh
            // dostane mensi chunk. kMaxBatchVertices je zamerne POD kapacitou,
            // kterou dScrPos uz ma z kresleni terenu, takze davkovani obvykle
            // nealokuje nic noveho.
            const uint32_t byVerts = range.vertexCount ? (kMaxBatchVertices / range.vertexCount) : 1u;
            uint32_t chunk = byVerts < 1u ? 1u : byVerts;
            if (chunk > kMaxInstancesPerLaunch) chunk = kMaxInstancesPerLaunch;
            if (chunk > count) chunk = count;

            // scratch pro vertex transform - ensure MUSI probehnout pred tim,
            // nez se pointery ulozi do parametru (growth realokuje)
            const size_t scratchVerts = size_t(range.vertexCount) * chunk;
            if (!dScrPos.ensure(scratchVerts * 3)
                || !dViewPos.ensure(scratchVerts * 3)
                || !dInvW.ensure(scratchVerts)
                || !dClipPos.ensure(scratchVerts * 4)
                || !dOutcode.ensure(scratchVerts))
            {
                deviceBroken = true;
                return;
            }

            // seznam velkych trojuhelniku: misto pro kazdy trojuhelnik chunku.
            // Rust je destruktivni (cudaFree), proto pred nim musi byt stream
            // idle - predchozi draw ze seznamu jeste muze cist.
            const size_t largeNeed = largeListWords(range.indexCount / 3, chunk);
            if (!wiredFlag && dLargeItems.size() < largeNeed)
            {
                if (!cudaCheck(cudaStreamSynchronize(stream), "sync pred rustem seznamu velkych trojuhelniku")
                    || !dLargeItems.ensure(largeNeed))
                {
                    deviceBroken = true;
                    return;
                }
            }

            // depth target je volitelny - stejna kompatibilita jako DIB
            // (bez nej painter's order v poradi commandu)
            float* depthPtr = nullptr;
            if (registry.targets.isValid(ctx.depthbufferHandle))
            {
                Target& d = registry.targets.get(ctx.depthbufferHandle);
                if (d.isDepthUsable() && d.pixelCount() == target.pixelCount()
                    && d.descriptor.width == target.descriptor.width)
                {
                    depthPtr = d.d_depth;
                }
            }

            DrawMeshParamsCUDA p{};
            p.positions = registry.dPositions.data() + size_t(range.vertexOffset) * 4;
            p.uvs = registry.dUVs.data() + size_t(range.vertexOffset) * 2;
            p.indices = registry.dIndices.data() + range.indexOffset;
            p.vertexCount = range.vertexCount;
            p.indexCount = range.indexCount;

            p.vpX = int32_t(ctx.getViewport().x);
            p.vpY = int32_t(ctx.getViewport().y);
            p.vpW = ctx.getViewport().width;
            p.vpH = ctx.getViewport().height;

            p.colorPixels = target.d_pixels;
            p.colorW = target.descriptor.width;
            p.colorH = target.descriptor.height;
            p.depth = depthPtr;

            p.scrPos = dScrPos.data();
            p.viewPos = dViewPos.data();
            p.invW = dInvW.data();
            p.clipPos = dClipPos.data();
            p.outcode = dOutcode.data();
            p.largeCount = dLargeCount;
            p.largeItems = dLargeItems.data();

            p.shaderId = uint8_t(ctx.fragmentShader);

            // bindnuta textura pruchodu (SetTexture) -> device pointery do
            // uniformu; stejna validace jako DIB rasterizeMesh (index +
            // generace + validni target), nevalidni = fallback barva
            if (ctx.texture.index < registry.textureRefs.size())
            {
                const auto& ref = registry.textureRefs[ctx.texture.index];
                if (ref.valid && ref.generation == ctx.texture.generation
                    && registry.targets.isValid(ref.target))
                {
                    Target& tex = registry.targets.get(ref.target);
                    if (!tex.broken && tex.d_pixels)
                    {
                        p.textureW = tex.descriptor.width;
                        p.textureH = tex.descriptor.height;

                        if (ref.dRipTexels && ref.dRipOffsets)
                        {
                            // staticka textura: souvisla tabulka urovni na GPU
                            p.texture = ref.dRipTexels;
                            p.levelOffsets = ref.dRipOffsets;
                            p.levelsU = ref.levelsU;
                            p.levelsV = ref.levelsV;
                        }
                        else
                        {
                            // dynamicka textura: sampluje se primo target
                            // (zadna kopie - render-to-texture zdarma)
                            p.texture = tex.d_pixels;
                            p.levelOffsets = dSingleLevelOffset;
                            p.levelsU = 1;
                            p.levelsV = 1;
                        }
                    }
                }
            }

            p.wireframe = wiredFlag;

            // smer ke svetlu ve view space (SetLight; jinak od kamery)
            ctx.lightDirectionView(p.lightX, p.lightY, p.lightZ);

            // statistika: odeslane trojuhelniky zna hostitel, vykreslene
            // spocita GPU (kCountVisible) a present je precte
            if (frameStatsOn)
            {
                p.triDrawn = dTriDrawn;
                frameStats.trianglesSubmitted += uint64_t(range.indexCount / 3) * count;
            }

            // po chuncich: naplnit pinned staging, jednim H2D poslat na GPU
            // a spustit set launchu s instancni dimenzi
            for (uint32_t base = 0; base < count; base += chunk)
            {
                const uint32_t n = (count - base < chunk) ? (count - base) : chunk;

                const uint32_t slot = instanceArenaTake(n);
                if (slot == kInvalidSlot) return;

                for (uint32_t i = 0; i < n; ++i)
                {
                    const MeshDrawItem& item = items[base + i];
                    InstanceCUDA& dst = hInstances[slot + i];

                    const Mtx4 mvp = ctx.getModelViewProjection(item.transform);
                    const Mtx4 mv = ctx.getModelView(item.transform);
                    std::memcpy(dst.mvp, mvp.getRawData(), sizeof(dst.mvp));
                    std::memcpy(dst.mv, mv.getRawData(), sizeof(dst.mv));
                    dst.colorARGB = item.color.toRGBA();
                }

                if (!cudaCheck(cudaMemcpyAsync(dInstances + slot, hInstances + slot,
                        size_t(n) * sizeof(InstanceCUDA), cudaMemcpyHostToDevice, stream),
                        "upload instanci davky"))
                {
                    deviceBroken = true;
                    return;
                }

                p.instances = dInstances + slot;
                p.instanceCount = n;

                cudaLaunchDrawMesh(stream, p);
            }
        }

        // orizne homogenni usecku AB rovinou v clip space (uvnitr = dot >= 0);
        // stejna logika jako DeviceDIB::clipSegmentWithPlane
        static bool clipSegmentWithPlane(Vec4& A, Vec4& B, const Vec4& plane) noexcept
        {
            const float ra = plane.x * A.x + plane.y * A.y + plane.z * A.z + plane.w * A.w;
            const float rb = plane.x * B.x + plane.y * B.y + plane.z * B.z + plane.w * B.w;

            if (ra < 0.0f && rb < 0.0f) return false;
            if (ra >= 0.0f && rb >= 0.0f) return true;

            const float t = ra / (ra - rb);
            const Vec4 P = A + (B - A) * t;
            if (ra < 0.0f) A = P; else B = P;
            return true;
        }

        // osy: host dela MVP + clip v clip space + viewport (stejne jako DIB),
        // kernel jen Bresenham; cary hloubku ignoruji (debug overlay)
        void drawAxisImpl(const Context& ctx, const Mtx4& transform)
        {
            if (deviceBroken) return;
            if (!registry.targets.isValid(ctx.framebufferHandle)) return;
            Target& target = registry.targets.get(ctx.framebufferHandle);
            if (target.broken || !target.d_pixels) return;

            const Mtx4 mvp = ctx.getModelViewProjection(transform);

            const uint32_t x = ctx.getViewport().x;
            const uint32_t y = ctx.getViewport().y;
            const uint32_t width = ctx.getViewport().width;
            const uint32_t height = ctx.getViewport().height;

            auto viewportTransform = [&](Vec4& v) {
                v.x = (v.x * 0.5f + 0.5f) * width + x;
                v.y = (-v.y * 0.5f + 0.5f) * height + y;
            };

            Vec4 axisVerts[6] = {
                {0,0,0,1}, {1,0,0,1},   // osa X
                {0,0,0,1}, {0,1,0,1},   // osa Y
                {0,0,0,1}, {0,0,1,1}    // osa Z
            };
            for (int i = 0; i < 6; i++)
                axisVerts[i] = mvp * axisVerts[i];

            // clip proti vsem 6 rovinam frustumu (near garantuje w > 0 pred
            // divideW, x/y roviny drzi Bresenham uvnitr viewportu - jako DIB)
            const Vec4 frustumPlanes[6] = {
                { 1.0f,  0.0f,  0.0f, 1.0f },
                {-1.0f,  0.0f,  0.0f, 1.0f },
                { 0.0f,  1.0f,  0.0f, 1.0f },
                { 0.0f, -1.0f,  0.0f, 1.0f },
                { 0.0f,  0.0f,  1.0f, 1.0f },
                { 0.0f,  0.0f, -1.0f, 1.0f },
            };

            const uint32_t axisColors[3] = { 0xFFFF0000, 0xFF00FF00, 0xFF0000FF }; // X, Y, Z

            LinesParamsCUDA lines{};
            lines.colorPixels = target.d_pixels;
            lines.w = target.descriptor.width;
            lines.h = target.descriptor.height;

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

                A.divideW();
                B.divideW();
                viewportTransform(A);
                viewportTransform(B);

                LineSegCUDA& s = lines.segs[lines.count++];
                s.x0 = int(A.x); s.y0 = int(A.y);
                s.x1 = int(B.x); s.y1 = int(B.y);
                s.color = axisColors[seg];
            }

            cudaLaunchLines(stream, lines);
        }

        void clearImpl(const Context& ctx) noexcept
        {
            if (deviceBroken) return;

            // hloubka (kdyz je bindnuta) - vsechny pixely na far (bitovy vzor floatu)
            if (registry.targets.isValid(ctx.depthbufferHandle))
            {
                Target& d = registry.targets.get(ctx.depthbufferHandle);
                if (d.isDepthUsable())
                {
                    cudaLaunchFill32(stream, reinterpret_cast<uint32_t*>(d.d_depth),
                        d.pixelCount(), std::bit_cast<uint32_t>(kDepthFar));
                }
            }

            if (!registry.targets.isValid(ctx.framebufferHandle)) return;

            Target& target = registry.targets.get(ctx.framebufferHandle);
            if (target.broken || !target.d_pixels) return;
            cudaLaunchFill32(stream, target.d_pixels, target.pixelCount(), ctx.clearColor.toRGBA());
        }

        void presentImpl(TargetHandle targetHandle) noexcept
        {
            if (deviceBroken) return;
            if (!registry.targets.isValid(targetHandle)) return;

            Target& target = registry.targets.get(targetHandle);
            // depth target ani textura nemaji present cestu
            if (target.isDepth() || target.isShaderResource()) return;
            if (target.broken || !target.d_pixels || !target.h_present) return;

            const uint32_t width = target.descriptor.width;
            const uint32_t height = target.descriptor.height;
            const size_t bytes = target.pixelCount() * sizeof(uint32_t);

            // D2H readback + JEDINA tvrda synchronizace za frame - slouzi zaroven
            // jako frame fence (meshUpdate/capture kopie framu N jsou po ni hotove)
            // a jako sber chyb ze vsech asynchronnich launchu
            if (!cudaCheck(cudaMemcpyAsync(target.h_present, target.d_pixels, bytes,
                cudaMemcpyDeviceToHost, stream), "present memcpy D2H")) { deviceBroken = true; return; }
            // pocitadlo vykreslenych trojuhelniku se precte a vynuluje v teze
            // synchronizaci - zadne cekani navic
            if (frameStatsOn)
            {
                if (!cudaCheck(cudaMemcpyAsync(hTriDrawn, dTriDrawn, sizeof(unsigned long long),
                        cudaMemcpyDeviceToHost, stream), "statistika: cteni pocitadla")
                    || !cudaCheck(cudaMemsetAsync(dTriDrawn, 0, sizeof(unsigned long long), stream),
                        "statistika: nulovani pocitadla"))
                { deviceBroken = true; return; }
            }
            if (!cudaCheck(cudaStreamSynchronize(stream), "present sync")) { deviceBroken = true; return; }
            if (frameStatsOn) frameStats.trianglesDrawn += *hTriDrawn;

            // Frame fence probehla, takze zadna kopie uz z pinned areny necte -
            // prstenec per-instance dat se muze bezpecne nulovat. Tenhle sync je
            // JEDINY duvod, proc arena nemusi byt zdvojena (viz komentar u ni).
            instanceArenaUsed = 0;

            HDC targetDC = window.getHDC();
            SetDIBitsToDevice(targetDC, 0, 0, width, height, 0, 0, 0, height,
                target.h_present, &target.bmi, DIB_RGB_COLORS);
        }

        FrameStats frameStatsTakeImpl() noexcept
        {
            const FrameStats taken = frameStats;
            frameStats = {};
            return taken;
        }

        // zmena zapnuti: zahodit host cast i to, co uz napocitalo GPU
        // (present pocitadlo cte a nuluje jen se zapnutou statistikou)
        void frameStatsResetImpl() noexcept
        {
            frameStats = FrameStats{};
            if (deviceBroken || !dTriDrawn) return;
            if (!cudaCheck(cudaMemsetAsync(dTriDrawn, 0, sizeof(unsigned long long), stream),
                    "statistika: nulovani pocitadla pri prepnuti"))
                deviceBroken = true;
        }

        Context createContextImpl() noexcept {
            Context ctx;
            return ctx;
        }

        // upload geometrie do host stagingu (stejny append-only layout jako DIB);
        // na GPU se flushuje lazy pri prvnim drawMesh (viz meshesFlush);
        // pri startu - kdyz dojde pamet, vyjimka projde ven
        void meshRegisterImpl(Assets::MeshHandle h, const Geometry::Mesh& mesh)
        {
            const auto& vb = mesh.getVertexBuffer();
            const auto& ib = mesh.getIndexBuffer();

            if (registry.meshRanges.size() <= h.index)
                registry.meshRanges.resize(h.index + 1);

            MeshRangeCUDA range;
            range.vertexOffset = static_cast<uint32_t>(registry.stagePositions.size());
            range.vertexCount = static_cast<uint32_t>(vb.size());
            range.indexOffset = static_cast<uint32_t>(registry.stageIndices.size());
            range.indexCount = static_cast<uint32_t>(ib.size());
            range.generation = h.generation;
            range.valid = true;

            registry.stagePositions.insert(registry.stagePositions.end(), vb.begin(), vb.end());
            registry.stageIndices.insert(registry.stageIndices.end(), ib.begin(), ib.end());

            // UV drzi stejne offsety jako pozice (2 floaty/vrchol, nuly bez UV)
            const auto& uv = mesh.getUVBuffer();
            if (uv.size() == vb.size() * 2)
                registry.stageUVs.insert(registry.stageUVs.end(), uv.begin(), uv.end());
            else
                registry.stageUVs.insert(registry.stageUVs.end(), vb.size() * 2, 0.0f);

            registry.meshRanges[h.index] = range;
            registry.meshesDirty = true;
        }

        // re-upload dat po mutaci kanonickeho meshe (dynamicke meshe - GridWave);
        // velikosti se menit nesmi - range je v polich pevne dany (jako DIB).
        // Aktualizuje se staging (host kopie zustava koherentni) a kdyz uz device
        // pole existuji, kopiruji se jen dotcene range (H2D z pageable pameti je
        // vuci hostu synchronni, staging lze hned dal mutovat)
        void meshUpdateImpl(Assets::MeshHandle h, const Geometry::Mesh& mesh) noexcept
        {
            if (deviceBroken) return;
            if (h.index >= registry.meshRanges.size()) return;
            const MeshRangeCUDA& range = registry.meshRanges[h.index];
            if (!range.valid || range.generation != h.generation) return;

            const auto& vb = mesh.getVertexBuffer();
            const auto& ib = mesh.getIndexBuffer();
            if (vb.size() != range.vertexCount || ib.size() != range.indexCount) return;

            std::copy(vb.begin(), vb.end(), registry.stagePositions.begin() + range.vertexOffset);
            std::copy(ib.begin(), ib.end(), registry.stageIndices.begin() + range.indexOffset);

            const auto& uv = mesh.getUVBuffer();
            const bool hasUV = uv.size() == vb.size() * 2;
            if (hasUV)
                std::copy(uv.begin(), uv.end(), registry.stageUVs.begin() + size_t(range.vertexOffset) * 2);

            // pred prvnim flushem staci dirty staging; po nem per-range kopie
            if (registry.meshesDirty || !registry.dPositions.data()) {
                registry.meshesDirty = true;
                return;
            }

            const bool ok =
                cudaCheck(cudaMemcpyAsync(
                    registry.dPositions.data() + size_t(range.vertexOffset) * 4,
                    reinterpret_cast<const float*>(registry.stagePositions.data() + range.vertexOffset),
                    size_t(range.vertexCount) * 4 * sizeof(float), cudaMemcpyHostToDevice, stream), "meshUpdate pozice")
                && cudaCheck(cudaMemcpyAsync(
                    registry.dIndices.data() + range.indexOffset,
                    registry.stageIndices.data() + range.indexOffset,
                    size_t(range.indexCount) * sizeof(uint32_t), cudaMemcpyHostToDevice, stream), "meshUpdate indexy")
                && (!hasUV || cudaCheck(cudaMemcpyAsync(
                    registry.dUVs.data() + size_t(range.vertexOffset) * 2,
                    registry.stageUVs.data() + size_t(range.vertexOffset) * 2,
                    size_t(range.vertexCount) * 2 * sizeof(float), cudaMemcpyHostToDevice, stream), "meshUpdate UV"));

            if (!ok) deviceBroken = true;
        }

        // vytvori ShaderResource target a nahraje kanonicke texely na GPU;
        // staticke textury dostanou RIP urovne (host buildRipMap + upload),
        // dynamicke ne - po prvnim framu by lhaly (stejne pravidlo jako DIB).
        // Pri startu - kdyz dojde pamet, vyjimka projde ven.
        void textureRegisterImpl(Assets::TextureHandle h, const Assets::TextureData& texture)
        {
            if (deviceBroken) return;
            if (!texture.isValid()) return;

            if (registry.textureRefs.size() <= h.index)
                registry.textureRefs.resize(h.index + 1);

            TargetHandle t = targetCreateImpl(RenderTargetDescriptor::Texture(texture.width, texture.height));
            Target& target = registry.targets.get(t);
            if (target.broken || !target.d_pixels) return;

            if (!cudaCheck(cudaMemcpyAsync(target.d_pixels, texture.pixels.data(),
                texture.pixels.size() * sizeof(uint32_t), cudaMemcpyHostToDevice, stream),
                "textura upload")) { deviceBroken = true; return; }

            auto& ref = registry.textureRefs[h.index];
            ref.target = t;
            ref.generation = h.generation;
            ref.valid = true;

            if (!texture.dynamic)
            {
                // urovne se stavi stavajicim host buildRipMap a nahravaji
                // jako jedno souvisle pole + tabulka offsetu (pamet ~4x zdroj)
                const RipLevels rip = buildRipMap(texture.pixels.data(), texture.width, texture.height);
                if (rip.empty()) return;

                void* pt = nullptr;
                void* po = nullptr;
                if (!cudaCheck(cudaMalloc(&pt, rip.texels.size() * sizeof(uint32_t)), "RIP texely cudaMalloc")
                    || !cudaCheck(cudaMalloc(&po, rip.offsets.size() * sizeof(uint32_t)), "RIP offsety cudaMalloc"))
                {
                    if (pt) cudaFree(pt);
                    return; // bez urovni - sampler pojede na urovni 0 targetu
                }

                // synchronni kopie: rip je lokalni promenna, async by cetla
                // uvolnenou pamet
                const bool ok =
                    cudaCheck(cudaMemcpy(pt, rip.texels.data(),
                        rip.texels.size() * sizeof(uint32_t), cudaMemcpyHostToDevice), "RIP texely upload")
                    && cudaCheck(cudaMemcpy(po, rip.offsets.data(),
                        rip.offsets.size() * sizeof(uint32_t), cudaMemcpyHostToDevice), "RIP offsety upload");
                if (!ok) { cudaFree(pt); cudaFree(po); return; }

                ref.dRipTexels = static_cast<uint32_t*>(pt);
                ref.dRipOffsets = static_cast<uint32_t*>(po);
                ref.levelsU = rip.levelsU;
                ref.levelsV = rip.levelsV;
            }
        }

        // resolvuje TextureHandle na residency target (protejsek DIB) -
        // umoznuje capture kopie a render-to-texture pres SetFramebuffer
        TargetHandle textureTargetGetImpl(Assets::TextureHandle h) noexcept
        {
            if (h.index >= registry.textureRefs.size()) return TARGET_INVALID;
            const auto& ref = registry.textureRefs[h.index];
            if (!ref.valid || ref.generation != h.generation) return TARGET_INVALID;
            return ref.target;
        }

        // kopie barvy target -> target (konec framu: framebuffer -> capture
        // textura); stejne guardy jako DIB, kopie je D2D na streamu -
        // sampling pristiho framu je stream-ordered, zadny sync neni potreba
        void targetCopyColorImpl(TargetHandle src_h, TargetHandle dst_h) noexcept
        {
            if (deviceBroken) return;
            if (!registry.targets.isValid(src_h) || !registry.targets.isValid(dst_h)) return;
            Target& src = registry.targets.get(src_h);
            Target& dst = registry.targets.get(dst_h);
            if (src.isDepth() || dst.isDepth()) return;
            if (src.broken || dst.broken || !src.d_pixels || !dst.d_pixels) return;
            if (src.descriptor.width != dst.descriptor.width
                || src.descriptor.height != dst.descriptor.height) return;

            if (!cudaCheck(cudaMemcpyAsync(dst.d_pixels, src.d_pixels,
                src.pixelCount() * sizeof(uint32_t), cudaMemcpyDeviceToDevice, stream),
                "targetCopyColor D2D")) deviceBroken = true;
        }

        // vizualizace hloubky: float NDC z -> grayscale ARGB kernelem
        // kDepthToGray (stejny vzorec jako convertDepthToGray* v DIB)
        void targetCopyDepthGrayImpl(TargetHandle src_h, TargetHandle dst_h) noexcept
        {
            if (deviceBroken) return;
            if (!registry.targets.isValid(src_h) || !registry.targets.isValid(dst_h)) return;
            Target& src = registry.targets.get(src_h);
            Target& dst = registry.targets.get(dst_h);
            if (!src.isDepthUsable() || dst.isDepth()) return;
            if (dst.broken || !dst.d_pixels) return;
            if (src.pixelCount() != dst.pixelCount()
                || src.descriptor.width != dst.descriptor.width) return;

            cudaLaunchDepthToGray(stream, src.d_depth, dst.d_pixels, src.pixelCount());
        }

    };

}
