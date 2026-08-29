#pragma once


#include "StableRegistry.h"
#include "Mesh.h"
#include "ResourceHandles.h"
#include "TextureData.h"
#include "Color.h"
#include "Mtx4.h"

#include <cstdint>
#include <type_traits>

namespace GLibpp::Render {

    // Jedna instance davky: presne to, co se v ramci jednoho meshe lisi draw
    // od drawu. Vse ostatni (geometrie, shader, textura, targety, viewport)
    // je pro celou davku spolecne, a proto zustava v parametrech volani.
    //
    // Jeden prolozeny struct misto dvou paralelnich poli: dve pole by nesla
    // nevynutitelny invariant "obe maji count prvku", zatimco jeden ukazatel
    // a jeden pocet zadny takovy invariant nemaji. Odpovida to i zdejsimu
    // zvyku (Geometry::MeshInstance, LinesParamsCUDA::segs[]).
    struct MeshDrawItem {
        Mtx4 transform = Mtx4::Identity();
        Color color = Color::Grayscale(0.3f);   // Color nema default ctor -> NSDMI nutne
    };

    static_assert(std::is_trivially_copyable_v<MeshDrawItem>,
        "polozka davky musi zustat trivialne kopirovatelna - zadne pointery/vlastnictvi");

    // trails - cpp koncept pro predavani informaci o typu (compile-time)
    // potreba, aby DeviceBase mohl deklarovat VertexBuffer (a dalsi) jako sablonu a kazdy backend tyto typy musel poskytovat
    template<typename Device>
    struct DeviceTraits;

    /** CLASS DeviceBase
     * CRTP — Curiously Recurring Template Pattern (v podstate compile-time polymorfizmus)
     * Base trida definuje rozhrani, ktere kazdy backend "DerivedDevice" musi implementovat
     */
    template <typename DerivedDevice, typename DerivedTarget>
    class DeviceBase
    {

    protected:
        Platform::WindowWin32& window;

    public:

        using Context = DeviceContext<DerivedDevice>;
        using Target = DerivedTarget;

        using TargetRegistry = Core::StableRegistry<Target>;
        using TargetHandle = typename TargetRegistry::Handle;
        static constexpr TargetHandle TARGET_INVALID = TargetRegistry::INVALID;


        // typy pro buffery
        using PositionBuffer = typename DeviceTraits<DerivedDevice>::GpuBuffer3D;
        using VectorBuffer = typename DeviceTraits<DerivedDevice>::GpuBuffer3D;
        using UVBuffer = typename DeviceTraits<DerivedDevice>::GpuBuffer2D;
        using IndexBuffer = typename DeviceTraits<DerivedDevice>::GpuIndexBuffer;

        DeviceBase(Platform::WindowWin32& window) : window(window) {}
        ~DeviceBase() = default;

		Platform::WindowWin32& getWindow() const noexcept { return window; }

        TargetHandle targetCreate(const RenderTargetDescriptor& descriptor) noexcept
        {
            return static_cast<DerivedDevice*>(this)->targetCreateImpl(descriptor);
		}

        TargetHandle targetResize(TargetHandle target_h, uint32_t width, uint32_t height) noexcept
        {
            return static_cast<DerivedDevice*>(this)->targetResizeImpl(target_h, width, height);
        }

        Target& targetGet(TargetHandle targetHandle)
        {
            return static_cast<DerivedDevice*>(this)->targetGetImpl(targetHandle);
		}
        
        // handle-based kresleni - backend cerpa z vlastni residency (identita = MeshHandle);
        // nevalidni/nezaregistrovany handle se tise preskoci
        void drawMesh(const Context& ctx, Assets::MeshHandle h, const Mtx4& transform, const Color& color = Color::Grayscale(0.3f), bool wiredFlag = false) noexcept
        {
            static_cast<DerivedDevice*>(this)->drawMeshImpl(ctx, h, transform, color, wiredFlag);
        }

        // davkove kresleni: N instanci TEHOZ meshe se shodnym stavem pruchodu
        // (shader, textura, targety, viewport) jednim volanim backendu. Vznika
        // slucovanim souvisleho runu DrawMesh commandu v submit fazi, takze
        // nikdy neprekroci state command a poradi pruchodu zustava zachovane.
        //
        // Poradi UVNITR davky neni definovane - slucuji se jen vyplnene
        // trojuhelniky s bindnutou hloubkou, kde o viditelnosti rozhoduje
        // depth buffer, ne poradi kresleni.
        void drawMeshBatch(const Context& ctx, Assets::MeshHandle h,
                           const MeshDrawItem* items, uint32_t count,
                           bool wiredFlag = false) noexcept
        {
            static_cast<DerivedDevice*>(this)->drawMeshBatchImpl(ctx, h, items, count, wiredFlag);
        }

        void drawAxis(const Context& ctx, const Mtx4& transform)
        {
            static_cast<DerivedDevice*>(this)->drawAxisImpl(ctx, transform);
        }

        void clear(const Context& ctx) noexcept
        {
            static_cast<DerivedDevice*>(this)->clearImpl(ctx);
        }

        void present(TargetHandle targetHandle) noexcept
        {
            static_cast<DerivedDevice*>(this)->presentImpl(targetHandle);
        }

        // registrace geometrie v backendu - identita = MeshHandle (razi ho ResourceManager)
        // backend si pod handlem uklada vlastni residency (kopie ve velkych polich, offsety, VBO, ...)
        // vola se z upload walku na zacatku runLoop (render vlakno - u GL tu bude aktivni context)
        void meshRegister(Assets::MeshHandle h, const Geometry::Mesh& mesh) noexcept
        {
            static_cast<DerivedDevice*>(this)->meshRegisterImpl(h, mesh);
        }

        // notifikace o zmene dat meshe (dynamicke meshe, napr. GridWave) - backend si obnovi svou kopii
        void meshUpdate(Assets::MeshHandle h, const Geometry::Mesh& mesh) noexcept
        {
            static_cast<DerivedDevice*>(this)->meshUpdateImpl(h, mesh);
        }

        // registrace textury v backendu - identita = TextureHandle; backend si pod
        // handlem vytvori vlastni residency (DIB: ShaderResource target, GL: texturu)
        // vola se z upload walku na zacatku runLoop, stejne jako meshRegister
        void textureRegister(Assets::TextureHandle h, const Assets::TextureData& texture) noexcept
        {
            static_cast<DerivedDevice*>(this)->textureRegisterImpl(h, texture);
        }

        // residency target textury (DIB: ShaderResource target, GL: textura FBO
        // attachmentu) - umoznuje bindnout texturu jako framebuffer commandem
        // SetFramebuffer a kreslit do ni (render-to-texture);
        // INVALID = textura nezaregistrovana / backend render-to-texture neumi
        TargetHandle textureTargetGet(Assets::TextureHandle h) noexcept
        {
            return static_cast<DerivedDevice*>(this)->textureTargetGetImpl(h);
        }

        // kopie barevneho obsahu targetu (napr. framebuffer -> capture textura
        // na konci framu; GL: glCopyTexSubImage/blit); nekompatibilni rozmery
        // nebo nevalidni handly se tise preskoci
        void targetCopyColor(TargetHandle src, TargetHandle dst) noexcept
        {
            static_cast<DerivedDevice*>(this)->targetCopyColorImpl(src, dst);
        }

        // vizualizace hloubky: depth target (float) -> barevny target jako
        // grayscale (near svetla, far cerna); konverzi formatu dela backend
        void targetCopyDepthGray(TargetHandle src, TargetHandle dst) noexcept
        {
            static_cast<DerivedDevice*>(this)->targetCopyDepthGrayImpl(src, dst);
        }

        Context createContext() noexcept {
            return static_cast<DerivedDevice*>(this)->createContextImpl();
        }

    protected:

        // default no-op - backend, ktery zadnou vlastni residency nepotrebuje, nic neimplementuje
        void meshRegisterImpl(Assets::MeshHandle, const Geometry::Mesh&) noexcept {}
        void meshUpdateImpl(Assets::MeshHandle, const Geometry::Mesh&) noexcept {}
        void textureRegisterImpl(Assets::TextureHandle, const Assets::TextureData&) noexcept {}
        TargetHandle textureTargetGetImpl(Assets::TextureHandle) noexcept { return TARGET_INVALID; }
        void targetCopyColorImpl(TargetHandle, TargetHandle) noexcept {}
        void targetCopyDepthGrayImpl(TargetHandle, TargetHandle) noexcept {}

        // default: davka se rozpadne na N samostatnych drawMeshImpl volani.
        // Backend, ktery instancovani neumi (DIB), tim nepotrebuje ZADNOU
        // zmenu a chova se presne jako drive - stejny vzor jako no-op
        // meshRegisterImpl vyse. Volani privatniho drawMeshImpl je legalni,
        // protoze oba backendy deklaruji DeviceBase jako friend.
        void drawMeshBatchImpl(const Context& ctx, Assets::MeshHandle h,
                               const MeshDrawItem* items, uint32_t count,
                               bool wiredFlag) noexcept
        {
            for (uint32_t i = 0; i < count; ++i)
                static_cast<DerivedDevice*>(this)->drawMeshImpl(
                    ctx, h, items[i].transform, items[i].color, wiredFlag);
        }

    };


}




