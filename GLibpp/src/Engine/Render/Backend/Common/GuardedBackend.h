#pragma once


#include "BackendFeatures.h"
#include "Color.h"
#include "Contract.h"
#include "DrawingState.h"
#include "FrameStats.h"
#include "Log.h"
#include "MeshData.h"
#include "MeshDrawItem.h"
#include "Mtx4.h"
#include "Overlay.h"
#include "PreparedTexture.h"
#include "Presenter.h"
#include "RenderBackend.h"
#include "RenderTargetDescriptor.h"
#include "ResourceHandles.h"
#include "SplitView.h"
#include "TargetCopy.h"
#include "TargetHandle.h"
#include "TextureData.h"
#include "VertexProgram.h"

#include <cstdint>
#include <cstdio>
#include <exception>
#include <utility>

namespace GLibpp::Render
{

    namespace internal
    {
        // Nahravac textur backendu (TextureUpload.h) jako typ obalu; kdyz ho
        // backend nema, nema ho ani obal.
        template <typename Backend>
        struct UploaderOfBackend {};
        template <typename Backend>
            requires requires { typename Backend::TextureUploader; }
        struct UploaderOfBackend<Backend>
        {
            using TextureUploader = typename Backend::TextureUploader;
        };

        // Totez pro nahravac siti (MeshStreaming.h).
        template <typename Backend>
        struct MeshUploaderOfBackend {};
        template <typename Backend>
            requires requires { typename Backend::MeshUploader; }
        struct MeshUploaderOfBackend<Backend>
        {
            using MeshUploader = typename Backend::MeshUploader;
        };
    }


    /** CLASS GuardedBackend
     * Hlidany backend - backend, jak ho vidi engine: trida, ktera kresli
     * (RenderBackend.h - co musi umet), a kolem ni to, co maji vsechny stejne - hlaseni selhani za behu,
     * kontrola dat od hry a zapinani statistiky. Kreslici trida je clen,
     * ne predek: nic o obalu nevi a mimo nej ho nikdo nevola. Vse je znamo pri prekladu,
     * zadna tabulka virtualnich funkci.
     *
     * Slova v nazvech (docs/backendy/kontrakt.html):
     *  - Render = vykreslovani jako celek (snimek, smycka, cil kresleni),
     *    Draw = jedno kresleni v nem;
     *  - backend = trida, ktera kresli, a pro engine i jeji hlidany obal;
     *    device (zarizeni) = jen skutecny hardware (karta, volant,
     *    monitor);
     *  - kontext = zive spojeni s ovladacem (GLContext); nastaveni kresleni je
     *    obycejna hodnota DrawingState.
     *
     * Jmena pro hostitele: GuardedBackendDIB, GuardedBackendCUDA,
     * GuardedBackendGL<Context>, GuardedBackendD3D12<Context> - kazde je
     * GuardedBackend nad svou kreslici tridou.
     *
     * Vlakna: backend vytvori, pouziva a znici render vlakno (Renderer);
     * zadna metoda neni bezpecna pro volani z jineho vlakna. Nahravac
     * backendu (TextureUpload.h), ktery bezi na pracovnim vlakne, je
     * samostatny objekt s vlastnim kontraktem.
     *
     * Selhani (pravidla v CLAUDE.md, "Errors and reporting"; backlog Chyba-3):
     *  - Pri startu (targetCreate, meshRegister, vertexShaderRegister, textureRegister) backend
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
     * Backend proto funkce, ktere muzou hodit, neoznacuje noexcept - vyjimka by
     * jinak ukoncila proces driv, nez ji obal chyti.
     */
    template <RenderBackend Backend>
    class GuardedBackend : public internal::UploaderOfBackend<Backend>, public internal::MeshUploaderOfBackend<Backend>
    {

    private:

        Backend backend;
        bool frameStatsOn = false;

        // probiha rada selhani (hlasi se jen jeji zacatek) - zvlast pro
        // zmenu rozmeru, zmenu rozmeru obrazu zachyceni a kresleni; jen render vlakno
        bool resizeFailing = false;
        bool captureResizeFailing = false;
        bool drawFailing = false;
        bool overlayReported = false;   // 2D neumi, ohlaseno jednou
        bool streamFailing = false;   // rada selhani textureStream
        bool meshStreamFailing = false;   // a meshAttach

        // Zapise hlaseni o selhani za behu, kdyz je to prvni selhani rady.
        static void reportRuntimeFailure(bool& failing, const char* operation, const char* reason) noexcept
        {
            if (!failing)
            {
                Core::Log::error("backend: %s selhalo: %s (dalsi selhani se nehlasi, dokud se to nepovede)",
                                 operation, reason);
            }
            failing = true;
        }

        // "<operace> na W x H" do hlaseni - bez alokace
        struct OperationText
        {
            char text[80];
        };

        static OperationText resizeOperation(const char* operation, uint32_t width, uint32_t height) noexcept
        {
            OperationText op{};
            std::snprintf(op.text, sizeof(op.text), "%s na %u x %u",
                          operation, static_cast<unsigned>(width), static_cast<unsigned>(height));
            return op;
        }

    public:

        using Target = typename Backend::Target;

        // Targety kazdeho backendu vydavaji tentyz typ handlu
        // (Render::TargetHandle, znacka RenderTargetTag), takze ho mohou
        // drzet i typy, ktere backend neznaji - draw command, stav kresleni
        // pruchodu, FrameInfo (backlog Engine-1).
        using TargetHandle = Render::TargetHandle;
        static constexpr TargetHandle TARGET_INVALID = Render::TARGET_INVALID;

        // jmeno backendu do titulku okna - jediny zpusob, jak z beziciho
        // programu poznat, ktery backend opravdu bezi
        static constexpr const char* kBackendName = Backend::kBackendName;

        // co backend umi nad zaklad
        static constexpr BackendFeatures kFeatures = Backend::kFeatures;

        // Vytvori backend. Kdyz na tomhle stroji nejde, vyhodi std::runtime_error.
        GuardedBackend() = default;

        // Vytvori target podle popisu a vrati jeho handle. Jen pri startu.
        // Kdyz target vzniknout nemuze (nulovy rozmer, dosla pamet), vyhodi vyjimku a registr targetu se nezmeni.
        // (Vyjimka CUDA: target, kteremu nevyjde alokace na GPU, vznikne jako
        // rozbity a vyjimku nehodi, backlog Chyba-14.)
        TargetHandle targetCreate(const RenderTargetDescriptor& descriptor)
        {
            return backend.targetCreate(descriptor);
        }

        // Zmeni rozmer targetu; handle zustava stejny (generace se nemeni).
        // Vrati target_h, nebo TARGET_INVALID, kdyz se zmena nepovedla:
        // neplatny handle, nulovy rozmer, nebo backend novy target nevytvoril
        // (to se nahlasi, viz uvod tridy). Pri neuspechu zustane puvodni
        // target i jeho handle nezmenene - volajici si handle nesmi prepsat
        // navratovou hodnotou. (Vyjimka CUDA: target, kteremu nevyjde alokace
        // na GPU, se jen oznaci jako rozbity, backlog Chyba-14.)
        // Backend, ktery vydava obraz se zpozdenim (CUDA), zahodi snimek, ktery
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

        // zmena rozmeru s obalem pro chyby za behu (viz uvod tridy);
        // failing = rada, do ktere selhani patri, operation = co se nahlasi
        TargetHandle resizeReported(bool& failing, const char* operation,
                                    TargetHandle target_h, uint32_t width, uint32_t height) noexcept
        {
            try
            {
                const TargetHandle result = backend.targetResize(target_h, width, height);
                if (result != TARGET_INVALID)
                {
                    failing = false;
                }
                return result;
            }
            catch (const std::exception& e)
            {
                reportRuntimeFailure(failing, resizeOperation(operation, width, height).text, e.what());
            }
            catch (...)
            {
                reportRuntimeFailure(failing, resizeOperation(operation, width, height).text, "neznama vyjimka");
            }
            return TARGET_INVALID;
        }

    public:

        // Objekt targetu (popis, rozmer) pro handle tohoto backendu. Odkaz
        // plati do pristi zmeny rozmeru nebo odebrani targetu (targetResize
        // muze objekt prestavet nebo premistit jeho pamet). Neplatny handle: kazdy backend vyhodi
        // std::runtime_error - volajici v enginu (FramePipeline::resize,
        // zachyceni v DrawListSubmit) proto pouzivaji jen handly, ktere si
        // predem overily (targetIsValid) nebo samy vytvorily.
        Target& targetGet(TargetHandle targetHandle)
        {
            return backend.targetGet(targetHandle);
        }

        // Patri handle zivemu targetu tohoto backendu? Prehrani draw listu
        // timhle overi target od hry (SetFramebuffer, SetDepthbuffer) driv,
        // nez ho pouzije (Stabilita-6). Jedno vyhledani v registru, nehazi.
        bool targetIsValid(TargetHandle targetHandle) const noexcept
        {
            return backend.targetIsValid(targetHandle);
        }

        // handle-based kresleni - backend cerpa z vlastni residency (identita = MeshHandle);
        // nevalidni/nezaregistrovany handle se tise preskoci; selhani backendu
        // (vyjimka) se nahlasi a kresleni se preskoci (viz uvod tridy)
        void drawMesh(const DrawingState& drawingState, Assets::MeshHandle h, const Mtx4& transform, const Core::Color& color = Core::Color::Grayscale(0.3f), bool wiredFlag = false) noexcept
        {
            if constexpr (!Backend::kFeatures.distortion)
            {
                if (drawingState.distorts(wiredFlag))
                {
                    return;
                }
            }
            try
            {
                backend.drawMesh(drawingState, h, transform, color, wiredFlag);
                if (drawFailing) [[unlikely]]
                {
                    drawFailing = false;   // bezna cesta jen cte, nezapisuje
                }
            }
            catch (const std::exception& e)
            {
                reportRuntimeFailure(drawFailing, "drawMesh", e.what());
            }
            catch (...)
            {
                reportRuntimeFailure(drawFailing, "drawMesh", "neznama vyjimka");
            }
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
        void drawMeshBatch(const DrawingState& drawingState, Assets::MeshHandle h,
                           const MeshDrawItem* items, uint32_t count,
                           bool wiredFlag = false) noexcept
        {
            if constexpr (!Backend::kFeatures.distortion)
            {
                if (drawingState.distorts(wiredFlag))
                {
                    return;
                }
            }
            try
            {
                backend.drawMeshBatch(drawingState, h, items, count, wiredFlag);
                if (drawFailing) [[unlikely]]
                {
                    drawFailing = false;
                }
            }
            catch (const std::exception& e)
            {
                reportRuntimeFailure(drawFailing, "drawMeshBatch", e.what());
            }
            catch (...)
            {
                reportRuntimeFailure(drawFailing, "drawMeshBatch", "neznama vyjimka");
            }
        }

        // Ladici osy: tri usecky delky 1 z pocatku transform (X, Y, Z) do
        // navazaneho framebufferu, bez hloubkoveho testu (prekryvaji vse
        // nakreslene drive). Bez platneho framebufferu nic. Usecky si orezava
        // backend sam. Backendy pri tom nealokuji a vyjimku nehazi, ale bez noexcept
        // a bez obalu - vyjimka z budouciho backendu by vysla ven.
        void drawAxis(const DrawingState& drawingState, const Mtx4& transform)
        {
            backend.drawAxis(drawingState, transform);
        }

        // 2D pres obraz (DrawList::drawRect, drawImage, drawText): obdelniky v
        // pixelech od rohu viewportu do navazaneho framebufferu, v poradi, bez
        // hloubky a orezane viewportem. Textura je drawingState.texture;
        // INVALID = plna barva, bez obsahu v backendu nebo sam cil se nekresli nic.
        // Bez platneho framebufferu nic.
        void drawQuads(const DrawingState& drawingState, const OverlayQuad* quads, uint32_t count) noexcept
        {
            if constexpr (Backend::kFeatures.overlay)
            {
                backend.drawQuads(drawingState, quads, count);
            }
            else if (!std::exchange(overlayReported, true)) [[unlikely]]
            {
                Core::Log::warning("backend %s neumi 2D pres obraz - napisy a obrazky se nenakresli (dalsi se nehlasi)", kBackendName);
            }
        }

        // Vyplni navazany framebuffer barvou drawingState.clearColor a navazany depth
        // buffer hodnotou "nejdal" (kDepthFar) - vzdy CELY target, viewport
        // se ignoruje. Neplatny nebo nenavazany target se preskoci.
        void clear(const DrawingState& drawingState) noexcept
        {
            backend.clear(drawingState);
        }

        // Uzavre snimek nakresleny do barevneho targetu a vrati obraz, ktery se
        // ma ted ukazat (posle ho prezenter, FramePresenter). Vola se jednou za
        // snimek, po poslednim kresleni.
        //  - CUDA vrati predchozi snimek (soubeh CPU a GPU, Present-1), prvni je
        //    tedy prazdny; ostatni vrati prave nakresleny.
        //  - Obraz plati do dalsiho volani backendu, pak ho muze prepsat.
        //  - Neplatny handle, hloubka, textura nebo rozbity backend: prazdny.
        [[nodiscard]] PresentImage finishFrame(TargetHandle targetHandle) noexcept
        {
            return backend.finishFrame(targetHandle);
        }

        // Zjistil posledni finishFrame, ze karta prestala odpovidat (restart
        // ovladace)? Backend uz nic nenakresli, zbyva ho zrusit a vytvorit novy.
        // Umi to rict jen Direct3D 12 (Chyba-39), ostatni vraci vzdy false.
        bool deviceLost() const noexcept
        {
            return backend.deviceLost();
        }

        // Vrati uz uzavreny snimek, ktery finishFrame jeste nevydal, a dal ho
        // nedrzi; pocka, az bude hotovy. Smycka si ho vyzvedne pred zmenou
        // rozmeru targetu, ktera by ho zahodila - jinak by se pri tazeni okraje
        // okna nekreslilo nic. Backend bez zpozdeni (DIB) vraci vzdy prazdny.
        [[nodiscard]] PresentImage pendingFrame() noexcept
        {
            return backend.pendingFrame();
        }

        // Pripravi misto na capacity bodovych svetel (1 az PointLights::kMax), jen
        // pri startu; kdyz to nejde, vyhodi vyjimku. Backend, ktery je neumi, nic nedela.
        // Kdyz pozdeji ve snimku dojde pamet (Direct3D 12), kresli se bez nich a ohlasi se to.
        void pointLightsReserve(uint32_t capacity)
        {
            backend.pointLightsReserve(capacity);
        }

        // index-te svetlo dalsiho kresleni (jejich pocet je v DrawingState::
        // pointLights); 0 zacina novy seznam, dalsi jdou po rade a pod capacity.
        // Drivejsi kresleni snimku si sva svetla necha a dalsi je maji i po
        // zachyceni obrazu nebo zmene rozmeru targetu.
        void pointLightSet(uint32_t index, const PointLightData& light) noexcept
        {
            backend.pointLightSet(index, light);
        }

        // Mapa stinu width x height (ShadowMap.h), jen pri startu. Backend, ktery
        // stiny neumi, vrati TARGET_INVALID; kdyz nevznikne, vyhodi vyjimku.
        TargetHandle shadowMapCreate(uint32_t width, uint32_t height)
        {
            return backend.shadowMapCreate(width, height);
        }

        // Mezi Begin a End se do mapy kresli (DrawingState::shadowPass, jen
        // hloubka); Begin ji s clear celou smaze. Mimo ne ji ostatni kresleni cte
        // (DrawingState::shadows, pointLights). Neplatny handle nedela nic.
        void shadowMapBegin(TargetHandle map, bool clear) noexcept
        {
            backend.shadowMapBegin(map, clear);
        }

        // Jen mezi Begin a End: smaze cast mapy, zbytek necha. Cast musi lezet v mape cela.
        void shadowMapClear(TargetHandle map, const Viewport& area) noexcept
        {
            backend.shadowMapClear(map, area);
        }

        void shadowMapEnd(TargetHandle map) noexcept
        {
            backend.shadowMapEnd(map);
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
            if (!mesh.isValid()) [[unlikely]]
            {
                Core::Log::error("backend: mesh %u/%u ma neplatna data (zmenena po registraci?) - nenahraje se a nebude se kreslit",
                                 static_cast<unsigned>(h.index), static_cast<unsigned>(h.generation));
                GLIBPP_CONTRACT_ASSERT(false, "neplatna data meshe pri nahrani do backendu - viz hlaseni (Core::Log)");
                return;
            }
            backend.meshRegister(h, mesh);
        }

        // ---- streamovane site (backlog Streaming-20) ----
        // Misto pro sit (ResourceManager::meshRegisterStreamed) ohlasi pri startu meshReserve;
        // jeho obsah se meni jen z render vlakna mezi snimky. Misto bez obsahu se nekresli.
        // Umi to jen backend s nahravacem (Backend::MeshUploader, MeshStreaming.h).
        void meshReserve(Assets::MeshHandle h)
        {
            backend.meshReserve(h);
        }

        // Zapoji sit, kterou nahral nahravac backendu, bez kopirovani; stary obsah uvolni.
        // Selhani se ohlasi a misto zustane prazdne.
        template <typename Staged>
        bool meshAttach(Assets::MeshHandle h, Staged&& staged) noexcept
        {
            try
            {
                if (backend.meshAttach(h, std::move(staged)))
                {
                    meshStreamFailing = false;
                    return true;
                }
                reportRuntimeFailure(meshStreamFailing, "meshAttach", "backend sit nezapojil");
            }
            catch (const std::exception& e)
            {
                reportRuntimeFailure(meshStreamFailing, "meshAttach", e.what());
            }
            catch (...)
            {
                reportRuntimeFailure(meshStreamFailing, "meshAttach", "neznama vyjimka");
            }
            return false;
        }

        // uvolni obsah mista; misto bez obsahu se nemeni
        void meshEvict(Assets::MeshHandle h) noexcept
        {
            backend.meshEvict(h);
        }

        // notifikace o zmene dat meshe (dynamicke meshe) - backend si obnovi svou kopii
        // pozic a UV a take normal, barev a vlastnich hodnot vrcholu (ty jen, kdyz je mesh mel
        // uz pri registraci). Indexy se menit nesmi a nekopiruji se; mesh s jinym poctem
        // vrcholu nez pri registraci se preskoci; UV jine delky nez 2 na vrchol
        // zustanou puvodni; normaly, barvy a vlastni hodnoty jineho poctu na vrchol stejne. Zatim bez hlaseni (Chyba-26).
        // Kdyz dojde pamet, muze se zmenit jen cast (Direct3D 12, ohlasi se).
        void meshUpdate(Assets::MeshHandle h, const Geometry::MeshData& mesh) noexcept
        {
            backend.meshUpdate(h, mesh);
        }

        // Ohlasi vertex shader, kterym se bude kreslit (jen pri startu, z
        // FramePipeline::uploadResources pro kazdy material; opakovane volani
        // nic nedela). Backend si k nemu pripravi svou verzi. Kdyz ji shader
        // nema nebo ji ovladac neprijme, vyhodi vyjimku. Kresleni s
        // neohlasenym shaderem se preskoci a jednou ohlasi (DIB ho nakresli).
        void vertexShaderRegister(const Assets::VertexProgram& shader)
        {
            backend.vertexShaderRegister(shader);
        }

        // registrace textury v backendu - identita = TextureHandle; backend si pod
        // handlem vytvori vlastni residency (DIB: ShaderResource target, GL: texturu)
        // vola se jednou pri startu z FramePipeline::uploadResources, stejne jako meshRegister,
        // a stejne jako on pri neuspechu vyhodi vyjimku
        void textureRegister(Assets::TextureHandle h, const Assets::TextureData& texture)
        {
            backend.textureRegister(h, texture);
        }

        // residency target textury (DIB: ShaderResource target, GL: textura FBO
        // attachmentu) - umoznuje bindnout texturu jako framebuffer commandem
        // SetFramebuffer a kreslit do ni (render-to-texture);
        // INVALID = textura nezaregistrovana / backend render-to-texture neumi.
        // Smysl ma jen u dynamicke textury: staticka se vzorkuje ze zmensenych
        // urovni, takze ji OpenGL target nevyda vubec
        TargetHandle textureTargetGet(Assets::TextureHandle h) noexcept
        {
            return backend.textureTargetGet(h);
        }

        // kopie barevneho obsahu targetu (napr. framebuffer -> capture textura
        // na konci framu; GL: glCopyImageSubData); nekompatibilni rozmery
        // nebo nevalidni handly se tise preskoci
        void targetCopyColor(TargetHandle src, TargetHandle dst) noexcept
        {
            backend.targetCopyColor(src, dst);
        }

        // vizualizace hloubky: depth target (float) -> barevny target jako
        // grayscale (near svetla, far cerna); konverzi formatu dela backend
        void targetCopyDepthGray(TargetHandle src, TargetHandle dst) noexcept
        {
            backend.targetCopyDepthGray(src, dst);
        }

        // Umi backend drawDepthPanel? Nemeni se za behu.
        bool depthPanels() const noexcept
        {
            return backend.depthPanels();
        }

        // Nakresli hloubku jako obrazek do casti barvy (rozdeleny pohled, SplitView.h).
        // depth je hloubka okna (rozmer a vzorky jako color), nebo s
        // panel.shadowMap mapa stinu. Vola se mezi prikazy kresleni, hloubku ani zbytek
        // barvy nemeni. Neplatny handle, jiny druh, rozmer nebo pocet vzorku a
        // panel.source mimo hloubku: nic.
        void drawDepthPanel(TargetHandle color, TargetHandle depth, const DepthPanel& panel) noexcept
        {
            if (!backend.targetIsValid(color) || !backend.targetIsValid(depth))
            {
                return;
            }
            const RenderTargetDescriptor& from = backend.targetGet(depth).descriptor;
            const Viewport& source = panel.source;
            if (uint64_t(source.x) + source.width > from.width || uint64_t(source.y) + source.height > from.height
                || (!panel.shadowMap && from.samples != backend.targetGet(color).descriptor.samples))
            {
                return;
            }
            backend.drawDepthPanel(color, depth, panel);
        }

        // Precte obsah targetu do pameti procesoru (ukladani snimku): barvu,
        // nebo hloubku vcetne mapy stinu. Vola se mezi snimky, po finishFrame, a
        // cte, co je v targetu ted; obraz z finishFrame plati dal. S vic
        // vzorky na pixel je barva slozena, hloubka ma jeden ze vzorku.
        // Pomale: ceka na kartu a alokuje. false = neplatny handle, backend to
        // neumi, nebo se to nepovedlo; out je prazdny a krome neplatneho handlu
        // se to pokazde nahlasi.
        bool targetRead(TargetHandle target, TargetCopy& out) noexcept
        {
            out = {};
            try
            {
                if (backend.targetRead(target, out))
                {
                    return true;
                }
                if (backend.targetIsValid(target))
                {
                    Core::Log::error("backend: targetRead selhalo: target nejde precist");
                }
            }
            catch (const std::exception& e)
            {
                Core::Log::error("backend: targetRead selhalo: %s", e.what());
            }
            catch (...)
            {
                Core::Log::error("backend: targetRead selhalo");
            }
            out = {};
            return false;
        }

        // ---- streamovane textury (backlog Streaming-12) ----
        // Obsah mista pro streamovanou texturu (ResourceManager::
        // textureRegisterStreamed) se za behu nahrava a uvolnuje. Vola je JEN
        // render vlakno a JEN mezi snimky - na zacatku iterace smycky, pred
        // krokem snimku. Predchozi snimek muze na backendu jeste bezet (CUDA
        // finishFrame ceka jen na snimek pred nim - Present-1): backend smi stary
        // obsah uvolnit jen tak, aby ho uvolnil az po vsem, co je zarazene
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
        // retired (nepovinne): backend do nej presune obsah, ktery z mista
        // vyndal (predchozi obsah, u textureEvict ten uvolneny), aby ho
        // volajici uvolnil jinde nez na render vlakne - velke bloky na halde
        // by jinak cekaly na zamek haldy (Chyba-23). Bez retired ho backend
        // uvolni sam. Backend, ktery obsah v pameti procesoru nedrzi (CUDA),
        // retired nechava prazdne;
        // OpenGL do nej da prave nahrane pixely, ktere uz nepotrebuje.
        bool textureStream(Assets::TextureHandle h, PreparedTexture&& texture, PreparedTexture* retired = nullptr) noexcept
        {
            try
            {
                if (backend.textureStream(h, std::move(texture), retired))
                {
                    streamFailing = false;
                    return true;
                }
                reportRuntimeFailure(streamFailing, "textureStream", "backend texturu nenahral");
            }
            catch (const std::exception& e)
            {
                reportRuntimeFailure(streamFailing, "textureStream", e.what());
            }
            catch (...)
            {
                reportRuntimeFailure(streamFailing, "textureStream", "neznama vyjimka");
            }
            return false;
        }

        // textureAttach zapoji do mista texturu, kterou uz nahral nahravac
        // backendu mimo render vlakno (TextureUpload.h, Streaming-13) - bez
        // kopirovani; stary obsah uvolni. Jen backend s vlastnim nahravacem
        // (Backend::TextureUploader) ho implementuje;
        // backend bez nej dostane obsah pres textureStream. Kontrakt a
        // hlaseni selhani jako u textureStream.
        template <typename Staged>
        bool textureAttach(Assets::TextureHandle h, Staged&& staged) noexcept
        {
            try
            {
                if (backend.textureAttach(h, std::move(staged)))
                {
                    streamFailing = false;
                    return true;
                }
                reportRuntimeFailure(streamFailing, "textureAttach", "backend texturu nezapojil");
            }
            catch (const std::exception& e)
            {
                reportRuntimeFailure(streamFailing, "textureAttach", e.what());
            }
            catch (...)
            {
                reportRuntimeFailure(streamFailing, "textureAttach", "neznama vyjimka");
            }
            return false;
        }

        // Ohlasi streamovane misto pri nahrani assetu (FramePipeline::
        // uploadResources, pri startu): backend si muze predem pripravit
        // evidenci, aby pozdejsi textureStream / textureAttach za behu
        // nealokovalo (Chyba-23). Selhani = vyjimka (start). Vychozi nic nedela.
        void textureReserve(Assets::TextureHandle h)
        {
            backend.textureReserve(h);
        }

        // Konec nahravani assetu pri startu (FramePipeline::uploadResources):
        // backend, ktery nahrava po davkach, tu dokonci posledni. Selhani =
        // vyjimka (start), aby se neukazalo az poskozenym snimkem. Vychozi nic
        // nedela.
        void uploadFinish()
        {
            backend.uploadFinish();
        }

        // uvolni obsah mista (retired viz textureStream); misto bez obsahu se nemeni
        void textureEvict(Assets::TextureHandle h, PreparedTexture* retired = nullptr) noexcept
        {
            backend.textureEvict(h, retired);
        }

        // ma textura (bezna i streamovana) v backendu obsah, ze ktereho se kresli?
        bool textureResident(Assets::TextureHandle h) const noexcept
        {
            return backend.textureResident(h);
        }

        // Novy stav kresleni s vychozimi hodnotami (DrawingState: jednotkove
        // matice, viewport 800 x 600, shader Lambert, zadne targety ani
        // textura, svetlo od kamery). FramePipeline si ho bere kazdy snimek
        // znovu a plni ho podle FrameInfo a draw listu, takze nic nepretrva
        // do dalsiho snimku.
        DrawingState createDrawingState() noexcept
        {
            return backend.createDrawingState();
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
            if (on == frameStatsOn)
            {
                return;
            }
            frameStatsOn = on;
            backend.frameStatsEnable(on);
        }

        bool frameStatsEnabled() const noexcept
        {
            return frameStatsOn;
        }

        FrameStats frameStatsTake() noexcept
        {
            return backend.frameStatsTake();
        }

    };

}
