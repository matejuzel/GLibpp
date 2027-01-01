#pragma once

#include <cstdint>
#include "Viewport.h"
#include "WorldPosition.h"
#include "Mtx4.h"
#include "Vec4.h"
#include <cmath>
#include <cstring>
#include "Color.h"
#include "DefaultLight.h"
#include "Displacement.h"
#include "Fog.h"
#include "FragmentShaderId.h"
#include "Material.h"
#include "ResourceHandles.h"
#include "PointLight.h"
#include "ShadowMap.h"
#include "TargetHandle.h"
#include "TextureMotion.h"
#include "VertexProgram.h"

namespace GLibpp::Render
{

    // S cim probehne dalsi kresleni pri prehravani draw listu: matice,
    // viewport, shader, textura a navazane targety. Plni ho
    // submitDrawList podle stavovych commandu, backend z nej cte. Na
    // backendu nezavisi - handly targetu jsou spolecny typ vsech backendu (Engine-1).
    // Nejmenuje se DrawState: to je makro z <windows.h>.
    //
    // Obycejna hodnota bez zdroju: vytvari ho GuardedBackend::createDrawingState
    // (vychozi stav nize), jeden na snimek, a zije jen na render vlakne.
    // Zadna metoda nehazi ani nic nekontroluje - platnost handlu a shaderu
    // overuje prehravani draw listu driv, nez je sem zapise.
    class DrawingState
    {

    public:
        DrawingState() = default;
        ~DrawingState() = default;

        // Obdelnik kresleni (SetViewport); vychozi 0, 0, 800 x 600.
        inline void setViewport(Viewport value)
        {
            viewport = value;
        }

        // View matice (svet -> kamera, SetView) a projekce (kamera -> clip
        // space, SetProjection); obe vychozi jednotkove. Kazda zmena hned
        // prepocita soucin projection * view (getViewProjection).
        inline void setView(const Mtx4& mtx)
        {
            view = mtx;
            updateViewProjection();
        }

        inline void setProjection(const Mtx4& mtx)
        {
            projection = mtx;
            updateViewProjection();
        }


        inline const Mtx4& getProjection() const
        {
            return projection;
        }

        // projection * view
        inline Mtx4 getViewProjection() const
        {
            return viewProjection;
        }

        // view * model - poloha v prostoru kamery (normaly, osvetleni)
        inline Mtx4 getModelView(const Mtx4& model) const
        {
            return view * model;
        }

        // projection * view * model - vrchol do clip space
        inline Mtx4 getModelViewProjection(const Mtx4& model) const
        {
            return viewProjection * model;
        }

        inline Viewport getViewport() const
        {
            return viewport;
        }

        // Smer ke svetlu v prostoru kamery, jednotkovy - to, s cim shadery
        // porovnavaji normalu trojuhelniku (ta je taky ve view space). Svetlo
        // ve svete se otoci jen rotacni casti view matice (translace smer
        // nemeni). Delka vektoru nehraje roli v celem rozsahu floatu (pred
        // normalizaci se vydeli nejvetsi slozkou, takze kvadrat nepretece ani
        // nepodtece). Bez svetla, s nulovym nebo neplatnym (NaN, nekonecno)
        // vektorem je vysledek (0, 0, 1): ke kamere.
        inline void lightDirectionView(float& x, float& y, float& z) const
        {
            x = 0.0f;
            y = 0.0f;
            z = 1.0f;
            const Vec4 v = view * Vec4(lightX, lightY, lightZ, 0.0f);
            if (!(std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z)))
            {
                return;
            }
            const float m = std::fmax(std::fabs(v.x), std::fmax(std::fabs(v.y), std::fabs(v.z)));
            if (!(m > 0.0f))
            {
                return; // nula
            }
            const float sx = v.x / m, sy = v.y / m, sz = v.z / m;
            const float inv = 1.0f / std::sqrt(sx * sx + sy * sy + sz * sz);
            x = sx * inv;
            y = sy * inv;
            z = sz * inv;
        }

        // Parametry vertex shaderu (command SetVertexParams): kMaxVertexParams bajtu.
        inline void setVertexParams(const Assets::VertexProgram* shader, const void* params) noexcept
        {
            vertexParamsOf = shader;
            std::memcpy(vertexParams, params, sizeof(vertexParams));
        }

        // Pocatek kresleni (command SetOrigin): od nej se meri view i vsechny modely.
        inline void setOrigin(const WorldPosition& position) noexcept
        {
            origin = position;
            relocates = true;
        }

        inline const WorldPosition& getOrigin() const noexcept
        {
            return origin;
        }

        // false = kresli se od pocatku sveta
        inline bool isRelocated() const noexcept
        {
            return relocates;
        }

        // Konstanty shaderu pro aktualni pohled a projekci, s parametry od hry. Pohled
        // dostane od pocatku sveta, ve kterem jsou i parametry, at je pocatek
        // kresleni kdekoli;
        // shader, pro ktery hra naposled nic nenastavila, dostane vychozi.
        inline Assets::VertexBlock vertexBlock(const Assets::VertexProgram& shader) const noexcept
        {
            const void* const params = &shader == vertexParamsOf ? vertexParams : nullptr;
            return shader.prepare(params, relocates ? worldView() : view, projection);
        }

        // Mlha pro aktualni pohled, projekci a viewport. Potrebuje
        // perspektivni projekci tvaru Mtx4::Perspective (w = hloubka); s jinou
        // je bez mlhy. Vyska kamery se bere z pohledu bez meritka.
        inline Fog fog() const
        {
            Fog f;
            if (!(fogDensity > 0.0f) || projection.at(3, 2) != -1.0f || projection.at(3, 3) != 0.0f)
            {
                return f;
            }

            f.color = fogColor.toRGBA();
            f.density = fogDensity;
            // stred pixelu x -> NDC -> smer ve view space
            const float dx = 2.0f / float(viewport.width), dy = -2.0f / float(viewport.height);
            f.rayDX = dx / projection.at(0, 0);
            f.rayDY = dy / projection.at(1, 1);
            f.rayX0 = ((0.5f - float(viewport.x)) * dx - 1.0f + projection.at(0, 2)) / projection.at(0, 0);
            f.rayY0 = ((0.5f - float(viewport.y)) * dy + 1.0f + projection.at(1, 2)) / projection.at(1, 1);
            if (!(fogFalloff > 0.0f))
            {
                return f;
            }

            // smer nahoru ve view space = sloupec Y rotace
            const float upX = view.at(0, 1), upY = view.at(1, 1), upZ = view.at(2, 1);
            const float cameraHeight = -(upX * view.at(0, 3) + upY * view.at(1, 3) + upZ * view.at(2, 3));
            f.invFalloff = 1.0f / fogFalloff;
            f.cameraLevel = (cameraHeight - fogBase) * f.invFalloff;
            f.cameraExp = std::exp(-fogLevel(f.cameraLevel));
            f.riseDX = upX * f.rayDX;
            f.riseDY = upY * f.rayDY;
            f.rise0 = upX * f.rayX0 + upY * f.rayY0 - upZ;
            f.groundBend = fogGroundBend;
            return f;
        }


    private:

        // pohled ze souradnic sveta; posun ma jen presnost floatu
        Mtx4 worldView() const noexcept
        {
            const float x = static_cast<float>(origin.x);
            const float y = static_cast<float>(origin.y);
            const float z = static_cast<float>(origin.z);
            return view * Mtx4::Translation(-x, -y, -z);
        }

        void updateViewProjection()
        {
            viewProjection = projection * view;
        }

        Viewport viewport = { 0,0,800,600 };
        Mtx4 view = Mtx4::Identity();
        Mtx4 projection = Mtx4::Identity();
        WorldPosition origin;
        bool relocates = false;

        // spocitane
        Mtx4 viewProjection = Mtx4::Identity();

        const Assets::VertexProgram* vertexParamsOf = nullptr;   // komu patri vertexParams
        unsigned char vertexParams[Assets::kMaxVertexParams] = {};


    public:

        // barva pro clear (command Clear); vychozi nepruhledna cerna
        Core::Color clearColor = { 0,0,0,255 };

        // poradove cislo snimku, ktery se kresli (FramePipeline ho
        // nastavi pred prehranim draw listu; backend z nej nic nevyvozuje)
        uint32_t frameIndex = 0;

        // fragment shader kresleni: prehrani draw listu ho pred kazdym
        // kreslenim meshe nastavi z materialu instance (Assets::Material);
        // default = vychozi material
        Assets::FragmentShaderId fragmentShader = Assets::FragmentShaderId::Lambert;

        // vertex shader kresleni, taky z materialu; nikdy nullptr
        const Assets::VertexProgram* vertexShader = &Assets::kVertexProgram<Assets::VertexTransform>;

        // alfa test kresleni (Assets::Material::alphaTest), taky z materialu
        bool alphaTest = false;
        uint32_t alphaTestLevel = Assets::Material{}.alphaTestLevel();   // 1 az 255, zustane alfa >= uroven

        // nekreslit rub (Assets::Material::cullBack), taky z materialu; stinovy pruchod kresli obe strany
        bool cullBack = false;

        // cteni mapy kvuli mekkemu stinu (softShadowSampleCount)
        uint32_t softShadowSamples = 18;

        // kolik svetla zastavi ve stinovem pruchodu (Assets::Material::shadowOpacity), taky z materialu
        float shadowOpacity = 1.0f;

        // pruhledne michani (Assets::Material::blend), taky z materialu
        bool blend = false;

        // mekky okraj pruhledneho povrchu (Assets::Material::softDistance), taky z materialu
        float softDistance = 0.0f;

        // druha vrstva normalove mapy (Assets::Material::secondNormalScale) a jeji posun v case, taky z materialu
        float secondNormalScale = 0.0f;
        Assets::UvOffset secondNormalOffset;

        // zkresleni obrazu za povrchem (Assets::Material::distortion), taky z materialu
        float distortion = 0.0f;

        // Ukaze kresleni misto sve barvy posunuty obraz za sebou?
        bool distorts(bool wired) const noexcept
        {
            return distortion > 0.0f && blend && !wired && !shadowPass;
        }

        // ztraceni tesne u kamery (Assets::Material::nearFadeStart a nearFadeEnd), taky z materialu
        float nearFadeStart = 0.0f;
        float nearFadeEnd = 0.0f;

        // posun UV kresleni (Assets::TextureMotion::at), z materialu a casu; 0..1
        Assets::UvOffset uvOffset;

        // cas pohybu textur v sekundach (command SetAnimationTime); backend ho necte
        double animationTime = 0.0;

        // mlha (commandy SetFog a SetHeightFog), pro shadery ji sklada fog():
        // hustota na jednotku sveta (0 = bez mlhy, vychozi), falloff = o kolik
        // vys je e-krat ridsi (0 = vsude stejne husta), base = svetova vyska Y,
        // kde ma hustotu fogDensity, groundBend = o kolik klesa zem na ctverec
        // vodorovne vzdalenosti od kamery (Fog::groundBend)
        Core::Color fogColor = { 0, 0, 0, 255 };
        float fogDensity = 0.0f;
        float fogBase = 0.0f;
        float fogFalloff = 0.0f;
        float fogGroundBend = 0.0f;

        // textura kresleni, taky z materialu (u streamovaneho mista uz ta,
        // ktera ma v backendu obsah);
        // INVALID = zadna - shadery pak vraci fallback (zakladni barvu instance)
        Assets::TextureHandle texture = Assets::TEXTURE_HANDLE_INVALID;

        // normalova mapa kresleni a jeji sila, z materialu (Assets::Material::normalMap);
        // INVALID = zadna nebo vypnuta (command SetNormalMaps)
        Assets::TextureHandle normalMap = Assets::TEXTURE_HANDLE_INVALID;
        float normalStrength = 1.0f;

        // hloubka povrchu v obraze (Assets::Material::parallaxDepth krat command SetParallax); 0 = bez ni
        float parallaxDepth = 0.0f;

        // hybe se povrchem (displacement nebo measured)?
        bool movesSurface() const noexcept
        {
            return displacement > 0.0f || measured.heightRange > 0.0f;
        }

        // posunuti povrchu, z materialu (Assets::Material::displacement krat Displacement::scale); 0 = bez nej
        float displacement = 0.0f;
        Assets::TextureHandle displacementMap = Assets::TEXTURE_HANDLE_INVALID;
        float displacementTile = 1.0f;
        Assets::Material::MeasuredSurface measured;         // heightRange 0 = bez nej
        float displacementReach = Displacement{}.reach;     // Displacement::reach
        float displacementFinest = Displacement{}.finest;   // Displacement::finest

        // odlesk, z materialu (Assets::Material::specular); 0 = zadny nebo vypnuty
        // (command SetSpecular)
        float specular = 0.0f;
        float shininess = 32.0f;

        // ladici odstin te textury (command SetDebugTint a
        // ResourceManager::textureSetDebugTint); 0xFFFFFFFF = zadny
        uint32_t textureTint = 0xFFFFFFFFu;

        // smerove svetlo pruchodu (nastavuje command SetLight): smer KE svetlu
        // ve svete, delka libovolna; nula = svetlo od kamery (vychozi).
        // Shadery ho dostanou otocene do view space (lightDirectionView).
        float lightX = 0.0f, lightY = 0.0f, lightZ = 0.0f;

        // barva smeroveho svetla a svetla odevsad (SetLight), slozky 0..1;
        // plocha licem ke svetlu ma jejich soucet, nejvys 1
        LightColor lightDiffuse = lightGray(1.0f - kDefaultAmbient);
        LightColor lightAmbient = lightGray(kDefaultAmbient);

        // stiny smeroveho svetla (command CastShadows); plati do dalsiho SetLight
        ShadowMap shadows;

        // bodova svetla (command AddPointLight); DIB a CUDA je nekresli
        PointLights pointLights;

        // Kresli se jen hloubka do mapy stinu (depthbufferHandle, mezi
        // shadowMapBegin a shadowMapEnd backendu): framebuffer se nepouzije a
        // viewport i orezava. Nastavuje jen prehrani CastShadows a AddPointLight.
        bool shadowPass = false;

        // Kde je ve svete kamera, od ktere se meri dosah posunuti; plati jen pri
        // shadowPass, kdy pohled patri svetlu.
        Vec4 shadowViewer{ 0.0f, 0.0f, 0.0f, 1.0f };

        // Zacne stinovy pruchod; poloha kamery je z dosavadniho pohledu (bez meritka).
        void beginShadowPass() noexcept
        {
            const float x = view.at(0, 3);
            const float y = view.at(1, 3);
            const float z = view.at(2, 3);
            shadowViewer = Vec4(-(view.at(0, 0) * x + view.at(1, 0) * y + view.at(2, 0) * z),
                                -(view.at(0, 1) * x + view.at(1, 1) * y + view.at(2, 1) * z),
                                -(view.at(0, 2) * x + view.at(1, 2) * y + view.at(2, 2) * z), 1.0f);
            shadowPass = true;
        }

        // navazane targety (SetFramebuffer, SetDepthbuffer). Bez framebufferu
        // (nebo s hloubkovym targetem misto barevneho) se kresleni preskoci; bez depth bufferu (nebo s depth bufferem
        // jineho rozmeru nez framebuffer) se kresli bez hloubkoveho testu.
        TargetHandle framebufferHandle = TARGET_INVALID;
        TargetHandle depthbufferHandle = TARGET_INVALID;
    };

}

