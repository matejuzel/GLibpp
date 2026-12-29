#pragma once


#include "StableRegistry.h"
#include "MeshData.h"
#include "ResourceHandles.h"
#include "TextureData.h"
#include "Color.h"
#include "Mtx4.h"
#include "MeshDrawItem.h"
#include "Log.h"
#include "Contract.h"
#include "TargetHandle.h"
#include "DeviceContext.h"
#include "RenderTargetDescriptor.h"
#include "FrameStats.h"
#include "PreparedTexture.h"
#include "Presenter.h"

#include <cstdint>
#include <cstdio>
#include <exception>
#include <type_traits>

namespace GLibpp::Render {

    /** CLASS DeviceBase
     * CRTP — Curiously Recurring Template Pattern (v podstate compile-time polymorfizmus)
     * Base trida definuje rozhrani, ktere kazdy backend "DerivedDevice" musi implementovat
     *
     * Backend (DeviceDIB, DeviceCUDA) z ni dedi jako
     * DeviceBase<SvujDevice, SvujTarget>, deklaruje ji jako friend a dodava
     * privatni *Impl funkce. Povinne: targetCreateImpl, targetResizeImpl,
     * targetGetImpl, targetIsValidImpl, drawMeshImpl, drawAxisImpl,
     * clearImpl, finishFrameImpl, createContextImpl. Nepovinne (vychozi verze
     * je nize v protected casti a nic nedela, resp. vrati "neumim"):
     * meshRegisterImpl, meshUpdateImpl, vertexShaderRegisterImpl, textureRegisterImpl,
     * textureTargetGetImpl, targetCopyColorImpl, targetCopyDepthGrayImpl,
     * drawMeshBatchImpl (vychozi rozpadne davku na drawMeshImpl),
     * textureStreamImpl, textureEvictImpl, textureReserveImpl,
     * textureResidentImpl, frameStatsTakeImpl, frameStatsResetImpl, pendingFrameImpl;
     * textureAttachImpl jen zarizeni s vlastnim nahravacem (TextureUpload.h).
     * Target dedi z DeviceTargetBase<SvujDevice>.
     *
     * Vlakna: zarizeni vytvori, pouziva a znici render vlakno (Renderer);
     * zadna metoda neni bezpecna pro volani z jineho vlakna. Nahravac
     * zarizeni (TextureUpload.h), ktery bezi na pracovnim vlakne, je
     * samostatny objekt s vlastnim kontraktem.
     *
     * Selhani (pravidla v CLAUDE.md, "Errors and reporting"; backlog Chyba-3):
     *  - Pri startu (targetCreate, meshRegister, vertexShaderRegister, textureRegister) zarizeni
     *    pri neuspechu vyhodi vyjimku. Vola je jen FramePipeline pred prvnim
     *    snimkem na render vlakne; hostitel vyjimku prevezme a po uklidu ji
     *    vyhodi na volajicim vlakne.
     *  - Za behu (targetResize, captureTargetResize, drawMesh, drawMeshBatch)
     *    vyjimka ven nevyjde.
     *    Kdyz ji backend vyhodi (dosla pamet),
     *    chyti ji tady obal, nahlasi ji pres Core::Log a vrati neuspech:
     *    targetResize vrati TARGET_INVALID a target i handle zustanou
     *    nezmenene, kresleni se preskoci. Opakovane selhani se hlasi jen
     *    poprve, dalsi az po nejakem uspechu (muze prijit kazdy snimek).
     *    Rady jsou tri: zmena rozmeru targetu okna, zmena rozmeru obrazu
     *    zachyceni a kresleni - jedna nezakryje druhou (Chyba-20).
     *  - Ostatni funkce s noexcept vyjimku nehazi vubec.
     * Backend proto *Impl funkce, ktere muzou hodit, neoznacuje noexcept -
     * vyjimka by jinak ukoncila proces driv, nez ji obal chyti.
     */
    template <typename DerivedDevice, typename DerivedTarget>
    class DeviceBase
    {

    private:
        // probiha rada selhani (hlasi se jen jeji zacatek) - zvlast pro
        // zmenu rozmeru, zmenu rozmeru obrazu zachyceni a kresleni; jen render vlakno
        bool resizeFailing = false;
        bool captureResizeFailing = false;
        bool drawFailing = false;
        bool streamFailing = false;   // rada selhani textureStream

        // Zapise hlaseni o selhani za behu, kdyz je to prvni selhani rady.
        static void reportRuntimeFailure(bool& failing, const char* operation, const char* reason) noexcept
        {
            if (!failing)
                Core::Log::error("zarizeni: %s selhalo: %s (dalsi selhani se nehlasi, dokud se to nepovede)",
                                 operation, reason);
            failing = true;
        }

        // "<operace> na W x H" do hlaseni - bez alokace
        struct OperationText { char text[80]; };
        static OperationText resizeOperation(const char* operation, uint32_t width, uint32_t height) noexcept
        {
            OperationText op{};
            std::snprintf(op.text, sizeof(op.text), "%s na %u x %u",
                          operation, static_cast<unsigned>(width), static_cast<unsigned>(height));
            return op;
        }

    public:

        using Context = DeviceContext;
        using Target = DerivedTarget;

        // Targety kazdeho backendu vydavaji tentyz typ handlu
        // (Render::TargetHandle, znacka RenderTargetTag), takze ho mohou
        // drzet i typy, ktere zarizeni neznaji - draw command, kontext
        // pruchodu, FrameInfo (backlog Engine-1).
        using TargetRegistry = Core::StableRegistry<Target, RenderTargetTag>;
        using TargetHandle = Render::TargetHandle;
        static constexpr TargetHandle TARGET_INVALID = Render::TARGET_INVALID;


        DeviceBase() = default;
        ~DeviceBase() = default;

        // Vytvori target podle popisu a vrati jeho handle. Jen pri startu.
        // Kdyz target vzniknout nemuze (nulovy rozmer, dosla pamet), vyhodi vyjimku a registr targetu se nezmeni.
        // (Vyjimka CUDA: target, kteremu nevyjde alokace na GPU, vznikne jako
        // rozbity a vyjimku nehodi, backlog Chyba-14.)
        TargetHandle targetCreate(const RenderTargetDescriptor& descriptor)
        {
            return static_cast<DerivedDevice*>(this)->targetCreateImpl(descriptor);
		}

        // Zmeni rozmer targetu; handle zustava stejny (generace se nemeni).
        // Vrati target_h, nebo TARGET_INVALID, kdyz se zmena nepovedla:
        // neplatny handle, nulovy rozmer, nebo backend novy target nevytvoril
        // (to se nahlasi, viz uvod tridy). Pri neuspechu zustane puvodni
        // target i jeho handle nezmenene - volajici si handle nesmi prepsat
        // navratovou hodnotou. (Vyjimka CUDA: target, kteremu nevyjde alokace
        // na GPU, se jen oznaci jako rozbity, backlog Chyba-14.)
        // Zarizeni, ktere vydava obraz se zpozdenim (CUDA), zahodi snimek, ktery
        // finishFrame jeste nevydal - kdo ho chce ukazat, vyzvedne ho predem
        // (pendingFrame).
        TargetHandle targetResize(TargetHandle target_h, uint32_t width, uint32_t height) noexcept
        {
            return resizeReported(resizeFailing, "targetResize", target_h, width, height);
        }

        // Zmena rozmeru obrazu textury pro zachyceni snimku (vola ji jen
        // prehrani draw listu, DrawListSubmit.h). Kontrakt jako targetResize,
        // jen s vlastni radou hlaseni: zachyceni, ktere selhava, tak neskryje
        // pozdejsi selhani zmeny velikosti okna a naopak (Chyba-20).
        TargetHandle captureTargetResize(TargetHandle target_h, uint32_t width, uint32_t height) noexcept
        {
            return resizeReported(captureResizeFailing, "zachyceni: targetResize", target_h, width, height);
        }

    private:

        // targetResizeImpl s obalem pro chyby za behu (viz uvod tridy);
        // failing = rada, do ktere selhani patri, operation = co se nahlasi
        TargetHandle resizeReported(bool& failing, const char* operation,
                                    TargetHandle target_h, uint32_t width, uint32_t height) noexcept
        {
            try {
                const TargetHandle result = static_cast<DerivedDevice*>(this)->targetResizeImpl(target_h, width, height);
                if (result != TARGET_INVALID) failing = false;
                return result;
            }
            catch (const std::exception& e) { reportRuntimeFailure(failing, resizeOperation(operation, width, height).text, e.what()); }
            catch (...) { reportRuntimeFailure(failing, resizeOperation(operation, width, height).text, "neznama vyjimka"); }
            return TARGET_INVALID;
        }

    public:

        // Objekt targetu (popis, rozmer) pro handle tohoto zarizeni. Odkaz
        // plati do pristi zmeny rozmeru nebo odebrani targetu (targetResize
        // muze objekt prestavet nebo premistit jeho pamet). Neplatny handle: oba backendy vyhodi
        // std::runtime_error - volajici v enginu (FramePipeline::resize,
        // zachyceni v DrawListSubmit) proto pouzivaji jen handly, ktere si
        // predem overily (targetIsValid) nebo samy vytvorily.
        Target& targetGet(TargetHandle targetHandle)
        {
            return static_cast<DerivedDevice*>(this)->targetGetImpl(targetHandle);
		}

        // Patri handle zivemu targetu tohoto zarizeni? Prehrani draw listu
        // timhle overi target od hry (SetFramebuffer, SetDepthbuffer) driv,
        // nez ho pouzije (Stabilita-6). Jedno vyhledani v registru, nehazi.
        bool targetIsValid(TargetHandle targetHandle) const noexcept
        {
            return static_cast<const DerivedDevice*>(this)->targetIsValidImpl(targetHandle);
        }
        
        // handle-based kresleni - backend cerpa z vlastni residency (identita = MeshHandle);
        // nevalidni/nezaregistrovany handle se tise preskoci; selhani backendu
        // (vyjimka) se nahlasi a kresleni se preskoci (viz uvod tridy)
        void drawMesh(const Context& ctx, Assets::MeshHandle h, const Mtx4& transform, const Core::Color& color = Core::Color::Grayscale(0.3f), bool wiredFlag = false) noexcept
        {
            try {
                static_cast<DerivedDevice*>(this)->drawMeshImpl(ctx, h, transform, color, wiredFlag);
                if (drawFailing) [[unlikely]] drawFailing = false;   // bezna cesta jen cte, nezapisuje
            }
            catch (const std::exception& e) { reportRuntimeFailure(drawFailing, "drawMesh", e.what()); }
            catch (...) { reportRuntimeFailure(drawFailing, "drawMesh", "neznama vyjimka"); }
        }

        // davkove kresleni: N instanci TEHOZ meshe se shodnym stavem pruchodu
        // (shader, textura, targety, viewport) jednim volanim backendu. Vznika
        // slucovanim souvisleho runu DrawMesh commandu v submit fazi, takze
        // nikdy neprekroci state command a poradi pruchodu zustava zachovane.
        //
        // Poradi UVNITR davky neni definovane - slucuji se jen vyplnene
        // trojuhelniky s bindnutou hloubkou, kde o viditelnosti rozhoduje
        // depth buffer, ne poradi kresleni.
        //
        // Selhani backendu se nahlasi a zbytek davky se preskoci (viz uvod
        // tridy); co uz se nakreslilo, zustane.
        void drawMeshBatch(const Context& ctx, Assets::MeshHandle h,
                           const MeshDrawItem* items, uint32_t count,
                           bool wiredFlag = false) noexcept
        {
            try {
                static_cast<DerivedDevice*>(this)->drawMeshBatchImpl(ctx, h, items, count, wiredFlag);
                if (drawFailing) [[unlikely]] drawFailing = false;
            }
            catch (const std::exception& e) { reportRuntimeFailure(drawFailing, "drawMeshBatch", e.what()); }
            catch (...) { reportRuntimeFailure(drawFailing, "drawMeshBatch", "neznama vyjimka"); }
        }

        // Ladici osy: tri usecky delky 1 z pocatku transform (X, Y, Z) do
        // navazaneho framebufferu, bez hloubkoveho testu (prekryvaji vse
        // nakreslene drive). Bez platneho framebufferu nic. Usecky si orezava
        // samo. Backendy pri tom nealokuji a vyjimku nehazi, ale bez noexcept
        // a bez obalu - vyjimka z budouciho backendu by vysla ven.
        void drawAxis(const Context& ctx, const Mtx4& transform)
        {
            static_cast<DerivedDevice*>(this)->drawAxisImpl(ctx, transform);
        }

        // Vyplni navazany framebuffer barvou ctx.clearColor a navazany depth
        // buffer hodnotou "nejdal" (kDepthFar) - vzdy CELY target, viewport
        // se ignoruje. Neplatny nebo nenavazany target se preskoci.
        void clear(const Context& ctx) noexcept
        {
            static_cast<DerivedDevice*>(this)->clearImpl(ctx);
        }

        // Uzavre snimek nakresleny do barevneho targetu a vrati obraz, ktery se
        // ma ted ukazat (posle ho prezenter, FramePresenter). Vola se jednou za
        // snimek, po poslednim kresleni.
        //  - DIB vrati prave nakresleny snimek, CUDA predchozi (soubeh CPU a
        //    GPU, Present-1) - prvni snimek je tedy prazdny.
        //  - Obraz plati do dalsiho volani zarizeni, pak ho muze prepsat.
        //  - Neplatny handle, hloubka, textura nebo rozbite zarizeni: prazdny.
        [[nodiscard]] PresentImage finishFrame(TargetHandle targetHandle) noexcept
        {
            return static_cast<DerivedDevice*>(this)->finishFrameImpl(targetHandle);
        }

        // Vrati uz uzavreny snimek, ktery finishFrame jeste nevydal, a dal ho
        // nedrzi; pocka, az bude hotovy. Smycka si ho vyzvedne pred zmenou
        // rozmeru targetu, ktera by ho zahodila - jinak by se pri tazeni okraje
        // okna nekreslilo nic. Zarizeni bez zpozdeni (DIB) vraci vzdy prazdny.
        [[nodiscard]] PresentImage pendingFrame() noexcept
        {
            return static_cast<DerivedDevice*>(this)->pendingFrameImpl();
        }

        // registrace geometrie v backendu - identita = MeshHandle (razi ho ResourceManager)
        // backend si pod handlem uklada vlastni residency (kopie ve velkych polich, offsety, VBO, ...)
        // vola se jednou pri startu z FramePipeline::uploadResources (render vlakno - u GL tu bude aktivni context)
        // Data musi byt platna (MeshData::isValid): vykreslovani uz indexy
        // nekontroluje a neplatny by cetl mimo pole. Uloziste je overilo pri
        // registraci, ale hra je mohla pred nahranim zmenit (meshGetDynamic
        // v setup), proto se overi i tady - neplatny mesh se nahlasi,
        // nenahraje a kresleni ho preskoci (v Debug zastavi assert).
        // Jen pri startu: kdyz backend kopii vytvorit nemuze (dosla pamet), vyhodi vyjimku.
        void meshRegister(Assets::MeshHandle h, const Geometry::MeshData& mesh)
        {
            if (!mesh.isValid()) [[unlikely]] {
                Core::Log::error("zarizeni: mesh %u/%u ma neplatna data (zmenena po registraci?) - nenahraje se a nebude se kreslit",
                                 static_cast<unsigned>(h.index), static_cast<unsigned>(h.generation));
                GLIBPP_CONTRACT_ASSERT(false, "neplatna data meshe pri nahrani do zarizeni - viz hlaseni (Core::Log)");
                return;
            }
            static_cast<DerivedDevice*>(this)->meshRegisterImpl(h, mesh);
        }

        // notifikace o zmene dat meshe (dynamicke meshe) - backend si obnovi svou kopii
        // pozic a UV. Indexy se menit nesmi a nekopiruji se; mesh s jinym poctem
        // vrcholu nez pri registraci se preskoci; UV jine delky nez 2 na vrchol
        // zustanou puvodni. Oboji zatim bez hlaseni (Chyba-26).
        void meshUpdate(Assets::MeshHandle h, const Geometry::MeshData& mesh) noexcept
        {
            static_cast<DerivedDevice*>(this)->meshUpdateImpl(h, mesh);
        }

        // Ohlasi vertex shader, kterym se bude kreslit (jen pri startu, z
        // FramePipeline::uploadResources pro kazdy material; opakovane volani
        // nic nedela). Zarizeni si k nemu pripravi svou verzi. Kdyz ji shader
        // nema nebo ji ovladac neprijme, vyhodi vyjimku. Kresleni s
        // neohlasenym shaderem se preskoci a jednou ohlasi (DIB ho nakresli).
        void vertexShaderRegister(const Assets::VertexProgram& shader)
        {
            static_cast<DerivedDevice*>(this)->vertexShaderRegisterImpl(shader);
        }

        // registrace textury v backendu - identita = TextureHandle; backend si pod
        // handlem vytvori vlastni residency (DIB: ShaderResource target, GL: texturu)
        // vola se jednou pri startu z FramePipeline::uploadResources, stejne jako meshRegister,
        // a stejne jako on pri neuspechu vyhodi vyjimku
        void textureRegister(Assets::TextureHandle h, const Assets::TextureData& texture)
        {
            static_cast<DerivedDevice*>(this)->textureRegisterImpl(h, texture);
        }

        // residency target textury (DIB: ShaderResource target, GL: textura FBO
        // attachmentu) - umoznuje bindnout texturu jako framebuffer commandem
        // SetFramebuffer a kreslit do ni (render-to-texture);
        // INVALID = textura nezaregistrovana / backend render-to-texture neumi.
        // Smysl ma jen u dynamicke textury: staticka se vzorkuje ze zmensenych
        // urovni, takze ji OpenGL target nevyda vubec
        TargetHandle textureTargetGet(Assets::TextureHandle h) noexcept
        {
            return static_cast<DerivedDevice*>(this)->textureTargetGetImpl(h);
        }

        // kopie barevneho obsahu targetu (napr. framebuffer -> capture textura
        // na konci framu; GL: glCopyImageSubData); nekompatibilni rozmery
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

        // ---- streamovane textury (backlog Streaming-12) ----
        // Obsah mista pro streamovanou texturu (ResourceManager::
        // textureRegisterStreamed) se za behu nahrava a uvolnuje. Vola je JEN
        // render vlakno a JEN mezi snimky - na zacatku iterace smycky, pred
        // krokem snimku. Predchozi snimek muze na zarizeni jeste bezet (CUDA
        // finishFrame ceka jen na snimek pred nim - Present-1): zarizeni smi stary
        // obsah uvolnit jen tak, aby ho uvolnilo az po vsem, co je zarazene
        // pred tim (CUDA: cudaFreeAsync na kreslicim streamu; DIB kresli
        // synchronne, takze hned).
        // Platny handle, ktery mistem neni, se nekontroluje - to hlida
        // hostitel, ktery mista zna.
        //
        // textureStream nahradi obsah mista (i jineho rozmeru) a vrati true;
        // selhani za behu (dosla pamet) vyjimku nevyhodi: nahlasi se
        // (Core::Log, opakovane jen poprve) a misto zustane bez obsahu - kresli
        // se nahradni textura.
        //
        // retired (nepovinne): zarizeni do nej presune obsah, ktery z mista
        // vyndalo (predchozi obsah, u textureEvict ten uvolneny), aby ho
        // volajici uvolnil jinde nez na render vlakne - velke bloky na halde
        // by jinak cekaly na zamek haldy (Chyba-23). Bez retired ho zarizeni
        // uvolni samo. Zarizeni, ktere obsah v pameti procesoru nedrzi (CUDA),
        // retired nechava prazdne;
        // OpenGL do nej da prave nahrane pixely, ktere uz nepotrebuje.
        bool textureStream(Assets::TextureHandle h, PreparedTexture&& texture, PreparedTexture* retired = nullptr) noexcept
        {
            try {
                if (static_cast<DerivedDevice*>(this)->textureStreamImpl(h, std::move(texture), retired)) {
                    streamFailing = false;
                    return true;
                }
                reportRuntimeFailure(streamFailing, "textureStream", "zarizeni texturu nenahralo");
            }
            catch (const std::exception& e) { reportRuntimeFailure(streamFailing, "textureStream", e.what()); }
            catch (...) { reportRuntimeFailure(streamFailing, "textureStream", "neznama vyjimka"); }
            return false;
        }

        // textureAttach zapoji do mista texturu, kterou uz nahral nahravac
        // zarizeni mimo render vlakno (TextureUpload.h, Streaming-13) - bez
        // kopirovani; stary obsah uvolni. Jen zarizeni s vlastnim nahravacem
        // (Device::TextureUploader) ho implementuje (textureAttachImpl);
        // zarizeni bez nej dostane obsah pres textureStream. Kontrakt a
        // hlaseni selhani jako u textureStream.
        template <typename Staged>
        bool textureAttach(Assets::TextureHandle h, Staged&& staged) noexcept
        {
            try {
                if (static_cast<DerivedDevice*>(this)->textureAttachImpl(h, std::move(staged))) {
                    streamFailing = false;
                    return true;
                }
                reportRuntimeFailure(streamFailing, "textureAttach", "zarizeni texturu nezapojilo");
            }
            catch (const std::exception& e) { reportRuntimeFailure(streamFailing, "textureAttach", e.what()); }
            catch (...) { reportRuntimeFailure(streamFailing, "textureAttach", "neznama vyjimka"); }
            return false;
        }

        // Ohlasi streamovane misto pri nahrani assetu (FramePipeline::
        // uploadResources, pri startu): zarizeni si muze predem pripravit
        // evidenci, aby pozdejsi textureStream / textureAttach za behu
        // nealokovalo (Chyba-23). Selhani = vyjimka (start). Vychozi nic nedela.
        void textureReserve(Assets::TextureHandle h)
        {
            static_cast<DerivedDevice*>(this)->textureReserveImpl(h);
        }

        // uvolni obsah mista (retired viz textureStream); misto bez obsahu se nemeni
        void textureEvict(Assets::TextureHandle h, PreparedTexture* retired = nullptr) noexcept
        {
            static_cast<DerivedDevice*>(this)->textureEvictImpl(h, retired);
        }

        // ma textura (bezna i streamovana) v zarizeni obsah, ze ktereho se kresli?
        bool textureResident(Assets::TextureHandle h) const noexcept
        {
            return static_cast<const DerivedDevice*>(this)->textureResidentImpl(h);
        }

        // Novy kontext pruchodu ve vychozim stavu (DeviceContext: jednotkove
        // matice, viewport 800 x 600, shader Lambert, zadne targety ani
        // textura, svetlo od kamery). FramePipeline si ho bere kazdy snimek
        // znovu a plni ho podle FrameInfo a draw listu, takze nic nepretrva
        // do dalsiho snimku.
        Context createContext() noexcept {
            return static_cast<DerivedDevice*>(this)->createContextImpl();
        }

        // ---- statistika trojuhelniku (diagnostika) ----
        //
        // frameStatsEnable(true) zapne pocitani trojuhelniku (co se pocita,
        // rika FrameStats.h); vychozi je vypnuto. frameStatsTake() vrati, co
        // se napocitalo od predchoziho volani, a pocitadla vynuluje - volany
        // jednou za snimek PO finishFrame() dava cisla jednoho snimku (CUDA s
        // jednim snimkem zpozdeni, jako obraz - zna je az po udalosti snimku). Vypnute pocitani vraci
        // nuly. Zmena zapnuti zahodi, co se napocitalo a jeste nevyzvedlo
        // (i na GPU), takze po zapnuti se pocita od nuly. Backend, ktery
        // pocitat neumi, vraci nuly vzdy.
        // Cena: DIB pricita ve smycce, kde o orezu stejne rozhoduje; CUDA
        // spousti na kazdou davku vykresleni maly kernel navic a ve finishFrame
        // cte jedno cislo; OpenGL spousti compute shader na kazdou cast davky a cte
        // cislo ve frameStatsTake.
        // Vola se z render vlakna.
        void frameStatsEnable(bool on) noexcept
        {
            if (on == frameStatsOn) return;
            frameStatsOn = on;
            static_cast<DerivedDevice*>(this)->frameStatsResetImpl();
        }
        bool frameStatsEnabled() const noexcept { return frameStatsOn; }

        FrameStats frameStatsTake() noexcept
        {
            return static_cast<DerivedDevice*>(this)->frameStatsTakeImpl();
        }

    protected:

        bool frameStatsOn = false;

        // default: backend vydava snimek hned, zadny mu nezbyva
        PresentImage pendingFrameImpl() noexcept { return {}; }

        // default: backend statistiku nepocita
        FrameStats frameStatsTakeImpl() noexcept { return {}; }
        void frameStatsResetImpl() noexcept {}

        // default no-op - backend, ktery zadnou vlastni residency nepotrebuje, nic neimplementuje
        void meshRegisterImpl(Assets::MeshHandle, const Geometry::MeshData&) noexcept {}
        void meshUpdateImpl(Assets::MeshHandle, const Geometry::MeshData&) noexcept {}
        void vertexShaderRegisterImpl(const Assets::VertexProgram&) noexcept {}
        void textureRegisterImpl(Assets::TextureHandle, const Assets::TextureData&) noexcept {}
        TargetHandle textureTargetGetImpl(Assets::TextureHandle) noexcept { return TARGET_INVALID; }
        // default: backend streamovane textury nedrzi (kresli se nahradni)
        bool textureStreamImpl(Assets::TextureHandle, PreparedTexture&&, PreparedTexture*) noexcept { return false; }
        void textureEvictImpl(Assets::TextureHandle, PreparedTexture*) noexcept {}
        void textureReserveImpl(Assets::TextureHandle) {}
        bool textureResidentImpl(Assets::TextureHandle) const noexcept { return false; }
        void targetCopyColorImpl(TargetHandle, TargetHandle) noexcept {}
        void targetCopyDepthGrayImpl(TargetHandle, TargetHandle) noexcept {}

        // default: davka se rozpadne na N samostatnych drawMeshImpl volani.
        // Backend, ktery instancovani neumi (DIB), tim nepotrebuje ZADNOU
        // zmenu a chova se presne jako drive - stejny vzor jako no-op
        // meshRegisterImpl vyse. Volani privatniho drawMeshImpl je legalni,
        // protoze oba backendy deklaruji DeviceBase jako friend.
        // Bez noexcept: drawMeshImpl smi hodit a chyta to az drawMeshBatch.
        void drawMeshBatchImpl(const Context& ctx, Assets::MeshHandle h,
                               const MeshDrawItem* items, uint32_t count,
                               bool wiredFlag)
        {
            for (uint32_t i = 0; i < count; ++i)
                static_cast<DerivedDevice*>(this)->drawMeshImpl(
                    ctx, h, items[i].transform, items[i].color, wiredFlag);
        }

    };


}




