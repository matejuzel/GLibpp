#pragma once

#include "DefaultLight.h"
#include "DepthRange.h"
#include "Mtx4.h"
#include "TargetHandle.h"
#include "Vec4.h"
#include "Viewport.h"

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace GLibpp::Render
{

    // Bodove svetlo (backlog Funkce-41), treba pochoden: sviti z mista ve
    // svete do vsech smeru.
    struct PointLight
    {
        Vec4 position{ 0.0f, 0.0f, 0.0f, 1.0f };   // ve svete; w se ignoruje
        LightColor color{ 1.0f, 1.0f, 1.0f };      // osvetleni tesne u svetla; smi byt i pres 1 (soucet svetel se ztlumi na plnou barvu, odstin zustane)
        float range = 10.0f;                       // odsud dal uz nesviti

        // Jak vypada jeho stin (delky v jednotkach sveta). Zaporna nebo
        // neplatna hodnota: svetlo nesviti (shines).
        float size = 0.0f;          // prumer svetla: vetsi = okraj stinu se s dalkou od prekazky rozsiruje (PCSS); 0 = vsude stejny, nic navic nestoji
        float softLimit = 0.5f;     // nejvetsi polovina sirky polostinu, tesne u svetla nejvys pulka vzdalenosti k nemu; bez size nic nedela
        float shadowBias = 1.0f;    // nasobek odsazeni, viz ShadowSettings::bias
        float shadowNear = 0.05f;   // bliz ke svetlu objekt stin nevrha (nejvys pulka range)

        // Kolik svetla zbyva ve vzdalenosti distance: 1 u svetla, 0 od range
        // dal, plynule. Totez pocitaji Mesh.frag a Mesh.ps.hlsl.
        float falloff(float distance) const noexcept
        {
            const float s = distance / range, edge = std::fmax(1.0f - s * s, 0.0f);
            return edge * edge / (1.0f + 12.0f * s * s);
        }

        // sviti vubec? Kladny konecny dosah, konecna poloha a aspon jedna kladna slozka barvy.
        bool shines() const noexcept
        {
            return range > 0.0f && std::isfinite(range) && std::isfinite(position.x) && std::isfinite(position.y) && std::isfinite(position.z)
                && std::isfinite(color.r) && std::isfinite(color.g) && std::isfinite(color.b)
                && color.r >= 0.0f && color.g >= 0.0f && color.b >= 0.0f && color.r + color.g + color.b > 0.0f
                && size >= 0.0f && std::isfinite(size) && softLimit >= 0.0f && std::isfinite(softLimit)
                && shadowBias >= 0.0f && std::isfinite(shadowBias) && shadowNear > 0.0f && std::isfinite(shadowNear);
        }
    };

    // Jedna ze sesti sten krychle kolem bodoveho svetla: pohled 90 stupnu podel
    // osy sveta (stena 2 * osa, zaporny smer o jednu vic). Do mapy kresli o
    // okraj sirsi zaber, at se pri rozmazani stinu necte ze sousedni steny.
    // Osy obrazu jsou dalsi dve osy sveta v poradi x, y, z; nektere steny jsou
    // tim zrcadlove, coz nevadi - zadna plocha se neodvraci.
    struct PointShadowFace
    {
        static constexpr uint32_t kFaces = 6;
        static constexpr float kEdgeTexels = 4.0f;   // okraj steny

        PointLight light;
        uint32_t face = 0;
        uint32_t tileSize = 0;   // strana steny v texelech

        int axis() const noexcept
        {
            return int(face / 2);
        }

        float sign() const noexcept
        {
            return face % 2 == 0 ? 1.0f : -1.0f;
        }

        // cast steny, kterou zabira presne 90 stupnu
        static float inner(uint32_t tileSize) noexcept
        {
            return 1.0f - 2.0f * kEdgeTexels / float(tileSize);
        }

        // vzdalenosti od svetla (podel osy steny), ktere mapa rozlisi
        static DepthRange depthRange(float lightRange, float shadowNear = PointLight{}.shadowNear) noexcept
        {
            return { std::fmin(shadowNear, 0.5f * lightRange), lightRange };
        }

        Mtx4 lightView() const noexcept
        {
            Mtx4 m = Mtx4::Identity();
            const float p[3] = { light.position.x, light.position.y, light.position.z };
            for (int r = 0; r < 3; ++r)
            {
                const int a = (axis() + 1 + r) % 3;   // prave, nahoru, dozadu
                const float s = r == 2 ? -sign() : 1.0f;
                for (int c = 0; c < 3; ++c)
                {
                    m.at(r, c) = c == a ? s : 0.0f;
                }
                m.at(r, 3) = -s * p[a];
            }
            return m;
        }

        Mtx4 lightProjection() const noexcept
        {
            const DepthRange depth = depthRange(light.range, light.shadowNear);
            const float front = depth.nearZ, back = depth.farZ;
            Mtx4 m = Mtx4::Identity();
            m.at(0, 0) = m.at(1, 1) = inner(tileSize);
            m.at(2, 2) = -(back + front) / (back - front);
            m.at(2, 3) = -2.0f * back * front / (back - front);
            m.at(3, 2) = -1.0f;
            m.at(3, 3) = 0.0f;
            return m;
        }

        // Muze koule (stred a polomer ve svete) vrhat stin do teto steny?
        // Nekonecny polomer = ano.
        bool casts(const Vec4& center, float radius) const noexcept
        {
            const float q[3] = { center.x - light.position.x, center.y - light.position.y, center.z - light.position.z };
            const float reach = light.range + radius;
            const float ahead = (sign() * q[axis()] + 1.5f * radius) / inner(tileSize);   // i s okrajem steny; sikme steny jehlanu: polomer krat odmocnina ze dvou
            return q[0] * q[0] + q[1] * q[1] + q[2] * q[2] <= reach * reach
                && std::fabs(q[(axis() + 1) % 3]) <= ahead && std::fabs(q[(axis() + 2) % 3]) <= ahead;
        }

        // mapa bodovych svetel vznika kazdy snimek znovu
        bool everyFrame() const noexcept
        {
            return true;
        }

        // objekty stini stejne podrobne, jak jsou videt
        float detail() const noexcept
        {
            return 1.0f;
        }

        // i drobnosti: u svetla vrhaji velky stin
        bool largeEnough(float) const noexcept
        {
            return true;
        }
    };

    // Bodove svetlo, jak ho cte shader (Mesh.frag, Mesh.ps.hlsl): tri ctverice.
    struct PointLightData
    {
        float x, y, z, range;   // ve svete
        float r, g, b, slot;    // kolikaty stinici, -1 = bez stinu
        float size, softLimit, bias, close;   // PointLight::size (0 = okraj vsude stejny) az shadowNear
    };
    static_assert(sizeof(PointLightData) == 12 * sizeof(float));

    // Bodova svetla dalsiho kresleni, soucast DrawingState; plni je prehrani
    // commandu AddPointLight, ctou backendy na karte. Samotna svetla ma backend
    // u sebe (GuardedBackend::pointLightSet), at se neposilaji s kazdym kreslenim.
    struct PointLights
    {
        static constexpr uint32_t kMax = 256;        // vic se pripravit neda (RenderSettings::pointLights)
        static constexpr uint32_t kMinTileSize = 64; // mensi stena mapy se nepouzije
        static constexpr uint32_t kMaxMapSize = 16384;   // vetsi texturu Direct3D 12 nedovoli

        uint32_t count = 0;
        uint32_t shadowed = 0;               // kolik z nich vrha stin
        TargetHandle map = TARGET_INVALID;   // spolecna mapa stinu; INVALID = zadne nevrha
        uint32_t tileSize = 0;
        uint32_t tilesPerRow = 0;

        // Rozlozeni mapy, do ktere se vejdou stiny lights svetel: radek ma sest
        // sten jednoho svetla, takze nic nezbyva. Velke steny se do sirky
        // nevejdou, tak jich je v radku min; kdyz by mapa byla moc vysoka, vic.
        // Strana steny musi byt kladna.
        struct Grid
        {
            uint32_t tilesPerRow = PointShadowFace::kFaces;
            uint32_t rows = 0;
        };

        static constexpr Grid gridFor(uint32_t lights, uint32_t tileSize) noexcept
        {
            const uint32_t fits = std::max(kMaxMapSize / tileSize, 1u), tiles = lights * PointShadowFace::kFaces;
            uint32_t row = std::min(PointShadowFace::kFaces, fits);
            while (row < fits && (tiles + row - 1) / row > fits)
            {
                ++row;
            }
            return { row, (tiles + row - 1) / row };
        }

        // misto steny v mape
        static Viewport tile(uint32_t slot, uint32_t face, uint32_t tileSize, uint32_t tilesPerRow) noexcept
        {
            const uint32_t i = slot * PointShadowFace::kFaces + face;
            return Viewport{ i % tilesPerRow * tileSize, i / tilesPerRow * tileSize, tileSize, tileSize };
        }

        // Radky konstant pro shadery (DrawConstants.h): 0 = pocet svetel, strana
        // steny, jeji vnitrni cast, sten v radku mapy; 1 az 3 z prostoru kamery
        // do sveta (view bez meritka).
        static constexpr int kConstantRows = 4;

        void constants(const Mtx4& view, float (*rows)[4]) const noexcept
        {
            rows[0][0] = float(count);
            rows[0][1] = float(tileSize);
            rows[0][2] = tileSize > 0 ? PointShadowFace::inner(tileSize) : 0.0f;
            rows[0][3] = float(tilesPerRow);
            for (int r = 0; r < 3; ++r)
            {
                for (int c = 0; c < 3; ++c)
                {
                    rows[1 + r][c] = view.at(c, r);
                }
                rows[1 + r][3] = -(view.at(0, r) * view.at(0, 3) + view.at(1, r) * view.at(1, 3) + view.at(2, r) * view.at(2, 3));
            }
        }
    };

}
