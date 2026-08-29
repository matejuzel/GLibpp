#pragma once

// CUDA backend - CRTP protejsek DeviceDIB. Rasterizace bezi na GPU pres kernely
// v RasterizerCUDA.cu (fasada RasterizerCUDA.h), present je D2H readback do pinned
// bufferu + SetDIBitsToDevice do okna. Vsechna prace backendu jede na jednom
// non-blocking streamu -> poradi kernelu = poradi draw commandu.
//
// Vlaknovy kontrakt (zrcadli DIB): ctor + prvni targetCreate/targetResize na hlavnim
// vlakne, kresleni na render vlakne, destrukce na hlavnim vlakne po joinu render
// vlakna. CUDA runtime primary context je per-proces, takze to je legalni.
//
// Chybova politika: ctor hazi (fail fast pri startu - chytne try/catch v main.cpp);
// za behu chyba launch/memcpy nastavi deviceBroken a vsechny ...Impl se tise
// preskakuji (okno zamrzne na poslednim dobrem framu, ESC funguje dal).

#include "Color.h"
#include "DeviceBase.h"
#include "DeviceTargetCUDA.h"
#include "RegistryCUDA.h"
#include "RasterizerCUDA.h"
#include "CudaUtil.h"
#include "WindowWin32.h"

#include <cuda_runtime_api.h>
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
        CudaBuffer<uint8_t> dValid;     // frustum flag na vrchol

        // stejna konvence jako DIB: NDC z v [-1,1] (GL), far = +1, mensi vyhrava
        static constexpr float kDepthFar = 1.0f;

    public:

        DeviceCUDA(Platform::WindowWin32& window)
            : Base(window)
        {
            // fail fast pri startu: bez zarizeni/driveru nema CUDA backend smysl
            if (cudaSetDevice(0) != cudaSuccess)
                throw std::runtime_error("DeviceCUDA: cudaSetDevice(0) selhalo - chybi CUDA zarizeni nebo driver");
            // vynuti inicializaci primary contextu uz na hlavnim vlakne
            if (cudaFree(nullptr) != cudaSuccess)
                throw std::runtime_error("DeviceCUDA: inicializace CUDA runtime selhala");
            if (cudaStreamCreateWithFlags(&stream, cudaStreamNonBlocking) != cudaSuccess)
                throw std::runtime_error("DeviceCUDA: cudaStreamCreateWithFlags selhalo");
        }

        ~DeviceCUDA()
        {
            // bezi na hlavnim vlakne po joinu render vlakna; pred uvolnenim
            // bufferu (dtory targetu v registry) musi byt stream idle
            if (stream) {
                cudaStreamSynchronize(stream);
                cudaStreamDestroy(stream);
            }
            // zadny cudaDeviceReset - primary context uvolni proces pri exitu
        }

        DeviceCUDA(const DeviceCUDA&) = delete;
        DeviceCUDA& operator=(const DeviceCUDA&) = delete;

    private:

        TargetHandle targetCreateImpl(const RenderTargetDescriptor& descriptor) noexcept
        {
            return registry.targets.add(descriptor);
        }

        TargetHandle targetResizeImpl(TargetHandle target_h, uint32_t width, uint32_t height) noexcept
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

        // handle-based kresleni z vlastni residency (protejsek DIB drawMeshImpl);
        // wireframe pribyde s dalsim milnikem - zatim se tise preskakuje
        void drawMeshImpl(const Context& ctx, Assets::MeshHandle h, const Mtx4& transform, const Color& color, bool wiredFlag) noexcept
        {
            if (deviceBroken) return;
            if (wiredFlag) return; // TODO milnik wireframe

            if (h.index >= registry.meshRanges.size()) return;
            const MeshRangeCUDA& range = registry.meshRanges[h.index];
            if (!range.valid || range.generation != h.generation) return;

            if (!registry.targets.isValid(ctx.framebufferHandle)) return;
            Target& target = registry.targets.get(ctx.framebufferHandle);
            if (target.broken || !target.d_pixels) return;

            if (!meshesFlush()) return;

            // scratch pro vertex transform
            if (!dScrPos.ensure(size_t(range.vertexCount) * 3)
                || !dViewPos.ensure(size_t(range.vertexCount) * 3)
                || !dInvW.ensure(range.vertexCount)
                || !dValid.ensure(range.vertexCount))
            {
                deviceBroken = true;
                return;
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

            const Mtx4 mvp = ctx.getModelViewProjection(transform);
            const Mtx4 mv = ctx.getModelView(transform);
            std::memcpy(p.mvp, mvp.getRawData(), sizeof(p.mvp));
            std::memcpy(p.mv, mv.getRawData(), sizeof(p.mv));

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
            p.valid = dValid.data();

            p.shaderId = uint8_t(ctx.fragmentShader);
            p.colorARGB = color.toRGBA();

            // textura pribyde s milnikem textury - zatim fallback barva instance
            p.texture = nullptr;

            cudaLaunchDrawMesh(stream, p);
        }

        // osy pribydou s milnikem wireframe
        void drawAxisImpl(const Context& ctx, const Mtx4& transform)
        {
            (void)ctx; (void)transform;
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
            if (!cudaCheck(cudaStreamSynchronize(stream), "present sync")) { deviceBroken = true; return; }

            HDC targetDC = window.getHDC();
            SetDIBitsToDevice(targetDC, 0, 0, width, height, 0, 0, 0, height,
                target.h_present, &target.bmi, DIB_RGB_COLORS);
        }

        Context createContextImpl() noexcept {
            Context ctx;
            return ctx;
        }

        // upload geometrie do host stagingu (stejny append-only layout jako DIB);
        // na GPU se flushuje lazy pri prvnim drawMesh (viz meshesFlush)
        void meshRegisterImpl(Assets::MeshHandle h, const Geometry::Mesh& mesh) noexcept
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

        // meshUpdate/textureRegister/textureTargetGet/targetCopyColor/
        // targetCopyDepthGray zatim dedi no-op defaulty z DeviceBase - pribydou
        // s milniky wireframe/textury/capture

    };

}
