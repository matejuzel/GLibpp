#pragma once

#include "BackendDIB.h"
#include "GuardedBackend.h"

namespace GLibpp::Render {

    // Hlidany backend DIB, jak ho pouziva hostitel a klient: BackendDIB v obalu
    // GuardedBackend. Vznik nic neoveruje a neselze; zadne targety jeste nema
    // (vytvari je FramePipeline pres targetCreate).
    using GuardedBackendDIB = GuardedBackend<BackendDIB>;

}
