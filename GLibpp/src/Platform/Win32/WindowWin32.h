#pragma once
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <string>

#include <iostream>
#include <type_traits>
#include <functional>
#include <memory>
#include "Vec4.h"
#include "Keymap.h"
#include "MouseButton.h"
#include "Win32DC.h"
#include "ZeroAllocTripleBuffer.h"

namespace GLibpp::Platform {

class WindowWin32;

// tady moznost definovat vlastni Window Message zpravy
constexpr UINT WM_CUSTOM_SET_TITLE = WM_APP + 1;

LRESULT CALLBACK WindowProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam);

// Okno Windows pro engine: vznik na zvolene obrazovce (build), pumpovani
// zprav (pollEvents) a prevod zprav na callbacky (klavesy pres raw input,
// mys, fokus, zmena velikosti, zavreni). Vlastni DC okna (CS_OWNDC), do
// ktereho backend kresli obraz (present).
//
// Zivotni cyklus: konstruktor jen ulozi pozadovany rozmer, okno vznikne
// az build(). Destruktor okno zrusi (a pred tim odpoji callbacky a vrati
// zamceny kurzor). Objekt nejde kopirovat a nesmi se presunout, dokud okno
// existuje (Windows drzi ukazatel na nej).
//
// Vlakna: build, pollEvents a nastavovani callbacku patri vlaknu, ktere
// okno vytvorilo (v hostiteli hlavni vlakno); callbacky bezi na nem,
// uvnitr zpracovani zpravy. Z jinych vlaken jen to, co to u sebe rika
// (postTitle, hide, getHDC, getClientWidth/Height) - a jen dokud objekt
// existuje.
//
// Selhani: build a enableMouseLook pri odmitnuti Windows vyhodi
// std::runtime_error (chyba prostredi pri startu); ostatni metody selhani
// Windows vyjimkou nehlasi. Alokujici (setTitle, toWideString,
// getMonitorInfoList) mohou hodit std::bad_alloc - u getMonitorInfoList
// by prosla Win32 callbackem EnumDisplayMonitors.
//
// Nepouzivane (engine ani priklady je nevolaji, backlog Engine-16):
// waitEvents, setFullscreenMode, moveToMonitor, releaseDeviceContext,
// setTitle(wstring), getWidth/getHeight.
class WindowWin32
{

	friend LRESULT CALLBACK WindowProc(HWND, UINT, WPARAM, LPARAM); // pouziva clenske metody tridy WindowWin32 -> proto friend

private:
	std::function<void(Core::KeyMap, bool)> onKeyEvent;
	std::function<void()> onClose;
	std::function<void(uint32_t width, uint32_t height)> onResize;
	std::function<void()> onFocusLost; // WM_KILLFOCUS - viz registerRawInputDevices
	std::function<void()> onFocusGained; // WM_SETFOCUS
	std::function<void()> onDevicesChanged; // WM_DEVICECHANGE (DBT_DEVNODES_CHANGED)
	std::function<void(Core::MouseButton, bool pressed, int x, int y)> onMouseButton;
	std::function<void(int x, int y)> onMouseMove;
	std::function<void(int dx, int dy)> onMouseMotion;  // raw input, jen se zamcenym kurzorem
	std::function<void(int delta)> onMouseWheel;        // WM_MOUSEWHEEL
	std::function<void(bool locked)> onMouseLockChanged;

	// Rozhlizeni mysi (enableMouseLook): kliknuti do okna kurzor zamkne
	// (skryty, sevreny do klientske plochy), ESC nebo ztrata fokusu ho pusti.
	bool mouseLookEnabled = false;
	bool mouseLocked = false;
	// ESC, ktery kurzor pustil, hra nedostane - ani jeho pusteni
	bool escapeSwallowed = false;

	// tlacitka mysi, ktera okno prave drzi (bit = poradi v Core::MouseButton);
	// dokud je nektere drzene, okno si mys "zachyti", aby pohyb a pusteni
	// prisly i mimo jeho plochu
	unsigned mouseButtonsDown = 0;

	HWND hwnd = nullptr;

	// titulek z jineho vlakna (postTitle): render zapisuje, vlakno okna cte
	struct TitleText { char utf8[256]; };
	GLibpp::Core::ZeroAllocTripleBuffer<TitleText> titleBuffer;
	HDC hdc = nullptr;
	int width;
	int height;
	bool maximized = false;

	// okno zavrel uzivatel a nikdo to neodebral (viz WM_CLOSE) - pri zaniku okna
	// se pak vlaknu posle WM_QUIT
	bool quitOnDestroy = false;

	// Klavesnice pres raw input, jen v popredi; vola ji build. Selhani:
	// std::runtime_error (bez registrace okno nedostane zadnou klavesu).
	void registerRawInputDevices();

public:

	// Jen ulozi pozadovany rozmer KLIENTSKE plochy (bez ramu a listy) a zda
	// se ma okno po build() maximalizovat. Okno jeste neexistuje.
	WindowWin32(int width, int height, bool maximized) :
		hwnd(nullptr),
		width(width),
		height(height),
		maximized(maximized)
	{}

	~WindowWin32()
	{
		// DestroyWindow niz jeste posila zpravy (napr. WM_KILLFOCUS) a callbacky
		// typicky ukazuji do objektu, ktery okno vlastni a ktery uz muze byt
		// z casti zniceny - behem ruseni okna proto nikoho nevolame
		onKeyEvent = nullptr;
		onClose = nullptr;
		onResize = nullptr;
		onFocusLost = nullptr;
		onFocusGained = nullptr;
		onDevicesChanged = nullptr;
		onMouseButton = nullptr;
		onMouseMove = nullptr;
		onMouseMotion = nullptr;
		onMouseWheel = nullptr;
		onMouseLockChanged = nullptr;

		// zamceny kurzor vratit systemu (sevreni plati pro celou plochu, ne jen
		// okno); callbacky uz nikoho nevolaji, staci uvolnit
		if (mouseLocked)
		{
			mouseLocked = false;
			ClipCursor(nullptr);
			ShowCursor(TRUE);
		}

		if (hwnd && hdc)
		{
			ReleaseDC(hwnd, hdc);
			hdc = nullptr;
		}

		if (hwnd) 
		{
			DestroyWindow(hwnd);
			hwnd = nullptr;
		}
	}

	WindowWin32(const WindowWin32&) = delete;
	WindowWin32& operator=(const WindowWin32&) = delete;

	// jmeno tridy okna Windows (RegisterClass)
	static const wchar_t* GetClassName() {
		return L"EngineWindowClass";
	}

	// Nastavi titulek hned (SetWindowText); jen vlakno okna. Text v UTF-8;
	// pred build() nic. Z jineho vlakna patri postTitle.
	void setTitle(const std::string& title);
	void setTitle(const std::wstring& title) {
		SetWindowTextW(hwnd, title.c_str());
	}

	// Titulek z jineho vlakna (render): text (UTF-8, nejvys 255 bajtu, delsi
	// se orizne) se zkopiruje do trojite vyrovnavaci pameti bez zamku a vlakno
	// okna ho nastavi pri zprave - posledni vyhrava. Nealokuje (Chyba-22).
	// Vola jedine vlakno (jeden zapisovatel).
	void postTitle(const char* utf8);

	// UTF-8 -> UTF-16 (pouziva ho zprava WM_CUSTOM_SET_TITLE z postTitle).
	// Neplatne sekvence se nahradi U+FFFD - napr. znak rozseknuty orezem
	// v postTitle; prazdny vystup jen pro prazdny vstup.
	static std::wstring toWideString(const std::string& str)
	{
		if (str.empty()) return std::wstring();

		int sizeNeeded = MultiByteToWideChar(CP_UTF8, 0, str.c_str(), -1, nullptr, 0);
		if (sizeNeeded <= 0)
			return std::wstring();

		std::wstring wstr(sizeNeeded, 0);
		MultiByteToWideChar(CP_UTF8, 0, str.c_str(), -1, &wstr[0], sizeNeeded);

		// odstranit nulový terminátor, protože std::wstring ho nepotřebuje
		if (!wstr.empty() && wstr.back() == L'\0') wstr.pop_back();

		return wstr;
	}

	// true = bez ramu pres celou obrazovku a bez kurzoru; false jen vrati
	// kurzor - puvodni ram ani rozmer neobnovi (@todo). Hostitel misto toho
	// vola removeOverlapProperty + resizeWindowToFillScreen primo.
	void setFullscreenMode(bool fullscreen)
	{
		if (fullscreen) {
			removeOverlapProperty();
			resizeWindowToFillScreen();
			hideCursor();
		}
		else {
			// @todo: restore previous window size and position
			showCursor();
		}
	}

	// Vytvori okno (na obrazovce preferedMonitor, jinak kde urci Windows),
	// ziska jeho DC, zaregistruje klavesnici (raw input) a okno ukaze. Jen
	// jednou, na vlakne, ktere pak pumpuje jeho zpravy. Kdyz Windows neco z
	// toho odmitne, vyhodi std::runtime_error s nazvem volani a GetLastError;
	// okno, ktere uz vzniklo, zrusi destruktor.
	void build(std::wstring preferedMonitor = L"");

	// Zpracuje zpravy vlakna, ktere vytvorilo okno: waitEvents ceka a
	// zpracovava, dokud neprijde WM_QUIT (blokuje); pollEvents zpracuje
	// vsechny cekajici zpravy a hned se vrati (hostitel ho vola, kdyz ho
	// MsgWaitForMultipleObjects vzbudi). Jen vlakno okna. Callbacky
	// bezi uvnitr techto volani.
	void waitEvents() const noexcept;
	void pollEvents() const noexcept;

	// Callback klavesy (KeyMap enginu, true = stisk; opakovani drzene
	// klavesy chodi jako dalsi stisky). Klavesy prichazeji pres raw input
	// jen oknu v popredi; ESC se zamcenym kurzorem okno spolkne
	// (enableMouseLook). Vlakno okna, nesmi blokovat; nullptr = nic.
	void setKeyCallback(std::function<void(Core::KeyMap, bool)> cb) noexcept;
	// Callback pri zadosti o zavreni okna (krizek, Alt+F4). Kdyz je nastaven,
	// okno se pri zadosti NEZRUSI - jen to oznami a existuje dal, dokud
	// nezanikne objekt WindowWin32. Volany tak stihne zastavit vlakno, ktere
	// do okna kresli, driv nez okno zmizi. Bez callbacku se okno zrusi hned a
	// vlaknu se posle WM_QUIT - takove okno proto nesmi pouzivat jine vlakno.
	// Vola se na vlakne, ktere pumpuje zpravy okna, uvnitr zpracovani zpravy.
	void setOnCloseCallback(std::function<void()> cb) noexcept;
	// Callback zmeny velikosti (WM_SIZE): novy rozmer klientske plochy v
	// pixelech. Pri minimalizaci prijde 0 x 0 - volajici ho ma ignorovat
	// (FramePipeline::resize to dela). Behem tazeni okrajem chodi mnohokrat.
	// Vlakno okna, nesmi blokovat - hostitel jen zapise zadost do schranky
	// render vlakna (RenderLoopControl::resizeRequest).
	void setOnResizeCallback(std::function<void(uint32_t, uint32_t)> cb) noexcept;

	// Callback pri ztrate klavesnicoveho fokusu (WM_KILLFOCUS): prepnuti do
	// jineho okna, minimalizace, zavreni okna. Od te chvile okno nedostava
	// klavesy vcetne jejich uvolneni, takze volany si ma stav klaves "pustit".
	// Okno pri tom pusti i zachycenou mys a drzena tlacitka uz jako pustena
	// neohlasi - i ta si ma volany pustit tady.
	// Vola se na vlakne, ktere pumpuje zpravy okna (pollEvents), uvnitr
	// zpracovani zpravy - nesmi blokovat. Behem destruktoru okna se uz nevola.
	// Nastavuje se pred prvnim pollEvents; nullptr = nic.
	void setOnFocusLostCallback(std::function<void()> cb) noexcept;

	// Callback pri ziskani klavesnicoveho fokusu (WM_SETFOCUS) - protejsek
	// setOnFocusLostCallback. Okno, ktere uz fokus ma ve chvili nastaveni
	// callbacku (dostalo ho pri build), ho neohlasi - stav zjisti hasFocus().
	// Stejna pravidla vlaken jako u ztraty fokusu.
	void setOnFocusGainedCallback(std::function<void()> cb) noexcept;

	// Ma okno prave klavesnicovy fokus? Jen z vlakna, ktere okno vytvorilo.
	bool hasFocus() const noexcept { return hwnd != nullptr && GetFocus() == hwnd; }

	// Callback, kdyz v systemu pribude nebo ubude zarizeni (WM_DEVICECHANGE s
	// DBT_DEVNODES_CHANGED - chodi vsem oknum nejvyssi urovne bez registrace,
	// casto v davkach a bez udaje, o ktere zarizeni jde). Stejna pravidla
	// vlaken jako ostatni callbacky: vlakno okna, nesmi blokovat.
	void setOnDevicesChangedCallback(std::function<void()> cb) noexcept;

	// Callbacky mysi. Poloha je v pixelech klientske plochy, pocatek vlevo
	// nahore, y dolu. Dokud je nektere tlacitko drzene, okno si mys zachyti
	// (SetCapture), takze pohyb i pusteni prijdou i s kurzorem mimo okno -
	// souradnice pak mohou byt zaporne nebo vetsi nez okno. Kdyz okno o
	// zachyceni prijde jinak nez pustenim tlacitka (prepnuti do jine aplikace),
	// ohlasi vsechna drzena tlacitka jako pustena.
	// Volaji se na vlakne, ktere pumpuje zpravy okna, uvnitr zpracovani zpravy -
	// nesmi blokovat. Nastavuji se pred prvnim pollEvents; nullptr = nic.
	void setMouseButtonCallback(std::function<void(Core::MouseButton, bool pressed, int x, int y)> cb) noexcept;
	void setMouseMoveCallback(std::function<void(int x, int y)> cb) noexcept;

	// Otoceni kolecka mysi (WM_MOUSEWHEEL) v jednotkach Windows, WHEEL_DELTA
	// (120) = jedna zarazka, dopredu kladne. Hlasi se jen, kdyz je okno v
	// popredi (Windows posila kolecko i neaktivnimu oknu pod kurzorem).
	// Stejna pravidla vlaken jako ostatni callbacky mysi.
	void setMouseWheelCallback(std::function<void(int delta)> cb) noexcept;

	// Rozhlizeni mysi (backlog Funkce-14). Po zapnuti:
	//  - kliknuti levym tlacitkem do klientske plochy kurzor ZAMKNE: skryje ho
	//    a sevre do klientske plochy (ClipCursor; pri posunu, zmene velikosti
	//    a znovuziskani fokusu se sevreni obnovi - system ho rusi napr. pri
	//    Ctrl+Alt+Del). Toto kliknuti se hre jako stisk neohlasi.
	//  - se zamcenym kurzorem okno hlasi pohyb mysi (raw input: counts
	//    snimace, bez zrychleni Windows; x doprava, y dolu) callbackem
	//    setMouseMotionCallback. Mys s absolutnimi souradnicemi (vzdalena
	//    plocha, tablet) se nehlasi.
	//  - ESC kurzor PUSTI a hra ho nedostane (ani jeho pusteni); dalsi ESC uz
	//    hra dostane. Ztrata fokusu (Alt+Tab) a minimalizace ho pusti taky.
	//  - zamceni a pusteni hlasi setMouseLockCallback.
	// Jen jednou, po build, na vlakne okna. Selhani registrace raw inputu:
	// std::runtime_error (chyba prostredi pri startu).
	void enableMouseLook();
	void setMouseMotionCallback(std::function<void(int dx, int dy)> cb) noexcept;
	void setMouseLockCallback(std::function<void(bool locked)> cb) noexcept;

	// Rezim celé obrazovky pro Settings::fullscreen (vola je hostitel po
	// build): removeOverlapProperty odebere ram a listu, resizeWindowToFill-
	// Screen roztahne okno pres celou obrazovku, na ktere lezi. Vratit zpet
	// nejde. Jen vlakno okna; selhani volani Windows se nehlasi.
	void removeOverlapProperty();
	void resizeWindowToFillScreen();

	// handle okna; pred build() a po zniceni okna nullptr
	HWND getHwnd() const noexcept;
	// Rozmer z KONSTRUKTORU (pozadovany pri vzniku) - po zmene velikosti
	// okna se NEMENI. Skutecny rozmer klientske plochy dava
	// getClientWidth/Height.
	uint32_t getWidth() const noexcept { return static_cast<uint32_t>(width); }
	uint32_t getHeight() const noexcept { return static_cast<uint32_t>(height); }
	// Aktualni rozmer klientske plochy v pixelech (GetClientRect); u
	// minimalizovaneho okna 0. Smi se volat z libovolneho vlakna, dokud
	// okno existuje (Renderer ho cte z render vlakna pri startu).
	uint32_t getClientWidth() const noexcept;
	uint32_t getClientHeight() const noexcept;
	// Skryje / ukaze kurzor (citac ShowCursor se dotahne do zaporu / nuly,
	// takze nezalezi na predchozich volanich). Kurzor patri vlaknu okna -
	// volat z nej.
	void hideCursor() const noexcept;

	// Schova okno z obrazovky; okno dal existuje (handle i DC plati), jen neni
	// videt. Pro ukoncovani: okno zmizi hned, i kdyz se na jeho zruseni jeste ceka.
	// Smi se volat z libovolneho vlakna, dokud objekt okna existuje a okno
	// nikdo nerusi, a neceka: zadost se jen zaradi vlaknu okna, ktere ji
	// provede, az bude pumpovat zpravy.
	void hide() const noexcept { if (hwnd) ShowWindowAsync(hwnd, SW_HIDE); }
	void showCursor() const noexcept;

	// DC klientske plochy (CS_OWNDC, plati od build() do zniceni okna;
	// predtim nullptr). Kresli do nej present zarizeni z render vlakna -
	// okno pri tom DC samo nepouziva a nezrusi ho driv, nez render vlakno
	// skonci (hostitel drzi poradi).
	HDC getHDC() const noexcept { return hdc; }

	// ReleaseDC pro hdc tohoto okna. DC z getHDC uvolnuje destruktor -
	// tohle volat nema.
	void releaseDeviceContext(HDC hdc) const {
		ReleaseDC(hwnd, hdc);
	}

	// Jedna obrazovka, jak ji hlasi Windows (aplikace neni DPI-aware, takze
	// pri zvetseni zobrazeni jde o logicke rozmery, ne fyzicke pixely).
	struct MonitorData {
		HMONITOR handle;      // Unikátní identifikátor ve Win32
		std::wstring name;    // Systémový název (např. pro ukládání do configu)
		int width;
		int height;
		int x;                // Souřadnice v rámci virtuální plochy
		int y;
		bool isPrimary;

		friend std::wostream& operator<<(std::wostream& os, const MonitorData& md) {
			os << "Monitor: " << md.name.c_str() << " (" << md.width << "x" << md.height << ") at (" << md.x << "," << md.y << ")";
			if (md.isPrimary) os << " [PRIMARY]";
			return os;
		}
	};

	// Vsechny obrazovky v poradi EnumDisplayMonitors (jmeno zarizeni typu
	// \\.\DISPLAY1, rozmer, poloha ve virtualni plose, isPrimary). Obrazovku,
	// o ktere Windows nic nevrati, vynecha. Nepotrebuje okno - hostitel z
	// ni vybira obrazovku pred build() (Host::selectMonitor). Alokuje.
	std::vector<MonitorData> getMonitorInfoList()
	{
		std::vector<MonitorData> monitors;

		auto callback = [](HMONITOR hMonitor, HDC hdc, LPRECT lprc, LPARAM data) -> BOOL {
			auto* list = reinterpret_cast<std::vector<MonitorData>*>(data);

			MONITORINFOEXW mi;
			mi.cbSize = sizeof(mi);

			if (GetMonitorInfoW(hMonitor, &mi)) {
				MonitorData d;
				d.handle = hMonitor;
				d.name = mi.szDevice;
				d.width = mi.rcMonitor.right - mi.rcMonitor.left;
				d.height = mi.rcMonitor.bottom - mi.rcMonitor.top;
				d.x = mi.rcMonitor.left;
				d.y = mi.rcMonitor.top;
				d.isPrimary = (mi.dwFlags & MONITORINFOF_PRIMARY);

				list->push_back(d);
			}
			return TRUE;
			};

		EnumDisplayMonitors(NULL, NULL, callback, reinterpret_cast<LPARAM>(&monitors));
		return monitors;
	}

	// presune okno hwnd (parametr, ne nutne toto) do leveho horniho rohu
	// obrazovky, rozmer necha
	void moveToMonitor(HWND hwnd, HMONITOR hMonitor) {
		MONITORINFO mi;
		mi.cbSize = sizeof(MONITORINFO);

		// Získáme informace o monitoru na základě jeho identifikátoru (handle)
		if (GetMonitorInfo(hMonitor, &mi)) {
			// mi.rcMonitor obsahuje souřadnice celého monitoru ve virtuální ploše
			SetWindowPos(hwnd, NULL,
				mi.rcMonitor.left,  // Toto definuje, na kterém monitoru okno skončí
				mi.rcMonitor.top,
				0, 0,
				SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
		}
	}

private:

	bool RegisterWindowClass(HINSTANCE hInstance);
	void handleMouseButton(Core::MouseButton button, bool pressed, LPARAM lParam);
	void lockMouse() noexcept;
	void unlockMouse() noexcept;
	void clipCursorToClient() const noexcept;
	LRESULT handleMessage(UINT msg, WPARAM wParam, LPARAM lParam);
	void setHwnd(HWND hwnd) { this->hwnd = hwnd; }
};

}