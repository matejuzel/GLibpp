#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace GLibpp::Render
{

    // Jak maji vypadat stiny svetla ze smeru (DrawList::castShadows). Plati pro
    // jeden snimek, hra je smi menit za behu. Delky jsou v jednotkach sveta.
    struct ShadowSettings
    {
        static constexpr uint32_t kMaxCascades = 4;
        static constexpr float kMaxBias = 8.0f;
        static constexpr float kMinCasterDetail = 0.01f;
        static constexpr uint32_t kMaxFarInterval = 64;

        // Kam az od kamery stiny sahaji.
        float distance = 100.0f;

        // Mekky okraj podle vzdalenosti prekazky (PCSS, Funkce-52): o kolik se
        // polostin rozsiri na jednotku vzdalenosti mezi prekazkou a plochou.
        // Skutecne slunce 0.009, viditelne mekke 0.03. 0 = vypnuto: okraj je
        // vsude stejny (3 texely mapy) a nic navic nestoji. Pocet cteni mapy
        // urcuje RenderSettings::softShadowSamples.
        float lightSize = 0.0f;

        // Nejvetsi polovina sirky polostinu. Vetsi = vic zrna a hrubsi blizke
        // pasmo, ktere se o ni rozsiri (hodnoty blizke distance ho rozmazou uplne).
        // Bez lightSize nic nedela.
        float softLimit = 0.5f;

        // Na kolik pasem se zaber deli, 1 az kMaxCascades: min pasem = mene
        // kresleni, ale hrubsi stin blizko kamery.
        uint32_t cascades = kMaxCascades;

        // Jak moc jsou podrobna blizka pasma: 0 = vsechna stejne dlouha,
        // 1 = blizka co nejkratsi a nejostrejsi.
        float nearDetail = 0.8f;

        // Jak daleko pred zaberem smerem ke svetlu jeste objekt vrha stin.
        float casterReach = 400.0f;

        // Mensi objekt (polomer v texelech pasma) stin nevrha, jen by zrnil.
        float minCasterTexels = 3.0f;

        // Jak podrobne objekty stin vrhaji, kMinCasterDetail az 1: 0.5 = jako by byly
        // dvakrat dal od kamery. Uroven detailu (MeshInstance::visibleFrom,
        // visibleTo) se ve stinu vystrida driv nez v obraze a konec dosahu
        // (i Material::maxDistance) nastane bliz. Min = mene kresleni do mapy.
        float casterDetail = 1.0f;

        // Nejpozdeji kolikaty snimek se prekresli nejvzdalenejsi pasmo, 1 az
        // kMaxFarInterval, zaokrouhli se dolu na mocninu dvou. Kazde blizsi
        // dvakrat casteji, prvni vzdy: 8 = pasma po 1, 2, 4 a 8 snimcich a
        // nejvys jedno vzdalene za snimek; 1 = vsechna pokazde (bez rezervy, o
        // ni jsou vzdalene stiny ostrejsi). Driv se pasmo prekresli, jen kdyz
        // kamera vyjede z jeho rezervy (ShadowMap::kFarSlack) nebo se svetlo
        // znatelne otoci. Vsechno ostatni se ve vzdalenem stinu projevi az
        // s nim: jina uroven detailu, prave nahrana textura, pohyb vrcholu.
        uint32_t farInterval = 1;

        // Nasobek odsazeni, kvuli kteremu plocha nestini sama sebe: vic = min
        // skvrn, ale stin se odlepuje od paty objektu. Vic nez kMaxBias se zmensi.
        float bias = 1.0f;

        // Na jake casti konce dosahu se stin ztraci, 0 az 1.
        float fade = 0.1f;

        // Neplatne nastaveni = stiny se nekresli.
        bool valid() const noexcept
        {
            const auto notNegative = [](float x) { return x >= 0.0f && std::isfinite(x); };
            return distance > 0.0f && std::isfinite(distance) && notNegative(lightSize) && notNegative(softLimit)
                && cascades >= 1 && cascades <= kMaxCascades && nearDetail >= 0.0f && nearDetail <= 1.0f
                && notNegative(casterReach) && notNegative(minCasterTexels)
                && casterDetail >= kMinCasterDetail && casterDetail <= 1.0f
                && farInterval >= 1 && farInterval <= kMaxFarInterval && notNegative(bias) && fade >= 0.0f && fade <= 1.0f;
        }

        bool operator==(const ShadowSettings&) const noexcept = default;

        bool soft() const noexcept
        {
            return lightSize > 0.0f && softLimit > 0.0f;
        }
    };

    // Kolikrat se kvuli mekkemu stinu cte mapa: nasobek deviti (vzorek 3 x 3
    // poloprusvitneho stinu pak vyjde rovnomerne), 9 az 63.
    constexpr uint32_t softShadowSampleCount(uint32_t wanted) noexcept
    {
        return std::clamp((std::min(wanted, 63u) + 8u) / 9u, 1u, 7u) * 9u;
    }

}
