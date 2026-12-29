#pragma once

#include "BackendCUDA.h"
#include "RenderDevice.h"

namespace GLibpp::Render {

    // Zarizeni CUDA, jak ho pouziva hostitel a klient: BackendCUDA v obalu
    // RenderDevice. Bez grafiky s CUDA nebo ovladace vznik vyhodi vyjimku.
    using DeviceCUDA = RenderDevice<BackendCUDA>;

}
