#pragma once

// Platforma hostitele pro Windows (backlog Engine-23): sklada okno, DirectInput,
// GDI a GDI+ z GLibpp::Platform do tvaru, ktery ceka Host::run (koncept
// HostPlatform, kontrakt metod je tam). Cim se obraz dostane do okna, urcuje
// parametr sablony (GDI, Direct3D 11 nebo Direct3D 12; backlog Present-2). Jediny soubor hostitele, ktery smi
// GLibpp::Platform vkladat (hlida docs/schema/zavislosti.ps1).

#include "HostPlatform.h"

#include "CommandLineWin32.h"
#include "ContextD3D12.h"
#include "ContextWGL.h"
#include "ControllerDirectInput.h"
#include "ExecutableDirWin32.h"
#include "ProcessorWin32.h"
#include "FatalErrorWin32.h"
#include "FontRasterizerWin32.h"
#include "ImageLoaderWin32.h"
#include "ImageSaverWin32.h"
#include "LogConsoleWin32.h"
#include "MonitorSelect.h"
#include "PresenterD3D11.h"
#include "PresenterD3D12.h"
#include "PresenterGDI.h"
#include "SleeperWin32.h"
#include "WheelProfiles.h"
#include "WindowWin32.h"

#include <concepts>
#include <filesystem>
#include <memory>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

namespace GLibpp::Host
{

    class HostPlatformWin32
    {

        // Vlakno ovladace se odtud dozvida o popredi okna a o zmenach zarizeni
        // (zapisuji callbacky okna) a o konci. Pred oknem: to do nej zapisuje.
        Platform::ControllerControl controllerControl;

        Platform::WindowWin32 window;
        bool mouseLook;
        bool textInput;

    public:

        using Presenter = Platform::PresenterGDI;
        using Sleeper = Platform::SleeperWin32;
        using Controller = Platform::ControllerReaderDirectInput;

        // spojeni s kartou pro backendy OpenGL (Render::GLContext) a Direct3D 12
        // (Render::D3D12Context); hostitel je nepotrebuje, bere si je odtud
        // HostBackends.h
        using GLContext = Platform::ContextWGL;
        using D3D12Context = Platform::ContextD3D12;

        // Udalost Windows: jedno vlakno ji nastavi, vlakno okna na ni ceka
        // zaroven se zpravami (pumpUntil).
        class Signal
        {
            HANDLE handle;
            friend class HostPlatformWin32;

        public:
            Signal() : handle(CreateEventW(nullptr, TRUE, FALSE, nullptr))
            {
                if (!handle)
                {
                    throw std::runtime_error("Failed to create event");
                }
            }

            ~Signal()
            {
                CloseHandle(handle);
            }

            Signal(const Signal&) = delete;
            Signal& operator=(const Signal&) = delete;

            void set() noexcept
            {
                SetEvent(handle);
            }
        };

        explicit HostPlatformWin32(const Settings& settings)
            : window(static_cast<int>(settings.width), static_cast<int>(settings.height), settings.maximized)
            , mouseLook(settings.mouseLook)
            , textInput(settings.textInput || settings.console.enabled)
        {
            Platform::WindowWin32::useRealPixels();
            // pri selhani vyhodi, ktere volani Windows to bylo (WindowWin32::build)
            window.build(Platform::selectMonitor(window.getMonitorInfoList(), settings.monitor));

            if (!settings.title.empty())
            {
                window.setTitle(settings.title);
            }

            if (settings.hideCursor)
            {
                window.hideCursor();
            }
            // kurzor, ktery ridi nekdo jiny, cela obrazovka neskryva ani neukazuje
            window.hideCursorInFullscreen(!settings.hideCursor && !settings.mouseLook);
            if (settings.fullscreen)
            {
                window.postFullscreen(true);
                window.applyFullscreen();   // hned, at prvni snimek uz ma spravny rozmer
            }
        }

        HostPlatformWin32(const HostPlatformWin32&) = delete;
        HostPlatformWin32& operator=(const HostPlatformWin32&) = delete;

        void connect(WindowEvents& events)
        {
            window.setOnCloseCallback([&events]() { events.closeRequested(); });
            window.setKeyCallback([&events](Input::KeyMap key, bool pressed) { events.key(key, pressed); });
            window.setMouseButtonCallback([&events](Input::MouseButton button, bool pressed, int x, int y)
            {
                events.mouseButton(button, pressed, x, y);
            });
            window.setMouseMoveCallback([&events](int x, int y) { events.mouseMove(x, y); });
            window.setMouseWheelCallback([&events](int delta) { events.mouseWheel(delta); });

            if (mouseLook)
            {
                window.setMouseMotionCallback([&events](int dx, int dy) { events.mouseMotion(dx, dy); });
                window.setMouseLockCallback([&events](bool locked) { events.mouseLocked(locked); });
                // pri selhani vyhodi (chyba prostredi pri startu)
                window.enableMouseLook();
            }

            if (textInput)
            {
                window.setCharacterCallback([&events](const Input::TypedCharacter& typed) { events.character(typed); });
                window.enableTextInput();
            }

            window.setOnFocusLostCallback([this, &events]()
            {
                events.focusLost();
                controllerControl.setFocused(false);
            });

            // fokus, ktery okno dostalo uz pri vzniku, callback neohlasil
            controllerControl.setFocused(window.hasFocus());

            window.setOnFocusGainedCallback([this]() { controllerControl.setFocused(true); });
            window.setOnDevicesChangedCallback([this]() { controllerControl.notifyDevicesChanged(); });
            window.setOnResizeCallback([&events](uint32_t width, uint32_t height) { events.resized(width, height); });
        }

        // Vlakno spi, dokud neprijde zprava (i takova, o ktere uz vi -
        // MWMO_INPUTAVAILABLE) nebo signal - nic neblokuje a nic netoci. Kdyz
        // cekani selze, konci taky: jinak by se tocilo naprazdno a konec by se
        // nikdy nepoznal.
        void pumpUntil(Signal& signal)
        {
            for (;;)
            {
                const DWORD result = MsgWaitForMultipleObjectsEx(1, &signal.handle, INFINITE,
                    QS_ALLINPUT, MWMO_INPUTAVAILABLE);
                if (result == WAIT_OBJECT_0 || result == WAIT_FAILED)
                {
                    return;
                }
                window.pollEvents();
            }
        }

        uint32_t clientWidth() const noexcept
        {
            return window.getClientWidth();
        }

        uint32_t clientHeight() const noexcept
        {
            return window.getClientHeight();
        }

        void hide() noexcept
        {
            window.hide();
        }

        void setFullscreen(bool on) noexcept
        {
            window.postFullscreen(on);
        }

        bool isFullscreen() const noexcept
        {
            return window.isFullscreen();
        }

        void postTitle(const char* utf8)
        {
            window.postTitle(utf8);
        }

        void copyText(const std::string& utf8)
        {
            window.postClipboard(utf8);
        }

        void keepEscape(bool keep) noexcept
        {
            window.keepEscape(keep);
        }

        // Prezenter do okna, i jiny nez vychozi (PresenterD3D11, PresenterD3D12).
        template <Render::FramePresenter WindowPresenter = Presenter>
            requires std::constructible_from<WindowPresenter, const Platform::WindowWin32&>
        WindowPresenter presenter()
        {
            return WindowPresenter(window);
        }

        // prednost ma zarizeni, pro ktere engine zna profil
        std::unique_ptr<Controller> createController(Input::ControllerState& out, bool log)
        {
            return std::make_unique<Controller>(window.getHwnd(), controllerControl, out,
                [](Input::DeviceId id) { return Input::findWheelProfile(id) != nullptr; }, log);
        }

        void stopController() noexcept
        {
            controllerControl.requestStop();
        }

        static Assets::TextureData loadImage(const std::string& path)
        {
            return Platform::ImageLoaderWin32::Load(path);
        }

        static Assets::FontData loadFont(const Assets::FontRequest& request)
        {
            return Platform::FontRasterizerWin32::Load(request);
        }

        static void saveImage(const std::filesystem::path& file, uint32_t width, uint32_t height, const uint32_t* argb)
        {
            Platform::ImageSaverWin32::Save(file, width, height, argb);
        }

        static void saveImage(const std::filesystem::path& file, uint32_t width, uint32_t height, const uint16_t* gray)
        {
            Platform::ImageSaverWin32::Save(file, width, height, gray);
        }

        static std::filesystem::path executableDirectory()
        {
            return Platform::executableDirectory();
        }

        // Argumenty procesu v UTF-8 bez jmena programu; jen pro runMain.
        static std::vector<std::string> commandLineArguments()
        {
            std::vector<std::string> arguments = Platform::commandLineArgumentsUtf8();
            if (!arguments.empty())
            {
                arguments.erase(arguments.begin());
            }
            return arguments;
        }

        // Ukaze chybu, ktera ukoncila program; jen pro runMain. Vraci navratovy kod.
        static int reportFatalError(const char* what, const std::string& appName)
        {
            return Platform::reportFatalError(what, appName);
        }

        static void writeLog(Core::LogLevel level, std::string_view line) noexcept
        {
            Platform::writeLogLine(level, line);
        }

        static uint32_t physicalCoreCount() noexcept
        {
            return Platform::physicalCoreCount();
        }

        static void setThreadPriority(ThreadPriority priority) noexcept
        {
            int value = THREAD_PRIORITY_NORMAL;
            switch (priority)
            {
            case ThreadPriority::BelowNormal:
                value = THREAD_PRIORITY_BELOW_NORMAL;
                break;
            case ThreadPriority::AboveNormal:
                value = THREAD_PRIORITY_ABOVE_NORMAL;
                break;
            case ThreadPriority::Highest:
                value = THREAD_PRIORITY_HIGHEST;
                break;
            }
            SetThreadPriority(GetCurrentThread(), value);
        }
    };

    static_assert(HostPlatform<HostPlatformWin32>);

}
