// Explicitni instanciace Host::run<GuardedBackendCUDA, ...> - drzi hostitele
// prubezne kompilovaneho pro CUDA backend nezavisle na tom, co instancuje
// aplikace.
// Soubor se kompiluje jen kdyz je na stroji CUDA toolkit (podminka v vcxproj).
//
// Hostitel je sablona i nad typem hry. Engine zadnou hru nezna, proto se tu
// instancuje s nejmensi moznou: nic nedela a slouzi jen tomuto prekladu.
// Ze se pro CUDA prelozi beh konkretni aplikace, si hlida aplikace sama
// (demo: Examples/Auto/src/DemoGameCUDA.cpp); Renderer sam o sobe hlida
// Engine/Render/Backend/CUDA/InstantiateCUDA.cpp.

#include "Host.h"
#include "HostPlatformWin32.h"
#include "GuardedBackendCUDA.h"

namespace
{

    struct ProbeState
    {
        friend ProbeState Slerp(const ProbeState& a, const ProbeState&, float)
        {
            return a;
        }
    };

    struct ProbeGame
    {
        using State = ProbeState;

        size_t drawListCapacity() const
        {
            return 1;
        }

        void setup(GLibpp::Host::SetupContext&, ProbeState&) {}
        void update(ProbeState&, GLibpp::Host::LogicStep&) const {}

        void buildDrawList(GLibpp::Render::DrawList&, const ProbeState&,
                           const GLibpp::Render::FrameInfo&) const
        {
        }
    };

}

template void GLibpp::Host::run<GLibpp::Render::GuardedBackendCUDA, ProbeGame, GLibpp::Host::HostPlatformWin32>(ProbeGame&, const GLibpp::Host::Settings&);
template void GLibpp::Host::run<GLibpp::Render::GuardedBackendCUDA, ProbeGame, GLibpp::Host::HostPlatformWin32D3D11>(ProbeGame&, const GLibpp::Host::Settings&);
