// Explicitni instanciace Host::run<DeviceCUDA, ...> - drzi hostitele
// prubezne kompilovaneho pro CUDA zarizeni, i kdyz je aktivni backend DIB.
// Soubor se kompiluje jen kdyz je na stroji CUDA toolkit (podminka v vcxproj).
//
// Hostitel je sablona i nad typem hry. Engine zadnou hru nezna, proto se tu
// instancuje s nejmensi moznou: nic nedela a slouzi jen tomuto prekladu.
// Ze se pro CUDA prelozi beh konkretni aplikace, si hlida aplikace sama
// (demo: src/App/DemoGameCUDA.cpp); Renderer sam o sobe hlida
// Engine/Render/Backend/CUDA/InstantiateCUDA.cpp.

#include "Host.h"
#include "DeviceCUDA.h"

namespace {

    struct ProbeState {
        friend ProbeState Slerp(const ProbeState& a, const ProbeState&, float) { return a; }
    };

    struct ProbeGame {
        using State = ProbeState;
        static constexpr size_t kDrawListCapacity = 1;

        void setup(GLibpp::Host::SetupContext&, ProbeState&) {}
        void update(ProbeState&, GLibpp::Host::LogicStep&) const {}

        void buildDrawList(GLibpp::Render::DrawList<GLibpp::Render::DeviceCUDA, kDrawListCapacity>&,
                           const ProbeState&,
                           const GLibpp::Render::FrameInfo<GLibpp::Render::DeviceCUDA>&) const
        {
        }
    };

}

template void GLibpp::Host::run<GLibpp::Render::DeviceCUDA, ProbeGame>(ProbeGame&, const GLibpp::Host::Settings&);
