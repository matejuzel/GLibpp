#pragma once

#include "BackendGL.h"
#include "RenderDevice.h"

namespace GLibpp::Render {

    // Zarizeni OpenGL, jak ho pouziva hostitel a klient: BackendGL v obalu
    // RenderDevice. Kontext dostane jako typ; kdyz nevznikne, vznik vyhodi vyjimku.
    template <GLContext GlContext>
    using DeviceGL = RenderDevice<BackendGL<GlContext>>;

}
