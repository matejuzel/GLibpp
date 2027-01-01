#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <dbt.h>
#include <format>
#include <stdexcept>
#include <string>
#include <vector>
#include "WindowWin32.h"
#include "Keymap.h"
#include "Log.h"
#include "KeymapWin32.h"

namespace GLibpp::Platform
{

void WindowWin32::setKeyCallback(std::function<void(Input::KeyMap, bool)> cb) noexcept
{
    onKeyEvent = std::move(cb);
}

void WindowWin32::setOnCloseCallback(std::function<void()> cb) noexcept
{
    onClose = std::move(cb);
}

void WindowWin32::setOnResizeCallback(std::function<void(uint32_t, uint32_t)> cb) noexcept
{
    onResize = std::move(cb);
}

void WindowWin32::setOnFocusLostCallback(std::function<void()> cb) noexcept
{
    onFocusLost = std::move(cb);
}

void WindowWin32::setOnFocusGainedCallback(std::function<void()> cb) noexcept
{
    onFocusGained = std::move(cb);
}

void WindowWin32::setOnDevicesChangedCallback(std::function<void()> cb) noexcept
{
    onDevicesChanged = std::move(cb);
}

void WindowWin32::setMouseButtonCallback(std::function<void(Input::MouseButton, bool, int, int)> cb) noexcept
{
    onMouseButton = std::move(cb);
}

void WindowWin32::setMouseMoveCallback(std::function<void(int, int)> cb) noexcept
{
    onMouseMove = std::move(cb);
}


namespace
{
    // poloha kurzoru ze zpravy mysi; se znamenkem - pri zachycene mysi muze byt mimo okno
    int mouseX(LPARAM lParam)
    {
        return static_cast<int>(static_cast<short>(LOWORD(lParam)));
    }

    int mouseY(LPARAM lParam)
    {
        return static_cast<int>(static_cast<short>(HIWORD(lParam)));
    }

    // selhani Windows pri vytvareni okna: chyba prostredi pri startu, takze
    // vyjimka, ktera rekne, ktere volani selhalo (CLAUDE.md, Errors and reporting)
    [[noreturn]] void throwWindowFailure(const char* call)
    {
        const unsigned long code = GetLastError();
        throw std::runtime_error(std::format("okno: {} selhalo (GetLastError {})", call, code));
    }
}

void WindowWin32::setMouseWheelCallback(std::function<void(int)> cb) noexcept
{
    onMouseWheel = std::move(cb);
}

void WindowWin32::setMouseMotionCallback(std::function<void(int, int)> cb) noexcept
{
    onMouseMotion = std::move(cb);
}

void WindowWin32::setMouseLockCallback(std::function<void(bool)> cb) noexcept
{
    onMouseLockChanged = std::move(cb);
}

void WindowWin32::setCharacterCallback(std::function<void(const Input::TypedCharacter&)> cb) noexcept
{
    onCharacter = std::move(cb);
}

void WindowWin32::enableTextInput()
{
    // Bez RIDEV_NOLEGACY posila system vedle raw inputu i WM_KEYDOWN, ze
    // kterych TranslateMessage dela WM_CHAR - se vsim, co umi klavesnice
    // uzivatele (mrtve klavesy, AltGr, Caps Lock, opakovani).
    textInput = true;
    registerRawInputDevices();
}

void WindowWin32::enableMouseLook()
{
    // Mys pres raw input jen v popredi a BEZ RIDEV_NOLEGACY: bezne zpravy
    // (WM_MOUSEMOVE, tlacitka, kolecko) chodi dal, raw input dodava jen
    // relativni pohyb pro rozhlizeni.
    RAWINPUTDEVICE rid{};
    rid.usUsagePage = 0x01;
    rid.usUsage = 0x02; // Mouse
    rid.dwFlags = 0;
    rid.hwndTarget = hwnd;
    if (!RegisterRawInputDevices(&rid, 1, sizeof(rid)))
    {
        throwWindowFailure("RegisterRawInputDevices (mys)");
    }
    mouseLook.enable();
}

void WindowWin32::clipCursorToClient() const noexcept
{
    RECT client{};
    if (!GetClientRect(hwnd, &client))
    {
        return;
    }
    POINT topLeft{ client.left, client.top };
    POINT bottomRight{ client.right, client.bottom };
    ClientToScreen(hwnd, &topLeft);
    ClientToScreen(hwnd, &bottomRight);
    const RECT screen{ topLeft.x, topLeft.y, bottomRight.x, bottomRight.y };
    ClipCursor(&screen);
}

// kurzor prave zamkl MouseLook: sevrit, skryt a ohlasit
void WindowWin32::captureCursor() noexcept
{
    clipCursorToClient();
    // ShowCursor je citac: jedno snizeni tady, jedno zvyseni ve freeCursor
    ShowCursor(FALSE);
    if (onMouseLockChanged)
    {
        onMouseLockChanged(true);
    }
}

// kurzor prave pustil MouseLook: vratit ho systemu a ohlasit
void WindowWin32::freeCursor() noexcept
{
    ClipCursor(nullptr);
    ShowCursor(TRUE);
    if (onMouseLockChanged)
    {
        onMouseLockChanged(false);
    }
}

void WindowWin32::handleMouseButton(Input::MouseButton button, bool pressed, LPARAM lParam)
{
    const unsigned bit = 1u << static_cast<unsigned>(button);
    if (pressed)
    {
        // prvni drzene tlacitko: zachytit mys, at tazeni pokracuje i mimo okno
        if (mouseButtonsDown == 0)
        {
            SetCapture(hwnd);
        }
        mouseButtonsDown |= bit;
    }
    else
    {
        mouseButtonsDown &= ~bit;
        if (mouseButtonsDown == 0 && GetCapture() == hwnd)
        {
            ReleaseCapture();
        }
    }
    if (onMouseButton)
    {
        onMouseButton(button, pressed, mouseX(lParam), mouseY(lParam));
    }
}

void WindowWin32::pollEvents() const noexcept
{
    MSG msg;
    while (PeekMessage(&msg, nullptr, 0, 0, PM_REMOVE))
    {
        TranslateMessage(&msg);
        DispatchMessage(&msg);
    }
}

LRESULT WindowWin32::handleMessage(UINT msg, WPARAM wParam, LPARAM lParam)
{
    switch (msg)
    {

    case WM_ERASEBKGND:
        return 1; // rikame systemu - nemaz pozadi pro rendering - resim to sam

    case WM_INPUT:
    {
        // Okno je registrovane pro klavesnici a s rozhlizenim mysi i pro mys;
        // oba zaznamy se vejdou do RAWINPUT - buffer je na zasobniku, zadna
        // alokace (a zadna vyjimka) uvnitr procedury okna. Zaznam, ktery se
        // nevejde nebo nejde precist, vrati -1 a preskoci se.
        RAWINPUT raw{};
        UINT size = sizeof(raw);
        if (GetRawInputData((HRAWINPUT)lParam, RID_INPUT, &raw, &size, sizeof(RAWINPUTHEADER)) == (UINT)-1)
        {
            break;
        }

        if (raw.header.dwType == RIM_TYPEKEYBOARD)
        {
            // VKey je USHORT a zarizeni umi poslat i kod mimo tabulku (0xFF a vys)
            const RAWKEYBOARD& keyboard = raw.data.keyboard;
            const Input::KeyMap key = keyFromScanCode(keyboard.MakeCode, (keyboard.Flags & RI_KEY_E0) != 0, keyboard.VKey);
            const bool isUp = (raw.data.keyboard.Flags & RI_KEY_BREAK) != 0;

            // ESC se zamcenym kurzorem kurzor pusti a hra ho nedostane - ani
            // jeho pusteni (enableMouseLook)
            bool swallow = false;
            if (key == Input::KeyMap::KEY_ESC && !isUp && escapeKept)
            {
                escapeForText = true;
            }
            if (key == Input::KeyMap::KEY_ESC && escapeForText)
            {
                escapeForText = !isUp;   // i opakovani a pusteni patri konzoli
                escapeSwallowed = false;
            }
            else if (key == Input::KeyMap::KEY_ESC)
            {
                const MouseLook::Escape escape = mouseLook.escape(!isUp);
                if (escape.unlock)
                {
                    freeCursor();
                }
                swallow = escape.swallow;
                escapeSwallowed = escape.swallow;
            }
            if (!swallow && onKeyEvent)
            {
                onKeyEvent(key, !isUp);
            }
        }
        else if (raw.header.dwType == RIM_TYPEMOUSE)
        {
            // relativni pohyb snimace; absolutni souradnice (vzdalena plocha,
            // tablet) rozhlizeni nepodporuje
            const RAWMOUSE& mouse = raw.data.mouse;
            const bool relative = (mouse.usFlags & MOUSE_MOVE_ABSOLUTE) == 0;
            const bool moved = mouse.lLastX != 0 || mouse.lLastY != 0;
            if (mouseLook.isLocked() && relative && moved && onMouseMotion)
            {
                onMouseMotion(static_cast<int>(mouse.lLastX), static_cast<int>(mouse.lLastY));
            }
        }
        // WM_INPUT musi po zpracovani dojit do DefWindowProc, aby si system
        // uklidil (plati pro vstup v popredi, RIM_INPUT - a bez INPUTSINK
        // jiny nechodi); drive se tu vracela nula
        break;
    }

    case WM_CHAR:
    {
        // jen s enableTextInput; pul znaku nad U+FFFF se zahodi
        const char32_t character = static_cast<char32_t>(wParam);
        constexpr char32_t kCtrlV = 0x16;
        if (textInput && character == kCtrlV)
        {
            pasteClipboard();
            return 0;
        }
        const bool surrogate = character >= 0xD800 && character <= 0xDFFF;
        const bool swallowed = character == VK_ESCAPE && escapeSwallowed;   // tenhle Esc jen pustil kurzor
        if (textInput && onCharacter && !surrogate && !swallowed)
        {
            const UINT scanCode = (lParam >> 16) & 0xFF;
            const bool extended = (lParam & (LPARAM(1) << 24)) != 0;
            onCharacter({
                .character = character,
                .key = keyFromScanCode(scanCode, extended, MapVirtualKeyW(scanCode, MAPVK_VSC_TO_VK)),
            });
        }
        return 0;
    }

    case WM_KEYDOWN:
        reportEditingKey(wParam);
        break;

    case WM_SYSCHAR:
        if (wParam != VK_SPACE)
        {
            return 0;   // Alt + pismeno: okno nema nabidku, Windows by pipl
        }
        break;

    case WM_SYSCOMMAND:
        if ((wParam & 0xFFF0) == SC_KEYMENU && lParam == 0)
        {
            return 0;   // samotny Alt nebo F10 by presunul klavesy do nabidky, kterou okno nema
        }
        break;

    case WM_MOUSEWHEEL:
        // Windows posila kolecko i neaktivnimu oknu pod kurzorem - hra ho ma
        // dostat jen v popredi, jako klavesy
        if (onMouseWheel && GetForegroundWindow() == hwnd)
        {
            onMouseWheel(static_cast<int>(GET_WHEEL_DELTA_WPARAM(wParam)));
        }
        return 0;

    case WM_MOVE:
        if (mouseLook.isLocked() && !IsIconic(hwnd))
        {
            clipCursorToClient();
        }
        break;

    case WM_CUSTOM_FULLSCREEN:
        applyFullscreen();
        return 0;

    case WM_CUSTOM_COPY_TEXT:
        writeClipboard();
        return 0;

    case WM_CUSTOM_SET_TITLE:
    {
        // nejnovejsi text z postTitle (vic zprav za sebou nastavi tentyz text)
        if (titleBuffer.update_reader())
        {
            const std::wstring title = toWideString(titleBuffer.get_read_buffer().utf8);
            SetWindowTextW(hwnd, title.c_str());
        }
        return 0;
    }

    case WM_LBUTTONDOWN:
        // s rozhlizenim mysi prvni kliknuti kurzor zamkne a hre se nehlasi
        if (mouseLook.pressLeft())
        {
            captureCursor();
            return 0;
        }
        handleMouseButton(Input::MouseButton::Left, true, lParam);
        return 0;
    case WM_LBUTTONUP:
        handleMouseButton(Input::MouseButton::Left, false, lParam);
        return 0;
    case WM_RBUTTONDOWN:
        handleMouseButton(Input::MouseButton::Right, true, lParam);
        return 0;
    case WM_RBUTTONUP:
        handleMouseButton(Input::MouseButton::Right, false, lParam);
        return 0;
    case WM_MBUTTONDOWN:
        handleMouseButton(Input::MouseButton::Middle, true, lParam);
        return 0;
    case WM_MBUTTONUP:
        handleMouseButton(Input::MouseButton::Middle, false, lParam);
        return 0;

    case WM_MOUSEMOVE:
        if (onMouseMove)
        {
            onMouseMove(mouseX(lParam), mouseY(lParam));
        }
        return 0;

    case WM_CAPTURECHANGED:
        // Okno prislo o zachycenou mys. Kdyz to nebylo nasim ReleaseCapture
        // (pak uz zadne tlacitko drzene neni), pusteni drzenych tlacitek uz
        // neprijde - ohlasit je jako pustena, jinak by zustala viset.
        if (mouseButtonsDown != 0)
        {
            const unsigned held = mouseButtonsDown;
            mouseButtonsDown = 0;
            if (onMouseButton)
            {
                POINT cursor{};
                GetCursorPos(&cursor);
                ScreenToClient(hwnd, &cursor);
                for (unsigned i = 0; i < static_cast<unsigned>(Input::MouseButton::Count); ++i)
                {
                    if (held & (1u << i))
                    {
                        onMouseButton(static_cast<Input::MouseButton>(i), false, cursor.x, cursor.y);
                    }
                }
            }
        }
        return 0;

    case WM_KILLFOCUS:
        escapeForText = false;   // pusteni Esc uz neprijde
        // okno ztratilo klavesnicovy fokus - uvolneni prave drzenych klaves uz
        // nedostaneme, takze at si aplikace stav klavesnice vynuluje.
        // Totez pro mys: drzena tlacitka se zapomenou a zachyceni se pusti
        // (aplikace je pusti v callbacku), jinak by dalsi stisk mys nezachytil.
        if (mouseButtonsDown != 0)
        {
            mouseButtonsDown = 0;
            if (GetCapture() == hwnd)
            {
                ReleaseCapture();
            }
        }
        // zamceny kurzor se v jinem okne nesmi zamykat dal; pusteni ESC, ktery
        // zamek pustil, uz okno nedostane - jinak by polklo pristi ESC
        if (mouseLook.loseFocus())
        {
            freeCursor();
        }
        if (onFocusLost)
        {
            onFocusLost();
        }
        break; // dal do DefWindowProc

    case WM_SETFOCUS:
        // sevreni kurzoru mohl mezitim zrusit system (Ctrl+Alt+Del, UAC)
        if (mouseLook.isLocked())
        {
            clipCursorToClient();
        }
        if (onFocusGained)
        {
            onFocusGained();
        }
        break; // dal do DefWindowProc

    case WM_DEVICECHANGE:
        // pribylo nebo ubylo zarizeni; ktere, zprava nerika - zjisti si to
        // ten, koho to zajima (vlakno ovladace hleda znovu)
        // ostatni druhy zpravy (dotazy na odebrani apod.) jdou dal do
        // DefWindowProc
        if (wParam == DBT_DEVNODES_CHANGED)
        {
            if (onDevicesChanged)
            {
                onDevicesChanged();
            }
            return TRUE;
        }
        break;

    case WM_SIZE:
    {
        // minimalizovane okno nema kam kurzor sevrit
        if (wParam == SIZE_MINIMIZED)
        {
            if (mouseLook.release())
            {
                freeCursor();
            }
        }
        else if (mouseLook.isLocked())
        {
            clipCursorToClient();
        }
        if (onResize)
        {
            const uint32_t newWidth = LOWORD(lParam);
            const uint32_t newHeight = HIWORD(lParam);
            onResize(newWidth, newHeight);
        }
        return 0;
    }


    case WM_CLOSE:
        // Zadost o zavreni (krizek, Alt+F4). Kdyz ji nekdo odebira, okno se
        // samo NERUSI: jine vlakno do nej muze jeste kreslit, takze ho zrusi
        // az destruktor - po tom, co dobehnou vsichni, kdo ho pouzivaji.
        // Bez odberatele se zrusi hned jako bezne okno.
        if (onClose)
        {
            onClose();
            return 0;
        }
        // okno zavrel uzivatel a nikdo to neodebira: s oknem konci i smycka zprav
        quitOnDestroy = true;
        DestroyWindow(hwnd);
        return 0;

    case WM_DESTROY:
        // okno prave zanika (z destruktoru, nebo z WM_CLOSE bez odberatele):
        // jeho DC prestava platit. Handle se zapomene az po posledni zprave
        // okna (WM_NCDESTROY ve WindowProc).
        if (hdc)
        {
            ReleaseDC(hwnd, hdc);
            hdc = nullptr;
        }
        // WM_QUIT jen kdyz okno zavrel uzivatel; okno zrusene programem
        // (destruktor) nenechava ve fronte vlakna zadost o ukonceni, ktera by
        // napr. hned zavrela MessageBox s chybou
        if (quitOnDestroy)
        {
            PostQuitMessage(0);
        }
        return 0;
    }

    return DefWindowProc(hwnd, msg, wParam, lParam);
}

bool WindowWin32::RegisterWindowClass(HINSTANCE hInstance)
{
    // staticky atribut deklarovany v teto staticke metode se provede pouze pri
    // prvnim volani metody (function-local static v C++)
    // zaroven v C++11+ by to melo byt thread safe - takze neni potreba resit atomic
    static bool registered = false;
    if (registered)
    {
        return true;
    }

    WNDCLASS wc = {};
    wc.lpfnWndProc = WindowProc;
    wc.hInstance = hInstance;
    wc.lpszClassName = GetClassName();

    wc.hCursor = LoadCursor(nullptr, IDC_ARROW);
    wc.hbrBackground = nullptr; // (HBRUSH)(COLOR_WINDOW + 1);
    wc.style = CS_HREDRAW | CS_VREDRAW | CS_OWNDC; // okno bude mit svuj vlastni Device Context

    ATOM cls = RegisterClass(&wc);
    if (cls == 0)
    {
        return false;
    }

    registered = true;

    return true;
}


void WindowWin32::postTitle(const char* utf8)
{
    if (!hwnd || !utf8)
    {
        return;
    }
    TitleText& slot = titleBuffer.get_write_buffer();
    strncpy_s(slot.utf8, sizeof(slot.utf8), utf8, _TRUNCATE);
    titleBuffer.publish();
    PostMessage(hwnd, WM_CUSTOM_SET_TITLE, 0, 0);   // zadny payload - text ceka ve schrance
}

void WindowWin32::reportEditingKey(WPARAM virtualKey)
{
    if (!textInput || !onCharacter)
    {
        return;
    }
    const Input::KeyMap key = keyFromVirtualKey(static_cast<unsigned>(virtualKey));
    switch (key)
    {
    case Input::KEY_LEFT:
    case Input::KEY_RIGHT:
    case Input::KEY_UP:
    case Input::KEY_DOWN:
    case Input::KEY_HOME:
    case Input::KEY_END:
    case Input::KEY_DELETE:
    case Input::KEY_PAGE_UP:
    case Input::KEY_PAGE_DOWN:
        onCharacter({ .key = key, .control = GetKeyState(VK_CONTROL) < 0 });
        break;
    default:
        break;
    }
}

void WindowWin32::pasteClipboard()
{
    constexpr size_t kLongest = 4000;   // vejde se do fronty Input::TextInput
    if (!onCharacter || !IsClipboardFormatAvailable(CF_UNICODETEXT))
    {
        return;
    }
    if (!OpenClipboard(hwnd))
    {
        Core::Log::warning("schranka: prave ji drzi jiny program (GetLastError %lu)", GetLastError());
        return;
    }
    const HANDLE data = GetClipboardData(CF_UNICODETEXT);
    const wchar_t* const text = data ? static_cast<const wchar_t*>(GlobalLock(data)) : nullptr;
    if (text)
    {
        const size_t length = wcsnlen(text, GlobalSize(data) / sizeof(wchar_t));
        const size_t used = length < kLongest ? length : kLongest;
        for (size_t i = 0; i < used; ++i)
        {
            char32_t character = text[i];
            const bool leading = character >= 0xD800 && character <= 0xDBFF;
            const bool trailing = character >= 0xDC00 && character <= 0xDFFF;
            if (leading && i + 1 < used && text[i + 1] >= 0xDC00 && text[i + 1] <= 0xDFFF)
            {
                character = 0x10000 + ((character - 0xD800) << 10) + (text[i + 1] - 0xDC00);
                ++i;
            }
            else if (leading || trailing || character == L'\r')
            {
                continue;   // pul znaku; konec radku nese \n
            }
            character = character == L'\n' ? VK_RETURN : character;
            if (character >= 0x20 || character == VK_RETURN)
            {
                onCharacter({ .character = character });
            }
        }
        GlobalUnlock(data);
        if (length > kLongest)
        {
            Core::Log::warning("schranka: text je dlouhy, vlozilo se jen prvnich %zu znaku", kLongest);
        }
    }
    CloseClipboard();
}

void WindowWin32::postClipboard(const std::string& utf8)
{
    if (!hwnd)
    {
        return;
    }
    std::string text = utf8;
    if (!clipboardTexts.tryPush(text))
    {
        Core::Log::warning("schranka: okno nestiha, text se nezkopiroval");
        return;
    }
    PostMessage(hwnd, WM_CUSTOM_COPY_TEXT, 0, 0);
}

void WindowWin32::writeClipboard()
{
    std::string newest;
    bool any = false;
    while (clipboardTexts.tryPop(newest))
    {
        any = true;
    }
    if (!any)
    {
        return;
    }
    const std::wstring text = toWideString(newest);
    const size_t bytes = (text.size() + 1) * sizeof(wchar_t);
    const HGLOBAL memory = GlobalAlloc(GMEM_MOVEABLE, bytes);
    void* const target = memory ? GlobalLock(memory) : nullptr;
    if (target)
    {
        memcpy(target, text.c_str(), bytes);
        GlobalUnlock(memory);
    }
    bool written = false;
    DWORD error = GetLastError();   // plati, jen kdyz selhala pamet
    if (target && OpenClipboard(hwnd))
    {
        EmptyClipboard();
        written = SetClipboardData(CF_UNICODETEXT, memory) != nullptr;   // pamet pak patri Windows
        error = GetLastError();
        CloseClipboard();
    }
    else if (target)
    {
        error = GetLastError();
    }
    if (!written)
    {
        GlobalFree(memory);
        Core::Log::warning("schranka: text nejde zapsat (GetLastError %lu)", error);
    }
}

std::wstring WindowWin32::toWideString(const std::string& str)
{
    if (str.empty())
    {
        return std::wstring();
    }

    const int sizeNeeded = MultiByteToWideChar(CP_UTF8, 0, str.c_str(), -1, nullptr, 0);
    if (sizeNeeded <= 0)
    {
        return std::wstring();
    }

    std::wstring wide(sizeNeeded, 0);
    MultiByteToWideChar(CP_UTF8, 0, str.c_str(), -1, wide.data(), sizeNeeded);
    wide.pop_back();   // koncova nula, std::wstring ma svou
    return wide;
}

void WindowWin32::setTitle(const std::string& title)
{
    if (!hwnd)
    {
        return;
    }

    SetWindowTextW(hwnd, toWideString(title).c_str());
}


void WindowWin32::useRealPixels() noexcept
{
    const bool changed = SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    // ERROR_ACCESS_DENIED = uz to nastavil nekdo pred nami (manifest, drivejsi beh)
    if (!changed && GetLastError() != ERROR_ACCESS_DENIED)
    {
        Core::Log::warning("okno: pri zvetseni zobrazeni ve Windows bude obraz rozmazany (kod %lu)", GetLastError());
    }
}

void WindowWin32::build(std::wstring preferedMonitor)
{
    HINSTANCE hInstance = GetModuleHandle(nullptr);

    if (!RegisterWindowClass(hInstance))
    {
        throwWindowFailure("RegisterClass");
    }

    // timto zjsitime jak velke se ma okno vytvorit (klientska oblast + vse ostatni jako okraje, ramecek, lista, ...)
    RECT rect = { 0, 0, width, height };
    AdjustWindowRectEx(&rect, WS_OVERLAPPEDWINDOW, FALSE, 0);
    int winWidth = rect.right - rect.left;
    int winHeight = rect.bottom - rect.top;

    auto xPos = CW_USEDEFAULT;
    auto yPos = CW_USEDEFAULT;

    if (true)
    {
        auto monitors = getMonitorInfoList();
        Core::Log::debug("okno: obrazovek %zu", monitors.size());
        for (auto& monitor : monitors)
        {

            if (monitor.name == preferedMonitor)
            {
                Core::Log::debug("okno: pozadovana obrazovka %ls nalezena", monitor.name.c_str());
                xPos = monitor.x;
                yPos = monitor.y;
            }
        }
    }

    // Rozhoduje navratova hodnota, ne clen hwnd: ten nastavi uz WM_NCCREATE,
    // a kdyz vytvoreni selze az potom, okno se zrusi. Clen pak vynuluje
    // WM_NCDESTROY; tady se to pro jistotu nepredpoklada.
    const HWND created = CreateWindowEx(
        0,
        GetClassName(),
        L"GLibpp",
        WS_OVERLAPPEDWINDOW,
        xPos, yPos,
        winWidth, winHeight,
        nullptr,
        nullptr,
        hInstance,
        this
    );
    if (created == nullptr)
    {
        hwnd = nullptr;
        throwWindowFailure("CreateWindowEx");
    }

    // Ramecek je na obrazovce se zvetsenim silnejsi, nez se pocitalo vyse;
    // teprve ted je jiste, na ktere okno je.
    RECT framed = { 0, 0, width, height };
    if (AdjustWindowRectExForDpi(&framed, WS_OVERLAPPEDWINDOW, FALSE, 0, GetDpiForWindow(created)))
    {
        SetWindowPos(created, nullptr, 0, 0, framed.right - framed.left, framed.bottom - framed.top,
                     SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
    }

    // DC okna (CS_OWNDC - plati po celou dobu okna); bez nej by present
    // kreslil do nicoty a okno zustalo cerne. Ziska se pred ShowWindow, aby
    // pri selhani okno ani neproblikl. Okno, ktere uz vzniklo, zrusi destruktor.
    SetLastError(0);   // GetDC kod chyby nenastavuje - at hlaseni nenese cizi
    hdc = GetDC(hwnd);
    if (hdc == nullptr)
    {
        throwWindowFailure("GetDC");
    }

    this->registerRawInputDevices();

    auto winShowMode = SW_SHOWNORMAL;
    if (maximized)
    {
        winShowMode = SW_MAXIMIZE;
    }

    ShowWindow(this->hwnd, winShowMode);
    UpdateWindow(this->hwnd);
}

HWND WindowWin32::getHwnd() const noexcept
{
    return this->hwnd;
}

uint32_t WindowWin32::getClientWidth() const noexcept
{
    RECT client{};
    GetClientRect(hwnd, &client);
    return static_cast<uint32_t>(client.right - client.left);
}

uint32_t WindowWin32::getClientHeight() const noexcept
{
    RECT client{};
    GetClientRect(hwnd, &client);
    return static_cast<uint32_t>(client.bottom - client.top);
}

void WindowWin32::hideCursor() const noexcept
{
    while (ShowCursor(FALSE) >= 0) {} // show cursor je inkrementalni counter proto ten cyklus
}

void WindowWin32::showCursor() const noexcept
{
    while (ShowCursor(TRUE) < 0) {}
}

void WindowWin32::registerRawInputDevices()
{
    // registrace Raw Input Devices - pro lepsi odchytavani stisku klaves

    RAWINPUTDEVICE rid;
    rid.usUsagePage = 0x01;
    rid.usUsage = 0x06; // Keyboard
    // RIDEV_NOLEGACY: posila jen WM_INPUT a nikoli legacy (WM_KEYDOWN resp. WM_KEYUP).
    // Zamerne BEZ RIDEV_INPUTSINK: ten dorucuje klavesy i oknu na pozadi, takze
    // ESC stisknute v jine aplikaci ukoncilo tuhle a sipky ridily auto. Bez nej
    // chodi vstup jen aplikaci v popredi; pusteni klavesy drzene pri prepnuti
    // okna uz neprijde, proto se stav klavesnice nuluje pri WM_KILLFOCUS.
    // Se psanim textu (enableTextInput) legacy zpravy chodit musi.
    rid.dwFlags = textInput ? 0 : RIDEV_NOLEGACY;
    rid.hwndTarget = this->hwnd;

    // Bez registrace by okno nedostalo zadnou klavesu (stare WM_KEYDOWN se
    // nezpracovavaji), ani ESC - hru by slo zavrit jen krizkem.
    if (!RegisterRawInputDevices(&rid, 1, sizeof(rid)))
    {
        throwWindowFailure("RegisterRawInputDevices");
    }
}

void WindowWin32::postFullscreen(bool on) noexcept
{
    fullscreenWanted = on;
    if (hwnd)
    {
        // zadny payload - prani ceka v fullscreenWanted
        if (!PostMessage(hwnd, WM_CUSTOM_FULLSCREEN, 0, 0))
        {
            Core::Log::warning("okno: zmena cele obrazovky se k oknu nedostala (kod %lu)", GetLastError());
        }
    }
}

void WindowWin32::applyFullscreen()
{
    const bool wanted = fullscreenWanted;
    if (wanted == fullscreen)
    {
        return;
    }
    if (IsIconic(hwnd))
    {
        // minimalizovane okno nema misto, ktere by slo zapamatovat nebo vratit
        ShowWindow(hwnd, SW_SHOWNOACTIVATE);
    }
    const bool changed = wanted ? enterFullscreen() : leaveFullscreen();
    if (!changed)
    {
        Core::Log::warning("okno: %s nejde (kod %lu)", wanted ? "cela obrazovka" : "navrat z cele obrazovky", GetLastError());
        // jen kdyz mezitim nikdo nechce neco jineho; to vyridi jeho zprava
        bool refused = wanted;
        fullscreenWanted.compare_exchange_strong(refused, fullscreen);
        return;
    }
    fullscreen = wanted;
    if (!fullscreenHidesCursor)
    {
        return;
    }
    if (fullscreen)
    {
        hideCursor();
    }
    else
    {
        showCursor();
    }
}

bool WindowWin32::enterFullscreen()
{
    MONITORINFO monitor = {};
    monitor.cbSize = sizeof(monitor);
    if (!GetMonitorInfo(MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST), &monitor))
    {
        return false;
    }
    const bool wasMaximized = IsZoomed(hwnd);
    if (wasMaximized)
    {
        // maximalizovane okno by Windows samy rovnaly na plochu bez listy
        ShowWindow(hwnd, SW_SHOWNOACTIVATE);
    }
    RECT place{};
    GetWindowRect(hwnd, &place);
    const LONG style = GetWindowLong(hwnd, GWL_STYLE);
    SetWindowLong(hwnd, GWL_STYLE, style & ~WS_OVERLAPPEDWINDOW);

    const RECT screen = monitor.rcMonitor;
    if (!SetWindowPos(hwnd, HWND_TOP, screen.left, screen.top, screen.right - screen.left, screen.bottom - screen.top,
                      SWP_FRAMECHANGED | SWP_NOOWNERZORDER | SWP_NOACTIVATE))
    {
        const DWORD reason = GetLastError();
        SetWindowLong(hwnd, GWL_STYLE, style);
        if (wasMaximized)
        {
            ShowWindow(hwnd, SW_MAXIMIZE);
        }
        SetLastError(reason);
        return false;
    }
    windowedPlace = place;
    windowedMaximized = wasMaximized;
    return true;
}

bool WindowWin32::leaveFullscreen()
{
    const LONG style = GetWindowLong(hwnd, GWL_STYLE);
    SetWindowLong(hwnd, GWL_STYLE, style | WS_OVERLAPPEDWINDOW);

    // obrazovku, na ktere okno bylo, mohl nekdo mezitim odpojit: pak zustane, kde je
    const bool placeExists = MonitorFromRect(&windowedPlace, MONITOR_DEFAULTTONULL) != nullptr;
    const UINT keepPlace = placeExists ? 0u : SWP_NOMOVE;
    if (!SetWindowPos(hwnd, nullptr, windowedPlace.left, windowedPlace.top, windowedPlace.right - windowedPlace.left,
                      windowedPlace.bottom - windowedPlace.top, SWP_FRAMECHANGED | SWP_NOZORDER | SWP_NOOWNERZORDER | SWP_NOACTIVATE | keepPlace))
    {
        const DWORD reason = GetLastError();
        SetWindowLong(hwnd, GWL_STYLE, style);
        SetLastError(reason);
        return false;
    }
    if (windowedMaximized)
    {
        ShowWindow(hwnd, SW_MAXIMIZE);
    }
    return true;
}

LRESULT WindowProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam)
{
    WindowWin32* window = nullptr;

    if (msg == WM_NCCREATE)
    {
        CREATESTRUCT* cs = reinterpret_cast<CREATESTRUCT*>(lParam);
        window = reinterpret_cast<WindowWin32*>(cs->lpCreateParams);

        SetWindowLongPtr(hwnd, GWLP_USERDATA, (LONG_PTR)window);
        window->setHwnd(hwnd);
    }
    else
    {
        window = reinterpret_cast<WindowWin32*>(GetWindowLongPtr(hwnd, GWLP_USERDATA));
    }

    if (window)
    {
        const LRESULT result = window->handleMessage(msg, wParam, lParam);

        // WM_NCDESTROY je posledni zprava okna: handle uz neplati, takze ho
        // objekt zapomene (destruktor pak nerusi neplatne okno) a okno
        // prestane na objekt ukazovat
        if (msg == WM_NCDESTROY)
        {
            SetWindowLongPtr(hwnd, GWLP_USERDATA, 0);
            window->setHwnd(nullptr);
        }
        return result;
    }

    return DefWindowProc(hwnd, msg, wParam, lParam);
}

}
