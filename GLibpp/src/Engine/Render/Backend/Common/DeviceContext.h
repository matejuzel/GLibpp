#pragma once

#include <cstdint>
#include "Viewport.h"
#include "Mtx4.h"
#include "Vec4.h"
#include <cmath>
#include "Color.h"
#include "FragmentShaderId.h"
#include "ResourceHandles.h"
#include "TargetHandle.h"

namespace GLibpp::Render {
	
    // Stav pruchodu pri prehravani draw listu: matice, viewport, shader,
    // textura a navazane targety. Plni ho submitDrawList podle stavovych
    // commandu, zarizeni z nej cte pri kresleni. Zarizeni nezna - handly
    // targetu jsou spolecny typ vsech backendu (backlog Engine-1).
    class DeviceContext {

    public:
        DeviceContext() = default;
        ~DeviceContext() = default;

        inline void setViewport(Viewport viewport)
        {
            this->viewport = viewport;
        }
        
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


        inline Mtx4 getViewProjection() const
        { 
            return viewProjection; 
        }

        inline Mtx4 getModelView(const Mtx4& model) const
        {
            return view * model;
        }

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

        Color clearColor = { 0,0,0,255 };
        uint32_t frameIndex = 0;

        // fragment shader aktualniho pruchodu (nastavuje command SetShader);
        // default Lambert = vzhled dema i bez explicitniho nastaveni
        FragmentShaderId fragmentShader = FragmentShaderId::Lambert;

        // textura bindnuta pro aktualni pruchod (nastavuje command SetTexture);
        // INVALID = zadna - shadery pak vraci fallback (zakladni barvu instance)
        Assets::TextureHandle texture = Assets::TEXTURE_HANDLE_INVALID;

        // ladici odstin navazane textury (SetTexture s debugTint a
        // ResourceManager::textureSetDebugTint); 0xFFFFFFFF = zadny
        uint32_t textureTint = 0xFFFFFFFFu;

        // smerove svetlo pruchodu (nastavuje command SetLight): smer KE svetlu
        // ve svete, delka libovolna; nula = svetlo od kamery (vychozi).
        // Shadery ho dostanou otocene do view space (lightDirectionView).
        float lightX = 0.0f, lightY = 0.0f, lightZ = 0.0f;

        // ambientni podlaha osvetleni 0..1 (SetLight); vychozi kDefaultAmbient
        float lightAmbient = kDefaultAmbient;

        TargetHandle framebufferHandle = TARGET_INVALID;
        TargetHandle depthbufferHandle = TARGET_INVALID;
    };

}

