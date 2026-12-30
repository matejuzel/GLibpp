#pragma once

#include "Color.h"
#include "Mtx4.h"

#include <type_traits>

namespace GLibpp::Render
{

    // Jedna instance davky: presne to, co se v ramci jednoho meshe lisi draw
    // od drawu. Vse ostatni (geometrie, shader, textura, targety, viewport)
    // je pro celou davku spolecne, a proto zustava v parametrech volani.
    //
    // Jeden prolozeny struct misto dvou paralelnich poli: dve pole by nesla
    // nevynutitelny invariant "obe maji count prvku", zatimco jeden ukazatel
    // a jeden pocet zadny takovy invariant nemaji. Odpovida to i zdejsimu
    // zvyku (Assets::MeshInstance, LinesParamsCUDA::segs[]).
    //
    // Vlastni hlavicka (ne GuardedBackend.h), aby ji slo pouzit i bez backendu -
    // z prehravani draw listu (DrawListSubmit.h) a z jeho testu.
    struct MeshDrawItem
    {
        Mtx4 transform = Mtx4::Identity();
        Core::Color color = Core::Color::Grayscale(0.3f);   // Color nema default ctor -> NSDMI nutne
    };

    static_assert(std::is_trivially_copyable_v<MeshDrawItem>,
        "polozka davky musi zustat trivialne kopirovatelna - zadne pointery/vlastnictvi");

}
