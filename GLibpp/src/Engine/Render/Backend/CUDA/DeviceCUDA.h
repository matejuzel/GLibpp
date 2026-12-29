#pragma once

// CUDA backend - CRTP protejsek DeviceDIB. Rasterizace bezi na GPU pres kernely
// v RasterizerCUDA.cu (fasada RasterizerCUDA.h), konec snimku je D2H readback
// do jednoho ze dvou pinned zrcadel; k zobrazeni se vyda predchozi snimek
// (soubeh CPU a GPU, obraz o snimek zpozdeny - finishFrameImpl). Vsechno kresleni
// jede na jednom non-blocking streamu -> poradi kernelu = poradi draw commandu.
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
#include "Log.h"
#include "RegistryCUDA.h"
#include "RasterizerCUDA.h"
#include "RipMap.h"   // host buildRipMap - urovne se stavi na CPU a nahravaji
#include "CudaUtil.h"
#include "TextureUploaderCUDA.h"

#include <cuda_runtime_api.h>
#include <bit>
#include <cstring>     // memcpy (matice do kernel parametru)
#include <stdexcept>
#include <string>

namespace GLibpp::Render {

    // forward - kvuli pouziti friend
    template<typename D, typename T> class DeviceBase;

    class DeviceCUDA;
    class DeviceTargetCUDA;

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
        CudaBuffer<float> dViewNormal;  // 3 floaty/vrchol, jen davky s hladkym osvetlenim
        CudaBuffer<uint8_t> dOutcode;   // poloha vrcholu vuci frustumu (viz clipOutcode)

        // seznamy velkych a orezavanych trojuhelniku jedne davky (plni a ctou
        // je kernely, viz DrawBatchParamsCUDA::largeItems) a jejich pocitadla
        CudaBuffer<uint32_t> dLargeItems;
        uint32_t* dLargeCount = nullptr;

        // statistika trojuhelniku (FrameStats.h): pocitadlo na GPU, ktere
        // pricita kCountVisible, a pinned kopie, do ktere ho present precte
        unsigned long long* dTriDrawn = nullptr;
        unsigned long long* hTriDrawn = nullptr;
        FrameStats frameStats;
        bool missingKernelReported = false;
        // jediny nulovy offset na GPU - protejsek kSingleLevelOffset z DIB
        // (dynamicke textury bez urovni: sampler jede na urovni 0 bez vetveni)
        uint32_t* dSingleLevelOffset = nullptr;

        // ---- tabulka vykresleni (backlog Funkce-15) ----
        // Vykresleni se neodesilaji hned: kazda instance kazdeho drawMesh je
        // radek tabulky (DrawEntryCUDA) a radky se stejnym cilem, viewportem,
        // shadery, mlhou a druhem vyplne tvori davku. Davka jde na GPU jednou kopii
        // tabulky a jednou sadou kernelu (flushDraws) - driv mel kazdy draw
        // vlastni kopii, nulovani a 5-6 kernelu a GPU vetsinu casu cekalo na
        // dalsi prikaz (profil Tater: 36 % prace, 61 % mezery).
        //
        // KONTRAKT ODLOZENI: dokud davka nebyla odeslana, radky odkazuji na
        // device pamet meshu, textur a targetu. Proto KAZDA operace, ktera na
        // stream vklada neco jineho (clear, osy, zachyceni, zmena velikosti,
        // nahrani meshe, statistika, present) nebo pamet uvolnuje, nejdriv
        // vola flushDraws(). Uvolnovani assetu za behu (streamovane textury) je
        // po flushDraws() a razene streamem (cudaFreeAsync) - predchozi snimek
        // muze na GPU jeste bezet (soubeh v finishFrameImpl).
        //
        // Do davky jde jen vypln s hloubkou (o viditelnosti rozhoduje hloubka,
        // poradi radku je jedno). Vykresleni bez hloubky a obrys zavisi na
        // poradi, takze tvori davku samy (instance jednoho draw spolu, jako
        // driv). PRIJATA ODCHYLKA: dve vykresleni s bitove stejnou hloubkou
        // v tomze pixelu (tentyz mesh se stejnou transformaci podruhe) si v
        // jedne davce pixel rozdeli nahodne - driv vyhralo pozdejsi. Dnes to
        // zadny klient nedela; deterministicke pravidlo by stalo atomicMin
        // nad dvojici (z, radek).
        //
        // Obe pole areny se alokuji JEDNOU v konstruktoru: rust za behu by
        // znamenal cudaFree pod bezicimi kernely. Pinned strana se nesmi
        // prepsat, dokud jeji kopie nedobehla. Snimky se stridaji po polovinach
        // areny: snimek N pise do jedne, a finishFrameImpl snimku N pocka na konec
        // snimku N-1 (jeho udalost), takze polovina, kterou pak dostane snimek
        // N+1, uz je volna - CPU pripravuje dalsi snimek, zatimco GPU kresli
        // tento. Pri preteceni poloviny v jednom snimku se fence vynuti
        // (cely stream, korektnost pred rychlosti).
        static constexpr uint32_t kEntryArenaSlots = 16384;        // ~3,5 MB device + pinned, dve poloviny po snimcich
        // Rozpocet davky: scratch ~45 B na vrchol a seznamy velkych ~24 B na
        // trojuhelnik rostou s celou davkou. Mesh vetsi nez rozpocet jde jako
        // davka sam (nic se nezahodi).
        static constexpr uint32_t kBatchVertexBudget = 4u << 20;   // vrcholu na davku
        static constexpr uint32_t kBatchTriBudget = 8u << 20;      // trojuhelniku na davku

        DrawEntryCUDA* dEntries = nullptr;    // device kopie, ze ktere ctou kernely
        DrawEntryCUDA* hEntries = nullptr;    // pinned staging, ktery plni host
        uint32_t entryArenaUsed = 0;    // radku v polovine aktualniho snimku
        uint32_t entryArenaBase = 0;    // zacatek poloviny aktualniho snimku (0 nebo kEntryArenaSlots / 2)

        // Soubeh CPU a GPU v presentu: snimek N zaradi kopii do h_present[N % 2]
        // a zapise frameDone[N % 2]; obraz snimku N-1 se ukaze az ve snimku N,
        // po jeho udalosti (o snimek vetsi zpozdeni obrazu, zadne cekani na
        // dokresleni aktualniho snimku).
        cudaEvent_t frameDone[2] = { nullptr, nullptr };
        uint32_t presentParity = 0;
        struct PendingPresent {
            bool valid = false;
            TargetHandle target = TARGET_INVALID;
            uint32_t width = 0, height = 0;
        } pendingPresent;

        // Statistika trojuhelniku jde se stejnym zpozdenim jako obraz: odeslane
        // (pocita host) se sbiraji v statsSubmittedAccum a v presentu snimku N
        // se odlozi do statsPending[N % 2]; vykreslene (GPU) prijdou do
        // hTriDrawn[N % 2]. frameStats dostane obe cisla snimku N-1 najednou,
        // az jeho udalost probehla - cisla jednoho snimku (kontrakt FrameStats).
        uint64_t statsSubmittedAccum = 0;
        uint64_t statsPending[2] = { 0, 0 };
        bool statsRecorded[2] = { false, false };

        // obraz snimku N-1 (pendingPresent) - volat az po jeho udalosti
        PresentImage pendingPresentImage() const noexcept
        {
            if (!pendingPresent.valid || !registry.targets.isValid(pendingPresent.target)) return {};
            const Target& shownTarget = registry.targets.get(pendingPresent.target);
            if (shownTarget.descriptor.width != pendingPresent.width
                || shownTarget.descriptor.height != pendingPresent.height) return {};
            return { shownTarget.h_present[presentParity ^ 1u], pendingPresent.width, pendingPresent.height };
        }

        // otevrena (neodeslana) davka: radky [first, first + count) areny
        struct PendingBatch {
            uint32_t first = 0, count = 0;
            uint32_t vertices = 0, tris = 0;
            // klic davky - co musi mit vsechny radky spolecne
            uint32_t* colorPixels = nullptr;
            uint32_t colorW = 0, colorH = 0;
            float* depth = nullptr;
            int32_t vpX = 0, vpY = 0;
            uint32_t vpW = 0, vpH = 0;
            uint8_t shaderId = 0;
            const Assets::VertexProgram* vertexShader = nullptr;
            bool wireframe = false;
            Fog fog;
            bool normals = false;    // neni klic: aspon jeden radek ma normaly vrcholu
        };
        PendingBatch batch;

        // stejna konvence jako DIB: NDC z v [-1,1] (GL), far = +1, mensi vyhrava
        static constexpr float kDepthFar = 1.0f;

    public:

        // jmeno backendu do titulku okna - jediny zpusob, jak z beziciho
        // programu poznat, ktery backend opravdu bezi (volba pri startu,
        // Host::runWithBackend; musi souhlasit s Host::backendName)
        static constexpr const char* kBackendName = "CUDA";

        // nahravac streamovanych textur mimo render vlakno (TextureUpload.h)
        using TextureUploader = TextureUploaderCUDA;


        DeviceCUDA()
        {
            // fail fast pri startu: bez zarizeni/driveru nema CUDA backend smysl
            if (cudaSetDevice(0) != cudaSuccess)
                throw std::runtime_error("DeviceCUDA: cudaSetDevice(0) selhalo - chybi CUDA zarizeni nebo driver");
            // vynuti inicializaci primary contextu hned pri vzniku zarizeni
            if (cudaFree(nullptr) != cudaSuccess)
                throw std::runtime_error("DeviceCUDA: inicializace CUDA runtime selhala");
            if (cudaStreamCreateWithFlags(&stream, cudaStreamNonBlocking) != cudaSuccess)
                throw std::runtime_error("DeviceCUDA: cudaStreamCreateWithFlags selhalo");

            // Pamet uvolnena do poolu (cudaFreeAsync: pracovni buffery, streamovane
            // textury) v nem zustane az do poloviny pameti GPU. Vychozi pool ji vraci
            // systemu pri kazde synchronizaci - a tu dela kazdy snimek - a dalsi
            // alokace by ji uprostred snimku zadala znovu (Chyba-28). Strop necha
            // misto pro cudaMalloc mimo pool (targety okna, staticke assety).
            // Kdyz to nejde nastavit, jede se dal s vychozim chovanim.
            cudaMemPool_t pool = nullptr;
            size_t freeBytes = 0, totalBytes = 0;
            if (cudaMemGetInfo(&freeBytes, &totalBytes) == cudaSuccess
                && cudaDeviceGetDefaultMemPool(&pool, 0) == cudaSuccess) {
                uint64_t threshold = uint64_t(totalBytes) / 2;
                (void)cudaMemPoolSetAttribute(pool, cudaMemPoolAttrReleaseThreshold, &threshold);
            }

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
            if (cudaMallocHost(&th, 2 * sizeof(unsigned long long)) != cudaSuccess)
                throw std::runtime_error("DeviceCUDA: alokace pinned pocitadla statistiky selhala");
            hTriDrawn = static_cast<unsigned long long*>(th);   // [2]: po snimcich jako h_present
            hTriDrawn[0] = hTriDrawn[1] = 0;

            for (cudaEvent_t& e : frameDone)
                if (cudaEventCreateWithFlags(&e, cudaEventDisableTiming) != cudaSuccess)
                    throw std::runtime_error("DeviceCUDA: vytvoreni udalosti konce snimku selhalo");

            // arena tabulky vykresleni - pevna velikost, alokace jen tady
            void* de = nullptr;
            if (cudaMalloc(&de, size_t(kEntryArenaSlots) * sizeof(DrawEntryCUDA)) != cudaSuccess)
                throw std::runtime_error("DeviceCUDA: alokace device tabulky vykresleni selhala");
            dEntries = static_cast<DrawEntryCUDA*>(de);

            void* he = nullptr;
            if (cudaMallocHost(&he, size_t(kEntryArenaSlots) * sizeof(DrawEntryCUDA)) != cudaSuccess)
                throw std::runtime_error("DeviceCUDA: alokace pinned tabulky vykresleni selhala");
            hEntries = static_cast<DrawEntryCUDA*>(he);
        }

        ~DeviceCUDA()
        {
            // bezi na render vlakne po skonceni vykreslovaci smycky; pred uvolnenim
            // bufferu (dtory targetu v registry) musi byt stream idle
            if (stream) {
                cudaStreamSynchronize(stream);
                cudaStreamDestroy(stream);
            }
            registry.textureRefs.forEach([](auto& ref) {
                if (ref.dRipTexels) cudaFree(ref.dRipTexels);
                if (ref.dRipOffsets) cudaFree(ref.dRipOffsets);
            });
            if (dSingleLevelOffset) cudaFree(dSingleLevelOffset);
            if (dLargeCount) cudaFree(dLargeCount);
            if (dTriDrawn) cudaFree(dTriDrawn);
            if (hTriDrawn) cudaFreeHost(hTriDrawn);
            for (cudaEvent_t e : frameDone) if (e) cudaEventDestroy(e);
            if (dEntries) cudaFree(dEntries);
            if (hEntries) cudaFreeHost(hEntries);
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
            flushDraws();   // radky davky muzou mirit do targetu, ktery se rusi
            if (!registry.targets.isValid(target_h)) return TARGET_INVALID;
            if (width == 0 || height == 0) return TARGET_INVALID;

            // stary buffer muze byt jeste v letu (in-flight kernely/kopie) -
            // pred destrukci targetu (reset) musi byt stream idle
            cudaStreamSynchronize(stream);
            // Zrcadlo s obrazem predchoziho snimku zanikne; kdo ho chce jeste
            // ukazat, vyzvedne si ho predem (pendingFrame).
            if (pendingPresent.target == target_h) pendingPresent.valid = false;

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

            // radky otevrene davky miri do dnesnich poli; nahrani je prepise
            // (a rust je i uvolni) - davka musi odejit drive
            if (!flushDraws()) return false;

            const size_t normalFloats = registry.meshes.normals().size();   // casto 0
            const size_t posFloats = registry.meshes.positions().size() * 4;
            if (!registry.dPositions.ensure(posFloats)
                || !registry.dUVs.ensure(registry.meshes.uvs().size())
                || (normalFloats && !registry.dNormals.ensure(normalFloats))
                || !registry.dIndices.ensure(registry.meshes.indices().size()))
            {
                deviceBroken = true;
                return false;
            }

            // Vec4 je {x, y, z, w} - layout kompatibilni se 4 floaty za sebou
            const bool ok =
                cudaCheck(cudaMemcpyAsync(registry.dPositions.data(),
                    reinterpret_cast<const float*>(registry.meshes.positions().data()),
                    posFloats * sizeof(float), cudaMemcpyHostToDevice, stream), "mesh flush pozice")
                && cudaCheck(cudaMemcpyAsync(registry.dUVs.data(), registry.meshes.uvs().data(),
                    registry.meshes.uvs().size() * sizeof(float), cudaMemcpyHostToDevice, stream), "mesh flush UV")
                && (normalFloats == 0 || cudaCheck(cudaMemcpyAsync(registry.dNormals.data(), registry.meshes.normals().data(),
                    normalFloats * sizeof(float), cudaMemcpyHostToDevice, stream), "mesh flush normaly"))
                && cudaCheck(cudaMemcpyAsync(registry.dIndices.data(), registry.meshes.indices().data(),
                    registry.meshes.indices().size() * sizeof(uint32_t), cudaMemcpyHostToDevice, stream), "mesh flush indexy");

            if (!ok) { deviceBroken = true; return false; }
            registry.meshesDirty = false;
            return true;
        }

        // Jediny draw je davka o jedne instanci -> JEDNA cesta kodu. Cely
        // resolve (mesh range, validace targetu, meshesFlush, scratch, depth
        // compat check, bind textury) tim existuje jednou misto N-krat.
        void drawMeshImpl(const Context& ctx, Assets::MeshHandle h, const Mtx4& transform, const Core::Color& color, bool wiredFlag) noexcept
        {
            const MeshDrawItem item{ transform, color };
            drawMeshBatchImpl(ctx, h, &item, 1u, wiredFlag);
        }

        // rezervace jednoho radku areny tabulky; kInvalidSlot pri chybe.
        // Pri preteceni v jednom snimku se otevrena davka odesle, vynuti se
        // fence a zacne se od zacatku - korektnost pred rychlosti
        static constexpr uint32_t kInvalidSlot = 0xFFFFFFFFu;
        uint32_t entryArenaTake() noexcept
        {
            if (entryArenaUsed >= kEntryArenaSlots / 2) {
                if (!flushDraws()) return kInvalidSlot;
                if (!cudaCheck(cudaStreamSynchronize(stream), "fence tabulky vykresleni")) {
                    deviceBroken = true;
                    return kInvalidSlot;
                }
                entryArenaUsed = 0;
            }
            return entryArenaBase + entryArenaUsed++;
        }

        // Odesle otevrenou davku: pripravi scratch a seznam velkych
        // trojuhelniku pro celou davku, jednou kopii posle tabulku a spusti
        // kernely jednou pro vsechny radky. false = zarizeni je rozbite.
        bool flushDraws() noexcept
        {
            if (batch.count == 0) return !deviceBroken;
            const PendingBatch b = batch;
            batch.count = 0;
            batch.vertices = 0;
            batch.tris = 0;
            batch.normals = false;
            if (deviceBroken) return false;

            // scratch a seznam velkych pro celou davku. Rostou razene streamem
            // (CudaBuffer::ensureOnStream): stara pamet se uvolni az po
            // predchozich davkach na streamu, ktere z ni ctou, a necekana se
            // na cele zarizeni (cudaFree by cekal i na nahravani streamovane
            // textury na streamu nahravace) a pri soubehu snimku se nemusi
            // cekat na dokresleni predchozi davky. Rostou nasobenim 2; po
            // odrezani mimo pohled muze davka poprve prerust scratch az za letu.
            const size_t verts = b.vertices;
            const size_t largeNeed = b.wireframe ? 0 : largeListWords(b.tris);
            if (!dScrPos.ensureOnStream(verts * 3, stream) || !dViewPos.ensureOnStream(verts * 3, stream)
                || !dInvW.ensureOnStream(verts, stream) || !dClipPos.ensureOnStream(verts * 4, stream)
                || !dOutcode.ensureOnStream(verts, stream)
                || (b.normals && !dViewNormal.ensureOnStream(verts * 3, stream))
                || (largeNeed && !dLargeItems.ensureOnStream(largeNeed, stream)))
            {
                deviceBroken = true;
                return false;
            }

            if (!cudaCheck(cudaMemcpyAsync(dEntries + b.first, hEntries + b.first,
                    size_t(b.count) * sizeof(DrawEntryCUDA), cudaMemcpyHostToDevice, stream),
                    "upload tabulky vykresleni"))
            {
                deviceBroken = true;
                return false;
            }

            DrawBatchParamsCUDA p{};
            p.entries = dEntries + b.first;
            p.entryCount = b.count;
            p.totalVertices = b.vertices;
            p.totalTris = b.tris;
            p.vpX = b.vpX; p.vpY = b.vpY; p.vpW = b.vpW; p.vpH = b.vpH;
            p.colorPixels = b.colorPixels; p.colorW = b.colorW; p.colorH = b.colorH;
            p.depth = b.depth;
            p.scrPos = dScrPos.data(); p.viewPos = dViewPos.data(); p.invW = dInvW.data();
            p.clipPos = dClipPos.data(); p.outcode = dOutcode.data();
            p.largeCount = dLargeCount;
            p.largeItems = dLargeItems.data();
            p.viewNormal = b.normals ? dViewNormal.data() : nullptr;
            p.shaderId = b.shaderId;
            p.vertexKernel = cudaVertexKernel(*b.vertexShader);
            if (!p.vertexKernel && !missingKernelReported) {   // start to hlida (vertexShaderRegister)
                Core::Log::error("CUDA: vertex shader '%s' nema kernel - nekresli se", b.vertexShader->name);
                missingKernelReported = true;
            }
            p.wireframe = b.wireframe;
            p.fog = b.fog;
            if (frameStatsOn) p.triDrawn = dTriDrawn;

            cudaLaunchDrawBatch(stream, p);
            return true;
        }

        // Davkove kresleni z vlastni residency: kazda instance je radek
        // tabulky. Neodesila se hned - viz "tabulka vykresleni" u clenu;
        // odejde s davkou, az se zmeni klic davky nebo prijde jina operace.
        void drawMeshBatchImpl(const Context& ctx, Assets::MeshHandle h,
                               const MeshDrawItem* items, uint32_t count, bool wiredFlag) noexcept
        {
            if (deviceBroken || !items || count == 0) return;

            const MeshRange* found = registry.meshes.find(h);
            if (!found) return;
            const MeshRange& range = *found;
            if (range.vertexCount == 0 || range.indexCount < 3) return;

            if (!registry.targets.isValid(ctx.framebufferHandle)) return;
            Target& target = registry.targets.get(ctx.framebufferHandle);
            if (target.broken || !target.d_pixels) return;

            if (!meshesFlush()) return;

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

            // spolecna cast radku (vse krome matic a barvy instance)
            DrawEntryCUDA tmpl{};
            tmpl.positions = registry.dPositions.data() + size_t(range.vertexOffset) * 4;
            tmpl.uvs = registry.dUVs.data() + size_t(range.vertexOffset) * 2;
            if (range.normalOffset != MeshRange::kNoNormals && Assets::usesVertexNormals(ctx.fragmentShader))
                tmpl.normals = registry.dNormals.data() + size_t(range.normalOffset) * 3;
            tmpl.indices = registry.dIndices.data() + range.indexOffset;
            tmpl.vertexCount = range.vertexCount;
            tmpl.triCount = range.indexCount / 3;
            tmpl.levelsU = 1;
            tmpl.levelsV = 1;

            // textura kresleni (ctx.texture, z materialu) -> device pointery do
            // uniformu; stejna validace jako DIB textureView (index +
            // generace + validni target), nevalidni = fallback barva
            if (const auto* foundTexture = registry.textureRefs.find(ctx.texture))
            {
                const auto& ref = *foundTexture;
                if (ref.streamed)
                {
                    // streamovane misto: jen RIP (Streaming-13)
                    tmpl.textureW = ref.width;
                    tmpl.textureH = ref.height;
                    tmpl.texture = ref.dRipTexels;
                    tmpl.levelOffsets = ref.dRipOffsets;
                    tmpl.levelsU = ref.levelsU;
                    tmpl.levelsV = ref.levelsV;
                }
                else if (registry.targets.isValid(ref.target))
                {
                    Target& tex = registry.targets.get(ref.target);
                    if (!tex.broken && tex.d_pixels)
                    {
                        tmpl.textureW = tex.descriptor.width;
                        tmpl.textureH = tex.descriptor.height;

                        if (ref.dRipTexels && ref.dRipOffsets)
                        {
                            // staticka textura: souvisla tabulka urovni na GPU
                            tmpl.texture = ref.dRipTexels;
                            tmpl.levelOffsets = ref.dRipOffsets;
                            tmpl.levelsU = ref.levelsU;
                            tmpl.levelsV = ref.levelsV;
                        }
                        else
                        {
                            // dynamicka textura: sampluje se primo target
                            // (zadna kopie - render-to-texture zdarma)
                            tmpl.texture = tex.d_pixels;
                            tmpl.levelOffsets = dSingleLevelOffset;
                            tmpl.levelsU = 1;
                            tmpl.levelsV = 1;
                        }
                    }
                }
            }

            // smer ke svetlu ve view space (SetLight; jinak od kamery)
            ctx.lightDirectionView(tmpl.lightX, tmpl.lightY, tmpl.lightZ);
            tmpl.tint = ctx.textureTint;
            tmpl.ambient = ctx.lightAmbient;
            const Assets::VertexBlock vertexBlock = ctx.vertexBlock(*ctx.vertexShader);
            static_assert(sizeof(tmpl.vertexBlock) == sizeof(vertexBlock.data));
            std::memcpy(tmpl.vertexBlock, vertexBlock.data, sizeof(tmpl.vertexBlock));

            // statistika: odeslane trojuhelniky zna hostitel, vykreslene
            // spocita GPU (kCountVisible) a present je precte
            if (frameStatsOn) statsSubmittedAccum += uint64_t(range.indexCount / 3) * count;

            // klic davky; do davky s jinymi smi jen vypln s hloubkou
            const Viewport vp = ctx.getViewport();
            const uint8_t shaderId = uint8_t(ctx.fragmentShader);
            const Fog fog = ctx.fog();
            const bool mergeable = !wiredFlag && depthPtr != nullptr;
            const bool sameKey = batch.count != 0
                && batch.colorPixels == target.d_pixels && batch.colorW == target.descriptor.width
                && batch.colorH == target.descriptor.height && batch.depth == depthPtr
                && batch.vpX == int32_t(vp.x) && batch.vpY == int32_t(vp.y)
                && batch.vpW == vp.width && batch.vpH == vp.height
                && batch.shaderId == shaderId && batch.vertexShader == ctx.vertexShader && batch.wireframe == wiredFlag
                && batch.fog == fog;
            if (batch.count != 0 && (!sameKey || !mergeable)) flushDraws();

            for (uint32_t i = 0; i < count; ++i)
            {
                if (batch.count != 0 && (batch.vertices + range.vertexCount > kBatchVertexBudget
                                         || batch.tris + range.indexCount / 3 > kBatchTriBudget))
                    flushDraws();

                // arena muze pri preteceni davku odeslat (a vynulovat) - davka
                // musi zustat souvisla, proto se otevira az po rezervaci
                const uint32_t slot = entryArenaTake();
                if (slot == kInvalidSlot) return;
                if (batch.count == 0) {
                    batch.first = slot;
                    batch.colorPixels = target.d_pixels;
                    batch.colorW = target.descriptor.width;
                    batch.colorH = target.descriptor.height;
                    batch.depth = depthPtr;
                    batch.vpX = int32_t(vp.x); batch.vpY = int32_t(vp.y);
                    batch.vpW = vp.width; batch.vpH = vp.height;
                    batch.shaderId = shaderId;
                    batch.vertexShader = ctx.vertexShader;
                    batch.wireframe = wiredFlag;
                    batch.fog = fog;
                }

                DrawEntryCUDA& e = hEntries[slot];
                e = tmpl;
                const Mtx4 mvp = ctx.getModelViewProjection(items[i].transform);
                const Mtx4 mv = ctx.getModelView(items[i].transform);
                std::memcpy(e.mvp, mvp.getRawData(), sizeof(e.mvp));
                std::memcpy(e.mv, mv.getRawData(), sizeof(e.mv));
                e.colorARGB = items[i].color.toRGBA();
                e.vertexBase = batch.vertices;
                e.triBase = batch.tris;

                batch.count += 1;
                batch.normals = batch.normals || tmpl.normals != nullptr;
                batch.vertices += range.vertexCount;
                batch.tris += range.indexCount / 3;
            }

            // vykresleni zavisle na poradi tvori davku samo
            if (!mergeable) flushDraws();
        }

        // orizne homogenni usecku AB rovinou v clip space (uvnitr = dot >= 0);
        // stejna logika jako GeometryPipelineDIB::clipSegmentWithPlane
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
            if (!flushDraws()) return;   // osy se kresli az po tom, co bylo pred nimi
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
            if (!flushDraws()) return;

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

        // Konec snimku se soubehem CPU a GPU: snimek N se na GPU dokresli a
        // zkopiruje do pinned zrcadla, zatimco CPU uz pripravuje snimek N+1;
        // vraci se obraz snimku N-1, na jehoz konec (udalost) se ceka - typicky
        // uz davno dobehl. Obraz je tak o jeden snimek zpozdeny. Udalost snimku
        // slouzi zaroven jako fence poloviny areny tabulky vykresleni a sbira
        // chyby asynchronnich launchu.
        PresentImage finishFrameImpl(TargetHandle targetHandle) noexcept
        {
            if (!flushDraws()) return {};
            if (!registry.targets.isValid(targetHandle)) return {};

            Target& target = registry.targets.get(targetHandle);
            // depth target ani textura nemaji present cestu
            if (target.isDepth() || target.isShaderResource()) return {};
            if (target.broken || !target.d_pixels || !target.h_present[0] || !target.h_present[1]) return {};

            const uint32_t width = target.descriptor.width;
            const uint32_t height = target.descriptor.height;
            const size_t bytes = target.pixelCount() * sizeof(uint32_t);
            const uint32_t cur = presentParity;
            const uint32_t prev = cur ^ 1u;

            // snimek N: kopie do zrcadla a pocitadla, udalost konce snimku
            if (!cudaCheck(cudaMemcpyAsync(target.h_present[cur], target.d_pixels, bytes,
                cudaMemcpyDeviceToHost, stream), "present memcpy D2H")) { deviceBroken = true; return {}; }
            if (frameStatsOn)
            {
                if (!cudaCheck(cudaMemcpyAsync(hTriDrawn + cur, dTriDrawn, sizeof(unsigned long long),
                        cudaMemcpyDeviceToHost, stream), "statistika: cteni pocitadla")
                    || !cudaCheck(cudaMemsetAsync(dTriDrawn, 0, sizeof(unsigned long long), stream),
                        "statistika: nulovani pocitadla"))
                { deviceBroken = true; return {}; }
            }
            if (!cudaCheck(cudaEventRecord(frameDone[cur], stream), "present: udalost snimku")) { deviceBroken = true; return {}; }

            // snimek N-1: jeho konec (a s nim polovina areny, kterou ted dostane
            // snimek N+1) - typicky uz hotovy, ceka se jen kdyz GPU nestiha
            if (!cudaCheck(cudaEventSynchronize(frameDone[prev]), "present: konec predchoziho snimku")) { deviceBroken = true; return {}; }

            // statistika snimku N-1 (obe cisla tehoz snimku), snimek N se odlozi
            if (statsRecorded[prev]) {
                frameStats.trianglesSubmitted += statsPending[prev];
                frameStats.trianglesDrawn += hTriDrawn[prev];
            }
            statsPending[cur] = statsSubmittedAccum;
            statsRecorded[cur] = frameStatsOn;
            statsSubmittedAccum = 0;

            // obraz snimku N-1; pak se snimek N stane rozpracovanym. Jeho
            // zrcadlo prepise az dalsi snimek.
            const PresentImage shown = pendingPresentImage();
            pendingPresent = PendingPresent{ true, targetHandle, width, height };
            presentParity = prev;
            entryArenaBase = prev * (kEntryArenaSlots / 2);
            entryArenaUsed = 0;
            return shown;
        }

        // uzavreny a jeste nevydany snimek; pocka na jeho dokresleni
        PresentImage pendingFrameImpl() noexcept
        {
            if (deviceBroken || !pendingPresent.valid) return {};
            if (!cudaCheck(cudaEventSynchronize(frameDone[presentParity ^ 1u]), "present: konec rozpracovaneho snimku")) { deviceBroken = true; return {}; }
            const PresentImage image = pendingPresentImage();
            pendingPresent.valid = false;
            return image;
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
            flushDraws();   // odeslat, at reset vynuluje i jeji pocitadlo na GPU
            frameStats = FrameStats{};
            statsSubmittedAccum = 0;
            statsRecorded[0] = statsRecorded[1] = false;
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
        void meshRegisterImpl(Assets::MeshHandle h, const Geometry::MeshData& mesh)
        {
            registry.meshes.add(h, mesh);
            registry.meshesDirty = true;
        }

        // Jen overi, ze kernel shaderu nekdo prelozil a prihlasil.
        void vertexShaderRegisterImpl(const Assets::VertexProgram& shader)
        {
            if (!cudaVertexKernel(shader))
                throw std::runtime_error(std::string("CUDA: vertex shader '") + shader.name + "' nema kernel (VertexKernelCUDA.h)");
        }

        // re-upload dat po mutaci kanonickeho meshe (dynamicke meshe);
        // velikosti se menit nesmi - range je v polich pevne dany (jako DIB).
        // Aktualizuje se staging (host kopie zustava koherentni) a kdyz uz device
        // pole existuji, kopiruji se jen dotcene range (H2D z pageable pameti je
        // vuci hostu synchronni, staging lze hned dal mutovat)
        void meshUpdateImpl(Assets::MeshHandle h, const Geometry::MeshData& mesh) noexcept
        {
            if (!flushDraws()) return;   // radky davky ctou dnesni data meshe
            const MeshRange* updated = registry.meshes.update(h, mesh);
            if (!updated) return;
            const MeshRange& range = *updated;

            // pred prvnim flushem staci dirty staging; po nem per-range kopie
            if (registry.meshesDirty || !registry.dPositions.data()) {
                registry.meshesDirty = true;
                return;
            }

            const bool ok =
                cudaCheck(cudaMemcpyAsync(
                    registry.dPositions.data() + size_t(range.vertexOffset) * 4,
                    reinterpret_cast<const float*>(registry.meshes.positions().data() + range.vertexOffset),
                    size_t(range.vertexCount) * 4 * sizeof(float), cudaMemcpyHostToDevice, stream), "meshUpdate pozice")
                && cudaCheck(cudaMemcpyAsync(
                    registry.dUVs.data() + size_t(range.vertexOffset) * 2,
                    registry.meshes.uvs().data() + size_t(range.vertexOffset) * 2,
                    size_t(range.vertexCount) * 2 * sizeof(float), cudaMemcpyHostToDevice, stream), "meshUpdate UV")
                && (range.normalOffset == MeshRange::kNoNormals || cudaCheck(cudaMemcpyAsync(
                    registry.dNormals.data() + size_t(range.normalOffset) * 3,
                    registry.meshes.normals().data() + size_t(range.normalOffset) * 3,
                    size_t(range.vertexCount) * 3 * sizeof(float), cudaMemcpyHostToDevice, stream), "meshUpdate normaly"));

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

            registry.textureRefs.reserve(h);

            TargetHandle t = targetCreateImpl(RenderTargetDescriptor::Texture(texture.width, texture.height));
            Target& target = registry.targets.get(t);
            if (target.broken || !target.d_pixels) return;

            if (!cudaCheck(cudaMemcpyAsync(target.d_pixels, texture.pixels.data(),
                texture.pixels.size() * sizeof(uint32_t), cudaMemcpyHostToDevice, stream),
                "textura upload")) { deviceBroken = true; return; }

            auto& ref = registry.textureRefs.put(h);
            ref = {};   // put() hodnotu nenuluje (HandleMap)
            ref.target = t;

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

        // ---- streamovane textury (DeviceBase::textureAttach, Streaming-13) ----
        // Obsah mista nahral nahravac (TextureUploaderCUDA) na pracovnim
        // vlakne; tady se jen prevezmou ukazatele - O(1), bez kopie a bez
        // synchronizace. Vola se jen mezi snimky a az status() rekl Ready
        // (kopie dobehla). Stary obsah se uvolni razene streamem.
        bool textureAttachImpl(Assets::TextureHandle h, StagedTextureCUDA&& staged)
        {
            if (deviceBroken) return false;
            if (!flushDraws()) return false;   // kontrakt odlozeni: pred zmenou residency
            textureEvictImpl(h);

            auto& ref = registry.textureRefs.put(h);
            ref = {};
            ref.streamed = true;
            ref.width = staged.width;
            ref.height = staged.height;
            ref.dRipTexels = staged.texels;
            ref.dRipOffsets = staged.offsets;
            ref.levelsU = staged.levelsU;
            ref.levelsV = staged.levelsV;
            staged.disown();
            return true;
        }

        // ohlasene streamovane misto: radek tabulky predem, aby zapojeni za
        // behu nealokovalo (Chyba-23)
        void textureReserveImpl(Assets::TextureHandle h)
        {
            registry.textureRefs.reserve(h);
        }

        // Uvolni obsah mista. Streamovane: cudaFreeAsync na kreslicim streamu -
        // az po vsem, co uz je na nem zarazene (otevrena davka se nejdriv
        // posle), a bez zastaveni zarizeni. retired nepouziva (obsah je na GPU).
        void textureEvictImpl(Assets::TextureHandle h, PreparedTexture* /*retired*/ = nullptr) noexcept
        {
            if (!textureResidentImpl(h)) return;
            flushDraws();   // kontrakt odlozeni: zadna davka nesmi mirit do uvolnene pameti
            auto& ref = *registry.textureRefs.find(h);
            if (ref.streamed) {
                if (ref.dRipTexels) cudaFreeAsync(ref.dRipTexels, stream);
                if (ref.dRipOffsets) cudaFreeAsync(ref.dRipOffsets, stream);
            }
            else {
                if (ref.dRipTexels) cudaFree(ref.dRipTexels);
                if (ref.dRipOffsets) cudaFree(ref.dRipOffsets);
                registry.targets.remove(ref.target);
            }
            ref = {};
            registry.textureRefs.erase(h);
        }

        bool textureResidentImpl(Assets::TextureHandle h) const noexcept
        {
            const auto* ref = registry.textureRefs.find(h);
            return ref && (ref->streamed || registry.targets.isValid(ref->target));
        }

        // resolvuje TextureHandle na residency target (protejsek DIB) -
        // umoznuje capture kopie a render-to-texture pres SetFramebuffer
        TargetHandle textureTargetGetImpl(Assets::TextureHandle h) noexcept
        {
            const auto* ref = registry.textureRefs.find(h);
            return ref ? ref->target : TARGET_INVALID;
        }

        // kopie barvy target -> target (konec framu: framebuffer -> capture
        // textura); stejne guardy jako DIB, kopie je D2D na streamu -
        // sampling pristiho framu je stream-ordered, zadny sync neni potreba
        void targetCopyColorImpl(TargetHandle src_h, TargetHandle dst_h) noexcept
        {
            if (!flushDraws()) return;   // zachyti se vse nakreslene pred prikazem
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
            if (!flushDraws()) return;   // zachyti se vse nakreslene pred prikazem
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
