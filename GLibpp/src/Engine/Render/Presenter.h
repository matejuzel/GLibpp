#pragma once

#include <concepts>
#include <cstdint>

namespace GLibpp::Render {

    // Hotovy obraz k zobrazeni: 0xAARRGGBB, radky shora dolu, bez mezer mezi
    // nimi. Jen pohled bez vlastnictvi - vydava ho backend (GuardedBackend::finishFrame,
    // pendingFrame) a plati do jeho dalsiho volani. Prazdny (vychozi) = neni co ukazat.
    struct PresentImage {
        const uint32_t* pixels = nullptr;
        uint32_t width = 0;
        uint32_t height = 0;

        bool empty() const noexcept { return pixels == nullptr; }
    };

    // Kam vykreslovaci smycka (Renderer) posila hotove obrazy a podle ceho drzi
    // takt. Diky nemu o okne ani o obrazovce nevi smycka ani backend. Vola se
    // jen z render vlakna; vyjimku nehazi.
    //
    // show: ukaze obraz a do navratu si ho cely precte; prazdny preskoci.
    // Nejvyse nekolikrat za snimek. Na obrazovku neceka; neuspech znamena, ze
    // na ni zustane predchozi obraz.
    //
    // refreshHz: obnovovaci frekvence obrazovky, 0 = neznama. Smycka se pta
    // jednou pri startu.
    //
    // waitForDisplay: pocka, az obrazovka prevezme obraz count-krat (count >= 1);
    // vola se se zapnutym vsync na konci kazdeho snimku. false = cekat nejde
    // (nebo ne celou dobu) a takt si pro tenhle snimek urci smycka sama.
    template <typename T>
    concept FramePresenter = std::move_constructible<T> && requires(T& presenter, const PresentImage& image, uint32_t count) {
        { presenter.show(image) } noexcept;
        { presenter.refreshHz() } noexcept -> std::same_as<double>;
        { presenter.waitForDisplay(count) } noexcept -> std::same_as<bool>;
    };

}
