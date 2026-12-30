#pragma once

#include <cstdint>

namespace GLibpp::Platform
{

    // Kdo a kolik ceka na obrazovku, kdyz umi cekat uz samotny Present. Smycka
    // rekne pocet obnoveni az po show (FramePresenter::waitForDisplay), Present
    // ho ale potrebuje predem; pocet se za behu nemeni, takze plati ten z
    // minuleho snimku. Spolecne pro PresenterD3D11 a PresenterD3D12; bez okna
    // a bez Direct3D, testovane (test_renderer.cpp).
    class PresentPacing
    {
    public:

        static constexpr uint32_t kMaxSyncInterval = 4;   // nejvic obnoveni, na ktere Present umi cekat

        // Kolik obnoveni ma cekat Present; 0 = neceka: vsync je vypnuty, jeste
        // se o nem nevi (prvni snimek), nebo je obnoveni vic, nez Present umi.
        uint32_t syncInterval() const noexcept
        {
            return wanted <= kMaxSyncInterval ? wanted : 0u;
        }

        // Smi se obraz na obrazovce roztrhnout? Jen dokud o cekani nikdo
        // nepozadal, tedy bez vsync (a u prvniho snimku s nim).
        bool mayTear() const noexcept
        {
            return wanted == 0;
        }

        // Present prosel; waited = opravdu na obrazovku cekal.
        void presented(bool waited) noexcept
        {
            waitedInShow = waitedInShow || waited;
        }

        // Konec snimku, smycka chce cekat count obnoveni. true = uz se cekalo
        // v show; false = musi pockat volajici.
        bool alreadyWaited(uint32_t count) noexcept
        {
            wanted = count;
            const bool waited = waitedInShow;
            waitedInShow = false;
            return waited;
        }

    private:

        uint32_t wanted = 0;
        bool waitedInShow = false;   // plati od posledniho alreadyWaited
    };

}
