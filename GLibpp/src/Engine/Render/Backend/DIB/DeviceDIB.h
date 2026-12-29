#pragma once

#include "BackendDIB.h"
#include "RenderDevice.h"

namespace GLibpp::Render {

    // Zarizeni DIB, jak ho pouziva hostitel a klient: BackendDIB v obalu
    // RenderDevice. Vznik nic neoveruje a neselze; zadne targety jeste nema
    // (vytvari je FramePipeline pres targetCreate).
    using DeviceDIB = RenderDevice<BackendDIB>;

}
