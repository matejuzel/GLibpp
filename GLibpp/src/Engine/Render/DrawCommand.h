#pragma once

#include "Log.h"
#include "Mtx4.h"
#include "Vec4.h"
#include "Color.h"
#include "Viewport.h"
#include "WorldPosition.h"
#include "Camera.h"
#include "DefaultLight.h"
#include "Displacement.h"
#include "Font.h"
#include "Overlay.h"
#include "ResourceHandles.h"
#include "MeshInstance.h"
#include "PointLight.h"
#include "ShadowSettings.h"
#include "Contract.h"
#include "TargetHandle.h"
#include "VertexProgram.h"
#include <atomic>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <memory>
#include <string_view>
#include <type_traits>

namespace GLibpp::Render
{

    // ---- draw commandy ----
    //
    // Command jednoho snimku. Hra je vytvari v Game::buildDrawList pres
    // DrawList (nize), Render::submitDrawList (DrawListSubmit.h) je hned potom
    // na tomtez render vlakne prehraje do backendu pres dispatch tabulku.
    // Kontrakt prehrani - poradi, stav, davky, chyby - je u submitDrawList.
    //
    // Tagged union s fixni velikosti (~100 B, dominuje Mtx4), bez vlastnictvi
    // (ukazatele jsou na popis shaderu, ktery zije po celou dobu programu, a do
    // OverlayBuffer tehoz snimku);
    // linearni prehravani je cache-friendly. Backend command nezna: handle
    // targetu je spolecny typ vsech backendu (TargetHandle.h, backlog Engine-1).
    //
    // Vedome rozhodnuti: Set* commandy delaji stream stavovym - budouci razeni
    // drawu (sort key, napr. podle materialu instance) smi
    // prehazovat jen souvisle runy DrawMesh mezi state commandy.
    //
    // Otevrena dvirka:
    //  - sort key (uint64) vedle commandu + razeni runu drawu
    //  - budouci hierarchicky graf (flat uzly {lokalni TRS, parent index})
    //    emituje do tehoz DrawListu - submit faze se nemeni
    //  - dalsi druhy commandu (UpdateMesh pro dynamicke meshe, ...)
    struct DrawCommand
    {

        // poradi enumu = poradi dispatch tabulky v DrawListSubmit.h (hlida static_assert)
        enum class Kind : uint8_t
        {
            DrawMesh,
            DrawAxis,
            SetView,
            SetProjection,
            SetViewport,
            SetFramebuffer,
            SetDepthbuffer,
            Clear,
            SetDebugTint,
            CopyColor,
            CopyDepthGray,
            SetLight,
            DrawStatic,
            SetVertexParams,
            SetFog,
            SetAnimationTime,
            CastShadows,
            AddPointLight,
            SetNormalMaps,
            SetSpecular,
            SetParallax,
            SetDisplacement,
            DrawQuads,
            SetOrigin,
            Count // pocet druhu - neni to command
        };

        struct DrawMeshPayload
        {
            Mtx4 model;                                                   // world * localTransform instance
            Assets::MeshHandle mesh;
            Assets::MaterialHandle material;
            Core::Color color = Core::Color::Grayscale(0.3f);             // Color nema default ctor
            float motionPhase = 0.0f;                                     // MeshInstance::motionPhase
        };

        struct DrawAxisPayload
        {
            Mtx4 world;
        };

        // SetView i SetProjection
        struct MatrixPayload
        {
            Mtx4 matrix;
        };

        struct ViewportPayload
        {
            Viewport viewport;
        };

        // SetFramebuffer i SetDepthbuffer
        struct TargetPayload
        {
            TargetHandle target;
        };

        struct ClearPayload
        {
            Core::Color color;
        };

        // SetDebugTint, SetNormalMaps a SetSpecular
        struct FlagPayload
        {
            bool enabled;
        };

        // SetParallax
        struct ScalePayload
        {
            float scale;
        };

        // CopyColor i CopyDepthGray
        struct TexturePayload
        {
            Assets::TextureHandle texture;
        };

        // SetLight: smer KE svetlu ve svete, barvy
        struct LightPayload
        {
            float x, y, z;
            LightColor diffuse, ambient;
        };

        // SetVertexParams: bajty Shader::Params
        struct VertexParamsPayload
        {
            const Assets::VertexProgram* shader;
            unsigned char data[Assets::kMaxVertexParams];
        };

        // SetFog, SetHeightFog: DrawingState::fog*
        struct FogPayload
        {
            Core::Color color;
            float density, base, falloff, groundBend;
        };

        // SetAnimationTime
        struct TimePayload
        {
            double seconds;
        };

        // CastShadows
        struct ShadowsPayload
        {
            Assets::StaticSetHandle set;
            ShadowSettings settings;
        };

        // AddPointLight
        struct PointLightPayload
        {
            PointLight light;
            Assets::StaticSetHandle set;
        };

        // DrawQuads: souvisly usek OverlayBuffer; bez textury plna barva
        struct QuadsPayload
        {
            const OverlayQuad* first;
            uint32_t count;
            Assets::TextureHandle texture;
        };

        // SetOrigin
        struct OriginPayload
        {
            double x, y, z;
        };

        // DrawStatic
        struct StaticSetPayload
        {
            Assets::StaticSetHandle set;
        };

        Kind kind = Kind::DrawMesh;
        union
        {
            DrawMeshPayload drawMesh{}; // NSDMI -> union ma default ctor (pole v DrawListu)
            DrawAxisPayload drawAxis;
            MatrixPayload   matrix;
            ViewportPayload viewport;
            TargetPayload   target;
            ClearPayload    clear;
            FlagPayload     flag;
            ScalePayload    scale;
            Displacement    displacement;
            TexturePayload  texture;
            LightPayload    light;
            TimePayload     time;
            StaticSetPayload staticSet;
            ShadowsPayload  shadows;
            PointLightPayload pointLight;
            VertexParamsPayload vertexParams;
            FogPayload      fog;
            QuadsPayload    quads;
            OriginPayload   origin;
        };
    };

    static_assert(std::is_trivially_copyable_v<DrawCommand>,
        "command musi zustat trivialne kopirovatelny - nic nevlastni");

    // Linearni seznam commandu jednoho snimku ("retained scene, immediate
    // draw list" - kazdy snimek se resetuje a plni znovu).
    //
    // Kontrakt:
    //  - kapacita se urci jednou, v konstruktoru, a pak se nemeni; pole pro
    //    commandy se alokuje tam a nikde jinde - plneni, reset ani
    //    prehravani nealokuji nic (backlog Engine-1, varianta B: kapacitu
    //    dodava hra pri startu vykreslovani, viz DrawListSource.h)
    //  - plni se VYHRADNE pres typovane emit metody, aby se tag a payload
    //    nerozjely; commandy jsou v seznamu v poradi emitu
    //  - command nad kapacitu je chyba programatora (Core/Contract.h): v Debug
    //    assert; v Release se zahodi a zapocita (dropped()), seznam zustane,
    //    jak byl - FramePipeline preteceni jednou nahlasi. Test vidi chovani
    //    z Release pres ScopedContractAssertsOff.
    //  - backend nezna (zadny parametr sablony), takze stavba snimku ve hre
    //    nemusi byt sablona
    class DrawList
    {

    public:

        using Command = DrawCommand;
        using Kind = Command::Kind;

        // Kolik commandu ma misto snimek hry, ktera nerekne jinak
        // (RenderSettings::drawCommands).
        static constexpr size_t kDefaultCapacity = 4096;

        // Alokuje misto pro capacity commandu. Selhani alokace vyhodi
        // std::bad_alloc (FramePipeline ho pri startu vykreslovani prevede
        // na std::runtime_error s popisem).
        explicit DrawList(size_t capacity)
            : commands(std::make_unique_for_overwrite<Command[]>(capacity))   // cte se jen, co se emitovalo
            , cap(capacity)
        {
        }

        // Seznam se nekopiruje: je velky (kapacita x ~100 B) a plni se vzdy ten
        // jeden, ktery se pak prehraje. Funkce, ktera by ho prevzala hodnotou,
        // by plnila kopii a puvodni seznam by zustal prazdny - takhle se
        // neprelozi.
        DrawList(const DrawList&) = delete;
        DrawList& operator=(const DrawList&) = delete;

        // ---- emit API (build faze) ----
        // Kazda metoda prida jeden command na konec seznamu. Stavove commandy
        // (set*) plati pro vse, co v seznamu nasleduje, az do dalsi zmeny.
        // Kazdy snimek zacina ve stejnem stavu, z minuleho se nic neprenasi:
        // kresli se do barvy a hloubky okna na celou jeho plochu (FrameInfo;
        // Engine-34), s jednotkovou matici pohledu i projekce (hra zacina
        // setCamera a clear), se svetlem od kamery (ambient kDefaultAmbient) a
        // bez ladiciho odstinu. Shader a textura stavem seznamu nejsou: patri
        // materialu instance (Assets::Material, backlog Registr-2).
        // Handly se tu nekontroluji. *_INVALID chyba neni (drawMesh se tise
        // preskoci, u set* znamena "zadny"). Handle, ktery neni *_INVALID a
        // presto nicemu nepatri, je chyba hry, kterou odhali az prehrani: v
        // Debug assert, v Release se jednou nahlasi. Neznamy target
        // se nenavaze (kresleni az do dalsiho Set* se preskoci).

        // Pocatek kresleni (Streaming-11): kam se pro kartu presune nula, aby se blizko
        // kamery pocitalo s malymi, tedy presnymi cisly. Svet hry se nemeni: vsechno
        // ostatni v seznamu se dal zadava v jeho souradnicich a pocatek odecte
        // seznam a prehrani. Vyjimka je setView: ta matice uz ma byt vuci pocatku
        // (Camera::calculateViewMatrix(origin)); setCamera to udela sama. Kdo si setView
        // prepne do prostoru kamery, kresli tam pres drawMesh(getOrigin(), ...).
        //
        // Nejvys jednou za snimek a jako prvni, jinak je to chyba hry: v Debug assert, v
        // Release se vynecha a jednou ohlasi. Kazdy snimek zacina v pocatku sveta. Kdo ho nenastavi
        // (nebo nastavi nulu), kresli presne jako bez nej a nic ho to nestoji.
        //
        // Ma lezet blizko kamery a nemenit se kazdy snimek (mapa stinu a vzorek
        // poloprusvitneho stinu se pri zmene jednou posunou o zlomek texelu), treba
        //   out.setOrigin(camera.position.snapped(1024.0));
        // Presnost je pak u kamery na desetinu milimetru. Vyplati se od desitek km.
        // Mesh, jehoz vrcholy jsou od jeho vlastni nuly daleko, tim presnejsi nebude: ma
        // mit stred u sebe a polohu v matici (Geometry::MeshData::recenter). Poloha
        // telesa ve world je dal float; nehybnemu to nevadi, pro pohyblive nebo
        // drzene u kamery je drawMesh s polohou v double.
        void setOrigin(const WorldPosition& wanted)
        {
            const bool allowed = count == 0 && droppedCount == 0 && wanted.isFinite();
            if (!allowed) [[unlikely]]
            {
                static std::atomic<bool> reported = false;
                if (!reported.exchange(true))
                {
                    Core::Log::error("DrawList::setOrigin neni prvni v seznamu nebo nema konecnou polohu - vynecha se; dalsi se nehlasi");
                }
            }
            GLIBPP_CONTRACT_ASSERT(allowed, "DrawList::setOrigin patri na zacatek seznamu a chce konecnou polohu");
            if (!allowed || wanted == WorldPosition{})
            {
                return;
            }
            if (Command* c = push(Kind::SetOrigin))
            {
                c->origin = { wanted.x, wanted.y, wanted.z };
                origin = wanted;
                relocates = true;
            }
        }

        // pocatek kresleni tohoto snimku; bez setOrigin nula
        const WorldPosition& getOrigin() const noexcept
        {
            return origin;
        }

        // Nakresli instanci s transformaci world * localTransform, jejim
        // materialem a odstinem. Instance se zkopiruje - po navratu ji hra smi
        // zmenit nebo zahodit. Bez meshe (MESH_HANDLE_INVALID) ji prehrani tise preskoci.
        void drawMesh(const Mtx4& world, const Assets::MeshInstance& instance)
        {
            if (Mtx4* const model = pushMesh(world, instance))
            {
                relocate(*model);
            }
        }

        // Totez, world je ale mereny od bodu at: pro to, co se pohybuje nebo je u
        // kamery a ma zustat presne i daleko od pocatku sveta.
        void drawMesh(const WorldPosition& at, const Mtx4& world, const Assets::MeshInstance& instance)
        {
            if (Mtx4* const model = pushMesh(world, instance))
            {
                model->at(0, 3) = static_cast<float>(at.x - origin.x + model->at(0, 3));
                model->at(1, 3) = static_cast<float>(at.y - origin.y + model->at(1, 3));
                model->at(2, 3) = static_cast<float>(at.z - origin.z + model->at(2, 3));
            }
        }

        // Nakresli zapecenou sadu nemennych objektu
        // (ResourceManager::staticSetRegister) - jeden command bez ohledu na
        // pocet objektu. Obraz je stejny, jako by hra kreslila kazdy objekt
        // sady pres drawMesh, jen v poradi, ktere sada nezarucuje: u plnych
        // modelu s hloubkou na nem nezalezi. Navic sada vynecha objekty mimo
        // rozsah vzdalenosti (MeshInstance::visibleFrom, visibleTo) a mimo
        // dosah materialu (Material::maxDistance). STATIC_SET_HANDLE_INVALID se
        // tise preskoci.
        void drawStatic(Assets::StaticSetHandle set)
        {
            if (Command* c = push(Kind::DrawStatic))
            {
                c->staticSet = { set };
            }
        }

        // Stiny smeroveho svetla (Funkce-41): sada je od tohoto mista vrha na
        // vsechno, co se dal kresli osvetlenym shaderem, az do dalsiho setLight.
        // Volat po setView, setProjection a setLight, s kterymi se bude kreslit.
        // settings = dosah, mekkost a presnost (ShadowSettings.h), smi se menit
        // kazdy snimek; blizke stiny jsou ostrejsi, ke konci dosahu se ztraceji. Stin zakryva jen svetlo ze smeru, svetlo
        // odevsad zustava. Stin nevrhaji pruhledne ani dratene objekty a
        // objekty s vertex shaderem, ktery hybe vrcholy; listi s alfa testem
        // ho vrha podle tvaru. Drobnosti stin vrhaji jen blizko kamery
        // a uroven detailu muze byt ve stinu hrubsi (ShadowSettings::casterDetail).
        // Tise nedela nic: kdyz jsou stiny vypnute (RenderSettings::
        // shadowMapSize) nebo je backend neumi (DIB, CUDA), se svetlem od
        // kamery nebo cernym, s jinou nez perspektivni projekci
        // (Mtx4::Perspective) a s neplatnym nastavenim. Stiny z drivejsiho
        // castShadows i tak skonci, plati vzdy jen posledni.
        void castShadows(Assets::StaticSetHandle set, const ShadowSettings& settings)
        {
            if (Command* c = push(Kind::CastShadows))
            {
                c->shadows = { set, settings };
            }
        }

        // totez s vychozim nastavenim az do vzdalenosti distance
        void castShadows(Assets::StaticSetHandle set, float distance)
        {
            castShadows(set, ShadowSettings{ .distance = distance });
        }

        // Bodove svetlo (Funkce-41), treba pochoden: pricte se k ostatnim svetlum
        // na vsem, co se dal kresli osvetlenym shaderem, az do konce snimku.
        // Volat po setView a setProjection, s kterymi se bude kreslit: svetlo,
        // jehoz dosah do zaberu nezasahne, se vynecha a do poctu nepatri.
        // casters = co pred nim vrha stin (pravidla jako castShadows, jen
        // drobnosti vrhaji vzdy); INVALID = sviti skrz vsechno. Stiny vrhaji
        // jen prvni svetla snimku, ktera sadu maji (RenderSettings::pointShadowLights) -
        // hra je proto ma pridat od nejblizsiho. Dalsi sviti bez stinu.
        // Vic svetel v zaberu nez RenderSettings::pointLights: zbyla se vynechaji a jednou
        // za beh se to ohlasi. Svetlo bez dosahu, cerne nebo s neplatnym cislem
        // nedela nic. DIB a CUDA bodova svetla nekresli; bez mapy
        // (pointShadowLights = 0) sviti bez stinu.
        void addPointLight(const PointLight& light, Assets::StaticSetHandle casters = Assets::STATIC_SET_HANDLE_INVALID)
        {
            if (Command* c = push(Kind::AddPointLight))
            {
                c->pointLight = { light, casters };
                if (relocates)
                {
                    c->pointLight.light.position = WorldPosition(light.position).relativeTo(origin);
                }
            }
        }

        // Tri barevne osy jednotkove delky v prostoru world (X, Y, Z z pocatku).
        // Cary hloubku nectou ani nepisi: kresli se pres vse, co bylo
        // nakresleno drive, a co se nakresli po nich, je prekryje.
        void drawAxis(const Mtx4& world)
        {
            if (Command* c = push(Kind::DrawAxis))
            {
                c->drawAxis = { world };
                relocate(c->drawAxis.world);
            }
        }

        // Pohled i projekce z kamery: setView a setProjection najednou. Z viewport
        // se bere jen pomer stran - patri sem ten, do ktereho se kresli, obvykle
        // FrameInfo::viewport. Obdelnik kresleni tim nenastavi (setViewport).
        void setCamera(const Geometry::Camera& camera, const Viewport& viewport)
        {
            setView(camera.calculateViewMatrix(origin));
            setProjection(camera.projection(viewport.computeAspectRatio()));
        }

        // Matice pohledu (svet -> kamera), napr. Camera::calculateViewMatrix. Svet se v ni
        // meri od pocatku kresleni (setOrigin).
        void setView(const Mtx4& matrix)
        {
            if (Command* c = push(Kind::SetView))
            {
                c->matrix = { matrix };
            }
        }

        // Projekce (kamera -> clip prostor), napr. Mtx4::Perspective. Vrchol se
        // sklada projection * view * world * localTransform.
        void setProjection(const Mtx4& matrix)
        {
            if (Command* c = push(Kind::SetProjection))
            {
                c->matrix = { matrix };
            }
        }

        // Obdelnik targetu v pixelech, do ktereho se obraz mapuje; snimek zacina
        // s FrameInfo::viewport (cele okno). Kdo kresli do textury, nastavi jeji. Neorezava: co presahuje
        // projekci, se nakresli i mimo obdelnik (az po okraj targetu); clear
        // ho take ignoruje.
        void setViewport(const Viewport& viewport)
        {
            if (Command* c = push(Kind::SetViewport))
            {
                c->viewport = { viewport };
            }
        }

        // Kam se kresli barva (setFramebuffer) a hloubka (setDepthbuffer), kdyz to
        // nema byt okno, se kterym snimek zacina. Zpatky do okna: handly z
        // FrameInfo. TARGET_INVALID = nikam. Bez framebufferu se
        // kresleni preskoci; bez depth bufferu se kresli bez hloubkoveho
        // testu (rozhoduje poradi) a nic se neslucuje do davek. Totez kdyz ma
        // depth buffer jiny rozmer nebo pocet vzorku na pixel nez framebuffer:
        // k texture se tedy hloubka okna s vyhlazenim nepripoji. Hloubkovy
        // target jako framebuffer nebo barevny jako depth buffer je chyba hry
        // (submitDrawList ji nahlasi a target nenavaze).
        void setFramebuffer(TargetHandle target)
        {
            if (Command* c = push(Kind::SetFramebuffer))
            {
                c->target = { target };
            }
        }

        void setDepthbuffer(TargetHandle target)
        {
            if (Command* c = push(Kind::SetDepthbuffer))
            {
                c->target = { target };
            }
        }

        // Smaze nastaveny framebuffer na color a nastaveny depth buffer na
        // nejvzdalenejsi hloubku (co z nich nastavene je) - cele, viewport
        // nebere v uvahu.
        void clear(const Core::Color& color)
        {
            if (Command* c = push(Kind::Clear))
            {
                c->clear = { color };
            }
        }

        // Ladici rezim dalsich DrawMesh: textura materialu (po retezu
        // streamovanych mist ta, ktera ma obsah) obarvi vysledek svym ladicim
        // odstinem (ResourceManager::textureSetDebugTint) - je videt, ktera
        // kvalita se opravdu kresli. Plati jen pro shader TexturedLit. Neni v
        // materialu, protoze se prepina za behu pro cely pohled.
        void setDebugTint(bool enabled)
        {
            if (Command* c = push(Kind::SetDebugTint))
            {
                c->flag = { enabled };
            }
        }

        // Kreslit dalsi DrawMesh a DrawStatic s normalovymi mapami materialu
        // (Assets::Material::normalMap)? Kazdy snimek zacina s nimi; vypnuti je
        // pro porovnani a pro slabsi stroje, nic se kvuli nemu nenacita znovu.
        void setNormalMaps(bool enabled)
        {
            if (Command* c = push(Kind::SetNormalMaps))
            {
                c->flag = { enabled };
            }
        }

        // Kreslit s odlesky (Material::specular)? Kazdy snimek zacina se
        // zapnutymi. Bez nich leskly material bez normalove mapy nebere ani
        // normaly vrcholu (krome shaderu SmoothLambert).
        void setSpecular(bool enabled)
        {
            if (Command* c = push(Kind::SetSpecular))
            {
                c->flag = { enabled };
            }
        }

        // Kolikrat hlubsi jsou povrchy s Material::parallaxDepth; 0 = rovne.
        // Kazdy snimek zacina s 1. Zaporne nebo nekonecne cislo plati za 0.
        void setParallax(float scale)
        {
            if (Command* c = push(Kind::SetParallax))
            {
                const bool valid = scale >= 0.0f && std::isfinite(scale);
                c->scale = { valid ? scale : 0.0f };
            }
        }

        // Jak silne, jak daleko a jak jemne se posouvaji povrchy s
        // Material::displacement. Kazdy snimek zacina s Displacement{}; hodnoty mimo
        // meze se upravi (Displacement::checked). Patri pred castShadows a addPointLight, at stin odpovida.
        void setDisplacement(const Displacement& settings)
        {
            if (Command* c = push(Kind::SetDisplacement))
            {
                c->displacement = settings.checked();
            }
        }

        // Zachyceni obrazu do textury: zkopiruje barevny obsah framebufferu,
        // ktery je v tu chvili nastaveny (SetFramebuffer), do textury. Kdo
        // texturu sampluje pozdeji - v tomtez snimku nebo v pristim - vidi
        // obraz tak, jak vypadal v miste tohoto commandu.
        // Textura MUSI byt oznacena jako dynamicka (TextureData::dynamic);
        // do jine se nezachyti nic. Presny kontrakt je u Render::submitDrawList.
        void copyColor(Assets::TextureHandle texture)
        {
            if (Command* c = push(Kind::CopyColor))
            {
                c->texture = { texture };
            }
        }

        // Totez pro hloubku: prevede prave nastaveny depth buffer
        // (SetDepthbuffer) do textury jako odstiny sedi - blizke svetle,
        // vzdalene a nepokryte cerne.
        void copyDepthGray(Assets::TextureHandle texture)
        {
            if (Command* c = push(Kind::CopyDepthGray))
            {
                c->texture = { texture };
            }
        }

        // Smerove svetlo pruchodu (backlog Funkce-17): towardLight je smer OD
        // POVRCHU KE SVETLU ve svetovych souradnicich (napr. ke slunci), delka
        // nehraje roli; w se ignoruje. Osvetleni pak nezavisi na natoceni
        // kamery. Nulovy nebo neplatny vektor (NaN, nekonecno) = vychozi svetlo
        // "od kamery" (svitilna), ktere plati i bez tohoto commandu - kazdy
        // snimek zacina s nim (FramePipeline sklada stav kresleni pro kazdy
        // snimek znovu). Pouzivaji ho shadery Lambert,
        // SmoothLambert a TexturedLit.
        // ambient = ambientni podlaha 0..1 (cast plne barvy, kterou ma plocha
        // odvracena od svetla); mimo rozsah se orizne, NaN = 0. Plati jako smer az do
        // dalsiho SetLight.
        void setLight(const Vec4& towardLight, float ambient = kDefaultAmbient)
        {
            const LightColor a = clampedLight(lightGray(ambient));
            setLight(towardLight, lightGray(1.0f - a.r), a);
        }

        // Totez s barevnym svetlem (Funkce-39): diffuse = barva svetla ze smeru
        // towardLight (slunce), ambient = barva svetla odevsad (obloha). Barva
        // povrchu se nasobi souctem ambient + diffuse * cos(uhel dopadu) po
        // slozkach, soucet se orizne na 1. Slozky mimo 0..1 se oriznou, NaN = 0.
        void setLight(const Vec4& towardLight, const LightColor& diffuse, const LightColor& ambient)
        {
            if (Command* c = push(Kind::SetLight))
            {
                c->light = { towardLight.x, towardLight.y, towardLight.z, diffuse, ambient };
            }
        }

        // Parametry vertex shaderu klienta pro dalsi kresleni s materialem,
        // ktery ho pouziva (Assets::Material::vertexShader):
        //     list.setVertexParams<MujShader>({ .sila = 0.5f });
        // Zkopiruji se. Plati jen posledni volani: kdo ve snimku kresli dvema
        // shadery s parametry, nastavi je pred kazdym z nich. Shader, pro ktery
        // naposled nic nastaveno nebylo, dostane vychozi Params - a s nimi
        // zacina kazdy snimek.
        template <Assets::VertexShader Shader>
        void setVertexParams(const typename Shader::Params& params)
        {
            if (Command* c = push(Kind::SetVertexParams))
            {
                c->vertexParams = { &Assets::kVertexProgram<Shader>, {} };
                std::memcpy(c->vertexParams.data, &params, sizeof(params));
            }
        }

        // Cas pro pohyb textur v dalsim kresleni (Material::motion),
        // sekundy od libovolneho pocatku; bez nej 0 = textury stoji. Hra ho ma
        // vzit ze sveho stavu (interpolovany cas logiky), at pohyb necuka a pri
        // pozastaveni stoji. Neplatny (NaN, nekonecno) se chova jako 0.
        void setAnimationTime(double seconds)
        {
            if (Command* c = push(Kind::SetAnimationTime))
            {
                c->time = { seconds };
            }
        }

        // Mlha pro dalsi kresleni, vsude stejne husta (opar v dalce). density =
        // hustota na jednotku sveta: ve vzdalenosti 1 / density zbyva z barvy
        // povrchu 37 %, v trojnasobku 5 %. Nula nebo neplatna hodnota = bez mlhy.
        // Osy (drawAxis) ani pozadi mlha nezahali: aby vzdalene objekty
        // nekoncily hranou, at ma clear stejnou barvu. Potrebuje perspektivni
        // projekci (Mtx4::Perspective), s jinou se nekresli. Kazdy snimek zacina bez mlhy.
        void setFog(const Core::Color& color, float density)
        {
            pushFog(color, density, 0.0f, 0.0f, 0.0f);
        }

        // Mlha, ktera s vyskou ridne (v udolich, stity nad ni). density plati ve
        // svetove vysce base (osa +Y) a o kazdych falloff vys je e-krat (2,7x)
        // ridsi, pod base hustne. Nekladny nebo neplatny parametr = bez mlhy.
        // groundBend: zem klesa o groundBend * d^2 se vzdalenosti d od kamery a
        // vyska se meri od ni (priblizne, viz Fog::groundBend); 0 = rovna zem.
        // Nahradi setFog a naopak - plati posledni.
        void setHeightFog(const Core::Color& color, float density, float base, float falloff, float groundBend = 0.0f)
        {
            const bool valid = falloff > 0.0f && std::isfinite(falloff) && std::isfinite(base) && std::isfinite(groundBend);
            pushFog(color, valid ? density : 0.0f, valid ? static_cast<float>(base - origin.y) : 0.0f, valid ? falloff : 0.0f, valid ? groundBend : 0.0f);
        }

        // ---- 2D pres obraz (backlog Funkce-76) ----
        // Napisy, obrazky a plochy v pixelech od leveho horniho rohu
        // viewportu (setViewport), do ktereho se orezavaji. Kresli se do
        // nastaveneho framebufferu, bez hloubky a svetla, pres vse, co je v
        // seznamu pred nimi - patri tedy na konec. Alfa barvy je nepruhlednost
        // a s obrazem se micha. Sousedni volani se stejnym obrazkem nebo
        // pismem jsou jeden command. Obdelniku (jeden na plochu, obrazek a
        // znak) se vejde RenderSettings::overlayQuads na snimek, zbytek se
        // vynecha a jednou za beh ohlasi.

        // Plocha jedne barvy.
        void drawRect(const ScreenRect& where, const Core::Color& color)
        {
            pushQuad(where, ImagePart{}, color, Assets::TEXTURE_HANDLE_INVALID);
        }

        // Obrazek roztazeny do where, jeho barvy i alfa nasobene tint. Smi to
        // byt i textura, do ktere se kresli nebo zachytava (ne ta, ktera je
        // prave framebufferem). TEXTURE_HANDLE_INVALID se tise preskoci.
        void drawImage(Assets::TextureHandle image, const ScreenRect& where,
                       const Core::Color& tint = Core::Color(255, 255, 255), const ImagePart& part = {})
        {
            if (image != Assets::TEXTURE_HANDLE_INVALID)
            {
                pushQuad(where, part, tint, image);
            }
        }

        // Text v UTF-8, levy horni roh prvniho radku v (x, y); poloha se
        // zaokrouhli na cele pixely, at je pismo ostre. '\n' zacina novy
        // radek, znak, ktery pismo nema, je otaznik (Font::layout). scale =
        // zvetseni; ostrejsi je pismo nactene rovnou v dane velikosti. Rozmer
        // dopredu rekne Font::measure. Bez pisma (nullptr) nic.
        void drawText(const Assets::Font* font, float x, float y, std::string_view utf8,
                      const Core::Color& color, float scale = 1.0f)
        {
            if (!font)
            {
                return;
            }
            const float left = std::floor(x + 0.5f);
            const float top = std::floor(y + 0.5f);
            font->layout(utf8, [&](const Assets::Glyph& glyph, float penX, float penY)
            {
                const ScreenRect where{
                    .x = left + (penX + glyph.left) * scale,
                    .y = top + (penY + glyph.top) * scale,
                    .width = glyph.width * scale,
                    .height = glyph.height * scale,
                };
                const ImagePart part{
                    .u0 = glyph.u0,
                    .v0 = glyph.v0,
                    .u1 = glyph.u1,
                    .v1 = glyph.v1,
                };
                pushQuad(where, part, color, font->atlas());
            });
        }

        // ---- sprava listu / iterace (submit faze) ----

        // Kam se ukladaji obdelniky 2D kresleni; musi seznam prezit. Bez ni
        // (nullptr) se 2D vynecha. Vola FramePipeline.
        void useOverlay(OverlayBuffer* buffer) noexcept
        {
            overlay = buffer;
        }

        // Vyprazdni seznam pred stavbou dalsiho snimku (vola FramePipeline).
        void reset() noexcept
        {
            count = 0;
            droppedCount = 0;
            origin = {};
            relocates = false;
            if (overlay)
            {
                overlay->reset();
            }
        }

        size_t size() const noexcept
        {
            return count;
        }

        // kolik commandu se od posledniho reset() neveslo a bylo zahozeno
        size_t dropped() const noexcept
        {
            return droppedCount;
        }

        size_t capacity() const noexcept
        {
            return cap;
        }

        const Command* begin() const noexcept
        {
            return commands.get();
        }

        const Command* end() const noexcept
        {
            return commands.get() + count;
        }

    private:

        // vraci matici telesa v commandu, aby ji slo presunout; nullptr = plny seznam
        Mtx4* pushMesh(const Mtx4& world, const Assets::MeshInstance& instance) noexcept
        {
            Command* const c = push(Kind::DrawMesh);
            if (!c)
            {
                return nullptr;
            }
            c->drawMesh = { world * instance.localTransform, instance.mesh, instance.material, instance.color, instance.motionPhase };
            return &c->drawMesh.model;
        }

        // matice ve svetovych souradnicich -> vuci pocatku kresleni
        void relocate(Mtx4& world) const noexcept
        {
            if (!relocates) [[likely]]
            {
                return;
            }
            world.at(0, 3) = static_cast<float>(world.at(0, 3) - origin.x);
            world.at(1, 3) = static_cast<float>(world.at(1, 3) - origin.y);
            world.at(2, 3) = static_cast<float>(world.at(2, 3) - origin.z);
        }

        void pushFog(const Core::Color& color, float density, float base, float falloff, float groundBend)
        {
            const bool valid = density > 0.0f && std::isfinite(density);
            if (Command* c = push(Kind::SetFog))
            {
                c->fog = { color, valid ? density : 0.0f, base, falloff, groundBend };
            }
        }

        void pushQuad(const ScreenRect& where, const ImagePart& part, const Core::Color& color, Assets::TextureHandle texture)
        {
            const float right = where.x + where.width;
            const float bottom = where.y + where.height;
            const bool visible = where.width > 0.0f && where.height > 0.0f && color.a > 0
                && std::isfinite(where.x) && std::isfinite(where.y) && std::isfinite(right) && std::isfinite(bottom);
            OverlayQuad* const quad = visible && overlay ? overlay->add() : nullptr;
            if (!quad)
            {
                return;
            }
            *quad = OverlayQuad{
                .left = where.x,
                .top = where.y,
                .right = right,
                .bottom = bottom,
                .u0 = part.u0,
                .v0 = part.v0,
                .u1 = part.u1,
                .v1 = part.v1,
                .color = { float(color.r) / 255.0f, float(color.g) / 255.0f, float(color.b) / 255.0f, float(color.a) / 255.0f },
            };

            if (count > 0)
            {
                Command& last = commands[count - 1];
                if (last.kind == Kind::DrawQuads && last.quads.texture == texture && last.quads.first + last.quads.count == quad)
                {
                    ++last.quads.count;
                    return;
                }
            }
            if (Command* c = push(Kind::DrawQuads))
            {
                c->quads = { quad, 1, texture };
            }
        }

        Command* push(Kind kind) noexcept
        {
            if (count >= cap)
            {
                ++droppedCount;
                GLIBPP_CONTRACT_ASSERT(count < cap,
                                       "DrawList je plny - zvys RenderSettings::drawCommands nebo drawListCapacity hry");
                return nullptr;
            }
            Command& c = commands[count++];
            c.kind = kind;
            return &c;
        }

        std::unique_ptr<Command[]> commands;
        size_t cap = 0;
        size_t count = 0;
        size_t droppedCount = 0;
        OverlayBuffer* overlay = nullptr;
        WorldPosition origin;     // setOrigin
        bool relocates = false;   // origin neni pocatek sveta
    };

}
