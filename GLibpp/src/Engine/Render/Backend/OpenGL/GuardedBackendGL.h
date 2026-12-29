#pragma once

#include "BackendGL.h"
#include "GuardedBackend.h"

namespace GLibpp::Render {

    // Hlidany backend OpenGL, jak ho pouziva hostitel a klient: BackendGL v obalu
    // GuardedBackend. Kontext dostane jako typ; kdyz nevznikne, vznik vyhodi vyjimku.
    template <GLContext GlContext>
    using GuardedBackendGL = GuardedBackend<BackendGL<GlContext>>;

}
