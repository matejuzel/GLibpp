#pragma once

#include <concepts>
#include <cstdint>

namespace GLibpp::Render
{

    // Hotovy obraz k zobrazeni: 0xAARRGGBB, radky shora dolu, bez mezer mezi
    // nimi. Jen pohled bez vlastnictvi - vydava ho backend (GuardedBackend::finishFrame,
    // pendingFrame) a plati do jeho dalsiho volani. Prazdny (vychozi) = neni co ukazat.
    //
    // Misto pixelu muze backend vydat snimek, ktery zustal na karte (d3d12, viz
    // FrameD3D12.h). Dela to jen, kdyz ho hostitel spojil s prezenterem, ktery
    // ho umi (HostBackends.h); ostatni prezentery takovy obraz preskoci.
    struct FrameD3D12;

    struct PresentImage
    {
        const uint32_t* pixels = nullptr;
        uint32_t width = 0;
        uint32_t height = 0;
        const FrameD3D12* d3d12 = nullptr;

        bool empty() const noexcept
        {
            return pixels == nullptr && d3d12 == nullptr;
        }
    };

    // Kam vykreslovaci smycka (Renderer) posila hotove obrazy a podle ceho drzi
    // takt. Diky nemu o okne ani o obrazovce nevi smycka ani backend. Vola se
    // jen z render vlakna; vyjimku nehazi.
    //
    // show: ukaze obraz a do navratu si ho cely precte; prazdny preskoci.
    // Nejvyse nekolikrat za snimek. Neuspech znamena, ze na obrazovce zustane
    // predchozi obraz. Bez vsync na obrazovku neceka; s nim smi cekat uz tady,
    // kdyz to pak waitForDisplay zapocita (PresenterD3D11, PresenterD3D12).
    //
    // refreshHz: obnovovaci frekvence obrazovky, 0 = neznama. Smycka se pta
    // jednou pri startu.
    //
    // waitForDisplay: pocka, az obrazovka prevezme obraz count-krat (count >= 1);
    // vola se se zapnutym vsync na konci kazdeho snimku. false = cekat nejde
    // (nebo ne celou dobu) a takt si pro tenhle snimek urci smycka sama.
    //
    // Nepovinne static constexpr const char* kName: jmeno do titulku okna za
    // backend ("[CUDA - D3D11]"); bez nej se neukazuje.
    template <typename T>
    concept FramePresenter = std::move_constructible<T> && requires(T& presenter, const PresentImage& image, uint32_t count) {
        { presenter.show(image) } noexcept;
        { presenter.refreshHz() } noexcept -> std::same_as<double>;
        { presenter.waitForDisplay(count) } noexcept -> std::same_as<bool>;
    };

    // Jmeno prezenteru do titulku; "" = nema ho.
    template <FramePresenter T>
    constexpr const char* presenterName() noexcept
    {
        if constexpr (requires { { T::kName } -> std::convertible_to<const char*>; })
        {
            return T::kName;
        }
        else
        {
            return "";
        }
    }

}
