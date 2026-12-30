#pragma once

#include "RenderTargetDescriptor.h"

namespace GLibpp::Render
{

    // Spolecny zaklad targetu kazdeho backendu (RenderTargetDIB,
    // RenderTargetCUDA): nese jeho popis. Backend z ni dedi a pridava vlastni
    // pamet (pole pixelu, hloubka, buffery na GPU). Target vznika
    // konstruktorem z RenderTargetDescriptor (targetCreate). Pri targetResize ho
    // backend postavi znovu (StableRegistry::reset, CUDA), nebo mu jen zmeni
    // rozmer (DIB). Pouziva ho jen render vlakno.
    class RenderTargetBase
    {
    public:

        // Popis targetu: rozmer, format, pouziti. Odpovida skutecnemu
        // rozmeru i po targetResize. Engine ho
        // jen cte (targetGet(h).descriptor); prepsat ho rucne by rozmer
        // pameti nezmenilo.
        RenderTargetDescriptor descriptor;

        // Ma target svou pamet? Backend, ktery pri nedostatku pameti nehazi
        // vyjimku a target jen oznaci jako rozbity (CUDA, Chyba-14), ji
        // prekryje vlastni - engine takovy target pri pristi zmene rozmeru
        // postavi znovu, i kdyz rozmer uz ma.
        bool isUsable() const noexcept
        {
            return true;
        }

        RenderTargetBase() = default;
        RenderTargetBase(const RenderTargetDescriptor& descriptor) :descriptor(descriptor) {}
        ~RenderTargetBase() = default;
    };

}