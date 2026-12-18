#pragma once

#include "RenderTargetDescriptor.h"

namespace GLibpp::Render {

    // Spolecny zaklad targetu kazdeho backendu (DeviceTargetDIB,
    // DeviceTargetCUDA): nese jeho popis. Backend z ni dedi a pridava vlastni
    // pamet (DIB sekce, pole texelu, hloubka, buffery na GPU). Target vznika
    // konstruktorem z RenderTargetDescriptor - tak ho registr targetu stavi
    // pri targetCreate i znovu pri targetResize. Parametr Device jen odlisi
    // typy ruznych backendu. Pouziva ho jen render vlakno (DeviceBase).
    template<typename Device>
    class DeviceTargetBase
    {
    public:

        // Popis targetu: rozmer, format, pouziti. Odpovida skutecnemu
        // rozmeru - zmena rozmeru stavi novy objekt s novym popisem. Engine ho
        // jen cte (targetGet(h).descriptor); prepsat ho rucne by rozmer
        // pameti nezmenilo.
        RenderTargetDescriptor descriptor;

        DeviceTargetBase() = default;
        DeviceTargetBase(const RenderTargetDescriptor& descriptor) :descriptor(descriptor) {}
        ~DeviceTargetBase() = default;
    };

}