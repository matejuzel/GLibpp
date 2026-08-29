#pragma once

// Privatni residency CUDA backendu - protejsek RegistryDIB.
// Zatim jen registr targetu; residency geometrie a textur pribyde
// s milniky fills a textury (stejny layout jako DIB, jen na GPU).

namespace GLibpp::Render {

    template<typename Device>
    struct RegistryCUDA
    {
        typename Device::TargetRegistry targets;
    };

}
