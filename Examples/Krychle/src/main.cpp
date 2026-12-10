// Rotujici krychle - druhe pouziti enginu vedle dema (backlog Engine-9).
//
// K cemu to je: engine dosud znal jedineho klienta, demo s autem, a rozhrani
// navrzene podle jedineho klienta se ohne podle nej. Krychle je nejmensi
// program, ktery engine pouziva stejnym zpusobem jako demo (vlakna hostitele,
// pevny krok logiky, interpolace mezi stavy), a ukazuje, co z toho engine nabizi
// hotove a co si klient musi napsat nebo obejit sam.
//
// Cely program je typ hry (CubeGame) a jedno volani Host::run. Okno, vlakna,
// smycku pevneho kroku, publikovani stavu a poradi ukonceni dela hostitel v
// enginu - od Engine-5; do te doby je krychle mela opsane z dema.
//
// ---------------------------------------------------------------------------
// CO SLO POUZIT TAK, JAK TO JE
// ---------------------------------------------------------------------------
//   - hostitel (Host::run<Device, Game>): okno a jeho udalosti, vyber
//     obrazovky, vlakna a jejich priority, smycka pevneho kroku,
//     publikovani stavu s casem kroku, vykreslovaci smycka s interpolaci,
//     poradi startu a ukonceni. Krychle k nemu doda typ hry a nastaveni okna
//   - stav klavesnice a mysi zmrazeny pro krok logiky (Core::Input):
//     klavesy, poloha kurzoru v okne a jeji posun mezi kroky, tlacitka
//   - uloziste assetu (Assets::ResourceManager) a MeshFactory
//   - draw list (Render::DrawList)
//   - matematika (Mtx4, Vec4, Quaternion) a kamera (Geometry::Camera)
//   - nastaveni prekladu: projekt zadne vlastni nema (Directory.Build.props)
//
// ---------------------------------------------------------------------------
// CO KRYCHLE MUSELA OBEJIT  (zadani pro dalsi polozky backlogu)
// ---------------------------------------------------------------------------
//  1. Titulek okna nema krychle v ruce. Jmeno aplikace jde zadat
//     (Host::Settings::title), ale vykreslovaci smycka do titulku jednou za
//     sekundu pise statistiky pevnym formatem, ve kterem pro nej neni misto,
//     takze "Krychle" je videt jen prvni sekundu. -> Engine-7.
//
//  2. Hlavicky enginu, ktere se neprelozi samy o sobe: DeviceDIB.h potrebuje
//     pred sebou WindowWin32.h a RenderTargetDescriptor.h (oboje prinese
//     Host.h, proto musi byt prvni). Dalsi takove jsou DeviceBase.h,
//     DeviceTargetBase.h, Viewport.h a TimeManager.h. -> Build-3.
//
//  3. Backend je napevno DIB. Demo ho voli makrem v App.h a cela cast buildu
//     pro CUDA je v GLibpp.vcxproj; priklad by ji musel opsat. -> Build-9.
//
//  4. DrawList je sablona nad typem zarizeni a kapacitou, takze je typ
//     zarizeni videt i v signature stavby draw listu a kapacitu musi hra
//     urcit pri prekladu. -> Engine-1.
//
//  5. Ktere .cpp enginu je potreba prelozit (Mtx4, Vec4, Mesh, MeshFactory,
//     WindowWin32, ControllerDirectInput), musi klient vedet a vypsat ve svem
//     projektu. ControllerDirectInput (herni volant, s knihovnami dinput8 a
//     dxguid) se preklada a linkuje, i kdyz ho krychle nepouziva - Host.h
//     drzi ovladani vlakna ovladace. -> Build-11.
//
// Pres vykreslovani z enginu se krychle stejne jako dema tyka Chyba-3:
// nepovedene vytvoreni nebo zmena velikosti targetu okna dnes ukonci proces.
//
// Ovladani: krychle se toci sama, dokud se poprve neklikne levym tlacitkem
// kamkoli do okna. Od te chvile ji otaci jen tazeni mysi s drzenym levym
// tlacitkem. ESC nebo zavreni okna ukonci program.

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <cstddef>
#include <exception>
#include <iostream>
#include <string>

// Host.h musi byt pred DeviceDIB.h (bod 2).
#include "Host.h"
#include "DeviceDIB.h"

#include "DrawCommand.h"
#include "DrawListSource.h"
#include "GameLogic.h"
#include "ResourceManager.h"
#include "MeshFactory.h"
#include "Camera.h"
#include "Mathematics.h"
#include "Mtx4.h"
#include "Vec4.h"
#include "Quaternion.h"
#include "Keymap.h"
#include "Input.h"

namespace {

    namespace Assets = GLibpp::Assets;
    namespace Core = GLibpp::Core;
    namespace Geometry = GLibpp::Geometry;
    namespace Host = GLibpp::Host;
    namespace Render = GLibpp::Render;

    // backend je dan pri prekladu (bod 3)
    using Device = Render::DeviceDIB;

    // Stav sveta: natoceni krychle a to, jestli ji uz prevzala mys.
    // Kopiruje se pri kazdem publikovani i interpolaci, proto zadna halda.
    struct CubeState {
        Quaternion orientation;

        // false = krychle se toci sama; true = uzivatel uz do okna kliknul a
        // krychli otaci jen tazenim mysi
        bool grabbed = false;

        // Stav mezi dvema kroky logiky. Skryty friend nalezeny pres ADL -
        // konvence interpolace enginu (viz Vec4.h); vola ho vykreslovani.
        friend CubeState Slerp(const CubeState& a, const CubeState& b, float t)
        {
            CubeState r;
            r.orientation = Slerp(a.orientation, b.orientation, t);
            r.grabbed = b.grabbed;
            return r;
        }
    };

    // Hra: typ, ktery se preda hostiteli. Co musi mit, rikaji koncepty
    // Host::GameLogic (setup, update) a Render::DrawListSource (State,
    // kDrawListCapacity, buildDrawList).
    struct CubeGame {

        using State = CubeState;

        // snimek krychle ma 9 commandu
        static constexpr size_t kDrawListCapacity = 16;

        // Co se kresli. Nastavi se v setup, tedy pred startem vykreslovani, a
        // pak uz se nemeni - proto nemusi cestovat ve stavu.
        Assets::MeshInstanceHandle cube = Assets::MESH_INSTANCE_HANDLE_INVALID;

        // Jednou pred startem vykreslovani: registrace assetu. Po navratu se
        // uloziste zmrazi a dalsi registraci neprijima.
        void setup(Host::SetupContext& context, CubeState& /*initial*/)
        {
            const Assets::MeshHandle mesh = context.resources.meshRegister(Geometry::MeshFactory::CreateCube(2.0f));
            cube = context.resources.meshInstanceRegister(mesh, Mtx4::Identity(), Render::Color(200, 120, 40), false);
        }

        // Jeden krok logiky (pevny krok step.dt sekund).
        // Dokud do okna nikdo nekliknul, toci se sama: dve ruzne rychlosti
        // kolem dvou os sveta, aby se prevalovala a ukazala vsechny steny.
        // Prvnim stiskem leveho tlacitka ji prevezme mys a otaci ji uz jen
        // tazeni: posun kurzoru doprava ji toci kolem svisle osy, posun dolu
        // kolem vodorovne - jako by se chytila za predni stenu.
        // Bezi soubezne s buildDrawList, proto je const: meni jen stav.
        void update(CubeState& state, Host::LogicStep& step) const
        {
            if (step.input.keyboard.wasPressed(Core::KeyMap::KEY_ESC)) step.requestQuit();

            const Core::Mouse& mouse = step.input.mouse;
            const bool pressedNow = mouse.wasPressed(Core::MouseButton::Left);
            if (pressedNow) state.grabbed = true;

            if (!state.grabbed)
            {
                constexpr float kSpinY = 0.9f; // rad/s
                constexpr float kSpinX = 0.5f; // rad/s

                state.orientation.rotateY(kSpinY * step.dt);
                state.orientation.rotateX(kSpinX * step.dt);
            }
            else if (mouse.isDown(Core::MouseButton::Left) && !pressedNow)
            {
                // V kroku, kdy tlacitko teprve stisklo, se posun nepocita:
                // obsahuje i pohyb z doby pred stiskem. Tazeni tak na zacatku
                // i na konci ztrati nejvys jeden krok pohybu (16 ms).
                constexpr float kRadiansPerPixel = 0.01f; // ~180 stupnu na 314 px

                // rotateX/rotateY otaceji kolem os SVETA; kamera se diva skoro
                // podel -Z, takze osy sveta X a Y jsou (priblizne) osy obrazovky
                state.orientation.rotateY(static_cast<float>(mouse.deltaX()) * kRadiansPerPixel);
                state.orientation.rotateX(static_cast<float>(mouse.deltaY()) * kRadiansPerPixel);
            }

            // skladani po krocich pomalu ztraci jednotkovou delku
            state.orientation.normalize();
        }

        // Jeden snimek: stav -> seznam commandu. Vola se na render vlakne;
        // cte jen svuj parametr a cube, ktere se po startu vlakna nemeni.
        void buildDrawList(Render::DrawList<Device, kDrawListCapacity>& out, const CubeState& state,
                           const Render::FrameInfo<Device>& frame) const
        {
            // kamera stoji, takze neni soucasti stavu
            const Geometry::Camera camera(
                Vec4(0.0f, 1.8f, 6.0f, 1.0f),   // odkud
                Vec4(0.0f, 0.0f, 0.0f, 1.0f),   // kam
                Vec4(0.0f, 1.0f, 0.0f, 0.0f),   // nahoru
                GLibpp::Math::deg2rad(45.0f), 0.1f, 50.0f);

            out.setFramebuffer(frame.framebuffer);
            out.setDepthbuffer(frame.depthbuffer);
            out.setView(camera.calculateViewMatrix());
            out.setProjection(Mtx4::Perspective(camera.fovRad, frame.viewport.computeAspectRatio(), camera.nearZ, camera.farZ));
            out.setViewport(frame.viewport);
            out.clear(Render::Color(24, 28, 40));

            const Mtx4 world = state.orientation.toMatrix();

            out.setShader(Render::FragmentShaderId::Lambert);
            out.drawMesh(world, cube);

            // osy vlastniho prostoru krychle, o kus delsi nez pul hrany, aby
            // vycnivaly ze sten; cary hloubku neresi, kresli se pres krychli
            out.drawAxis(Mtx4(world).scale(1.6f));
        }
    };

}

// Fatalni chyba (vyjimka z Host::run nebo z pripravy pred nim): na chybovy
// vystup a do okna se zpravou - konzole spustena z Pruzkumnika se pri konci
// hned zavre a samotny vypis by nikdo nevidel. Engine zadne UI nema, okno
// je vec aplikace (CLAUDE.md, "Errors and reporting"). Okno je modalni:
// program skonci az po jeho zavreni (i pri spusteni skriptem).
static int reportFatal(const char* what)
{
    std::cerr << "chyba: " << what << std::endl;

    // text vyjimky je UTF-8; neni-li (napr. std::system_error s textem
    // Windows v ANSI kodove strance), prevede se z ANSI
    auto widen = [what](UINT codePage, DWORD flags) {
        const int length = MultiByteToWideChar(codePage, flags, what, -1, nullptr, 0);
        std::wstring wide(length > 0 ? static_cast<size_t>(length) : 1, L'\0');
        if (length > 0) MultiByteToWideChar(codePage, flags, what, -1, wide.data(), length);
        wide.resize(wcslen(wide.c_str()));
        return wide;
    };
    std::wstring text = widen(CP_UTF8, MB_ERR_INVALID_CHARS);
    if (text.empty() && what[0] != '\0') text = widen(CP_ACP, 0);
    MessageBoxW(nullptr, text.c_str(), L"Krychle - chyba", MB_OK | MB_ICONERROR);
    return 1;
}

int main()
{
    try
    {
        CubeGame game;

        // okno 800 x 600 na nejmensi obrazovce (vychozi volba), logika 60 Hz
        Host::Settings settings;
        settings.width = 800;
        settings.height = 600;
        settings.title = "Krychle";

        Host::run<Device, CubeGame>(game, settings);
    }
    catch (const std::exception& error)
    {
        return reportFatal(error.what());
    }
    catch (...)
    {
        return reportFatal("neznama chyba (vyjimka, ktera neni std::exception)");
    }

    return 0;
}
