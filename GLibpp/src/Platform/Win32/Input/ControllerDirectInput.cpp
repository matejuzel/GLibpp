#include "ControllerDirectInput.h"
#include "DirectInputJoyState.h"

#include "ControllerSession.h"
#include "Log.h"

#include <array>
#include <chrono>
#include <cmath>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

// DirectInput je soucast Windows SDK - knihovny dostane jen program, ktery
// tenhle soubor preklada.
#pragma comment(lib, "dinput8.lib")
#pragma comment(lib, "dxguid.lib")

namespace GLibpp::Platform
{

// ---------------------------------------------------------------- ControllerControl

ControllerControl::ControllerControl()
    : m_wake(CreateEventW(nullptr, FALSE, FALSE, nullptr))   // auto-reset; nullptr = nepodarilo se
{
}

ControllerControl::~ControllerControl()
{
    if (m_wake)
    {
        CloseHandle(m_wake);
    }
}

void ControllerControl::requestStop() noexcept
{
    m_stop.store(true, std::memory_order_release);
    SetEvent(m_wake);
}

void ControllerControl::setFocused(bool focused) noexcept
{
    m_focused.store(focused, std::memory_order_release);
    SetEvent(m_wake);
}

void ControllerControl::notifyDevicesChanged() noexcept
{
    m_devicesChanged.store(true, std::memory_order_release);
    SetEvent(m_wake);
}

// ---------------------------------------------------------------- backend DirectInput

namespace
{

    std::string toUtf8(const wchar_t* text)
    {
        const int size = WideCharToMultiByte(CP_UTF8, 0, text, -1, nullptr, 0, nullptr, nullptr);
        if (size <= 1)
        {
            return std::string();
        }
        std::string out(static_cast<size_t>(size), '\0');
        WideCharToMultiByte(CP_UTF8, 0, text, -1, out.data(), size, nullptr, nullptr);
        out.pop_back();   // nulovy terminator
        return out;
    }

    // Backend pro Input::ControllerSession nad DirectInput 8. Vsechny metody
    // na vlakne ovladace.
    class DirectInputBackend
    {
        HWND m_window;
        HANDLE m_deviceEvent;    // nastavi ho DirectInput pri kazde zmene stavu zarizeni
        bool m_verbose;

        IDirectInput8W* m_input = nullptr;
        IDirectInputDevice8W* m_device = nullptr;

        std::vector<GUID> m_found;   // instance z posledniho enumerate(), ve stejnem poradi
        std::array<DirectInputAxisRange, Input::kControllerAxisCount> m_ranges{};

    public:
        DirectInputBackend(HWND window, bool verbose)
            : m_window(window)
            , m_deviceEvent(CreateEventW(nullptr, FALSE, FALSE, nullptr))
            , m_verbose(verbose)
        {
            if (!m_deviceEvent)
            {
                throw std::runtime_error("ovladac: nepodarilo se vytvorit udalost zarizeni");
            }

            const HRESULT hr = DirectInput8Create(GetModuleHandleW(nullptr), DIRECTINPUT_VERSION, IID_IDirectInput8W,
                                                  reinterpret_cast<void**>(&m_input), nullptr);
            if (FAILED(hr))
            {
                m_input = nullptr;
                Core::Log::error("ovladac: DirectInput nejde vytvorit (0x%08lX), hra pojede bez volantu",
                                 static_cast<unsigned long>(hr));
            }
        }

        ~DirectInputBackend()
        {
            close();
            if (m_input)
            {
                m_input->Release();
            }
            CloseHandle(m_deviceEvent);
        }

        DirectInputBackend(const DirectInputBackend&) = delete;
        DirectInputBackend& operator=(const DirectInputBackend&) = delete;

        HANDLE deviceEvent() const noexcept
        {
            return m_deviceEvent;
        }

        std::vector<Input::FoundController> enumerate()
        {
            m_found.clear();
            std::vector<Input::FoundController> result;
            if (!m_input)
            {
                return result;
            }

            struct Context
            {
                std::vector<GUID>* guids;
                std::vector<Input::FoundController>* found;
            } context{ &m_found, &result };

            auto callback = [](LPCDIDEVICEINSTANCEW instance, LPVOID data) -> BOOL
            {
                auto* ctx = static_cast<Context*>(data);
                // u HID zarizeni nese guidProduct.Data1 = MAKELONG(VID, PID)
                const DWORD vidPid = instance->guidProduct.Data1;
                Input::FoundController controller;
                controller.id.vendor = static_cast<uint16_t>(LOWORD(vidPid));
                controller.id.product = static_cast<uint16_t>(HIWORD(vidPid));
                controller.name = toUtf8(instance->tszProductName);
                ctx->guids->push_back(instance->guidInstance);
                ctx->found->push_back(std::move(controller));
                return DIENUM_CONTINUE;
            };

            const HRESULT hr = m_input->EnumDevices(DI8DEVCLASS_GAMECTRL, callback, &context, DIEDFL_ATTACHEDONLY);
            if (FAILED(hr))
            {
                Core::Log::warning("ovladac: hledani zarizeni selhalo (0x%08lX)", static_cast<unsigned long>(hr));
                m_found.clear();
                result.clear();
            }
            return result;
        }

        bool open(size_t index)
        {
            if (!m_input || index >= m_found.size() || m_device)
            {
                return false;
            }

            if (FAILED(m_input->CreateDevice(m_found[index], &m_device, nullptr)))
            {
                m_device = nullptr;
                return false;
            }

            if (FAILED(m_device->SetDataFormat(&c_dfDIJoystick2))
                || FAILED(m_device->SetCooperativeLevel(m_window, DISCL_BACKGROUND | DISCL_NONEXCLUSIVE)))
            {
                close();
                return false;
            }

            findAxes();

            // udalost jen u neacquirovaneho zarizeni (jinak DIERR_ACQUIRED)
            if (FAILED(m_device->SetEventNotification(m_deviceEvent)))
            {
                close();
                return false;
            }

            // Udalost sdili vsechna zarizeni: hlaseni predchoziho zarizeni,
            // ktere mezitim prislo, nesmi platit za prvni hlaseni tohoto
            // (sezeni ho bere jako "osy uz plati").
            ResetEvent(m_deviceEvent);

            if (FAILED(m_device->Acquire()))
            {
                close();
                return false;
            }

            if (m_verbose)
            {
                logCapabilities();
            }
            return true;
        }

        bool read(Input::ControllerReading& out)
        {
            if (!m_device)
            {
                return false;
            }

            DIJOYSTATE2 state{};
            if (!readState(state))
            {
                // zarizeni prislo o acquire (napr. kratka chyba ovladace) - jednou
                // zkusit znovu; odpojene zarizeni Acquire odmitne (DIERR_UNPLUGGED)
                if (FAILED(m_device->Acquire()) || !readState(state))
                {
                    return false;
                }
            }

            out = readingFromJoyState(state, m_ranges);
            return true;
        }

        void close()
        {
            if (!m_device)
            {
                return;
            }
            m_device->Unacquire();
            m_device->SetEventNotification(nullptr);
            m_device->Release();
            ResetEvent(m_deviceEvent);
            m_device = nullptr;
            m_ranges = {};
        }

    private:
        bool readState(DIJOYSTATE2& state)
        {
            // Poll vraci u zarizeni, ktera dotazovani nepotrebuji, DI_NOEFFECT
            // - proto SUCCEEDED, ne == DI_OK
            if (FAILED(m_device->Poll()))
            {
                return false;
            }
            return SUCCEEDED(m_device->GetDeviceState(sizeof(state), &state));
        }

        // Ktere osy zarizeni ma a jaky maji rozsah. Pozadovany rozsah je
        // -32768..32767; kdyz ho ovladac neprijme, plati ten, ktery hlasi.
        void findAxes()
        {
            m_ranges = {};

            for (size_t a = 0; a < Input::kControllerAxisCount; ++a)
            {
                DIDEVICEOBJECTINSTANCEW info{};
                info.dwSize = sizeof(info);
                if (FAILED(m_device->GetObjectInfo(&info, kJoyStateAxisOffsets[a], DIPH_BYOFFSET)))
                {
                    continue;
                }

                DIPROPRANGE range{};
                range.diph.dwSize = sizeof(range);
                range.diph.dwHeaderSize = sizeof(range.diph);
                range.diph.dwObj = kJoyStateAxisOffsets[a];
                range.diph.dwHow = DIPH_BYOFFSET;
                range.lMin = -32768;
                range.lMax = 32767;
                m_device->SetProperty(DIPROP_RANGE, &range.diph);

                if (FAILED(m_device->GetProperty(DIPROP_RANGE, &range.diph)))
                {
                    continue;
                }

                m_ranges[a] = DirectInputAxisRange{
                    .present = true,
                    .min = static_cast<int32_t>(range.lMin),
                    .max = static_cast<int32_t>(range.lMax),
                };
            }
        }

        void logCapabilities()
        {
            static constexpr const char* kAxisNames[Input::kControllerAxisCount] = {
                "X", "Y", "Z", "RX", "RY", "RZ", "Slider0", "Slider1",
            };

            DIDEVCAPS caps{};
            caps.dwSize = sizeof(caps);
            if (SUCCEEDED(m_device->GetCapabilities(&caps)))
            {
                Core::Log::info("  os: %lu, tlacitek: %lu, POV: %lu", static_cast<unsigned long>(caps.dwAxes),
                                static_cast<unsigned long>(caps.dwButtons), static_cast<unsigned long>(caps.dwPOVs));
            }
            for (size_t a = 0; a < Input::kControllerAxisCount; ++a)
            {
                if (m_ranges[a].present)
                {
                    Core::Log::info("  osa %s: rozsah %ld .. %ld", kAxisNames[a],
                                    static_cast<long>(m_ranges[a].min), static_cast<long>(m_ranges[a].max));
                }
            }
        }
    };

    static_assert(Input::ControllerBackend<DirectInputBackend>);
}

// ---------------------------------------------------------------- ctecka

struct ControllerReaderDirectInput::Impl
{
    ControllerControl& control;
    DirectInputBackend backend;
    Input::ControllerSession<DirectInputBackend> session;

    Impl(HWND window, ControllerControl& control, Input::ControllerState& out,
         std::function<bool(Input::DeviceId)> preferred, bool verbose)
        : control(control)
        , backend(window, verbose)
        , session(backend, out, std::move(preferred), verbose)
    {
    }
};

ControllerReaderDirectInput::ControllerReaderDirectInput(HWND window, ControllerControl& control,
                                                         Input::ControllerState& out,
                                                         std::function<bool(Input::DeviceId)> preferred, bool verbose)
    : m_impl(std::make_unique<Impl>(window, control, out, std::move(preferred), verbose))
{
}

ControllerReaderDirectInput::~ControllerReaderDirectInput() = default;

void ControllerReaderDirectInput::run()
{
    using Clock = std::chrono::steady_clock;
    const Clock::time_point epoch = Clock::now();
    auto now = [epoch]() { return std::chrono::duration<double>(Clock::now() - epoch).count(); };

    ControllerControl& control = m_impl->control;
    using Session = Input::ControllerSession<DirectInputBackend>;

    if (!control.wakeHandle())
    {
        throw std::runtime_error("ovladac: nepodarilo se vytvorit udalost pro probouzeni");
    }

    double next = m_impl->session.start(now(), control.focused());

    while (!control.stopRequested())
    {
        DWORD timeout = INFINITE;
        if (next != Session::kNever)
        {
            const double ms = (next - now()) * 1000.0;
            timeout = ms <= 0.0 ? 0 : static_cast<DWORD>(std::ceil(ms));
        }

        const HANDLE handles[2] = { control.wakeHandle(), m_impl->backend.deviceEvent() };
        const DWORD result = WaitForMultipleObjects(2, handles, FALSE, timeout);
        if (result == WAIT_FAILED)
        {
            throw std::runtime_error("ovladac: cekani na udalost selhalo");
        }

        if (control.stopRequested())
        {
            break;
        }

        // Kdyz jsou nastavene obe udalosti, WaitForMultipleObjects vrati jen
        // prvni; udalost zarizeni je auto-reset a vybere se tady.
        Input::ControllerEvents events;
        events.deviceSignalled = (result == WAIT_OBJECT_0 + 1)
            || WaitForSingleObject(m_impl->backend.deviceEvent(), 0) == WAIT_OBJECT_0;
        events.devicesChanged = control.consumeDevicesChanged();
        events.focused = control.focused();

        next = m_impl->session.tick(now(), events);
    }
}

}
