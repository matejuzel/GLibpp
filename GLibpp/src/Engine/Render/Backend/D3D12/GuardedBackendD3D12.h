#pragma once

#include "BackendD3D12.h"
#include "GuardedBackend.h"

namespace GLibpp::Render {

    // Hlidany backend Direct3D 12, jak ho pouziva hostitel a klient: BackendD3D12
    // v obalu GuardedBackend. Spojeni s kartou dostane jako typ; kdyz nevznikne,
    // vznik vyhodi vyjimku.
    // Output: kam vydava hotovy snimek.
    template <D3D12Context Context, FrameOutputD3D12 Output = FrameOutputD3D12::Memory>
    using GuardedBackendD3D12 = GuardedBackend<BackendD3D12<Context, Output>>;

}
