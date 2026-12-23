#pragma once

#include <cstdint>
#include "Viewport.h"
#include "Mtx4.h"
#include "Vec4.h"
#include <cmath>
#include "Color.h"
#include "DefaultLight.h"
#include "EarthCurvature.h"
#include "FragmentShaderId.h"
#include "ResourceHandles.h"
#include "TargetHandle.h"
#include "VertexShaderId.h"

namespace GLibpp::Render {
	
    // Stav pruchodu pri prehravani draw listu: matice, viewport, shader,
    // textura a navazane targety. Plni ho submitDrawList podle stavovych
    // commandu, zarizeni z nej cte pri kresleni. Zarizeni nezna - handly
    // targetu jsou spolecny typ vsech backendu (backlog Engine-1).
    //
    // Obycejna hodnota bez zdroju: vytvari ho DeviceBase::createContext
    // (vychozi stav nize), jeden na snimek, a zije jen na render vlakne.
    // Zadna metoda nehazi ani nic nekontroluje - platnost handlu a shaderu
    // overuje prehravani draw listu driv, nez je sem zapise.
    class DeviceContext {

    public:
        DeviceContext() = default;
        ~DeviceContext() = default;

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
            x = 0.0f; y = 0.0f; z = 1.0f;
            const Vec4 v = view * Vec4(lightX, lightY, lightZ, 0.0f);
            if (!(std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z))) return;
            const float m = std::fmax(std::fabs(v.x), std::fmax(std::fabs(v.y), std::fabs(v.z)));
            if (!(m > 0.0f)) return; // nula
            const float sx = v.x / m, sy = v.y / m, sz = v.z / m;
            const float inv = 1.0f / std::sqrt(sx * sx + sy * sy + sz * sz);
            x = sx * inv; y = sy * inv; z = sz * inv;
        }

        // Zakriveni Zeme pro aktualni pohled a projekci (vertex shader
        // EarthCurvature a odrezani objektu mimo pohled). Smer nahoru se bere
        // jen z rotace view matice - pohled bez meritka, jaky dela Camera.
        inline Geometry::EarthCurvature earthCurvature() const
        {
            Geometry::EarthCurvature e;
            if (earthBend == 0.0f) return e;
            const Vec4 up = view * Vec4(0.0f, 1.0f, 0.0f, 0.0f);
            const Vec4 clip = projection * Vec4(up.x, up.y, up.z, 0.0f);
            e.bend = earthBend;
            e.upX = up.x; e.upY = up.y; e.upZ = up.z;
            e.clipUpX = clip.x; e.clipUpY = clip.y; e.clipUpZ = clip.z; e.clipUpW = clip.w;
            return e;
        }


    private:

        void updateViewProjection() 
        {
            viewProjection = projection * view;
		}

        Viewport viewport = { 0,0,800,600 };
        Mtx4 view = Mtx4::Identity();
        Mtx4 projection = Mtx4::Identity();

        // spocitane
        Mtx4 viewProjection = Mtx4::Identity();


    public:

        // barva pro clear (command Clear); vychozi nepruhledna cerna
        Core::Color clearColor = { 0,0,0,255 };

        // poradove cislo snimku, ktery kontext kresli (FramePipeline ho
        // nastavi pred prehranim draw listu; zarizeni z nej nic nevyvozuje)
        uint32_t frameIndex = 0;

        // fragment shader kresleni: prehrani draw listu ho pred kazdym
        // kreslenim meshe nastavi z materialu instance (Assets::Material);
        // default = vychozi material
        Assets::FragmentShaderId fragmentShader = Assets::FragmentShaderId::Lambert;

        // vertex shader kresleni, taky z materialu
        Assets::VertexShaderId vertexShader = Assets::VertexShaderId::Transform;

        // zakriveni Zeme (command SetEarthCurvature): pokles na ctverec
        // vzdalenosti (Geometry::EarthCurvature::bend), svet ma vysku v ose +Y;
        // 0 = rovna zem (vychozi)
        float earthBend = 0.0f;

        // textura kresleni, taky z materialu (u streamovaneho mista uz ta,
        // ktera ma v zarizeni obsah);
        // INVALID = zadna - shadery pak vraci fallback (zakladni barvu instance)
        Assets::TextureHandle texture = Assets::TEXTURE_HANDLE_INVALID;

        // ladici odstin te textury (command SetDebugTint a
        // ResourceManager::textureSetDebugTint); 0xFFFFFFFF = zadny
        uint32_t textureTint = 0xFFFFFFFFu;

        // smerove svetlo pruchodu (nastavuje command SetLight): smer KE svetlu
        // ve svete, delka libovolna; nula = svetlo od kamery (vychozi).
        // Shadery ho dostanou otocene do view space (lightDirectionView).
        float lightX = 0.0f, lightY = 0.0f, lightZ = 0.0f;

        // ambientni podlaha osvetleni 0..1 (SetLight); vychozi kDefaultAmbient
        float lightAmbient = kDefaultAmbient;

        // navazane targety (SetFramebuffer, SetDepthbuffer). Bez framebufferu
        // (nebo s hloubkovym targetem misto barevneho) se kresleni preskoci; bez depth bufferu (nebo s depth bufferem
        // jineho rozmeru nez framebuffer) se kresli bez hloubkoveho testu.
        TargetHandle framebufferHandle = TARGET_INVALID;
        TargetHandle depthbufferHandle = TARGET_INVALID;
    };

}

