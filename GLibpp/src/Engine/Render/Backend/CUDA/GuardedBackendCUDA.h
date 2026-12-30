#pragma once

#include "BackendCUDA.h"
#include "GuardedBackend.h"

namespace GLibpp::Render
{

    // Hlidany backend CUDA, jak ho pouziva hostitel a klient: BackendCUDA v obalu
    // GuardedBackend. Bez grafiky s CUDA nebo ovladace vznik vyhodi vyjimku.
    using GuardedBackendCUDA = GuardedBackend<BackendCUDA>;

}
