#pragma once

// Co hostitel (Host::run) potrebuje od operacniho systemu (backlog Engine-23).
// Typ platformy se dosazuje pri prekladu jako backend a hra; Host.h proto
// nezna okno Windows, DirectInput ani GDI a jeho poradi startu a konce overuje
// test s platformou bez okna (test_host_run.cpp). Platforma pro Windows je
// HostPlatformWin32.h.

#include "HostSettings.h"

#include "Font.h"

#include "AtomicMailbox.h"
#include "ControllerState.h"
#include "InputState.h"
#include "Keymap.h"
#include "Log.h"
#include "MouseButton.h"
#include "Presenter.h"
#include "Renderer.h"   // Render::ResizeRequest
#include "RunState.h"
#include "Sleeper.h"
#include "TextureData.h"

#include <atomic>
#include <concepts>
#include <utility>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <memory>
#include <string>
#include <string_view>

namespace GLibpp::Host
{

    // Priorita vlakna hostitele; bezna je ta, se kterou vlakno vznikne.
    enum class ThreadPriority { BelowNormal, AboveNormal, Highest };

    // Co okno hlasi hostiteli. Vlastni ji Host::run, vola ji platforma z vlakna
    // okna (uvnitr HostPlatform::pumpUntil). Nic neceka ani nevyhazuje: hodnoty
    // jen zapise do atomickych prostredku, ze kterych je ctou ostatni vlakna.
    class WindowEvents
    {
        Input::InputState& input;
        Core::RunState& running;
        Core::AtomicMailbox<Render::ResizeRequest>& resizeRequest;
        std::atomic<bool>& screenshotRequest;
        std::atomic<bool>& splitView;
        std::function<void()> toggleFullscreen;
        bool screenshotKeyDown = false;   // drzena klavesa se hlasi opakovane
        bool splitViewKeyDown = false;
        bool fullscreenKeyDown = false;

        // true jen pri stisku, ne pri opakovani drzene klavesy
        static bool justPressed(bool& down, bool pressed) noexcept
        {
            return !std::exchange(down, pressed) && pressed;
        }

    public:
        WindowEvents(Input::InputState& input, Core::RunState& running,
                     Core::AtomicMailbox<Render::ResizeRequest>& resizeRequest,
                     std::atomic<bool>& screenshotRequest, std::atomic<bool>& splitView,
                     std::function<void()> toggleFullscreen = {}) noexcept
            : input(input)
            , running(running)
            , resizeRequest(resizeRequest)
            , screenshotRequest(screenshotRequest)
            , splitView(splitView)
            , toggleFullscreen(std::move(toggleFullscreen))
        {
        }

        WindowEvents(const WindowEvents&) = delete;
        WindowEvents& operator=(const WindowEvents&) = delete;

        // Uzivatel chce okno zavrit. Okno musi existovat dal a zustat videt:
        // schova ho logika (HostPlatform::hide), az opravdu konci - zaseknuty
        // program tak nezustane bezet neviditelne.
        void closeRequested() noexcept
        {
            running.stop();
        }

        // Tri klavesy patri i hostiteli: F9 zada render vlakno o ulozeni snimku,
        // F8 zapne nebo vypne rozdeleny pohled, F11 celou obrazovku.
        void key(Input::KeyMap key, bool pressed) noexcept
        {
            if (key == Input::KEY_F9 && justPressed(screenshotKeyDown, pressed))
            {
                screenshotRequest = true;
            }
            if (key == Input::KEY_F8 && justPressed(splitViewKeyDown, pressed))
            {
                splitView = !splitView;   // zapisuje i prikaz konzole (logika); pri soubehu plati posledni
            }
            if (key == Input::KEY_F11 && justPressed(fullscreenKeyDown, pressed) && toggleFullscreen)
            {
                toggleFullscreen();
            }
            input.keyboard.setKeyState(key, pressed);
        }

        // poloha kurzoru v klientske plose
        void mouseMove(int x, int y) noexcept
        {
            input.mouse.setPosition(x, y);
        }

        // napsany znak; jen se Settings::textInput nebo konzoli
        void character(const Input::TypedCharacter& typed) noexcept
        {
            input.text.add(typed);
        }

        void mouseButton(Input::MouseButton button, bool pressed, int x, int y) noexcept
        {
            input.mouse.setPosition(x, y);
            input.mouse.setButtonState(button, pressed);
        }

        void mouseWheel(int delta) noexcept
        {
            input.mouse.addWheel(delta);
        }

        // jen se Settings::mouseLook: relativni pohyb a zamek kurzoru
        void mouseMotion(int dx, int dy) noexcept
        {
            input.mouse.addMotion(dx, dy);
        }

        void mouseLocked(bool locked) noexcept
        {
            input.mouse.setLocked(locked);
        }

        // Okno ztratilo fokus: vsechny klavesy i tlacitka mysi "pustit". Jejich
        // uvolneni uz okno nedostane (vstup chodi jen aplikaci v popredi) a
        // hra by je jinak povazovala za stale drzene.
        void focusLost() noexcept
        {
            screenshotKeyDown = false;
            splitViewKeyDown = false;
            fullscreenKeyDown = false;
            input.keyboard.releaseAll();
            input.mouse.releaseAll();
        }

        // novy rozmer klientske plochy (0 x 0 = minimalizace); velikost se
        // zmeni na render vlakne, na zacatku dalsiho snimku. Hra ho vidi od
        // dalsiho kroku (InputState::window).
        void resized(uint32_t width, uint32_t height) noexcept
        {
            input.window.set(width, height);
            resizeRequest.set({ width, height });
        }
    };

    // Pozadavky na platformu. "Vlakno okna" = to, ktere objekt vytvorilo a na
    // kterem Host::run bezi.
    //
    //   P(settings)          vytvori a ukaze okno; selhani vyhodi (std::runtime_error).
    //                        Destruktor okno zrusi a uz pri tom nic nehlasi.
    //   connect(events)      jednou, vlakno okna: od te chvile hlasi udalosti
    //                        okna do events. Se Settings::mouseLook tu zapne
    //                        rozhlizeni mysi; selhani vyhodi.
    //   pumpUntil(signal)    vlakno okna: zpracovava zpravy a spi, dokud nekdo
    //                        signal nenastavi. Kdyz cekat nejde, vrati se taky.
    //   clientWidth/Height   rozmer klientske plochy; libovolne vlakno
    //   hide                 schova okno, neceka a nevyhazuje; libovolne vlakno
    //   setFullscreen(bool)  cela obrazovka a zpatky (Settings::fullscreen); libovolne
    //                        vlakno, neceka: novy rozmer prijde pres resized
    //   isFullscreen()       co se naposledy chtelo, kdyz to system neodmitl; libovolne vlakno
    //   postTitle(utf8)      titulek; jen render vlakno, neceka
    //   copyText(utf8)       text do schranky; vlakno logiky, neceka
    //   keepEscape(bool)     true = Esc patri otevrene konzoli a zamek kurzoru
    //                        nepousti; libovolne vlakno, neceka
    //   presenter()          kam se posilaji hotove obrazy; render vlakno, selhani vyhodi
    //   createController(out, log)  ctecka volantu, ktera zapisuje do out; vola
    //                        se na vlakne ovladace, tam i bezi (run) a zanika.
    //                        Popredi okna a zmeny zarizeni ji hlasi platforma sama.
    //   stopController       run() ctecky ma skoncit; libovolne vlakno, i vickrat
    //                        a i driv, nez ctecka vznikla
    //   loadImage(cesta)     dekoduje obrazek (cesta v UTF-8), selhani vyhodi;
    //                        libovolne vlakno, i z vice naraz
    //   loadFont(pozadavek)  vykresli pismo ze systemu, selhani vyhodi; vlakno logiky
    //   saveImage(cesta, sirka, vyska, pixely)  zapise PNG, radky shora dolu:
    //                        0xAARRGGBB (alfa se zahodi), nebo 16 bitu sede;
    //                        selhani vyhodi; libovolne vlakno
    //   executableDirectory  slozka programu
    //   setThreadPriority    priorita volajiciho vlakna; neuspech se nehlasi. I driv,
    //                        nez platforma vznikne, a po jejim zaniku
    //   physicalCoreCount    fyzickych jader procesoru, aspon 1; i driv, nez
    //                        platforma vznikne
    //   writeLog(uroven, radek)  vypise jedno hlaseni enginu (UTF-8, bez konce
    //                        radku); vlakno vypisu, i driv nez platforma
    //                        vznikne a po jejim zaniku
    //   Sleeper              presne uspani vlakna (Core::Sleeper); vlakno logiky
    //                        i vykreslovani si vytvori svuj
    //
    // Signal: jednou nastaveny uz zustava; set() z libovolneho vlakna.
    // Vsechno krome objektu z createController (ten zanika driv) musi platit,
    // dokud platforma nezanikne; zanika po vsech vlaknech hostitele.
    template <typename P>
    concept HostPlatform =
        std::constructible_from<P, const Settings&>
        && std::default_initializable<typename P::Signal>
        && Render::FramePresenter<typename P::Presenter>
        && std::default_initializable<typename P::Sleeper>
        && Core::Sleeper<typename P::Sleeper>
        && requires(P& platform, const P& view, WindowEvents& events, typename P::Signal& signal,
                    typename P::Controller& controller, Input::ControllerState& wheel, const std::string& path,
                    const Assets::FontRequest& font, const std::filesystem::path& file, const uint32_t* color, const uint16_t* gray) {
            platform.connect(events);
            platform.pumpUntil(signal);
            { signal.set() } noexcept;
            { view.clientWidth() } noexcept -> std::same_as<uint32_t>;
            { view.clientHeight() } noexcept -> std::same_as<uint32_t>;
            { platform.hide() } noexcept;
            { platform.setFullscreen(true) } noexcept;
            { view.isFullscreen() } noexcept -> std::same_as<bool>;
            platform.postTitle("");
            platform.copyText(path);
            { platform.keepEscape(true) } noexcept;
            { platform.presenter() } -> std::same_as<typename P::Presenter>;
            { platform.createController(wheel, true) } -> std::same_as<std::unique_ptr<typename P::Controller>>;
            controller.run();
            { platform.stopController() } noexcept;
            { P::loadImage(path) } -> std::same_as<Assets::TextureData>;
            { P::loadFont(font) } -> std::same_as<Assets::FontData>;
            P::saveImage(file, 1u, 1u, color);
            P::saveImage(file, 1u, 1u, gray);
            { P::executableDirectory() } -> std::same_as<std::filesystem::path>;
            { P::setThreadPriority(ThreadPriority::Highest) } noexcept;
            { P::physicalCoreCount() } noexcept -> std::same_as<uint32_t>;
            { P::writeLog(Core::LogLevel::Info, std::string_view()) } noexcept;
        };

}
