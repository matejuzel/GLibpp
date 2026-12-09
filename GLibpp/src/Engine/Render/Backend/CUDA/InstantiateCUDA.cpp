// Explicitni instanciace Renderer<DeviceCUDA, ...> - drzi CUDA vetev
// Rendereru prubezne kompilovanou pod cl, i kdyz je aktivni backend DIB
// (zadny tichy rot). Soubor se kompiluje jen kdyz je na stroji CUDA toolkit
// (podminka v vcxproj).
//
// Renderer je sablona i nad typem hry. Engine zadnou hru nezna, proto se tu
// instancuje s nejmensi moznou: nic nekresli a slouzi jen tomuto prekladu.
// Ze se pro CUDA prelozi i stavba sceny konkretni aplikace, si hlida
// aplikace sama (demo: src/App/DemoGameCUDA.cpp).

#include "Renderer.h"
#include "DeviceCUDA.h"

namespace {

    struct ProbeState {
        friend ProbeState Slerp(const ProbeState& a, const ProbeState&, float) { return a; }
    };

    struct ProbeGame {
        using State = ProbeState;
        static constexpr size_t kDrawListCapacity = 1;

        void buildDrawList(GLibpp::Render::DrawList<GLibpp::Render::DeviceCUDA, kDrawListCapacity>&,
                           const ProbeState&,
                           const GLibpp::Render::FrameInfo<GLibpp::Render::DeviceCUDA>&) const
        {
        }
    };

}

template class GLibpp::Render::Renderer<GLibpp::Render::DeviceCUDA, ProbeGame>;
