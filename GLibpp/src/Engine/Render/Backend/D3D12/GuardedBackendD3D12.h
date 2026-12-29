#pragma once

#include "BackendD3D12.h"
#include "GuardedBackend.h"

namespace GLibpp::Render {

    // Hlidany backend Direct3D 12, jak ho pouziva hostitel a klient: BackendD3D12
    // v obalu GuardedBackend. Spojeni s kartou dostane jako typ; kdyz nevznikne,
    // vznik vyhodi vyjimku.
    template <D3D12Context Context>
    using GuardedBackendD3D12 = GuardedBackend<BackendD3D12<Context>>;

}
