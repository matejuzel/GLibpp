#pragma once

#include "HostDevice.h"

#include <cmath>
#include <cstdint>

namespace GLibpp::Render
{

    // Mlha pripravena pro jedno kresleni; sklada ji DrawingState::fog z prikazu
    // DrawList::setFog a setHeightFog. Vychozi hodnota (density = 0) = bez mlhy.
    //
    // Pocita se se SKUTECNOU vzdalenosti bodu od kamery, ne s hloubkou w:
    // pri otaceni kamery se tak mlha na zadnem miste sceny nemeni. Bod pixelu
    // je ve view space  w * (rx, ry, -1)  a paprsek (rx, ry) je v pixelech
    // linearni, takze vzdalenost je  w * sqrt(1 + rx^2 + ry^2).
    //
    // Mlha podle vysky ma hustotu  density * e^(-(vyska - zakladna) / falloff).
    // Prumer hustoty po useku od kamery k bodu ma presny vzorec (integral
    // exponenciely), nekrokuje se.
    struct Fog
    {
        uint32_t color = 0;        // ARGB; alfa se nepouziva
        float density = 0.0f;      // na jednotku sveta; 0 = bez mlhy

        // paprsek pixelem (x, y) targetu: rx = rayX0 + x * rayDX, ry obdobne
        float rayX0 = 0.0f, rayDX = 0.0f;
        float rayY0 = 0.0f, rayDY = 0.0f;

        // --- jen mlha podle vysky ---
        float invFalloff = 0.0f;   // 1 / falloff; 0 = vsude stejne husta
        float cameraLevel = 0.0f;  // (vyska kamery - zakladna) / falloff, neoriznuta
        float cameraExp = 0.0f;    // e^(-fogLevel(cameraLevel))
        // vyska bodu nad kamerou na jednotku w: riseX0 + x * riseDX + y * riseDY
        float rise0 = 0.0f, riseDX = 0.0f, riseDY = 0.0f;
        // Zem, ktera s vodorovnou vzdalenosti d od kamery klesa o groundBend * d^2:
        // vyska se meri od ni, takze mlha lezi v udolich i v dalce.
        // Presne plati v obou koncich useku; mezi nimi se vyska bere jako
        // primka, uprostred je tak o groundBend * d^2 / 4 vys (15 m na 30 km)
        float groundBend = 0.0f;

        bool operator==(const Fog&) const = default;
    };

    // Kresli se s mlhou? Podle toho backend vybere tabulku shaderu; bez ni se
    // obal Fogged vubec nezavola.
    GLIB_HD bool fogEnabled(const Fog& fog) noexcept
    {
        return fog.density > 0.0f;
    }

    // Uroven = vyska nad zakladnou v nasobcich falloff. Hodne hluboko pod ni se
    // orizne, aby e^(-uroven) nepretekla; tak husta mlha stejne zakryje vse.
    GLIB_HD float fogLevel(float level) noexcept
    {
        return level > -60.0f ? level : -60.0f;
    }

    // Kolik mlhy je mezi kamerou a bodem v pixelu (x, y) targetu: 0 = zadna,
    // 1 = bod neni videt. invW = 1 / w pixelu, kladne.
    GLIB_HD float fogAmount(const Fog& fog, int x, int y, float invW) noexcept
    {
        const float px = float(x), py = float(y);
        const float rx = fog.rayX0 + px * fog.rayDX;
        const float ry = fog.rayY0 + py * fog.rayDY;
        const float w = 1.0f / invW;
        const float ray2 = 1.0f + rx * rx + ry * ry;
        float thickness = fog.density * w * sqrtf(ray2);

        if (fog.invFalloff > 0.0f)
        {
            float rise = w * (fog.rise0 + px * fog.riseDX + py * fog.riseDY);
            rise += fog.groundBend * (w * w * ray2 - rise * rise);

            // prumer e^(-h) mezi obema vyskami; pro skoro stejne vysky by
            // rozdil exponenciel ztratil presnost, staci jejich prumer
            const float pointLevel = fogLevel(fog.cameraLevel + rise * fog.invFalloff);
            const float step = pointLevel - fogLevel(fog.cameraLevel);
            const float pointExp = expf(-pointLevel);
            thickness *= (step > -0.02f && step < 0.02f)
                ? 0.5f * (fog.cameraExp + pointExp)
                : (fog.cameraExp - pointExp) / step;
        }

        const float amount = 1.0f - expf(-thickness);
        return amount > 0.0f ? amount : 0.0f;
    }

}
