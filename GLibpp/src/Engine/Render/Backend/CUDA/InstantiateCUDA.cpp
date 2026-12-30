// Explicitni instanciace Renderer<GuardedBackendCUDA, ...> - drzi CUDA vetev
// Rendereru prubezne kompilovanou pod cl nezavisle na tom, co instancuje
// aplikace (zadny tichy rot). Soubor se kompiluje jen kdyz je na stroji CUDA toolkit
// (podminka v vcxproj).
//
// Renderer je sablona i nad typem hry. Engine zadnou hru nezna, proto se tu
// instancuje s nejmensi moznou: nic nekresli a slouzi jen tomuto prekladu
// (stejne tak prezenter - o okne backend nevi).
// Ze se pro CUDA prelozi i stavba sceny konkretni aplikace, si hlida
// aplikace sama (demo: Examples/Auto/src/DemoGameCUDA.cpp).

#include "Renderer.h"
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

        void buildDrawList(GLibpp::Render::DrawList&, const ProbeState&,
                           const GLibpp::Render::FrameInfo&) const
        {
        }
    };

    struct ProbePresenter
    {
        void show(const GLibpp::Render::PresentImage&) noexcept {}

        double refreshHz() const noexcept
        {
            return 0.0;
        }

        bool waitForDisplay(uint32_t) const noexcept
        {
            return false;
        }
    };

}

template class GLibpp::Render::Renderer<GLibpp::Render::GuardedBackendCUDA, ProbeGame, ProbePresenter, GLibpp::Core::ThreadSleeper>;
