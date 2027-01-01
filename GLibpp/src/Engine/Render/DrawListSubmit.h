#pragma once

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <iterator>
#include <memory>
#include <utility>

#include "DrawCommand.h"
#include "DrawingState.h"
#include "TargetHandle.h"
#include "TextureFormat.h"
#include "MeshDrawItem.h"
#include "Material.h"
#include "ResourceManager.h"
#include "Contract.h"
#include "Log.h"

namespace GLibpp::Render
{

    // Submit faze: prehraje linearni seznam draw commandu do backendu.
    //
    // Co slibuje:
    //  - Commandy se provadeji v poradi, v jakem jsou v seznamu. Stavove
    //    commandy (SetView, SetProjection, SetViewport, SetFramebuffer,
    //    SetDepthbuffer, SetDebugTint, SetLight, SetVertexParams, SetFog, SetAnimationTime, CastShadows, AddPointLight, SetNormalMaps, SetSpecular, SetParallax, SetDisplacement) meni stav pruchodu; kazde
    //    kresleni a kazdy Clear vidi presne ten, ktery byl nastaven pred nim.
    //  - Kazdy DrawMesh s platnou instanci se vykresli prave jednou, s
    //    transformaci world * localTransform, s odstinem sve instance a s
    //    jejim materialem (shader, textura, priznaky; instance bez materialu
    //    s vychozim) - krome
    //    instance, jejiz obalka meshe (ResourceManager::meshBounds) lezi po
    //    teto transformaci CELA mimo pohledove teleso aktualni projekce a
    //    pohledu (Geometry::boundsOutsideClip, backlog Funkce-16): ta se
    //    preskoci, backend ji vubec nedostane. Kdyz vertex shader materialu
    //    vrcholy posouva, pocita se s obalkou zvetsenou o ten posun. Plati pro plnene i dratene
    //    modely; mesh bez obalky (prazdny, dynamicky) se neodrezava nikdy.
    //    Cena: 8 rohu obalky na instanci (s posunem 16) (nasobeni maticemi), zadna alokace.
    //    DrawMesh bez meshe (MESH_HANDLE_INVALID) se tise preskoci
    //    (prvni snimky kresli vychozi stav hry).
    //  - Slucovani do davek: souvisly usek DrawMesh commandu se STEJNYM meshem
    //    a STEJNYM materialem (handlem) se preda backendu jednim volanim (drawMeshBatch), pokud jde o plnenou
    //    geometrii a je nastaveny depth buffer - o viditelnosti pak rozhoduje
    //    hloubka, takze poradi uvnitr davky je nepodstatne. Klicem davky je
    //    {mesh, material}; odstin je udaj instance a davku nedeli.
    //  - Davka nikdy neprekroci jiny command nez DrawMesh, takze vsechny jeji
    //    instance sdili tentyz stav a poradi pruchodu se nemeni.
    //  - Drateny model (Material::wireframe) se neslucuje nikdy a kresli se
    //    presne na svem miste v poradi: hloubku ignoruje, plati "posledni emit
    //    vyhrava". Bez nastaveneho depth bufferu se neslucuje nic.
    //
    //  - DrawStatic nakresli zapecenou sadu (Assets::StaticSet, Engine-21) se
    //    stejnym vysledkem, jako by jeji objekty prisly v DrawMesh za sebou:
    //    tytez materialy, orez i pravidla davek, jen poradi objektu sada
    //    nezarucuje - obraz je tedy stejny pro plne modely s hloubkou.
    //    Vyjimka: vynecha objekty mimo jejich rozsah vzdalenosti
    //    (MeshInstance::visibleFrom, visibleTo; meri se k pocatku objektu) a
    //    mimo dosah materialu (Material::maxDistance), DrawMesh kresli vzdy.
    //    Bunky mimo pohledove teleso se zahodi cele, bez ohledu
    //    na pocet objektu. Davka ma nejvys tolik polozek co vetsi z aren
    //    (batchArena, SubmitState::staticArena). Se sousednimi DrawMesh se
    //    neslucuje.
    //
    //  - CastShadows nakresli sadu z pohledu svetla do mapy stinu
    //    (SubmitState::shadowMap) a dalsi kresleni ji ctou; ostatni stav
    //    necha, jak byl. Rusi ho SetLight a dalsi CastShadows. Co stin
    //    nevrha a kdy command nedela nic: DrawList::castShadows.
    //
    //  - AddPointLight prida bodove svetlo dalsimu kresleni; ma-li vrhat stin,
    //    nakresli sadu sesti pohledy kolem nej do SubmitState::pointShadowMap.
    //    Ktera svetla se vynechaji: DrawList::addPointLight.
    //
    //  - Streamovana textura (ResourceManager::textureRegisterStreamed,
    //    backlog Streaming-12): material s mistem, ktere v backendu nema
    //    obsah (backend.textureResident), kresli nahradni texturou mista; je-li
    //    i ta streamovana bez obsahu, jeji nahradni atd. (retez kvalit konci
    //    beznou texturou) - hra se na pripravenost neptá a nic nebliká.
    //  - Zachyceni obrazu: CopyColor zkopiruje barvu PRAVE NASTAVENEHO
    //    framebufferu do textury, CopyDepthGray prevede prave nastaveny depth
    //    buffer do textury jako odstiny sedi. Provedou se na svem miste v
    //    poradi, takze textura dostane obraz se vsim, co se nakreslilo pred
    //    commandem, a s nicim, co prijde po nem. Stav (drawingState) nemeni.
    //  - Obraz textury v backendu ma po zachyceni rozmer zdroje: kdyz se lisi
    //    (typicky po zmene velikosti okna), pred kopii se na nej zmeni
    //    (captureTargetResize - selhani hlasi backend ve vlastni rade, ktera
    //    nezakryje selhani okna). Kdyz se zmena nepovede, zachyceni se
    //    preskoci a pri tomze rozmeru zdroje se uz znovu nezkousi - dalsi
    //    pokus az po zmene rozmeru zdroje (SubmitState; Chyba-20). I
    //    prechodne selhani (napr. chvilkovy nedostatek pameti po zmene
    //    velikosti okna) tak zachyceni zablokuje az do zmeny rozmeru zdroje;
    //    obraz textury mezitim zustane posledni povedeny.
    //    Kanonicka TextureData v ulozisti zustava, jak byla.
    //  - Zachytava se jen do DYNAMICKE textury (TextureData::dynamic). Staticka
    //    ma v backendu filtracni urovne postavene z puvodniho obrazu a sampler
    //    cte je; zachyceny obraz by nikdo nevidel a zmena rozmeru by vedla ke
    //    cteni mimo ne. Do staticke textury se proto nezachyti nic.
    //  - Zachyceni se tise preskoci, kdyz neni odkud nebo kam kopirovat:
    //    zdroj neni nastaveny (TARGET_INVALID), textura je
    //    TEXTURE_HANDLE_INVALID, nema v backendu obraz (backend zachyceni
    //    neumi) nebo zmena rozmeru selhala (tu hlasi backend).
    //
    //  - Chyba hry v seznamu (chyba programatora, Core/Contract.h; backlog
    //    Stabilita-6): mesh nebo material instance, staticka sada, target nebo zachytavana textura,
    //    ktery neni *_INVALID a presto nicemu nepatri; hloubkovy target v
    //    SetFramebuffer nebo barevny v SetDepthbuffer; zachyceni do staticke
    //    textury nebo do sebe sama.
    //    V Debug zastavi assert. V Release se command preskoci - neplatny
    //    target se nenavaze (kresleni do dalsiho Set* jde do niceho a
    //    preskoci se) - a kazdy druh se nahlasi jen poprve za beh (Core::Log;
    //    co uz bylo nahlaseno, drzi volajici v SubmitState).
    //    Shader a texturu materialu overil ResourceManager pri registraci,
    //    tady se uz nekontroluji.
    //    Cena: SetFramebuffer a SetDepthbuffer s platnym handlem jedno az dve
    //    vyhledani v registru; DrawMesh porovnani meshe a materialu a na
    //    kazdy usek (i samostatny draw) vyhledani meshe, materialu a jeho textury. Hlaseni a assert jen pri chybe.
    //
    // Co neslibuje: poradi instanci uvnitr jedne davky; zda se osamoceny draw
    // preda pres drawMesh, nebo jako davka o jedne polozce; ze neplatny handle
    // uprostred useku davku nerozdeli (dnes ji rozdeli); ze se neopakuje
    // nepovedena zmena rozmeru textury, kterou seznam zachytava ze dvou
    // zdroju ruzneho rozmeru (pamatuje se jen posledni rozmer), nebo kdyz
    // selhava vic textur nez SubmitState::kCaptureFailures.
    //
    // batchArena je pracovni pole volajiciho (zadna alokace za behu). Usek
    // delsi nez arena se rozdeli do vice davek; s prazdnou arenou se
    // neslucuje.
    //
    // Od backendu potrebuje metody drawMesh, drawMeshBatch, drawAxis, clear a
    // targetIsValid a targetGet s descriptor.format (stav kresleni je DrawingState,
    // handly targetu Render::TargetHandle);
    // pro zachyceni navic textureTargetGet (a u targetu
    // descriptor.width a descriptor.height), captureTargetResize, targetCopyColor
    // a targetCopyDepthGray; pro stiny shadowMapBegin, shadowMapClear a shadowMapEnd.
    // Vola se z render vlakna; resources musi byt po freeze(). drawingState musi
    // prijit s targety, ktere backend zna, nebo s TARGET_INVALID (jako z
    // createDrawingState): prehrani overuje jen targety nastavene commandem.
    struct SubmitState;
    template <typename Backend>
    void submitDrawList(Backend& backend, DrawingState& drawingState,
                        const DrawCommand* first, const DrawCommand* last,
                        const Assets::ResourceManager& resources,
                        MeshDrawItem* batchArena, size_t batchArenaCapacity,
                        SubmitState& state);

    // Druhy chyb hry, ktere prehrani hlasi (kazdy jednou za beh).
    enum class SubmitMisuse : uint32_t
    {
        UnknownMesh,           // DrawMesh: mesh instance neni v ulozisti
        UnknownMaterial,       // DrawMesh: material instance neni v ulozisti
        UnknownFramebuffer,    // SetFramebuffer: target backend nezna
        UnknownDepthbuffer,    // SetDepthbuffer: target backend nezna
        UnknownCaptureTexture, // CopyColor/CopyDepthGray: textura neni v ulozisti
        StaticCaptureTexture,  // zachyceni do staticke textury
        CaptureIntoItself,     // zachyceni do textury navazane jako zdroj
        DepthAsFramebuffer,    // SetFramebuffer: hloubkovy target (nema barvu)
        ColorAsDepthbuffer,    // SetDepthbuffer: barevny target (nema hloubku)
        UnknownStaticSet,      // DrawStatic, CastShadows, AddPointLight: sada neni v ulozisti
        UnknownImage,          // DrawQuads: textura neni v ulozisti
        Count
    };

    // Co si prehrani pamatuje mezi snimky: co uz nahlasilo (chyba hry
    // opakovana kazdy snimek se nahlasi jen jednou) a ktera zachyceni se
    // nepovedla (nezkousi se znovu, dokud se nezmeni rozmer zdroje). Drzi ho
    // volajici - FramePipeline po cely beh. Prehrani nic nealokuje; jedina
    // pamet navic je arena pro davky statickych sad, a tu pripravi
    // reserveStaticArena pri startu.
    struct SubmitState
    {
        uint32_t reported = 0;   // bit = SubmitMisuse

        bool wasReported(SubmitMisuse m) const noexcept
        {
            return (reported >> static_cast<uint32_t>(m)) & 1u;
        }

        // Pracovni pole pro davky z DrawStatic. Bez nej (nebo kdyz je mensi) se
        // pouzije batchArena volajiciho a velke useky se rozdeli do vic davek.
        std::unique_ptr<MeshDrawItem[]> staticArena;
        size_t staticArenaCapacity = 0;

        // Mapa stinu a jeji strana; vytvori ji FramePipeline pri startu, bez ni
        // command CastShadows nedela nic.
        TargetHandle shadowMap = TARGET_INVALID;
        uint32_t shadowMapSize = 0;
        bool shadowMapDrawn = false;   // CastShadows ji plnil; nuluje ten, koho to zajima
        // Co v mape je od minula: pasma, sada a poradi prehrani (ShadowMap::reuse).
        // Do mapy proto nesmi kreslit nikdo jiny. Snimek, ktery backend zahodil
        // (ztracena karta), se tu nepozna: spatna pasma zmizi nejpozdeji po
        // ShadowSettings::farInterval snimcich.
        ShadowMap shadowsBefore;
        Assets::StaticSetHandle shadowSetBefore = Assets::STATIC_SET_HANDLE_INVALID;
        uint32_t shadowFrame = 0;
        WorldPosition shadowOriginBefore;   // od ceho se pasma v shadowsBefore meri

        // Totez pro stiny bodovych svetel; bez ni sviti bez stinu.
        TargetHandle pointShadowMap = TARGET_INVALID;
        uint32_t pointShadowTile = 0;     // strana jedne steny (PointShadowFace)
        uint32_t pointShadowLights = 0;   // kolik svetel se do mapy vejde
        uint32_t softShadowSamples = 18;  // softShadowSampleCount(RenderSettings::softShadowSamples)
        uint32_t pointLights = 0;         // na kolik svetel se backend pripravil
        bool tooManyLightsReported = false;
        float pointShadowNear = PointLight{}.shadowNear;   // shadowNear tehoz svetla
        float pointShadowRange = 0.0f;    // nejdelsi dosah svetla, ktere do ni kreslilo; nuluje ten, koho to zajima

        uint32_t pointShadowPerRow() const noexcept
        {
            return PointLights::gridFor(pointShadowLights, pointShadowTile).tilesPerRow;
        }

        // Pripravi arenu pro capacity polozek (ResourceManager::
        // staticSetLargestRun). Nepovedena alokace vyhodi std::bad_alloc.
        void reserveStaticArena(size_t capacity)
        {
            if (capacity <= staticArenaCapacity)
            {
                return;
            }
            staticArena = std::make_unique_for_overwrite<MeshDrawItem[]>(capacity);
            staticArenaCapacity = capacity;
        }

        // Textura, jejiz obraz se nepodarilo zmenit na rozmer zdroje (jeden
        // zaznam na texturu). Novy zaznam jde do prazdneho mista; kdyz zadne
        // neni, prepise se jiny zaznam (dokola) a jeho textura se zkusi
        // znovu - pri vic selhavajicich texturach nez kCaptureFailures se
        // tak muze kazda zkouset kazdy snimek.
        struct CaptureFailure
        {
            Assets::TextureHandle texture = Assets::TEXTURE_HANDLE_INVALID;
            uint32_t width = 0;
            uint32_t height = 0;
        };
        static constexpr size_t kCaptureFailures = 4;
        CaptureFailure captureFailures[kCaptureFailures];
        uint32_t nextCaptureFailure = 0;

        CaptureFailure* findCaptureFailure(Assets::TextureHandle texture) noexcept
        {
            for (CaptureFailure& f : captureFailures)
            {
                if (f.texture == texture)
                {
                    return &f;
                }
            }
            return nullptr;
        }

        // misto pro novy zaznam: prazdne, jinak dalsi na rade
        CaptureFailure& newCaptureFailure() noexcept
        {
            if (CaptureFailure* empty = findCaptureFailure(Assets::TEXTURE_HANDLE_INVALID))
            {
                return *empty;
            }
            CaptureFailure& victim = captureFailures[nextCaptureFailure];
            nextCaptureFailure = (nextCaptureFailure + 1) % kCaptureFailures;
            return victim;
        }
    };

    namespace detail
    {

        // Co vrha stin do jednoho pasma mapy; stejne rozhrani jako PointShadowFace.
        struct CascadeCasters
        {
            const ShadowMap& shadows;
            uint32_t cascade;

            // ShadowSettings::casterDetail
            float detail() const noexcept
            {
                return shadows.settings.casterDetail;
            }

            bool everyFrame() const noexcept
            {
                return shadows.everyFrame(cascade);
            }

            bool largeEnough(float radius) const noexcept
            {
                return shadows.largeEnough(cascade, radius);
            }

            bool casts(const Vec4& center, float radius) const noexcept
            {
                return shadows.casts(cascade, center, radius);
            }
        };

        // Stav jednoho prehrani + executory jednotlivych commandu.
        template <typename Backend>
        struct DrawListReplay
        {

            using Cmd = DrawCommand;

            Backend& backend;
            DrawingState& drawingState;
            const Assets::ResourceManager& resources;
            MeshDrawItem* batchArena;
            size_t batchArenaCapacity;
            SubmitState& state;
            bool debugTint = false;   // SetDebugTint; kazdy snimek zacina bez nej
            float parallaxScale = 1.0f;   // SetParallax; kazdy snimek zacina s 1
            Displacement displacement;    // SetDisplacement
            bool normalMaps = true;   // SetNormalMaps; kazdy snimek zacina s nimi
            bool specular = true;     // SetSpecular; stejne

            // Chyba hry v seznamu: poprve nahlasit, v Debug zastavit (assert
            // az po hlaseni). Jen cesta selhani - na bezne ceste se nevola.
            template <typename Handle>
            void misuse(SubmitMisuse kind, Handle h) noexcept
            {
                static constexpr const char* kWhat[] = {
                    "DrawMesh s meshem, ktery neni v ulozisti",
                    "DrawMesh s materialem, ktery neni v ulozisti",
                    "SetFramebuffer s targetem, ktery backend nezna",
                    "SetDepthbuffer s targetem, ktery backend nezna",
                    "zachyceni do textury, ktera neni v ulozisti",
                    "zachyceni do staticke textury (jen dynamic)",
                    "zachyceni do textury, ktera je zaroven zdrojem",
                    "SetFramebuffer s hloubkovym targetem",
                    "SetDepthbuffer s barevnym targetem",
                    "DrawStatic, CastShadows nebo AddPointLight se sadou, ktera neni v ulozisti",
                    "drawImage s texturou, ktera neni v ulozisti",
                };
                static_assert(std::size(kWhat) == static_cast<size_t>(SubmitMisuse::Count));

                const uint32_t bit = 1u << static_cast<uint32_t>(kind);
                if ((state.reported & bit) == 0)
                {
                    state.reported |= bit;
                    Core::Log::error("draw list: %s (handle %u/%u) - command se preskoci; dalsi takove se nehlasi",
                                     kWhat[static_cast<uint32_t>(kind)],
                                     static_cast<unsigned>(h.index), static_cast<unsigned>(h.generation));
                }
                GLIBPP_CONTRACT_ASSERT(false, "chyba hry v draw listu - viz hlaseni (Core::Log)");
            }

            void run(const Cmd* it, const Cmd* last)
            {
                while (it != last)
                {
                    if (it->kind == Cmd::Kind::DrawMesh)
                    {
                        it = submitMeshRun(it, last);
                        continue;
                    }

                    kDispatch[static_cast<size_t>(it->kind)](*this, *it);
                    ++it;
                }
            }

            // Je objekt cely mimo pohled? Pripravi se jednou na usek se stejnym
            // materialem. Kam vertex shader vrcholy posouva, rika jeho sweep; bez
            // nej se neodrezava nic.
            struct Culling
            {
                enum class Rule { Plain, Moved, Never };
                Mtx4 viewProjection;
                Rule rule;
                const Assets::VertexProgram& shader;
                Mtx4 view;                    // jen pro Moved
                Assets::VertexBlock block;

                Culling(const DrawingState& drawingState, const Assets::VertexProgram& shader)
                    : viewProjection(drawingState.getViewProjection())
                    , rule(!shader.moves ? Rule::Plain : shader.sweep ? Rule::Moved : Rule::Never), shader(shader)
                {
                    if (rule != Rule::Moved)
                    {
                        return;
                    }
                    view = drawingState.getModelView(Mtx4::Identity());
                    block = drawingState.vertexBlock(shader);
                }

                bool outside(const Mtx4& model, const Geometry::MeshBounds& bounds) const
                {
                    if (rule == Rule::Plain) [[likely]]
                    {
                        return Geometry::boundsOutsideClip(viewProjection * model, bounds);
                    }
                    if (rule == Rule::Never)
                    {
                        return false;
                    }
                    return Geometry::boundsOutsideClip(viewProjection * model, view * model, bounds, sweep());
                }

                // totez pro obalku uz ve svetovych souradnicich
                bool outsideWorld(const Geometry::MeshBounds& bounds) const
                {
                    if (rule == Rule::Plain) [[likely]]
                    {
                        return Geometry::boundsOutsideClip(viewProjection, bounds);
                    }
                    if (rule == Rule::Never)
                    {
                        return false;
                    }
                    return Geometry::boundsOutsideClip(viewProjection, view, bounds, sweep());
                }

            private:
                auto sweep() const noexcept
                {
                    return [this](const Vec4* corners) noexcept { return shader.sweep(corners, block); };
                }
            };

            // Slouci co nejdelsi usek DrawMesh commandu se shodnym klicem davky do
            // jednoho volani backendu; vraci prvni command ZA zpracovanym usekem.
            //
            // Klic je {mesh, material} a u pohyblive textury jeste faze pohybu - odstin se zamerne NEUCASTNI: kazda instance
            // scenerie ma vlastni, takze s barvou v klici by se neslouclo nic.
            // Targety, pohled a svetlo v klici byt nemusi, usek je nikdy neprekroci.
            const Cmd* submitMeshRun(const Cmd* first, const Cmd* last)
            {
                const Cmd::DrawMeshPayload& head = first->drawMesh;
                if (!checkDrawable(head)) [[unlikely]]
                {
                    return first + 1;
                }

                const Assets::Material& material = resources.materialGet(head.material);
                const Geometry::MeshBounds bounds = resources.drawnBounds(head.mesh, material);
                const float phase = material.usedPhase(head.motionPhase);
                bindMaterial(material, phase);
                const Culling culling(drawingState, *material.vertexShader);

                // Davkuje se jen tam, kde je poradi uvnitr davky nepodstatne: vyplnene
                // trojuhelniky s bindnutou hloubkou (o viditelnosti rozhoduje depth
                // buffer). Drateny model hloubku ignoruje - debug overlay, kde plati
                // "posledni emit vyhrava" - takovy draw proto jde sam.
                if (material.wireframe || drawingState.depthbufferHandle == TARGET_INVALID || batchArenaCapacity == 0)
                {
                    if (!culling.outside(head.model, bounds))   // jinak mimo pohled
                    {
                        backend.drawMesh(drawingState, head.mesh, head.model, head.color, material.wireframe);
                    }
                    return first + 1;
                }

                size_t count = 0;
                const Cmd* it = first;
                for (; it != last && it->kind == Cmd::Kind::DrawMesh && count < batchArenaCapacity; ++it)
                {
                    // shodne handly = platne handly, overit stacilo prvni
                    const Cmd::DrawMeshPayload& draw = it->drawMesh;
                    if (!(draw.mesh == head.mesh) || !(draw.material == head.material))
                    {
                        break;
                    }
                    if (draw.motionPhase != head.motionPhase && material.usedPhase(draw.motionPhase) != phase)
                    {
                        break;   // textura se hybe jinak
                    }

                    if (culling.outside(draw.model, bounds))
                    {
                        continue;   // mimo pohled
                    }
                    batchArena[count++] = { draw.model, draw.color };
                }

                sendBatch(head.mesh, batchArena, count);
                return it;
            }

            void sendBatch(Assets::MeshHandle mesh, const MeshDrawItem* batch, size_t count)
            {
                if (count == 0)
                {
                    return;
                }
                if (count == 1)
                {
                    backend.drawMesh(drawingState, mesh, batch[0].transform, batch[0].color, false);
                }
                else
                {
                    backend.drawMeshBatch(drawingState, mesh, batch, static_cast<uint32_t>(count), false);
                }
            }

            // Je cely objekt dal nez distance od kamery? Meri se ke stredu obalky v
            // prostoru kamery (view) mene polomer obalky; detail zkracuje oboji.
            static bool fartherThan(const Mtx4& view, const Mtx4& model, const Geometry::MeshBounds& b, float distance, float detail)
            {
                if (!b.bounded)
                {
                    return false;
                }
                const Vec4 center = view * (model * Vec4((b.min.x + b.max.x) * 0.5f, (b.min.y + b.max.y) * 0.5f,
                                                         (b.min.z + b.max.z) * 0.5f, 1.0f));
                const float hx = (b.max.x - b.min.x) * 0.5f;
                const float hy = (b.max.y - b.min.y) * 0.5f;
                const float hz = (b.max.z - b.min.z) * 0.5f;
                float scale = 0.0f;   // nejvetsi meritko modelu (delka sloupce 3x3)
                for (int c = 0; c < 3; ++c)
                {
                    const float l = model.at(0, c) * model.at(0, c) + model.at(1, c) * model.at(1, c) + model.at(2, c) * model.at(2, c);
                    if (l > scale)
                    {
                        scale = l;
                    }
                }
                const float reach = (distance + std::sqrt((hx * hx + hy * hy + hz * hz) * scale)) * detail;
                return center.x * center.x + center.y * center.y + center.z * center.z > reach * reach;
            }

            // Zapecena sada: nejdriv viditelnost bunek, pak useky {mesh,
            // material} a v nich jen polozky viditelnych bunek. Handly meshu a
            // materialu overila registrace sady.
            // cameraView = pohled kamery, od ktere se meri vzdalenosti; pri
            // kresleni stinu (shadows) je v drawingState pohled svetla.
            template <typename Casters = CascadeCasters>
            void submitStaticSet(const Assets::StaticSet& set, const Mtx4& cameraView, const Casters* shadows = nullptr)
            {
                // Sada je zapecena ve svetovych souradnicich, kresli se od pocatku kresleni.
                const WorldPosition origin = drawingState.getOrigin();
                const bool relocated = drawingState.isRelocated();
                const auto placedPoint = [&origin, relocated](const Vec4& p)
                {
                    return relocated ? WorldPosition(p).relativeTo(origin) : p;
                };
                const auto placedBounds = [&placedPoint](const Geometry::MeshBounds& b)
                {
                    return Geometry::MeshBounds{ placedPoint(b.min), placedPoint(b.max), b.bounded };
                };
                // vraci source, nebo jeho presunutou kopii v storage
                const auto placedModel = [&placedPoint, relocated](const Mtx4& source, Mtx4& storage) -> const Mtx4&
                {
                    if (!relocated) [[likely]]
                    {
                        return source;
                    }
                    const Vec4 place = placedPoint(Vec4(source.at(0, 3), source.at(1, 3), source.at(2, 3), 1.0f));
                    storage = source;
                    storage.at(0, 3) = place.x;
                    storage.at(1, 3) = place.y;
                    storage.at(2, 3) = place.z;
                    return storage;
                };
                Mtx4 moved;

                // V bunce mohou byt objekty s ruznymi vertex shadery: je videt,
                // kdyz ji do zaberu dostane aspon jeden z nich.
                bool visible[Assets::StaticSet::kMaxCells] = {};
                bool whole[Assets::StaticSet::kMaxCells] = {};   // cela v zaberu: jeji polozky se neorezavaji (Rule::Plain)
                for (const Assets::VertexProgram* shader : set.vertexShaders)
                {
                    const Culling cells(drawingState, *shader);
                    for (size_t c = 0; c < set.cells.size(); ++c)
                    {
                        visible[c] = visible[c] || !cells.outsideWorld(placedBounds(set.cells[c]));
                    }
                }
                for (size_t c = 0; c < set.cells.size(); ++c)
                {
                    whole[c] = visible[c] && Geometry::boundsInsideClip(drawingState.getViewProjection(), placedBounds(set.cells[c]));
                }

                // Stin smi videt objekty dal, nez jsou (ShadowSettings::casterDetail):
                // vzdalenosti pro urovne detailu se nasobi, dosah materialu zkrati.
                const float detail = shadows ? shadows->detail() : 1.0f;
                const float farther = 1.0f / (detail * detail);   // nasobek vzdalenosti na druhou

                // dosah zobrazeni (Material::maxDistance): vzdalenost stredu
                // obalky od kamery v prostoru kamery, mene polomer obalky
                const Mtx4& view = cameraView;
                auto beyond = [&view, detail](const Mtx4& model, const Geometry::MeshBounds& b, float maxDistance)
                {
                    return maxDistance > 0.0f && fartherThan(view, model, b, maxDistance, detail);
                };

                // rozsah vzdalenosti instance (LOD): podle pocatku objektu, ne podle
                // obalky - urovne tehoz objektu maji ruzne obalky a jen spolecny
                // bod zaruci, ze se vystridaji bez mezery a bez prekryti
                auto outOfRange = [&view, farther](const Mtx4& model, const Assets::StaticSet::Range& range)
                {
                    if (!range.limited())
                    {
                        return false;
                    }
                    const Vec4 p = view * Vec4(model.at(0, 3), model.at(1, 3), model.at(2, 3), 1.0f);
                    return !range.contains((p.x * p.x + p.y * p.y + p.z * p.z) * farther);
                };

                // nejblizsi a nejvzdalenejsi pocatek objektu bunky od kamery (mocniny)
                struct
                {
                    float nearest, farthest;
                } reach[Assets::StaticSet::kMaxCells];
                for (size_t c = 0; c < set.cells.size(); ++c)
                {
                    if (!visible[c])
                    {
                        continue;
                    }
                    const Assets::StaticSet::Origins& origins = set.cellOrigins[c];
                    const Vec4 p = view * placedPoint(origins.center);
                    const float d = std::sqrt(p.x * p.x + p.y * p.y + p.z * p.z);
                    // poloha objektu v prostoru kamery se zaokrouhluje umerne vzdalenosti
                    // kamery od pocatku sveta, odmocnina a mocnina umerne d
                    const float fromWorld = static_cast<float>(std::fabs(origin.x) + std::fabs(origin.y) + std::fabs(origin.z));
                    const float slack = 1e-5f * (d + std::fabs(view.at(0, 3)) + std::fabs(view.at(1, 3)) + std::fabs(view.at(2, 3)) + fromWorld);
                    const float radius = origins.radius + slack;
                    const float nearest = d > radius ? d - radius : 0.0f, farthest = d + radius;
                    reach[c] = { nearest * nearest * farther, farthest * farthest * farther };
                }
                auto skipped = [&](const Assets::StaticSet::Part& part)
                {
                    if (shadows && !shadows->largeEnough(part.largest))
                    {
                        return true;
                    }
                    const Assets::StaticSet::Range& range = shadows ? part.casterRange : part.range;
                    return !visible[part.cell] || reach[part.cell].nearest >= range.to || reach[part.cell].farthest < range.from;
                };

                const bool ownArena = state.staticArenaCapacity > batchArenaCapacity;
                MeshDrawItem* const arena = ownArena ? state.staticArena.get() : batchArena;
                const size_t arenaCapacity = ownArena ? state.staticArenaCapacity : batchArenaCapacity;

                for (const Assets::StaticSet::Run& run : set.runs)
                {
                    const Assets::StaticSet::Part* const parts = set.parts.data() + run.firstPart;
                    uint32_t p = 0;
                    while (p < run.partCount && skipped(parts[p]))
                    {
                        ++p;
                    }
                    if (p == run.partCount)
                    {
                        continue;   // z useku neni videt nic
                    }

                    const Assets::Material& material = resources.materialGet(run.material);
                    const Geometry::MeshBounds bounds = resources.drawnBounds(run.mesh, material);
                    if (shadows && (material.wireframe || !material.vertexShader->castsShadow || !(material.shadowOpacity > 0.0f)))
                    {
                        continue;
                    }
                    bindMaterial(material, run.motionPhase);
                    if (shadows)
                    {
                        drawingState.fragmentShader = Assets::FragmentShaderId::Solid;   // barva se nepise
                        if (!shadows->everyFrame() && !material.vertexShader->steady)
                        {
                            drawingState.vertexShader = &Assets::kVertexProgram<Assets::VertexTransform>;   // v klidu
                        }
                    }
                    // Posunuti ve stinu zustava i v pasmech, ktera se kresli jen nekdy
                    // (everyFrame): od stare kamery se lisi o milimetry, puvodni povrch o cely posun.
                    const bool moves = drawingState.movesSurface();
                    const float displaced = drawingState.displacement;
                    const float measuredRange = drawingState.measured.heightRange;
                    const Culling culling(drawingState, *material.vertexShader);
                    // kdy se nesmi davkovat: viz submitMeshRun
                    const bool single = material.wireframe || drawingState.depthbufferHandle == TARGET_INVALID || arenaCapacity == 0;

                    size_t count = 0;
                    for (; p < run.partCount; ++p)
                    {
                        if (skipped(parts[p]))
                        {
                            continue;
                        }
                        const bool cull = !(whole[parts[p].cell] && culling.rule == Culling::Rule::Plain);
                        const Assets::StaticSet::Item* item = set.items.data() + parts[p].first;
                        for (const Assets::StaticSet::Item* const end = item + parts[p].count; item != end; ++item)
                        {
                            if (shadows && !shadows->casts(placedPoint(item->center), item->radius))
                            {
                                continue;
                            }
                            const Mtx4& model = placedModel(item->model, moved);
                            if (outOfRange(model, shadows ? item->casterRange : item->range)
                                || (cull && !shadows && culling.outside(model, bounds)) || beyond(model, bounds, material.maxDistance))
                            {
                                continue;
                            }
                            if (moves) [[unlikely]]
                            {
                                // cely za dosahem: bez deleni na karte, obraz je stejny
                                const bool wanted = !fartherThan(view, model, bounds, drawingState.displacementReach, 1.0f);
                                if (wanted != drawingState.movesSurface())
                                {
                                    sendBatch(run.mesh, arena, count);
                                    count = 0;
                                    drawingState.displacement = wanted ? displaced : 0.0f;
                                    drawingState.measured.heightRange = wanted ? measuredRange : 0.0f;
                                }
                            }
                            if (single)
                            {
                                backend.drawMesh(drawingState, run.mesh, model, item->color, material.wireframe);
                                continue;
                            }
                            if (count == arenaCapacity)
                            {
                                sendBatch(run.mesh, arena, count);
                                count = 0;
                            }
                            arena[count++] = { model, item->color };
                        }
                    }
                    sendBatch(run.mesh, arena, count);
                }

                if (shadows)
                {
                    return;   // pruhledne stin nevrhaji
                }

                // pruhledne polozky az po vsech ostatnich, v poradi registrace, kazda sama
                for (const Assets::StaticSet::BlendedItem& item : set.blended)
                {
                    const Assets::Material& material = resources.materialGet(item.material);
                    const Geometry::MeshBounds itemBounds = resources.drawnBounds(item.mesh, material);
                    const Mtx4& model = placedModel(item.model, moved);
                    if (outOfRange(model, item.range)
                        || Culling(drawingState, *material.vertexShader).outside(model, itemBounds)
                        || beyond(model, itemBounds, material.maxDistance))
                    {
                        continue;
                    }
                    bindMaterial(material, item.motionPhase);
                    if (drawingState.movesSurface() && fartherThan(view, model, itemBounds, drawingState.displacementReach, 1.0f))
                    {
                        drawingState.displacement = 0.0f;
                        drawingState.measured.heightRange = 0.0f;
                    }
                    backend.drawMesh(drawingState, item.mesh, model, item.color, material.wireframe);
                }
            }

            // Mesh a material od hry. Bez meshe (INVALID) se tise nekresli -
            // vychozi instance; jiny neplatny handle je chyba hry.
            bool checkDrawable(const Cmd::DrawMeshPayload& draw) noexcept
            {
                if (!resources.meshIsValid(draw.mesh)) [[unlikely]]
                {
                    if (!(draw.mesh == Assets::MESH_HANDLE_INVALID))
                    {
                        misuse(SubmitMisuse::UnknownMesh, draw.mesh);
                    }
                    return false;
                }
                if (!(draw.material == Assets::MATERIAL_HANDLE_INVALID) && !resources.materialIsValid(draw.material)) [[unlikely]]
                {
                    misuse(SubmitMisuse::UnknownMaterial, draw.material);
                    return false;
                }
                return true;
            }

            // Streamovane misto, ktere v backendu jeste (nebo uz) nema obsah,
            // kresli svou nahradni texturu - po retezu az k texture s obsahem
            // (Streaming-12; retez konci beznou texturou).
            Assets::TextureHandle withContent(Assets::TextureHandle t) const
            {
                while (resources.textureIsStreamed(t) && !backend.textureResident(t)) [[unlikely]]
                {
                    t = resources.textureFallback(t);
                }
                return t;
            }

            // Shader a textury dalsiho kresleni podle materialu. Platnost obou
            // overila registrace (ResourceManager::materialRegister).
            // phase = o kolik sekund je napred pohyb textur (Material::usedPhase).
            void bindMaterial(const Assets::Material& material, float phase)
            {
                const double motionTime = drawingState.animationTime + double(phase);
                const Assets::TextureHandle t = withContent(material.texture);

                drawingState.fragmentShader = material.shader;
                drawingState.vertexShader = material.vertexShader;
                drawingState.alphaTest = material.alphaTest;
                drawingState.alphaTestLevel = material.alphaTestLevel();
                drawingState.blend = material.blend;
                drawingState.softDistance = material.softDistance;
                drawingState.secondNormalScale = material.secondNormalScale;
                drawingState.secondNormalOffset = material.secondNormalMotion.at(motionTime);
                drawingState.distortion = material.distortion;
                drawingState.nearFadeStart = material.nearFadeStart;
                drawingState.nearFadeEnd = material.nearFadeEnd;
                drawingState.cullBack = material.cullBack;
                drawingState.shadowOpacity = material.shadowOpacity;
                drawingState.uvOffset = material.motion.at(motionTime);
                drawingState.texture = t;
                drawingState.normalMap = (normalMaps || (material.distortion > 0.0f && material.blend)) && material.normalStrength != 0.0f ? withContent(material.normalMap) : Assets::TEXTURE_HANDLE_INVALID;
                drawingState.normalStrength = material.normalStrength;
                drawingState.parallaxDepth = material.parallaxDepth * parallaxScale;
                // podle shaderu materialu: ve stinu ho muze zastoupit VertexTransform, ktery posun dovoli
                drawingState.displacement = material.vertexShader->displaceable ? material.displacement * displacement.scale : 0.0f;
                drawingState.displacementMap = withContent(material.displacementMap);
                drawingState.displacementTile = material.displacementTile;
                drawingState.measured = material.vertexShader->displaceable ? material.measured : Assets::Material::MeasuredSurface{};
                drawingState.measured.map = withContent(drawingState.measured.map);
                drawingState.displacementReach = displacement.reach;
                drawingState.displacementFinest = displacement.finest;
                drawingState.specular = specular ? material.specular : 0.0f;
                drawingState.shininess = material.shininess;
                drawingState.textureTint = debugTint ? resources.textureDebugTint(t) : 0xFFFFFFFFu;
            }

            // ---- executory draw commandu ----
            // jednotna signatura (DrawListReplay&, command) kvuli dispatch tabulce

            // Radek dispatch tabulky; run() posila DrawMesh rovnou do submitMeshRun.
            static void execDrawMesh(DrawListReplay& r, const Cmd& c)
            {
                r.submitMeshRun(&c, &c + 1);
            }

            static void execDrawAxis(DrawListReplay& r, const Cmd& c)
            {
                r.backend.drawAxis(r.drawingState, c.drawAxis.world);
            }

            static void execSetOrigin(DrawListReplay& r, const Cmd& c)
            {
                r.drawingState.setOrigin({ c.origin.x, c.origin.y, c.origin.z });
            }

            static void execSetView(DrawListReplay& r, const Cmd& c)
            {
                r.drawingState.setView(c.matrix.matrix);
            }

            static void execSetProjection(DrawListReplay& r, const Cmd& c)
            {
                r.drawingState.setProjection(c.matrix.matrix);
            }

            static void execSetViewport(DrawListReplay& r, const Cmd& c)
            {
                r.drawingState.setViewport(c.viewport.viewport);
            }

            // Target od hry: TARGET_INVALID = nic nenavazat; neznamy handle je
            // chyba hry a nenavaze se taky (kresleni do nej se pak preskoci).
            // Totez target druheho druhu - hloubkovy na miste barevneho a naopak.
            TargetHandle checkedTarget(TargetHandle h, SubmitMisuse kind)
            {
                if (h == TARGET_INVALID)
                {
                    return h;
                }
                if (backend.targetIsValid(h)) [[likely]]
                {
                    const bool wantsDepth = kind == SubmitMisuse::UnknownDepthbuffer;
                    if (isDepthFormat(backend.targetGet(h).descriptor.format) == wantsDepth) [[likely]]
                    {
                        return h;
                    }
                    misuse(wantsDepth ? SubmitMisuse::ColorAsDepthbuffer : SubmitMisuse::DepthAsFramebuffer, h);
                    return TARGET_INVALID;
                }
                misuse(kind, h);
                return TARGET_INVALID;
            }

            static void execSetFramebuffer(DrawListReplay& r, const Cmd& c)
            {
                r.drawingState.framebufferHandle = r.checkedTarget(c.target.target, SubmitMisuse::UnknownFramebuffer);
            }

            static void execSetDepthbuffer(DrawListReplay& r, const Cmd& c)
            {
                r.drawingState.depthbufferHandle = r.checkedTarget(c.target.target, SubmitMisuse::UnknownDepthbuffer);
            }

            static void execClear(DrawListReplay& r, const Cmd& c)
            {
                r.drawingState.clearColor = c.clear.color;
                r.backend.clear(r.drawingState);
            }

            static void execSetNormalMaps(DrawListReplay& r, const Cmd& c)
            {
                r.normalMaps = c.flag.enabled;
            }

            static void execSetSpecular(DrawListReplay& r, const Cmd& c)
            {
                r.specular = c.flag.enabled;
            }

            static void execSetParallax(DrawListReplay& r, const Cmd& c)
            {
                r.parallaxScale = c.scale.scale;
            }

            static void execSetDisplacement(DrawListReplay& r, const Cmd& c)
            {
                r.displacement = c.displacement;
            }

            static void execDrawQuads(DrawListReplay& r, const Cmd& c)
            {
                const Assets::TextureHandle texture = c.quads.texture;
                if (texture != Assets::TEXTURE_HANDLE_INVALID && !r.resources.textureIsValid(texture)) [[unlikely]]
                {
                    r.misuse(SubmitMisuse::UnknownImage, texture);
                    return;
                }
                r.drawingState.texture = r.withContent(texture);
                r.backend.drawQuads(r.drawingState, c.quads.first, c.quads.count);
            }

            static void execSetDebugTint(DrawListReplay& r, const Cmd& c)
            {
                r.debugTint = c.flag.enabled;
            }

            // Kam zachyceni kopiruje: obraz textury v backendu, dorovnany na
            // rozmer zdroje. TARGET_INVALID = neni odkud nebo kam kopirovat.
            TargetHandle captureDestination(TargetHandle source,
                                                             Assets::TextureHandle texture)
            {
                if (source == TARGET_INVALID)
                {
                    return TARGET_INVALID;
                }

                if (texture == Assets::TEXTURE_HANDLE_INVALID)
                {
                    return TARGET_INVALID;
                }
                if (!resources.textureIsValid(texture)) [[unlikely]]
                {
                    misuse(SubmitMisuse::UnknownCaptureTexture, texture);
                    return TARGET_INVALID;
                }

                // jen dynamicke textury - staticka se sampluje z filtracnich
                // urovni, ne z obrazu, do ktereho by se kopirovalo (viz kontrakt)
                if (!resources.textureGet(texture).dynamic) [[unlikely]]
                {
                    misuse(SubmitMisuse::StaticCaptureTexture, texture);
                    return TARGET_INVALID;
                }

                // backend zachyceni neumi (zadny obraz textury) - neni chyba hry
                const TargetHandle destination = backend.textureTargetGet(texture);
                if (destination == TARGET_INVALID)
                {
                    return TARGET_INVALID;
                }

                // textura navazana jako framebuffer a zachytavana sama do sebe
                if (destination == source) [[unlikely]]
                {
                    misuse(SubmitMisuse::CaptureIntoItself, texture);
                    return TARGET_INVALID;
                }

                // zdroj je platny: Set* neznamy target nenavaze

                // rozmery zdroje bokem - zmena velikosti cile muze prestavet jeho objekt
                const uint32_t width = backend.targetGet(source).descriptor.width;
                const uint32_t height = backend.targetGet(source).descriptor.height;

                const auto& current = backend.targetGet(destination).descriptor;
                if (current.width == width && current.height == height)
                {
                    return destination;
                }

                // pri tomto rozmeru zdroje uz se to nepovedlo: znovu az po jeho zmene
                SubmitState::CaptureFailure* failed = state.findCaptureFailure(texture);
                if (failed && failed->width == width && failed->height == height)
                {
                    return TARGET_INVALID;
                }

                // pri neuspechu vraci TARGET_INVALID (backend ho nahlasi) a zachyceni se preskoci
                const TargetHandle resized = backend.captureTargetResize(destination, width, height);
                if (resized == TARGET_INVALID)
                {
                    if (!failed)
                    {
                        failed = &state.newCaptureFailure();
                    }
                    *failed = { texture, width, height };
                }
                else if (failed)
                {
                    *failed = {};
                }
                return resized;
            }

            static void execCopyColor(DrawListReplay& r, const Cmd& c)
            {
                const TargetHandle source = r.drawingState.framebufferHandle;
                const TargetHandle destination = r.captureDestination(source, c.texture.texture);
                if (destination != TARGET_INVALID)
                {
                    r.backend.targetCopyColor(source, destination);
                }
            }

            static void execCopyDepthGray(DrawListReplay& r, const Cmd& c)
            {
                const TargetHandle source = r.drawingState.depthbufferHandle;
                const TargetHandle destination = r.captureDestination(source, c.texture.texture);
                if (destination != TARGET_INVALID)
                {
                    r.backend.targetCopyDepthGray(source, destination);
                }
            }

            static void execSetLight(DrawListReplay& r, const Cmd& c)
            {
                r.drawingState.lightX = c.light.x;
                r.drawingState.lightY = c.light.y;
                r.drawingState.lightZ = c.light.z;
                r.drawingState.lightDiffuse = clampedLight(c.light.diffuse);
                r.drawingState.lightAmbient = clampedLight(c.light.ambient);
                r.drawingState.shadows = {};   // patrily predchozimu svetlu
            }

            static void execSetVertexParams(DrawListReplay& r, const Cmd& c)
            {
                r.drawingState.setVertexParams(c.vertexParams.shader, c.vertexParams.data);
            }

            static void execSetFog(DrawListReplay& r, const Cmd& c)
            {
                r.drawingState.fogColor = c.fog.color;
                r.drawingState.fogDensity = c.fog.density;
                r.drawingState.fogBase = c.fog.base;
                r.drawingState.fogFalloff = c.fog.falloff;
                r.drawingState.fogGroundBend = c.fog.groundBend;
            }

            static void execSetAnimationTime(DrawListReplay& r, const Cmd& c)
            {
                r.drawingState.animationTime = c.time.seconds;
            }

            static void execDrawStatic(DrawListReplay& r, const Cmd& c)
            {
                const Assets::StaticSetHandle set = c.staticSet.set;
                if (r.resources.staticSetIsValid(set)) [[likely]]
                {
                    r.submitStaticSet(r.resources.staticSetGet(set), r.drawingState.getModelView(Mtx4::Identity()));
                }
                else if (!(set == Assets::STATIC_SET_HANDLE_INVALID))
                {
                    r.misuse(SubmitMisuse::UnknownStaticSet, set);
                }
            }

            // Nakresli sadu do mapy stinu, jednou za kazde pasmo, a mapu nastavi
            // dalsimu kresleni. Stav kresleni je pak jinak stejny jako predtim.
            static void execCastShadows(DrawListReplay& r, const Cmd& c)
            {
                const Assets::StaticSetHandle set = c.shadows.set;
                DrawingState& now = r.drawingState;
                now.shadows = {};   // plati jen posledni command, i kdyz nic nenakresli
                if (!r.resources.staticSetIsValid(set)) [[unlikely]]
                {
                    if (!(set == Assets::STATIC_SET_HANDLE_INVALID))
                    {
                        r.misuse(SubmitMisuse::UnknownStaticSet, set);
                    }
                    return;
                }
                const TargetHandle map = r.state.shadowMap;
                if (map == TARGET_INVALID || !(now.lightDiffuse.r > 0.0f || now.lightDiffuse.g > 0.0f || now.lightDiffuse.b > 0.0f))
                {
                    return;
                }

                const Mtx4 view = now.getModelView(Mtx4::Identity());
                ShadowMap shadows;
                shadows.map = map;
                if (!ShadowMap::fit(shadows, view, now.getProjection(), Vec4(now.lightX, now.lightY, now.lightZ, 0.0f),
                                    c.shadows.settings, r.state.shadowMapSize))
                {
                    return;
                }

                // jina sada = v mape neni nic, co by slo nechat
                ShadowMap drawn = r.state.shadowSetBefore == set ? r.state.shadowsBefore : ShadowMap{};
                if (!(r.state.shadowOriginBefore == now.getOrigin())) [[unlikely]]
                {
                    drawn.moveOrigin(now.getOrigin() - r.state.shadowOriginBefore);
                }
                const uint32_t redraw = shadows.reuse(drawn, r.state.shadowFrame);
                const bool whole = redraw == (1u << shadows.count) - 1u;
                ++r.state.shadowFrame;

                const DrawingState before = now;
                now.beginShadowPass();
                now.depthbufferHandle = map;
                now.framebufferHandle = TARGET_INVALID;
                r.backend.shadowMapBegin(map, whole);
                for (uint32_t i = 0; i < shadows.count; ++i)
                {
                    if ((redraw >> i & 1u) == 0)
                    {
                        continue;   // v mape uz je
                    }
                    if (!whole)
                    {
                        r.backend.shadowMapClear(map, shadows.tile(i));
                    }
                    now.setView(shadows.lightView(i));
                    now.setProjection(shadows.lightProjection(i));
                    now.setViewport(shadows.tile(i));
                    const CascadeCasters casters{ shadows, i };
                    r.submitStaticSet(r.resources.staticSetGet(set), view, &casters);
                }
                r.backend.shadowMapEnd(map);
                r.state.shadowMapDrawn = true;
                r.state.shadowsBefore = shadows;
                r.state.shadowSetBefore = set;
                r.state.shadowOriginBefore = now.getOrigin();
                now = before;
                now.shadows = shadows;
                now.softShadowSamples = r.state.softShadowSamples;
            }

            // Osova krychle kolem svetla (face < 0), nebo jen jeji cast, kterou
            // osvetluje stena face. Mimo zaber = svetlo tam nic nezmeni.
            static bool lightOutside(const DrawingState& now, const PointLight& light, int face)
            {
                float low[3] = { -light.range, -light.range, -light.range }, high[3] = { light.range, light.range, light.range };
                if (face >= 0)
                {
                    (face % 2 == 0 ? low : high)[face / 2] = 0.0f;
                }
                const Vec4& p = light.position;
                Geometry::MeshBounds box;
                box.bounded = true;
                box.min = Vec4(p.x + low[0], p.y + low[1], p.z + low[2], 1.0f);
                box.max = Vec4(p.x + high[0], p.y + high[1], p.z + high[2], 1.0f);
                return Geometry::boundsOutsideClip(now.getViewProjection(), box);
            }

            // Prida svetlo dalsimu kresleni a kdyz ma vrhat stin, nakresli sadu do
            // jeho sten mapy. Stav kresleni je pak jinak stejny jako predtim.
            static void execAddPointLight(DrawListReplay& r, const Cmd& c)
            {
                const PointLight& light = c.pointLight.light;
                const Assets::StaticSetHandle set = c.pointLight.set;
                const bool known = r.resources.staticSetIsValid(set);
                if (!known && !(set == Assets::STATIC_SET_HANDLE_INVALID)) [[unlikely]]
                {
                    r.misuse(SubmitMisuse::UnknownStaticSet, set);
                }
                DrawingState& now = r.drawingState;
                if (!light.shines() || lightOutside(now, light, -1))
                {
                    return;
                }
                if (now.pointLights.count >= r.state.pointLights) [[unlikely]]
                {
                    if (r.state.pointLights > 0 && !std::exchange(r.state.tooManyLightsReported, true))
                    {
                        Core::Log::warning("draw list: v zaberu je vic nez %u bodovych svetel, zbyla se vynechaji (dalsi se nehlasi)", r.state.pointLights);
                    }
                    return;
                }

                int slot = -1;
                const TargetHandle map = r.state.pointShadowMap;
                if (known && map != TARGET_INVALID && r.state.pointShadowTile >= PointLights::kMinTileSize && now.pointLights.shadowed < r.state.pointShadowLights)
                {
                    slot = int(now.pointLights.shadowed);
                    r.drawPointShadow(r.resources.staticSetGet(set), light, uint32_t(slot));
                    now.pointLights.map = map;
                    now.pointLights.tileSize = r.state.pointShadowTile;
                    now.pointLights.tilesPerRow = r.state.pointShadowPerRow();
                    ++now.pointLights.shadowed;
                }
                r.backend.pointLightSet(now.pointLights.count++, { light.position.x, light.position.y, light.position.z, light.range,
                                                                    light.color.r, light.color.g, light.color.b, float(slot),
                                                                    light.softLimit > 0.0f ? light.size : 0.0f, light.softLimit,
                                                                    std::fmin(light.shadowBias, ShadowSettings::kMaxBias), light.shadowNear });
                now.softShadowSamples = r.state.softShadowSamples;
            }

            void drawPointShadow(const Assets::StaticSet& set, const PointLight& light, uint32_t slot)
            {
                const TargetHandle map = state.pointShadowMap;
                const DrawingState before = drawingState;
                const Mtx4 view = before.getModelView(Mtx4::Identity());
                PointShadowFace face{ light, 0, state.pointShadowTile };
                const uint32_t perRow = state.pointShadowPerRow();
                drawingState.beginShadowPass();
                drawingState.depthbufferHandle = map;
                drawingState.framebufferHandle = TARGET_INVALID;
                backend.shadowMapBegin(map, slot == 0);   // druhe svetlo steny prvniho necha
                for (; face.face < PointShadowFace::kFaces; ++face.face)
                {
                    if (lightOutside(before, light, int(face.face)))
                    {
                        continue;   // kam stena sviti, kamera nevidi
                    }
                    drawingState.setView(face.lightView());
                    drawingState.setProjection(face.lightProjection());
                    drawingState.setViewport(PointLights::tile(slot, face.face, face.tileSize, perRow));
                    submitStaticSet(set, view, &face);
                }
                backend.shadowMapEnd(map);
                if (light.range > state.pointShadowRange)
                {
                    state.pointShadowRange = light.range;
                    state.pointShadowNear = light.shadowNear;
                }
                drawingState = before;
            }

            using ExecuteFn = void (*)(DrawListReplay&, const Cmd&);

            // dispatch tabulka: index = Cmd::Kind, poradi radku musi sedet s enumem
            static constexpr ExecuteFn kDispatch[] = {
                &DrawListReplay::execDrawMesh,
                &DrawListReplay::execDrawAxis,
                &DrawListReplay::execSetView,
                &DrawListReplay::execSetProjection,
                &DrawListReplay::execSetViewport,
                &DrawListReplay::execSetFramebuffer,
                &DrawListReplay::execSetDepthbuffer,
                &DrawListReplay::execClear,
                &DrawListReplay::execSetDebugTint,
                &DrawListReplay::execCopyColor,
                &DrawListReplay::execCopyDepthGray,
                &DrawListReplay::execSetLight,
                &DrawListReplay::execDrawStatic,
                &DrawListReplay::execSetVertexParams,
                &DrawListReplay::execSetFog,
                &DrawListReplay::execSetAnimationTime,
                &DrawListReplay::execCastShadows,
                &DrawListReplay::execAddPointLight,
                &DrawListReplay::execSetNormalMaps,
                &DrawListReplay::execSetSpecular,
                &DrawListReplay::execSetParallax,
                &DrawListReplay::execSetDisplacement,
                &DrawListReplay::execDrawQuads,
                &DrawListReplay::execSetOrigin,
            };
            static_assert(std::size(kDispatch) == static_cast<size_t>(Cmd::Kind::Count),
                "dispatch tabulka musi pokryvat vsechny druhy commandu");
        };
    }

    template <typename Backend>
    void submitDrawList(Backend& backend, DrawingState& drawingState,
                        const DrawCommand* first, const DrawCommand* last,
                        const Assets::ResourceManager& resources,
                        MeshDrawItem* batchArena, size_t batchArenaCapacity,
                        SubmitState& state)
    {
        detail::DrawListReplay<Backend> replay{ backend, drawingState, resources, batchArena, batchArenaCapacity, state };
        replay.run(first, last);
    }

}
