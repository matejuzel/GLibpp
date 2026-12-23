#pragma once

#include <concepts>
#include <cstdint>

namespace GLibpp::Render {

    // Hotovy obraz k zobrazeni: 0xAARRGGBB, radky shora dolu, bez mezer mezi
    // nimi. Jen pohled bez vlastnictvi - vydava ho zarizeni (DeviceBase::finishFrame,
    // pendingFrame) a plati do jeho dalsiho volani. Prazdny (vychozi) = neni co ukazat.
    struct PresentImage {
        const uint32_t* pixels = nullptr;
        uint32_t width = 0;
        uint32_t height = 0;

        bool empty() const noexcept { return pixels == nullptr; }
    };

    // Kam vykreslovaci smycka (Renderer) posila hotove obrazy. Diky nemu o okne
    // nevi smycka ani zarizeni.
    //
    // show: ukaze obraz a do navratu si ho cely precte; prazdny preskoci.
    // Vola se jen z render vlakna, nejvyse nekolikrat za snimek. Na kompozici
    // obrazovky neceka a vyjimku nehazi - neuspech znamena, ze na obrazovce
    // zustane predchozi obraz.
    template <typename T>
    concept FramePresenter = std::move_constructible<T> && requires(T& presenter, const PresentImage& image) {
        { presenter.show(image) } noexcept;
    };

}
