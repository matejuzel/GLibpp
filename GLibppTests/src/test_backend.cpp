// Backend DIB bez okna: cela cesta mesh -> pixely pres verejne rozhrani
// GuardedBackend (registrace meshe a textury, stav kresleni, drawMesh/drawAxis, clear).
//
// Backend o okne nevi (Present-2). Kresli se do barevneho a
// hloubkoveho targetu v pameti a pixely se ctou primo z nich.
//
// Kazda scena ma dva druhy kontrol (viz ReferenceImage.h):
//   1) VYPOCTENE z kontraktu - kde ma plocha na obrazovce lezet, jakou ma mit
//      barvu, co je videt pres co. Ty rikaji, ze obraz je SPRAVNE. Ocekavane
//      hodnoty pocita test vlastnim modelem promitani (project() nize), ne
//      kodem enginu.
//   2) REFERENCNI OBRAZEK - hlida, ze se obraz NEZMENIL. Zachyti i to, na co
//      vypoctene kontroly nemysli, ale spravnost sam nedokazuje.
//
// Aby obrazy vysly na bit stejne na kazdem stroji i v Debug a Release, sceny
// se vyhybaji funkcim, jejichz vysledek zavisi na verzi knihovny (sin, cos,
// tan): rotace jsou slozene z presnych konstant (trojuhelniky 3-4-5 a
// 7-24-25), projekcni matice je zadana rucne a z primitiv se pouzivaji jen
// ta bez goniometrie (krychle, icosphere, quad, teren). Zbyva scitani,
// nasobeni, deleni a odmocnina, ktere IEEE 754 urcuje presne.

#define NOMINMAX          // jinak makra min/max z windows.h rozbiji std::min/std::max
#include <windows.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <iterator>
#include <stdexcept>
#include <string>
#include <vector>

#include "RenderTargetDescriptor.h"
#include "Viewport.h"
#include "Color.h"
#include "DrawCommand.h"
#include "DrawListSubmit.h"
#include "Contract.h"
#include "Log.h"
#include "DrawingState.h"
#include "GuardedBackend.h"
#include "RenderTargetBase.h"
#include "ResourceManager.h"
#include "GuardedBackendDIB.h"
#include "MeshResidency.h"
#include "FrameStats.h"
#include "Renderer.h"     // triangleStatsText
#include "MeshFactory.h"
#include "TextureFactory.h"

#include "HeapOps.h"
#include "ReferenceImage.h"
#include "TestRunner.h"

using GLibpp::Assets::MeshHandle;
using GLibpp::Assets::MeshInstance;
using GLibpp::Assets::ResourceManager;
using GLibpp::Assets::TextureData;
using GLibpp::Assets::TextureHandle;
using GLibpp::Geometry::MeshData;
using GLibpp::Geometry::MeshFactory;
using GLibpp::Core::Color;
using GLibpp::Render::GuardedBackendDIB;
using GLibpp::Render::DrawList;
using GLibpp::Assets::FragmentShaderId;
using GLibpp::Render::MeshDrawItem;
using GLibpp::Render::RenderTargetDescriptor;
using GLibpp::Render::ShaderLambert;
using GLibppTests::Image;
using GLibppTests::check;
using GLibppTests::kRgbMask;

namespace
{

    constexpr uint32_t W = 320;
    constexpr uint32_t H = 240;

    constexpr Color kBackground(16, 24, 64);
    constexpr Color kOrange(200, 120, 40);
    constexpr Color kBlue(40, 90, 220);
    constexpr Color kGreen(60, 170, 80);
    constexpr Color kWhite(235, 235, 235);

    constexpr uint32_t rgb(const Color& c)
    {
        return c.toRGBA() & kRgbMask;
    }

    // ---- kamera a promitani ----
    //
    // Konvence enginu (CLAUDE.md): pravotocivy system, kamera se ve view space
    // diva po -Z, +Y je nahoru; NDC jako v OpenGL; na obrazovce roste y dolu
    // a pixel (x, y) ma stred v (x + 0.5, y + 0.5).
    //
    // Projekce je zadana rucne (stejny tvar jako Mtx4::Perspective, ale bez
    // volani tan): ohnisko 2 svisle (zorny uhel ~53 stupnu), pomer stran 4:3,
    // near 1, far 33. Vsechny prvky matice jsou presne zobrazitelna cisla.
    constexpr double kProjX = 1.5;
    constexpr double kProjY = 2.0;

    Mtx4 projection()
    {
        return Mtx4(
            1.5f, 0.0f, 0.0f, 0.0f,
            0.0f, 2.0f, 0.0f, 0.0f,
            0.0f, 0.0f, -1.0625f, -2.0625f,   // (far+near)/(near-far), 2*far*near/(near-far)
            0.0f, 0.0f, -1.0f, 0.0f);
    }

    // Tataz projekce s near 0.5 a far 32.5 pro sceny, ktere prochazeji near
    // rovinou. Vrchol vznikly orezem na near rovine ma w = near; pri near = 1
    // by tedy mel 1/w = 1 a chybejici perspektivni korekce by se neprojevila
    // (odhalila to umyslna chyba v mutace.ps1). S near 0.5 navic podlaha
    // presahne i bocni ochranne roviny orezu (x = +-32 w).
    Mtx4 projectionNearHalf()
    {
        return Mtx4(
            1.5f, 0.0f, 0.0f, 0.0f,
            0.0f, 2.0f, 0.0f, 0.0f,
            0.0f, 0.0f, -1.03125f, -1.015625f,
            0.0f, 0.0f, -1.0f, 0.0f);
    }

    struct P3
    {
        double x, y, z;
    };

    struct P2
    {
        double x, y;
    };

    // Model promitani v testu: bod ve view space -> spojite souradnice obrazovky.
    // Nezavisly na kodu enginu, vychazi jen z konvence vyse.
    P2 project(const P3& v)
    {
        const double w = -v.z;
        return { (kProjX * v.x / w * 0.5 + 0.5) * W,
                 (-(kProjY * v.y / w) * 0.5 + 0.5) * H };
    }

    int pixelOf(double coord)
    {
        return int(std::floor(coord));
    }

    // Rotace z presnych konstant: cos = 0.8, sin = 0.6 (uhel ~36.87 stupne)
    constexpr float kC = 0.8f;
    constexpr float kS = 0.6f;

    Mtx4 rotY()
    {
        return Mtx4(
            kC, 0.0f, kS, 0.0f,
            0.0f, 1.0f, 0.0f, 0.0f,
            -kS, 0.0f, kC, 0.0f,
            0.0f, 0.0f, 0.0f, 1.0f);
    }

    Mtx4 rotX()
    {
        return Mtx4(
            1.0f, 0.0f, 0.0f, 0.0f,
            0.0f, kC, -kS, 0.0f,
            0.0f, kS, kC, 0.0f,
            0.0f, 0.0f, 0.0f, 1.0f);
    }

    // tataz rotace rotX * rotY v modelu testu
    P3 rotXY(const P3& p)
    {
        const P3 a{ 0.8 * p.x + 0.6 * p.z, p.y, -0.6 * p.x + 0.8 * p.z };
        return { a.x, 0.8 * a.y - 0.6 * a.z, 0.6 * a.y + 0.8 * a.z };
    }

    // Polozeni plocheho utvaru z roviny XY (lic k +Z) na zem (lic k +Y):
    // (x, y, z) -> (x, z, -y). Je to rotateX(-90 stupnu), jen presne.
    Mtx4 layFlat()
    {
        return Mtx4(
            1.0f, 0.0f, 0.0f, 0.0f,
            0.0f, 0.0f, 1.0f, 0.0f,
            0.0f, -1.0f, 0.0f, 0.0f,
            0.0f, 0.0f, 0.0f, 1.0f);
    }

    // ---- jeviste: backend bez okna + barevny a hloubkovy target ----
    struct Stage
    {
        GuardedBackendDIB backend;
        ResourceManager resources;
        GuardedBackendDIB::TargetHandle color;
        GuardedBackendDIB::TargetHandle depth;
        GLibpp::Render::DrawingState drawingState;

        Stage()
        {
            color = backend.targetCreate(RenderTargetDescriptor::FramebufferRGBA32bit(W, H));
            depth = backend.targetCreate(RenderTargetDescriptor::Depthbuffer32F(W, H));
            drawingState = backend.createDrawingState();
            drawingState.framebufferHandle = color;
            drawingState.depthbufferHandle = depth;
            drawingState.setViewport({ 0, 0, W, H });
            drawingState.setProjection(projection());
            drawingState.setView(Mtx4::Identity());
            drawingState.clearColor = kBackground;
            backend.clear(drawingState);
        }

        // registrace stejnou cestou jako upload walk v Renderer::runLoop
        MeshHandle add(MeshData mesh)
        {
            const MeshHandle h = resources.meshRegister(std::move(mesh));
            backend.meshRegister(h, resources.meshGet(h));
            return h;
        }

        TextureHandle add(TextureData texture)
        {
            const TextureHandle h = resources.textureRegister(std::move(texture));
            backend.textureRegister(h, resources.textureGet(h));
            return h;
        }

        void clear()
        {
            backend.clear(drawingState);
        }

        void draw(MeshHandle h, const Mtx4& model, const Color& c, bool wire = false)
        {
            backend.drawMesh(drawingState, h, model, c, wire);
        }

        Image grab()
        {
            const uint32_t* fb = backend.targetGet(color).framebuffer;
            Image img;
            img.width = W;
            img.height = H;
            img.pixels.resize(size_t(W) * H);
            for (size_t i = 0; i < img.pixels.size(); ++i)
            {
                img.pixels[i] = fb[i] & kRgbMask;
            }
            return img;
        }

        // pixel je zakryty geometrii = hloubka uz neni na hodnote po clear (far = 1)
        std::vector<uint8_t> coverage()
        {
            const std::vector<float>& d = backend.targetGet(depth).depthbuffer;
            std::vector<uint8_t> m(d.size());
            for (size_t i = 0; i < d.size(); ++i)
            {
                m[i] = d[i] < 1.0f ? 1 : 0;
            }
            return m;
        }
    };

    // ---- pomocne kontroly ----

    int channel(uint32_t p, int shift)
    {
        return int((p >> shift) & 0xFF);
    }

    // barva pixelu odpovida zakladni barve nasobene intenzitou (s toleranci na kanal)
    bool closeToScaled(uint32_t pixel, const Color& base, double intensity, double tolerance)
    {
        return std::fabs(channel(pixel, 16) - base.r * intensity) <= tolerance
            && std::fabs(channel(pixel, 8) - base.g * intensity) <= tolerance
            && std::fabs(channel(pixel, 0) - base.b * intensity) <= tolerance;
    }

    // Lambertova intenzita plochy s danou normalou ve view space. Svetlo sviti
    // od kamery (smer ke svetlu je +Z), plocha odvracena dostane jen ambient.
    double lambert(const P3& viewNormal)
    {
        const double facing = std::max(0.0, viewNormal.z);
        return ShaderLambert::kAmbient + facing * (ShaderLambert::kDiffuse - ShaderLambert::kAmbient);
    }

    // Pixely, jejichz STRED lezi v obdelniku [left, right) x [top, bottom) -
    // pravidlo pokryti rasterizeru (stred pixelu, leva a horni hrana patri dovnitr).
    // vcetne obou kraju
    struct PixelRect
    {
        int x0, y0, x1, y1;
    };

    PixelRect pixelsCoveredBy(double left, double top, double right, double bottom)
    {
        return { int(std::ceil(left - 0.5)), int(std::ceil(top - 0.5)),
                 int(std::ceil(right - 0.5)) - 1, int(std::ceil(bottom - 0.5)) - 1 };
    }

    bool inRect(const PixelRect& r, int x, int y)
    {
        return x >= r.x0 && x <= r.x1 && y >= r.y0 && y <= r.y1;
    }

    // Spocita pixely, ktere nesplnuji ocekavani: uvnitr obdelniku ma platit
    // inside(pixel), vsude jinde ma zustat pozadi.
    template <typename InsidePredicate>
    void checkRect(const Image& img, const PixelRect& r, InsidePredicate inside, const std::string& label)
    {
        int wrongInside = 0, wrongOutside = 0;
        for (int y = 0; y < int(H); ++y)
        {
            for (int x = 0; x < int(W); ++x)
            {
                const uint32_t p = img.at(x, y);
                if (inRect(r, x, y))
                {
                    if (!inside(p))
                    {
                        ++wrongInside;
                    }
                }
                else if (p != rgb(kBackground))
                {
                    ++wrongOutside;
                }
            }
        }

        const int expected = (r.x1 - r.x0 + 1) * (r.y1 - r.y0 + 1);
        check(wrongInside == 0, label + ": vsech " + std::to_string(expected)
            + " pixelu plochy ma ocekavanou barvu (spatne " + std::to_string(wrongInside) + ")");
        check(wrongOutside == 0, label + ": mimo plochu zustalo pozadi (spatne "
            + std::to_string(wrongOutside) + ")");
    }

    // Celni stena krychle o hrane 2 se stredem v (0, 0, -6): lezi v z = -5
    PixelRect frontFaceRect()
    {
        const P2 topLeft = project({ -1.0, 1.0, -5.0 });
        const P2 bottomRight = project({ 1.0, -1.0, -5.0 });
        return pixelsCoveredBy(topLeft.x, topLeft.y, bottomRight.x, bottomRight.y);
    }

    Mtx4 atDistance6()
    {
        return Mtx4::Translation(0.0f, 0.0f, -6.0f);
    }

    TextureData uniformTexture(const Color& c)
    {
        TextureData t;
        t.width = 4;
        t.height = 4;
        t.pixels.assign(16, c.toRGBA());
        return t;
    }

    // ---- 1) krychle celem ke kamere: poloha na obrazovce a osvetleni ----
    //
    // Retez, ktery driv zadny test neprochazel cely: poradi vrcholu meshe ->
    // plocha normala v backendu -> osvetleny pixel.
    void testFrontFacingCube()
    {
        Stage s;
        const MeshHandle cube = s.add(MeshFactory::CreateCube(2.0f));
        MeshData inverted = MeshFactory::CreateCube(2.0f);
        inverted.flipFaces();
        const MeshHandle cubeInverted = s.add(std::move(inverted));

        const PixelRect face = frontFaceRect();
        check(face.x0 == 112 && face.x1 == 207 && face.y0 == 72 && face.y1 == 167,
            "model promitani: celni stena krychle zabira pixely 112..207 x 72..167");

        // Lambert, lic ke kamere -> plna barva. Bocni steny jsou z osy pohledu
        // schovane za celni (ubihaji ke stredu a jsou dal), takze obraz je
        // presne jeden ctverec.
        s.clear();
        s.draw(cube, atDistance6(), kOrange);
        checkRect(s.grab(), face, [](uint32_t p) { return p == rgb(kOrange); },
            "krychle celem ke kamere (Lambert, plne osvetlena)");

        // tataz krychle s obracenou orientaci: stena je ke kamere rubem -> jen ambient
        s.clear();
        s.draw(cubeInverted, atDistance6(), kOrange);
        checkRect(s.grab(), face,
            [](uint32_t p) { return closeToScaled(p, kOrange, ShaderLambert::kAmbient, 1.0); },
            "krychle s obracenou orientaci (Lambert, jen ambient)");

        // ambientni podlaha ze stavu kresleni (SetLight) dojde az do shaderu
        s.drawingState.lightAmbient = GLibpp::Render::lightGray(0.5f);
        s.drawingState.lightDiffuse = GLibpp::Render::lightGray(1.0f - 0.5f);
        s.clear();
        s.draw(cubeInverted, atDistance6(), kOrange);
        checkRect(s.grab(), face,
            [](uint32_t p) { return closeToScaled(p, kOrange, 0.5f, 1.0); },
            "krychle s obracenou orientaci (Lambert, ambient 0,5 ze stavu kresleni)");
        s.drawingState.lightAmbient = GLibpp::Render::lightGray(ShaderLambert::kAmbient);
        s.drawingState.lightDiffuse = GLibpp::Render::lightGray(1.0f - ShaderLambert::kAmbient);

        // TexturedLit: textura nasobena stejnou intenzitou. Krychle nema UV,
        // takze vzorkuje jediny bod textury - proto jednobarevna textura.
        const TextureHandle tex = s.add(uniformTexture(kBlue));
        s.drawingState.fragmentShader = FragmentShaderId::TexturedLit;
        s.drawingState.texture = tex;

        s.clear();
        s.draw(cube, atDistance6(), kOrange);
        checkRect(s.grab(), face, [](uint32_t p) { return p == rgb(kBlue); },
            "krychle celem ke kamere (TexturedLit, plna barva textury)");

        s.clear();
        s.draw(cubeInverted, atDistance6(), kOrange);
        checkRect(s.grab(), face,
            [](uint32_t p) { return closeToScaled(p, kBlue, ShaderLambert::kAmbient, 2.0); },
            "krychle s obracenou orientaci (TexturedLit, jen ambient)");

        s.drawingState.lightAmbient = GLibpp::Render::lightGray(0.5f);
        s.drawingState.lightDiffuse = GLibpp::Render::lightGray(1.0f - 0.5f);
        s.clear();
        s.draw(cubeInverted, atDistance6(), kOrange);
        checkRect(s.grab(), face,
            [](uint32_t p) { return closeToScaled(p, kBlue, 0.5f, 2.0); },
            "krychle s obracenou orientaci (TexturedLit, ambient 0,5 ze stavu kresleni)");
        s.drawingState.lightAmbient = GLibpp::Render::lightGray(ShaderLambert::kAmbient);
        s.drawingState.lightDiffuse = GLibpp::Render::lightGray(1.0f - ShaderLambert::kAmbient);
    }

    // ---- 2) natocena krychle: tri steny, kazda jinak osvetlena ----
    Mtx4 rotatedCubeModel()
    {
        return atDistance6() * rotX() * rotY();
    }

    // Rotace je tu rozdelena mezi kameru a model (view = posun * rotX, model
    // = rotY), aby vypoctene kontroly prochazely i view matici: normala pro
    // osvetleni i poloha na obrazovce se maji pocitat z view * model, a to
    // v tomto poradi. Vysledna transformace je stejna jako rotatedCubeModel().
    Image renderRotatedCube(Stage& s, MeshHandle cube)
    {
        s.drawingState.fragmentShader = FragmentShaderId::Lambert;
        s.drawingState.setView(atDistance6() * rotX());
        s.clear();
        s.draw(cube, rotY(), kOrange);
        s.drawingState.setView(Mtx4::Identity());
        return s.grab();
    }

    void testRotatedCube()
    {
        Stage s;
        const MeshHandle cube = s.add(MeshFactory::CreateCube(2.0f));
        const Image img = renderRotatedCube(s, cube);

        // Po rotaci jsou ke kamere privracene steny +Z, -X a +Y. Stred steny
        // lezi ve vzdalenosti 1 od stredu krychle ve smeru jeji normaly.
        struct Face
        {
            const char* name;
            P3 normal;
        };
        const Face faces[] = {
            { "+Z", { 0.0, 0.0, 1.0 } },
            { "-X", { -1.0, 0.0, 0.0 } },
            { "+Y", { 0.0, 1.0, 0.0 } },
        };

        uint32_t seen[3] = {};
        int index = 0;
        for (const Face& f : faces)
        {
            const P3 n = rotXY(f.normal);
            const P2 centre = project({ n.x, n.y, n.z - 6.0 });
            const uint32_t p = img.at(pixelOf(centre.x), pixelOf(centre.y));
            seen[index++] = p;
            check(closeToScaled(p, kOrange, lambert(n), 1.0),
                std::string("natocena krychle: stena ") + f.name + " ma intenzitu podle sve normaly ("
                + std::to_string(lambert(n)) + ")");
        }
        check(seen[0] != seen[1] && seen[1] != seen[2] && seen[0] != seen[2],
            "natocena krychle: tri viditelne steny maji tri ruzne odstiny");

        GLibppTests::checkReference("krychle", img);
    }

    // ---- 2b) svetlo ve svete (SetLight, Funkce-17): osvetleni nezavisi na kamere ----
    //
    // Natocena krychle se vykresli dvakrat s ruznou kamerou (jednou s
    // otocenim rotX, jednou bez nej). Svetlo je zadane ve svete, takze
    // stena musi mit v obou obrazech intenzitu podle sve SVETOVE normaly -
    // s vychozim svetlem od kamery by se lisila.
    P3 rotYOnly(const P3& p)
    {
        return { 0.8 * p.x + 0.6 * p.z, p.y, -0.6 * p.x + 0.8 * p.z };
    }

    void testWorldLight()
    {
        {
            // prevod do view space: vychozi stav, rotace, posun, nula a NaN
            GLibpp::Render::DrawingState c;
            float x = 0, y = 0, z = 0;
            c.lightDirectionView(x, y, z);
            check(x == 0.0f && y == 0.0f && z == 1.0f, "svetlo: bez SetLight sviti od kamery (0, 0, 1)");

            c.lightX = 0.0f;
            c.lightY = 3.0f;
            c.lightZ = 4.0f;
            c.lightDirectionView(x, y, z);
            check(std::fabs(x) < 1e-6f && std::fabs(y - 0.6f) < 1e-6f && std::fabs(z - 0.8f) < 1e-6f,
                "svetlo: s jednotkovou view je smer stejny, jen normalizovany (0, 0.6, 0.8)");

            c.lightX = 0.0f;
            c.lightY = 1.0f;
            c.lightZ = 0.0f;
            c.setView(Mtx4::Translation(5.0f, -7.0f, 11.0f) * rotX());
            c.lightDirectionView(x, y, z);
            // rotX: y' = 0.8 y - 0.6 z, z' = 0.6 y + 0.8 z -> (0, 0.8, 0.6); posun smer nemeni
            check(std::fabs(x) < 1e-6f && std::fabs(y - 0.8f) < 1e-6f && std::fabs(z - 0.6f) < 1e-6f,
                "svetlo: otoci se rotaci view matice, posun kamery smer nemeni");

            c.setView(Mtx4::Identity());
            c.lightX = 3e30f;
            c.lightY = 4e30f;
            c.lightZ = 0.0f;
            c.lightDirectionView(x, y, z);
            check(std::fabs(x - 0.6f) < 1e-6f && std::fabs(y - 0.8f) < 1e-6f && z == 0.0f,
                "svetlo: velmi dlouhy vektor se normalizuje (kvadrat nepretece)");
            c.lightX = 3e-30f;
            c.lightY = 4e-30f;
            c.lightDirectionView(x, y, z);
            check(std::fabs(x - 0.6f) < 1e-6f && std::fabs(y - 0.8f) < 1e-6f && z == 0.0f,
                "svetlo: velmi kratky nenulovy vektor se normalizuje (neni to nula)");

            c.lightX = 0.0f;
            c.lightY = 0.0f;
            c.lightZ = 0.0f;
            c.lightDirectionView(x, y, z);
            check(x == 0.0f && y == 0.0f && z == 1.0f, "svetlo: nulovy vektor = zpet svetlo od kamery");

            c.lightX = NAN;
            c.lightDirectionView(x, y, z);
            check(x == 0.0f && y == 0.0f && z == 1.0f, "svetlo: neplatny vektor (NaN) = svetlo od kamery");
            c.lightX = INFINITY;
            c.lightDirectionView(x, y, z);
            check(x == 0.0f && y == 0.0f && z == 1.0f, "svetlo: nekonecny vektor = svetlo od kamery");
        }

        Stage s;
        const MeshHandle cube = s.add(MeshFactory::CreateCube(2.0f));
        s.drawingState.fragmentShader = FragmentShaderId::Lambert;
        s.drawingState.lightX = 0.6f;
        s.drawingState.lightY = 0.8f;
        s.drawingState.lightZ = 0.0f;   // ke svetlu ve svete

        // svetova normala steny +Z po rotY a jeji intenzita
        const P3 n = rotYOnly({ 0.0, 0.0, 1.0 });
        const double expected = ShaderLambert::kAmbient
            + std::max(0.0, n.x * 0.6 + n.y * 0.8) * (ShaderLambert::kDiffuse - ShaderLambert::kAmbient);

        // kamera s rotX
        s.drawingState.setView(atDistance6() * rotX());
        s.clear();
        s.draw(cube, rotY(), kOrange);
        const P3 nv = rotXY({ 0.0, 0.0, 1.0 });
        const P2 c1 = project({ nv.x, nv.y, nv.z - 6.0 });
        const uint32_t p1 = s.grab().at(pixelOf(c1.x), pixelOf(c1.y));

        // kamera bez rotX
        s.drawingState.setView(atDistance6());
        s.clear();
        s.draw(cube, rotY(), kOrange);
        const P2 c2 = project({ n.x, n.y, n.z - 6.0 });
        const uint32_t p2 = s.grab().at(pixelOf(c2.x), pixelOf(c2.y));

        check(closeToScaled(p1, kOrange, expected, 1.0) && closeToScaled(p2, kOrange, expected, 1.0),
            "svetlo ve svete: stena +Z ma s obema kamerami intenzitu podle svetove normaly ("
            + std::to_string(expected) + ")");
        check(!closeToScaled(p1, kOrange, lambert(nv), 1.0),
            "svetlo ve svete: intenzita neni ta od kamery (svetlo se s kamerou netoci)");

        // TexturedLit pouziva totez svetlo
        const TextureHandle tex = s.add(uniformTexture(kBlue));
        s.drawingState.fragmentShader = FragmentShaderId::TexturedLit;
        s.drawingState.texture = tex;
        s.drawingState.setView(atDistance6() * rotX());
        s.clear();
        s.draw(cube, rotY(), kOrange);
        const uint32_t p3 = s.grab().at(pixelOf(c1.x), pixelOf(c1.y));
        check(closeToScaled(p3, kBlue, expected, 2.0), "svetlo ve svete: TexturedLit sviti stejnym svetlem");

        s.drawingState.setView(Mtx4::Identity());
    }

    // ---- 3) hloubka: o viditelnosti rozhoduje vzdalenost, ne poradi kresleni ----
    void testDepth()
    {
        Stage s;
        const MeshHandle cube = s.add(MeshFactory::CreateCube(2.0f));
        // koule o polomeru 1.3 prorusta stenami krychle (1 < 1.3 < odmocnina ze 2)
        const MeshHandle ball = s.add(MeshFactory::CreateIcosphere(1.3f, 2));

        // Pevna barva, nenatoceno: ve stredu obrazu je koule (jeji predni bod
        // je v z = -4.7, stena krychle az v -5); bod (0.9, 0.9) na celni stene
        // krychle lezi mimo obrys koule, tam je videt krychle.
        const P2 corner = project({ 0.9, 0.9, -5.0 });
        const int cx = pixelOf(corner.x), cy = pixelOf(corner.y);
        const int mx = int(W) / 2, my = int(H) / 2;

        s.drawingState.fragmentShader = FragmentShaderId::Solid;

        s.clear();
        s.draw(cube, atDistance6(), kOrange);
        s.draw(ball, atDistance6(), kBlue);
        const Image cubeFirst = s.grab();

        s.clear();
        s.draw(ball, atDistance6(), kBlue);
        s.draw(cube, atDistance6(), kOrange);
        const Image ballFirst = s.grab();

        check(cubeFirst.at(mx, my) == rgb(kBlue) && ballFirst.at(mx, my) == rgb(kBlue),
            "hloubka: uprostred je videt blizsi koule, at se kresli prvni nebo druha");
        check(cubeFirst.at(cx, cy) == rgb(kOrange) && ballFirst.at(cx, cy) == rgb(kOrange),
            "hloubka: v rohu steny, kam koule nedosahne, je videt krychle");
        check(cubeFirst.pixels == ballFirst.pixels,
            "hloubka: obraz nezavisi na poradi kresleni (pevna barva)");

        // bez hloubkoveho bufferu rozhoduje poradi: posledni kresleny vyhrava
        const GuardedBackendDIB::TargetHandle keptDepth = s.drawingState.depthbufferHandle;
        s.drawingState.depthbufferHandle = GuardedBackendDIB::TARGET_INVALID;

        s.clear();
        s.draw(ball, atDistance6(), kBlue);
        s.draw(cube, atDistance6(), kOrange);
        check(s.grab().at(mx, my) == rgb(kOrange),
            "bez hloubkoveho bufferu: pozdeji kreslena krychle prekryje blizsi kouli");

        s.clear();
        s.draw(cube, atDistance6(), kOrange);
        s.draw(ball, atDistance6(), kBlue);
        check(s.grab().at(mx, my) == rgb(kBlue),
            "bez hloubkoveho bufferu: pozdeji kreslena koule prekryje krychli");

        s.drawingState.depthbufferHandle = keptDepth;

        // referencni scena: tataz dvojice natocena a osvetlena, v obou poradich
        const Mtx4 model = rotatedCubeModel();
        s.drawingState.fragmentShader = FragmentShaderId::Lambert;

        s.clear();
        s.draw(cube, model, kOrange);
        s.draw(ball, model, kBlue);
        const Image litA = s.grab();

        s.clear();
        s.draw(ball, model, kBlue);
        s.draw(cube, model, kOrange);
        const Image litB = s.grab();

        check(litA.pixels == litB.pixels,
            "hloubka: obraz nezavisi na poradi kresleni (osvetlena natocena scena)");

        GLibppTests::checkReference("hloubka", litA);
    }

    // ---- 4) podlaha pres near rovinu: orezani a perspektivne spravne UV ----

    // textura 8x8, kazdy texel ma jinou barvu (cervena nese sloupec, zelena
    // radek, modra dela sachovnici pro lidske oko)
    constexpr uint32_t kCodedSize = 8;

    uint32_t codedTexel(uint32_t tx, uint32_t ty)
    {
        const uint32_t r = 40u + tx * 24u;
        const uint32_t g = 40u + ty * 24u;
        const uint32_t b = ((tx + ty) & 1u) ? 220u : 60u;
        return (r << 16) | (g << 8) | b;
    }

    TextureData codedTexture()
    {
        TextureData t;
        t.width = kCodedSize;
        t.height = kCodedSize;
        t.pixels.resize(size_t(kCodedSize) * kCodedSize);
        for (uint32_t y = 0; y < kCodedSize; ++y)
        {
            for (uint32_t x = 0; x < kCodedSize; ++x)
            {
                t.pixels[size_t(y) * kCodedSize + x] = 0xFF000000u | codedTexel(x, y);
            }
        }
        return t;
    }

    void testFloor()
    {
        Stage s;

        // krychle se registruje PRED podlahou, aby UV podlahy nelezela na
        // zacatku poli backendu (chyba v posunu by se jinak neprojevila)
        const MeshHandle cube = s.add(MeshFactory::CreateCube(2.0f));

        // Podlaha 40 x 40 ve vysce y = -1, kamera v pocatku. Saha od z = -20
        // az po z = +20, tedy daleko ZA kameru: oba trojuhelniky protinaji
        // near rovinu a bez orezani by zmizely cele.
        constexpr double kFloorSize = 40.0;
        const MeshHandle floor = s.add(MeshFactory::CreateQuad(float(kFloorSize)));
        const TextureHandle tex = s.add(codedTexture());
        const Mtx4 floorModel = Mtx4::Translation(0.0f, -1.0f, 0.0f) * layFlat();

        s.drawingState.setProjection(projectionNearHalf());
        s.drawingState.fragmentShader = FragmentShaderId::Textured;   // nearest: presne barvy texelu
        s.drawingState.texture = tex;
        s.clear();
        s.draw(floor, floorModel, kWhite);
        const Image img = s.grab();

        // Vzdalena hrana (z = -20) se promita na vodorovnou primku; podlaha je
        // tam sirsi nez obraz, takze pod ni je pokryty kazdy pixel a nad ni zadny.
        const double horizon = project({ 0.0, -1.0, -20.0 }).y;
        const int firstRow = int(std::ceil(horizon - 0.5));
        check(firstRow == 132, "model promitani: vzdalena hrana podlahy lezi na radku 132");

        int holes = 0, spills = 0;
        for (int y = 0; y < int(H); ++y)
        {
            for (int x = 0; x < int(W); ++x)
            {
                const bool covered = img.at(x, y) != rgb(kBackground);
                if (y >= firstRow && !covered)
                {
                    ++holes;
                }
                if (y < firstRow && covered)
                {
                    ++spills;
                }
            }
        }
        check(holes == 0, "podlaha pres near rovinu: pod vzdalenou hranou neni dira (der "
            + std::to_string(holes) + ")");
        check(spills == 0, "podlaha pres near rovinu: nad vzdalenou hranou zustalo pozadi (pixelu navic "
            + std::to_string(spills) + ")");

        // UV: paprsek stredem pixelu protne rovinu y = -1; z bodu dopadu plyne
        // texel, ktery tam ma byt. Pixely tesne u hranice dvou texelu se
        // preskakuji (o tech rozhoduje zaokrouhleni, ne spravnost).
        int checkedPixels = 0, wrongTexels = 0;
        for (int y = firstRow; y < int(H); y += 3)
        {
            for (int x = 1; x < int(W); x += 5)
            {
                const double ndcX = (x + 0.5) / (W * 0.5) - 1.0;
                const double ndcY = 1.0 - (y + 0.5) / (H * 0.5);
                const double dirX = ndcX / kProjX;
                const double dirY = ndcY / kProjY;       // smer paprsku (dirX, dirY, -1)
                const double t = -1.0 / dirY;            // dopad na y = -1
                const double worldX = dirX * t;
                const double worldZ = -t;

                // quad lezi v XY, layFlat ho poklada (x, y) -> (x, -z):
                // mesh.x = worldX, mesh.y = -worldZ; UV quadu: u = x/size + 0.5, v = 0.5 - y/size
                const double u = worldX / kFloorSize + 0.5;
                const double v = 0.5 - (-worldZ) / kFloorSize;

                const double fu = u * kCodedSize, fv = v * kCodedSize;
                const double du = fu - std::floor(fu), dv = fv - std::floor(fv);
                if (du < 0.03 || du > 0.97 || dv < 0.03 || dv > 0.97)
                {
                    continue;
                }

                ++checkedPixels;
                if (img.at(x, y) != codedTexel(uint32_t(fu), uint32_t(fv)))
                {
                    ++wrongTexels;
                }
            }
        }
        check(checkedPixels > 1500, "podlaha: kontrola UV prosla dost pixelu ("
            + std::to_string(checkedPixels) + ")");
        check(wrongTexels == 0, "podlaha pres near rovinu: kazdy kontrolovany pixel ukazuje texel, "
            "ktery tam podle perspektivy patri (spatne " + std::to_string(wrongTexels) + ")");

        // referencni obraz: na podlahu se postavi osvetlena krychle
        s.drawingState.fragmentShader = FragmentShaderId::Lambert;
        s.draw(cube, Mtx4::Translation(-2.5f, 0.0f, -8.0f) * rotY(), kOrange);
        GLibppTests::checkReference("podlaha", s.grab());
    }

    // ---- 4b) stena pres near rovinu: rez je videt na obrazovce ----
    //
    // U podlahy i terenu lezi rez near rovinou mimo obraz. Tady je videt:
    // svisla stena v rovine x = -0.3 bezi podel smeru pohledu od z = +12.5 (za
    // kamerou) po z = -27.5. Na obrazovce zacina tam, kam se promita jeji rez
    // near rovinou (z = -0.5), a konci u sveho vzdaleneho okraje.
    void testWallThroughNearPlane()
    {
        Stage s;
        const MeshHandle wall = s.add(MeshFactory::CreateQuad(40.0f));

        // quad z roviny XY postaveny do roviny x = konst., lic k +X: (x, y, z) -> (z, y, -x)
        const Mtx4 stand(
            0.0f, 0.0f, 1.0f, 0.0f,
            0.0f, 1.0f, 0.0f, 0.0f,
            -1.0f, 0.0f, 0.0f, 0.0f,
            0.0f, 0.0f, 0.0f, 1.0f);

        s.drawingState.setProjection(projectionNearHalf());
        s.drawingState.fragmentShader = FragmentShaderId::Solid;
        s.clear();
        s.draw(wall, Mtx4::Translation(-0.3f, 0.0f, -7.5f) * stand, kGreen);

        const double cut = project({ -0.3, 0.0, -0.5 }).x;        // rez near rovinou
        const double farEnd = project({ -0.3, 0.0, -27.5 }).x;    // vzdaleny okraj steny
        const PixelRect expected = pixelsCoveredBy(cut, 0.0, farEnd, double(H));
        check(expected.x0 == 16 && expected.x1 == 156 && expected.y0 == 0 && expected.y1 == int(H) - 1,
            "model promitani: stena zabira sloupce 16..156 v cele vysce obrazu");

        checkRect(s.grab(), expected, [](uint32_t p) { return p == rgb(kGreen); },
            "stena pres near rovinu: zacina presne na rezu near rovinou a konci u vzdaleneho okraje");
    }

    // ---- 5) teren: texturovany, osvetleny, prochazi near rovinou ----
    void testTerrain()
    {
        Stage s;

        // 33 x 33 vrcholu po 2 jednotkach (rozloha 64 x 64), kopce do vysky 3,
        // uprostred rovny pruh vozovky sirky 6
        // rovny pruh (sirka 6, nabeh 6) podel stredu x = 32 - tvar sceny testu
        const auto strip = [](float x, float)
        {
            const float t = (std::fabs(x - 32.0f) - 3.0f) / 6.0f;
            return (t <= 0.0f) ? 0.0f : ((t >= 1.0f) ? 1.0f : t * t * (3.0f - 2.0f * t));
        };
        const MeshHandle terrain = s.add(MeshFactory::CreateGridHeightmap(33, 2.0f, 3.0f, 7u, 16.0f, strip));
        const TextureHandle tex = s.add(GLibpp::Assets::GenerateTerrainTexture(64, 64, 3u));

        // Kamera stoji 1.5 nad stredem vozovky a diva se podel ni, sklopena
        // o ~16 stupnu dolu (cos 0.96, sin 0.28). Teren saha 8 jednotek za ni.
        s.drawingState.setView(Mtx4(
            1.0f, 0.0f, 0.0f, 0.0f,
            0.0f, 0.96f, -0.28f, 0.0f,
            0.0f, 0.28f, 0.96f, 0.0f,
            0.0f, 0.0f, 0.0f, 1.0f));
        s.drawingState.setProjection(projectionNearHalf());
        s.drawingState.fragmentShader = FragmentShaderId::TexturedLit;
        s.drawingState.texture = tex;

        s.clear();
        s.draw(terrain, Mtx4::Translation(-32.0f, -1.5f, 8.0f) * layFlat(), kWhite);

        // Kamera je nad povrchem a teren je vyskove pole bez previsu: v kazdem
        // sloupci obrazu proto musi byt teren souvisly od dolniho okraje az po
        // svuj obrys proti obloze. Mezera = dira nebo prasklina mezi
        // trojuhelniky, vcetne tech, ktere prosly orezem (vejir z orezaneho
        // trojuhelniku musi navazat na neorezane sousedy).
        //
        // Co tahle kontrola NEHLIDA: kanonicke poradi koncovych bodu v
        // clipIntersect. Vrcholy vznikle na near rovine se tu promitaji daleko
        // pod obraz, takze hrana rezu neni videt (overeno: vypnuti toho poradi
        // obraz nezmeni). Bitovou shodu rezu sousedu hlida test_clipping.cpp,
        // polohu rezu na obrazovce testWallThroughNearPlane nize.
        //
        // Souvislost sloupce plati pro tuto scenu (mirne svahy); u sloupcu
        // mimo stred neni rovina sloupce svisla, protoze kamera je sklopena,
        // a hodne strmy teren by ji mohl porusit i bez chyby v enginu.
        const std::vector<uint8_t> covered = s.coverage();
        int brokenColumns = 0, emptyColumns = 0;
        size_t coveredPixels = 0;
        for (int x = 0; x < int(W); ++x)
        {
            if (!covered[size_t(H - 1) * W + x])
            {
                ++emptyColumns;
                continue;
            }
            bool sky = false;
            bool broken = false;
            for (int y = int(H) - 1; y >= 0; --y)
            {
                const bool c = covered[size_t(y) * W + x] != 0;
                if (c)
                {
                    ++coveredPixels;
                }
                if (!c)
                {
                    sky = true;
                }
                else if (sky)
                {
                    broken = true;   // teren nad kusem oblohy
                }
            }
            if (broken)
            {
                ++brokenColumns;
            }
        }
        check(emptyColumns == 0, "teren: dosahuje k dolnimu okraji v kazdem sloupci (prazdnych "
            + std::to_string(emptyColumns) + ")");
        check(brokenColumns == 0, "teren: v zadnem sloupci neni dira ani prasklina (porusenych "
            + std::to_string(brokenColumns) + ")");
        check(coveredPixels > size_t(W) * H / 3 && coveredPixels < size_t(W) * H,
            "teren: zabira rozumnou cast obrazu a zbyva obloha (" + std::to_string(coveredPixels) + " pixelu)");

        GLibppTests::checkReference("teren", s.grab());
    }

    // ---- 6) drateny model a osy: kresli se pres vsechno, hloubku ignoruji ----
    void testLines()
    {
        Stage s;
        const MeshHandle cube = s.add(MeshFactory::CreateCube(2.0f));
        const MeshHandle quad = s.add(MeshFactory::CreateQuad(2.0f));
        const MeshHandle ball = s.add(MeshFactory::CreateIcosphere(1.9f, 1));

        s.drawingState.fragmentShader = FragmentShaderId::Solid;

        // Osy lezi ZA krychli (pocatek v z = -8, krychle konci v z = -7), a
        // presto maji byt videt. Delka os 2: X (cervena) konci na (220, 120),
        // Y (zelena) na (160, 60), Z (modra) miri ke kamere a promita se do
        // jedineho bodu (160, 120).
        s.clear();
        s.draw(cube, atDistance6(), kOrange);
        s.backend.drawAxis(s.drawingState, Mtx4::Translation(0.0f, 0.0f, -8.0f) * Mtx4::Scaling(2.0f));
        Image img = s.grab();

        check(img.at(190, 120) == 0xFF0000u, "osy: osa X je cervena a je videt i za krychli");
        check(img.at(160, 90) == 0x00FF00u, "osy: osa Y je zelena a miri na obrazovce nahoru");
        // v pocatku se potkavaji vsechny tri osy; ktera z nich tam zustane
        // navrchu, je vec poradi kresleni uvnitr drawAxis a nikdo na ni nestoji
        const uint32_t origin = img.at(160, 120);
        check(origin == 0xFF0000u || origin == 0x00FF00u || origin == 0x0000FFu,
            "osy: pocatek ma barvu nektere z os (i ten lezi za krychli)");
        check(img.at(190, 121) == rgb(kOrange) && img.at(161, 90) == rgb(kOrange),
            "osy: cara je siroka jeden pixel, vedle ni zustava krychle");

        // Drateny ctverec za krychli (z = -8): rohy na (130..190, 90..150).
        // Kresli se jen obrys a uhlopricka, vnitrek zustava.
        s.clear();
        s.draw(cube, atDistance6(), kOrange);
        s.draw(quad, Mtx4::Translation(0.0f, 0.0f, -8.0f), kWhite, true);
        img = s.grab();

        check(img.at(160, 150) == rgb(kWhite) && img.at(130, 120) == rgb(kWhite),
            "drateny model: hrany jsou videt i za blizsi krychli (hloubku ignoruje)");
        check(img.at(160, 120) == rgb(kWhite), "drateny model: kresli se i uhlopricka trojuhelniku");
        check(img.at(150, 140) == rgb(kOrange) && img.at(175, 100) == rgb(kOrange),
            "drateny model: vnitrek trojuhelniku se nevyplnuje");

        // referencni scena: osvetlena krychle, kolem ni dratena koule a osy
        const Mtx4 model = rotatedCubeModel();
        s.drawingState.fragmentShader = FragmentShaderId::Lambert;
        s.clear();
        s.draw(cube, model, kOrange);
        s.draw(ball, model, kWhite, true);
        s.backend.drawAxis(s.drawingState, model * Mtx4::Scaling(2.4f));
        GLibppTests::checkReference("draty-a-osy", s.grab());
    }

    // ---- 7) viewport: kresli se do zadane casti targetu ----
    void testViewport()
    {
        Stage s;
        const MeshHandle cube = s.add(MeshFactory::CreateCube(2.0f));

        // pravy dolni ctvrtobraz: posun v obou osach, polovicni rozmery
        const double vx = W * 0.5, vy = H * 0.5, vw = W * 0.5, vh = H * 0.5;
        s.drawingState.setViewport({ W / 2, H / 2, W / 2, H / 2 });
        s.clear();
        s.draw(cube, atDistance6(), kOrange);

        // celni stena saha v NDC od -0.3 do 0.3 vodorovne a od -0.4 do 0.4 svisle
        const PixelRect face = pixelsCoveredBy(
            vx + (-0.3 * 0.5 + 0.5) * vw, vy + (-0.4 * 0.5 + 0.5) * vh,
            vx + (0.3 * 0.5 + 0.5) * vw, vy + (0.4 * 0.5 + 0.5) * vh);

        checkRect(s.grab(), face, [](uint32_t p) { return p == rgb(kOrange); },
            "viewport v pravem dolnim ctvrtobrazu: krychle lezi v nem, zbytek obrazu zustal prazdny");

        // Osy maji vlastni prepocet na obrazovku. Pocatek je ve stredu
        // viewportu (240, 180), X konci na (270, 180), Y na (240, 150).
        s.backend.drawAxis(s.drawingState, Mtx4::Translation(0.0f, 0.0f, -8.0f) * Mtx4::Scaling(2.0f));
        const Image img = s.grab();
        check(img.at(255, 180) == 0xFF0000u && img.at(240, 165) == 0x00FF00u,
            "viewport v pravem dolnim ctvrtobrazu: osy se kresli do nej");
    }

    // ---- 8) clear vraci target do vychoziho stavu ----
    void testClearAndReuse()
    {
        Stage fresh;
        const Image expected = renderRotatedCube(fresh, fresh.add(MeshFactory::CreateCube(2.0f)));

        Stage used;
        const MeshHandle cube = used.add(MeshFactory::CreateCube(2.0f));

        // nejdriv neco velkeho tesne pred kamerou: zaplni barvu i hloubku
        used.drawingState.fragmentShader = FragmentShaderId::Solid;
        used.draw(cube, Mtx4::Translation(0.0f, 0.0f, -2.5f), kGreen);
        const Image full = used.grab();
        check(std::all_of(full.pixels.begin(), full.pixels.end(), [](uint32_t p) { return p == rgb(kGreen); }),
            "clear: predpoklad - krychle tesne pred kamerou zaplni cely obraz");

        used.clear();
        const Image cleared = used.grab();
        check(std::all_of(cleared.pixels.begin(), cleared.pixels.end(),
            [](uint32_t p) { return p == rgb(kBackground); }),
            "clear: kazdy pixel ma barvu pozadi");
        const std::vector<uint8_t> covered = used.coverage();
        check(std::none_of(covered.begin(), covered.end(), [](uint8_t c) { return c != 0; }),
            "clear: hloubka je vsude zpet na nejvzdalenejsi hodnote");

        check(renderRotatedCube(used, cube).pixels == expected.pixels,
            "clear: scena nakreslena po clear je stejna jako na cistem backendu");
    }

    // ---- 9) neplatne handly se tise preskoci ----
    void testHandles()
    {
        Stage s;
        const MeshHandle second = s.add(MeshFactory::CreateIcosphere(1.3f, 1));

        // Handle na tentyz slot s jinou generaci (dnes ho vyrobi jen chyba,
        // meshe se neodebiraji): backend musi porovnat i generaci.
        const MeshHandle first{ second.index, second.generation + 1u };

        auto untouched = [&]()
        {
            const Image img = s.grab();
            return std::all_of(img.pixels.begin(), img.pixels.end(),
                [](uint32_t p) { return p == rgb(kBackground); });
        };

        s.clear();
        s.draw(first, atDistance6(), kOrange);
        check(untouched(), "handly: handle s cizi generaci na obsazenem slotu nic nenakresli");

        s.draw(GLibpp::Assets::MESH_HANDLE_INVALID, atDistance6(), kOrange);
        s.draw(MeshHandle{ second.index + 50u, 0u }, atDistance6(), kOrange);
        check(untouched(), "handly: neplatny a nikdy neregistrovany handle nic nenakresli");

        s.draw(second, atDistance6(), kOrange);
        check(!untouched(), "handly: platny handle na temze slotu kresli");
    }

    // ---- 9b) hloubkovy target navazany jako framebuffer (Chyba-17) ----
    // Pojistka backendu pod kontrolou draw listu (submitDrawList takovy target
    // nenavaze a nahlasi). Barvu nema kam zapsat: kresleni i clear barvy se preskoci jako u
    // neplatneho handlu (drive zapis pres nulovy ukazatel).
    void testDepthTargetAsFramebuffer()
    {
        Stage s;
        const MeshHandle cube = s.add(MeshFactory::CreateCube(2.0f));
        std::vector<float>& d = s.backend.targetGet(s.depth).depthbuffer;
        std::fill(d.begin(), d.end(), 0.25f);

        s.drawingState.framebufferHandle = s.depth;
        s.drawingState.depthbufferHandle = GLibpp::Render::TARGET_INVALID;
        s.draw(cube, atDistance6(), kOrange);
        s.draw(cube, atDistance6(), kOrange, true);
        s.backend.drawAxis(s.drawingState, atDistance6());
        s.clear();
        check(std::all_of(d.begin(), d.end(), [](float z) { return z == 0.25f; }),
            "hloubkovy target jako framebuffer: krychle, obrys, osy ani clear do nej nezapisou");

        s.drawingState.framebufferHandle = s.color;
        s.drawingState.depthbufferHandle = s.depth;
        s.clear();
        s.draw(cube, atDistance6(), kOrange);
        const Image img = s.grab();
        check(std::any_of(img.pixels.begin(), img.pixels.end(), [](uint32_t p) { return p != rgb(kBackground); }),
            "hloubkovy target jako framebuffer: backend potom kresli dal");
    }

    // ---- 9b2) hloubka jineho rozmeru nez barva ----
    // Kresli se, jako by navazana nebyla: test se nedela a nic se do ni nezapise.
    // Cela je na nejblizsi hodnote, takze s testem by nebylo videt nic. Druhy
    // rozmer ma stejny pocet pixelu, jen jinou sirku radku.
    void testDepthOfOtherSize()
    {
        Stage s;
        const MeshHandle cube = s.add(MeshFactory::CreateCube(2.0f));
        s.drawingState.depthbufferHandle = GLibpp::Render::TARGET_INVALID;
        s.draw(cube, atDistance6(), kOrange);
        const Image expected = s.grab();
        check(std::any_of(expected.pixels.begin(), expected.pixels.end(), [](uint32_t p) { return p != rgb(kBackground); }),
            "hloubka jineho rozmeru: predloha neni prazdna");

        const uint32_t sizes[2][2] = { { 2 * W, H }, { W / 2, 2 * H } };
        for (const auto& size : sizes)
        {
            s.clear();
            const auto other = s.backend.targetCreate(RenderTargetDescriptor::Depthbuffer32F(size[0], size[1]));
            std::vector<float>& d = s.backend.targetGet(other).depthbuffer;
            std::fill(d.begin(), d.end(), -1.0f);

            s.drawingState.depthbufferHandle = other;
            s.draw(cube, atDistance6(), kOrange);
            check(s.grab().pixels == expected.pixels, "hloubka jineho rozmeru: kresli se bez testu hloubky");
            check(std::all_of(d.begin(), d.end(), [](float z) { return z == -1.0f; }),
                "hloubka jineho rozmeru: nic se do ni nezapise");
            s.drawingState.depthbufferHandle = GLibpp::Render::TARGET_INVALID;
        }
    }

    // ---- 9b3) dynamicka textura se vzorkuje stejne jako staticka ----
    // Nema filtracni urovne, cte se primo jeji obraz; nejblizsi vzorek
    // (Textured) pouziva jen uroven 0, takze vysledek musi byt presne stejny.
    void testDynamicTextureSampling()
    {
        TextureData t;
        t.width = 8;
        t.height = 4;
        for (uint32_t i = 0; i < 32; ++i)
        {
            t.pixels.push_back(0xFF000000u | (i * 0x070503u + 0x101010u));
        }
        TextureData dynamic = t;
        dynamic.dynamic = true;

        MeshData quad;
        quad.positions = { Vec4(-2, -2, 0, 1), Vec4(2, -2, 0, 1), Vec4(2, 2, 0, 1), Vec4(-2, 2, 0, 1) };
        quad.uvs = { 0, 1, 1, 1, 1, 0, 0, 0 };
        quad.indices = { 0, 1, 2, 0, 2, 3 };

        Stage s;
        const MeshHandle h = s.add(std::move(quad));
        s.drawingState.fragmentShader = FragmentShaderId::Textured;
        s.drawingState.texture = s.add(std::move(t));
        s.draw(h, atDistance6(), kOrange);
        const Image expected = s.grab();
        check(expected.at(W / 2, H / 2) != rgb(kBackground) && expected.at(W / 2, H / 2) != rgb(kOrange),
            "dynamicka textura: predloha je otexturovana");

        s.clear();
        s.drawingState.texture = s.add(std::move(dynamic));
        s.draw(h, atDistance6(), kOrange);
        check(s.grab().pixels == expected.pixels, "dynamicka textura: vzorkuje se stejne jako staticka");
    }

    // ---- 9b4) alfa test (Material::alphaTest, AlphaTested.h) ----
    // Ctverec s texturou 2x1: levy texel nepruhledny (cerveny), pravy s alfou
    // 0 (zeleny). Za nim modra stena. S alfa testem musi byt v prave pulce
    // videt stena a v hloubce zustat jeji hloubka; bez nej zeleny texel.
    void testAlphaTest()
    {
        constexpr uint32_t kOpaqueRed = 0xFFE01010u;
        constexpr uint32_t kClearGreen = 0x0010E010u;   // alfa 0
        auto texture = [&]
        {
            TextureData t;
            t.width = 2;
            t.height = 1;
            t.pixels = { kOpaqueRed, kClearGreen };
            return t;
        };
        auto quad = [](float half)
        {
            MeshData q;
            q.positions = { Vec4(-half, -half, 0.0f, 1.0f), Vec4(half, -half, 0.0f, 1.0f), Vec4(half, half, 0.0f, 1.0f), Vec4(-half, half, 0.0f, 1.0f) };
            q.uvs = { 0, 1, 1, 1, 1, 0, 0, 0 };
            q.indices = { 0, 1, 2, 0, 2, 3 };
            return q;
        };
        const int left = int(W / 2 - W / 16), right = int(W / 2 + W / 16), y = int(H / 2);

        for (int withAlpha = 0; withAlpha < 2; ++withAlpha)
        {
            Stage s;
            const MeshHandle wall = s.add(quad(6.0f));
            const MeshHandle front = s.add(quad(2.0f));
            const TextureHandle tex = s.add(texture());

            s.drawingState.fragmentShader = FragmentShaderId::Solid;
            s.drawingState.alphaTest = false;
            s.drawingState.texture = GLibpp::Assets::TEXTURE_HANDLE_INVALID;
            s.draw(wall, Mtx4::Translation(0.0f, 0.0f, -10.0f), kBlue);
            const float wallDepth = s.backend.targetGet(s.depth).depthbuffer[size_t(y) * W + right];

            s.drawingState.fragmentShader = FragmentShaderId::Textured;   // nejblizsi texel, presne barvy
            s.drawingState.texture = tex;
            s.drawingState.alphaTest = withAlpha != 0;
            s.draw(front, atDistance6(), kOrange);

            const Image img = s.grab();
            const float rightDepth = s.backend.targetGet(s.depth).depthbuffer[size_t(y) * W + right];
            check(img.at(left, y) == (kOpaqueRed & kRgbMask),
                withAlpha ? "alfa test: nepruhledny texel se nakresli" : "bez alfa testu: nepruhledny texel se nakresli");
            if (withAlpha)
            {
                check(img.at(right, y) == rgb(kBlue), "alfa test: pruhledny texel se zahodi - je videt stena za nim");
                check(rightDepth == wallDepth, "alfa test: zahozeny pixel nezapise hloubku");
            }
            else
            {
                check(img.at(right, y) == (kClearGreen & kRgbMask) && rightDepth < wallDepth,
                    "bez alfa testu: pruhledny texel se kresli jako kazdy jiny (predpoklad testu)");
            }
        }

        // s mlhou: alfa test plati dal a obraz je zahaleny (tabulka mlha x alfa test)
        {
            auto scene = [&](bool withFront)
            {
                Stage s;
                s.drawingState.fogDensity = 0.05f;
                s.drawingState.fogColor = kWhite;
                const MeshHandle wall = s.add(quad(6.0f));
                const MeshHandle front = s.add(quad(2.0f));
                const TextureHandle tex = s.add(texture());
                s.drawingState.fragmentShader = FragmentShaderId::Solid;
                s.drawingState.texture = GLibpp::Assets::TEXTURE_HANDLE_INVALID;
                s.draw(wall, Mtx4::Translation(0.0f, 0.0f, -10.0f), kBlue);
                if (withFront)
                {
                    s.drawingState.fragmentShader = FragmentShaderId::Textured;
                    s.drawingState.texture = tex;
                    s.drawingState.alphaTest = true;
                    s.draw(front, atDistance6(), kOrange);
                }
                return s.grab();
            };
            const Image wallOnly = scene(false), both = scene(true);
            check(wallOnly.at(right, y) != rgb(kBlue), "alfa test s mlhou: predpoklad - mlha stenu zahali");
            check(both.at(right, y) == wallOnly.at(right, y), "alfa test s mlhou: pruhledny texel se zahodi i s mlhou");
            check(both.at(left, y) != (kOpaqueRed & kRgbMask) && both.at(left, y) != wallOnly.at(left, y),
                "alfa test s mlhou: nepruhledny texel se nakresli a mlha ho zahali");
        }

        // bez textury alfa test nic nedela: plocha se kresli cela
        {
            Stage s;
            const MeshHandle front = s.add(quad(2.0f));
            s.drawingState.fragmentShader = FragmentShaderId::Solid;
            s.drawingState.texture = GLibpp::Assets::TEXTURE_HANDLE_INVALID;
            s.drawingState.alphaTest = true;
            s.draw(front, atDistance6(), kOrange);
            const Image img = s.grab();
            check(img.at(left, y) == rgb(kOrange) && img.at(right, y) == rgb(kOrange), "alfa test bez textury: kresli se vse");
        }
    }

    // ---- 9c) zmena dat meshe za behu (meshUpdate) ----
    // Prenesou se vrcholy; indexy ne - overily se pri registraci a vykreslovani
    // je uz nekontroluje, takze neplatny index se k nemu nesmi dostat.
    void testMeshUpdate()
    {
        Stage s;
        const MeshHandle quad = s.add(MeshFactory::CreateQuad(2.0f));
        s.draw(quad, atDistance6(), kOrange);
        const std::vector<uint8_t> before = s.coverage();

        MeshData& data = s.resources.meshGetDynamic(quad);
        for (Vec4& p : data.positions)
        {
            p.x += 1.0f;
        }
        data.indices[5] = data.indices[4];   // kdyby se prenesl, jeden trojuhelnik zmizi
        s.backend.meshUpdate(quad, data);
        s.clear();
        s.draw(quad, atDistance6(), kOrange);
        const std::vector<uint8_t> after = s.coverage();

        Stage reference;
        const MeshHandle moved = reference.add(MeshFactory::CreateQuad(2.0f).applyTransformation(Mtx4::Translation(1.0f, 0.0f, 0.0f)));
        reference.draw(moved, atDistance6(), kOrange);
        check(after != before && after == reference.coverage(),
            "meshUpdate: nove pozice se projevi, zmenene indexy ne");

        // jiny pocet vrcholu: preskoci se (zapsal by pres sousedni mesh)
        const MeshHandle neighbour = s.add(MeshFactory::CreateQuad(2.0f));
        for (Vec4& p : data.positions)
        {
            p.x += 1.0f;
        }
        data.positions.resize(8, Vec4(0.0f, 0.0f, 0.0f, 1.0f));
        s.backend.meshUpdate(quad, data);
        s.clear();
        s.draw(quad, atDistance6(), kOrange);
        const std::vector<uint8_t> same = s.coverage();
        data.positions.resize(3);
        s.backend.meshUpdate(quad, data);
        s.clear();
        s.draw(quad, atDistance6(), kOrange);
        const std::vector<uint8_t> sameAfterSmaller = s.coverage();
        s.clear();
        s.draw(neighbour, atDistance6(), kOrange);
        check(same == after && sameAfterSmaller == after && s.coverage() == before,
            "meshUpdate: mesh s jinym poctem vrcholu se preskoci a sousedni mesh zustane");
    }

    // ---- 9c2) geometrie meshu spolecna backendum (MeshResidency, Registr-4) ----
    // Rozlozeni poli je kontrakt: CUDA je kopiruje na GPU tak, jak jsou.
    void testMeshResidency()
    {
        using GLibpp::Geometry::MeshData;
        GLibpp::Render::MeshResidency r;
        const MeshHandle a{ 0, 0 }, b{ 1, 3 };
        const Vec4 p0(1, 0, 0, 1), p1(2, 0, 0, 1), p2(3, 0, 0, 1);

        r.add(a, MeshData{ { p0, p1, p2, p2 }, { 0, 1, 2, 2, 1, 3 }, {} });   // ctverec: offsety vrcholu a indexu se lisi
        r.add(b, MeshData{ { p2, p1, p0 }, { 2, 1, 0 }, { 1, 2, 3, 4, 5, 6 } });

        const auto* rb = r.find(b);
        check(rb && rb->vertexOffset == 4 && rb->vertexCount == 3 && rb->indexOffset == 6 && rb->indexCount == 3,
            "geometrie meshu: druhy mesh lezi za prvnim");
        check(r.uvs() == std::vector<float>{ 0, 0, 0, 0, 0, 0, 0, 0, 1, 2, 3, 4, 5, 6 },
            "geometrie meshu: mesh bez UV dostane nuly, UV dalsiho lezi na dvojnasobku offsetu vrcholu");
        check(r.indices() == std::vector<uint32_t>{ 0, 1, 2, 2, 1, 3, 2, 1, 0 },
            "geometrie meshu: indexy zustavaji lokalni vuci meshi");
        check(r.find(MeshHandle{ 1, 2 }) == nullptr && r.find(MeshHandle{}) == nullptr,
            "geometrie meshu: zastaraly ani vychozi handle se nenajde");

        const auto* updated = r.update(b, MeshData{ { p0, p0, p0 }, { 0, 0, 0 }, { 9, 9, 9, 9, 9, 9 } });
        check(updated == r.find(b) && updated && r.positions()[4].x == 1.0f && r.positions()[6].x == 1.0f
            && r.uvs()[8] == 9.0f && r.uvs()[13] == 9.0f && r.uvs()[7] == 0.0f && r.positions()[3].x == 3.0f,
            "geometrie meshu: update prepise pozice a UV jen sveho meshe");
        check(r.indices() == std::vector<uint32_t>{ 0, 1, 2, 2, 1, 3, 2, 1, 0 }, "geometrie meshu: update indexy nemeni");
        check(r.update(MeshHandle{ 1, 2 }, MeshData{ { p2, p2, p2 }, {}, {} }) == nullptr
            && r.update(b, MeshData{ { p2 }, {}, {} }) == nullptr && r.positions()[4].x == 1.0f,
            "geometrie meshu: update se zastaralym handlem nebo jinym poctem vrcholu nic nezmeni");

        MeshData two{ { p0, p1, p2 }, { 0, 1, 2 }, {} };
        two.customCount = 2;
        two.custom = { 1, 2, 3, 4, 5, 6 };
        MeshData one = two;
        one.customCount = 1;
        one.custom = { 7, 8, 9 };
        const MeshHandle c{ 2, 0 }, d{ 3, 0 };
        r.add(c, two);
        r.add(d, one);
        check(r.find(a)->customCount == 0 && r.find(d)->customOffset == 6 && r.find(d)->customCount == 1
            && r.custom() == std::vector<float>{ 1, 2, 3, 4, 5, 6, 7, 8, 9 },
            "geometrie meshu: vlastni hodnoty maji jen meshe, ktere s nimi prisly");
        r.update(c, one);
        const bool kept = r.custom()[0] == 1.0f && r.custom()[6] == 7.0f;
        one.custom = { 10, 11, 12 };
        r.update(d, one);
        check(kept && r.custom() == std::vector<float>{ 1, 2, 3, 4, 5, 6, 10, 11, 12 },
            "geometrie meshu: update prepise vlastni hodnoty jen pri stejnem poctu na vrchol");
    }

    // ---- 9c3) pracovni pole vrcholu pripravi uz nahrani meshe (Chyba-29) ----
    void testFirstDrawNoHeap()
    {
        Stage s;
        const MeshHandle big = s.add(MeshFactory::CreateIcosphere(1.0f, 3));
        const MeshHandle quad = s.add(MeshFactory::CreateQuad(2.0f));   // mensi mesh pole nezmensi
        long ops = -1;
        {
            GLibppTests::HeapOpsScope heap;
            s.draw(quad, atDistance6(), kOrange);
            s.draw(big, atDistance6(), kOrange);
            ops = heap.ops();
        }
        const std::vector<uint8_t> m = s.coverage();
        check(ops == 0 && std::any_of(m.begin(), m.end(), [](uint8_t c) { return c != 0; }),
            "prvni kresleni meshe na halde nic nealokuje");
    }

    // ---- 9d) mesh rozbity mezi registraci a nahranim (Registr-1) ----
    void testInvalidMeshUpload()
    {
        GLibpp::Core::ScopedContractAssertsOff releaseBehaviour;
        Stage s;
        const MeshHandle h = s.resources.meshRegister(MeshFactory::CreateQuad(2.0f));
        s.resources.meshGetDynamic(h).indices[5] = 4u;   // prvni index za vrcholy
        GLibpp::Core::LogRecord r;
        while (GLibpp::Core::Log::buffer().pop(r)) {}
        s.backend.meshRegister(h, s.resources.meshGet(h));
        int reports = 0;
        while (GLibpp::Core::Log::buffer().pop(r))
        {
            if (r.level == GLibpp::Core::LogLevel::Error && std::string(r.text).find("neplatna data") != std::string::npos)
            {
                ++reports;
            }
        }
        check(reports == 1, "mesh s neplatnymi daty se pri nahrani nahlasi");
        s.draw(h, atDistance6(), kOrange);
        const std::vector<uint8_t> m = s.coverage();
        check(std::all_of(m.begin(), m.end(), [](uint8_t c) { return c == 0; }),
            "mesh s neplatnymi daty se do backendu nenahraje a nekresli");

        const MeshHandle good = s.add(MeshFactory::CreateQuad(2.0f));
        s.draw(good, atDistance6(), kOrange);
        check(s.coverage() != m, "po odmitnutem meshi se dalsi mesh nahraje a kresli");
    }

    // ---- 10) kopie na konci snimku: barva a hloubka jako odstiny sedi ----
    void testCapture()
    {
        Stage s;
        const MeshHandle cube = s.add(MeshFactory::CreateCube(2.0f));

        auto captureTarget = [&]()
        {
            TextureData t;
            t.width = W;
            t.height = H;
            t.pixels.assign(size_t(W) * H, 0u);
            t.dynamic = true;   // obsah plni backend, ne soubor
            return s.backend.textureTargetGet(s.add(std::move(t)));
        };
        const GuardedBackendDIB::TargetHandle colorCopy = captureTarget();
        const GuardedBackendDIB::TargetHandle depthCopy = captureTarget();
        check(!(colorCopy == GuardedBackendDIB::TARGET_INVALID) && !(depthCopy == GuardedBackendDIB::TARGET_INVALID),
            "kopie snimku: textura ma v backendu svuj target");

        // blizsi krychle uprostred, vzdalenejsi vpravo (celni steny v z = -5 a z = -11)
        s.draw(cube, atDistance6(), kOrange);
        s.draw(cube, Mtx4::Translation(3.0f, 0.0f, -12.0f), kBlue);

        // obraz se zapamatuje PRED kopii: kopie opacnym smerem by obraz
        // prepsala prazdnou texturou a oba targety by se pak shodovaly take
        const Image before = s.grab();
        s.backend.targetCopyColor(s.color, colorCopy);

        const uint32_t* copied = s.backend.targetGet(colorCopy).framebuffer;
        size_t differing = 0;
        for (size_t i = 0; i < before.pixels.size(); ++i)
        {
            if ((copied[i] & kRgbMask) != before.pixels[i])
            {
                ++differing;
            }
        }
        check(differing == 0, "kopie snimku: barevna kopie je shodna s obrazem pred kopii (lisi se "
            + std::to_string(differing) + " pixelu)");
        check(s.grab().pixels == before.pixels, "kopie snimku: zdrojovy obraz kopie nezmenila");

        s.backend.targetCopyDepthGray(s.depth, depthCopy);
        const uint32_t* gray = s.backend.targetGet(depthCopy).framebuffer;
        auto grayAt = [&](int x, int y) { return gray[size_t(y) * W + x]; };

        const uint32_t nearGray = grayAt(160, 120);
        const uint32_t farGray = grayAt(230, 120);
        check((grayAt(5, 5) & kRgbMask) == 0u, "kopie hloubky: pozadi je cerne");
        check(channel(nearGray, 16) == channel(nearGray, 8) && channel(nearGray, 8) == channel(nearGray, 0),
            "kopie hloubky: vystup je odstin sedi");
        check(channel(nearGray, 0) > channel(farGray, 0) && channel(farGray, 0) > 0,
            "kopie hloubky: blizsi plocha je svetlejsi nez vzdalenejsi a ta svetlejsi nez pozadi");
    }

    // ---- 11) davka pres skutecny backend da stejny obraz jako jednotlive drawy ----
    void testBatching()
    {
        Stage s;
        const MeshHandle cube = s.add(MeshFactory::CreateCube(1.6f));
        const MeshHandle ball = s.add(MeshFactory::CreateIcosphere(1.0f, 1));

        // pet krychli ruznych barev, ktere se navzajem prekryvaji, a koule
        struct Item
        {
            float x, y, z;
            Color color;
        };
        const Item items[] = {
            { -1.8f, 0.4f, -7.0f, kOrange },
            { -0.6f, -0.5f, -6.0f, kBlue },
            { 0.5f, 0.6f, -8.0f, kGreen },
            { 1.4f, -0.2f, -6.5f, kWhite },
            { 0.0f, 0.0f, -9.0f, Color(180, 60, 160) },
        };

        MeshInstance instances[std::size(items)];
        Mtx4 worlds[std::size(items)];
        for (size_t i = 0; i < std::size(items); ++i)
        {
            instances[i] = MeshInstance{ cube, rotY(), items[i].color };
            worlds[i] = Mtx4::Translation(items[i].x, items[i].y, items[i].z) * rotX();
        }
        const MeshInstance ballInstance = MeshInstance{ ball, Mtx4::Identity(), kBlue };
        const Mtx4 ballWorld = Mtx4::Translation(0.3f, 0.1f, -6.2f);

        using List = DrawList;
        MeshDrawItem arena[8];

        GLibpp::Render::SubmitState reports;
        auto play = [&](const List& list)
        {
            GLibpp::Render::submitDrawList(s.backend, s.drawingState, list.begin(), list.end(),
                                           s.resources, arena, std::size(arena), reports);
            return s.grab();
        };

        // a) krychle za sebou -> jedna davka
        List batched{ 32 };
        batched.clear(kBackground);
        for (size_t i = 0; i < std::size(items); ++i)
        {
            batched.drawMesh(worlds[i], instances[i]);
        }
        batched.drawMesh(ballWorld, ballInstance);
        const Image imgBatched = play(batched);

        // b) opacne poradi a mezi kazdymi dvema krychlemi zmena stavu -> nic se neslouci
        List single{ 32 };
        single.clear(kBackground);
        single.drawMesh(ballWorld, ballInstance);
        for (size_t i = std::size(items); i-- > 0;)
        {
            single.setLight(Vec4(0.0f, 0.0f, 0.0f, 0.0f));   // vychozi svetlo - obraz nemeni
            single.drawMesh(worlds[i], instances[i]);
        }
        const Image imgSingle = play(single);

        const size_t drawn = size_t(std::count_if(imgBatched.pixels.begin(), imgBatched.pixels.end(),
            [](uint32_t p) { return p != rgb(kBackground); }));
        check(drawn > 4000, "davka: scena neni prazdna (" + std::to_string(drawn) + " pixelu)");
        check(imgBatched.pixels == imgSingle.pixels,
            "davka: obraz je stejny jako pri kresleni po jednom v opacnem poradi");
    }

    // ---- 12) zachyceni obrazu commandy draw listu (CopyColor, CopyDepthGray) ----
    // Stejna vec jako v testu 10, ale cela cesta: command -> prehrani ->
    // backend -> pixely v texture. Textury maji na zacatku jiny rozmer nez
    // obraz, takze se overi i dorovnani rozmeru.
    void testCaptureCommands()
    {
        Stage s;
        const MeshHandle cube = s.add(MeshFactory::CreateCube(2.0f));
        const MeshInstance nearCube = MeshInstance{ cube, Mtx4::Identity(), kOrange };
        const MeshInstance farCube = MeshInstance{ cube, Mtx4::Identity(), kBlue };

        auto smallTexture = [&]()
        {
            TextureData t;
            t.width = 8;
            t.height = 8;
            t.pixels.assign(64, 0x00FF00FFu);
            t.dynamic = true;   // obsah plni backend, ne soubor
            return s.add(std::move(t));
        };
        const TextureHandle colorTexture = smallTexture();
        const TextureHandle depthTexture = smallTexture();

        using List = DrawList;
        MeshDrawItem arena[4];

        // spolecny zacatek: targety, pohled, clear a dve krychle (jako v testu 10)
        auto scene = [&](List& list)
        {
            list.setFramebuffer(s.color);
            list.setDepthbuffer(s.depth);
            list.setProjection(projection());
            list.setView(Mtx4::Identity());
            list.setViewport({ 0, 0, W, H });
            list.clear(kBackground);
            list.drawMesh(atDistance6(), nearCube);
            list.drawMesh(Mtx4::Translation(3.0f, 0.0f, -12.0f), farCube);
        };
        GLibpp::Render::SubmitState reports;
        auto play = [&](const List& list)
        {
            GLibpp::Render::submitDrawList(s.backend, s.drawingState, list.begin(), list.end(),
                                           s.resources, arena, std::size(arena), reports);
        };
        auto imageOf = [&](TextureHandle texture)
        {
            const auto& target = s.backend.targetGet(s.backend.textureTargetGet(texture));
            Image img;
            img.width = target.descriptor.width;
            img.height = target.descriptor.height;
            if (target.framebuffer)
            {
                img.pixels.resize(size_t(img.width) * img.height);
                for (size_t i = 0; i < img.pixels.size(); ++i)
                {
                    img.pixels[i] = target.framebuffer[i] & kRgbMask;
                }
            }
            return img;
        };

        // a) jen scena: tak ma zachyceny obraz vypadat
        List plain{ 32 };
        scene(plain);
        play(plain);
        const Image expected = s.grab();
        const size_t drawn = size_t(std::count_if(expected.pixels.begin(), expected.pixels.end(),
            [](uint32_t p) { return p != rgb(kBackground); }));
        check(drawn > 4000, "zachyceni commandem: scena neni prazdna (" + std::to_string(drawn) + " pixelu)");

        // b) scena, zachyceni a az POTOM osy pres obraz
        List captured{ 32 };
        scene(captured);
        captured.copyColor(colorTexture);
        captured.copyDepthGray(depthTexture);
        captured.drawAxis(atDistance6() * Mtx4::Scaling(1.6f));
        play(captured);

        const Image color = imageOf(colorTexture);
        check(color.width == W && color.height == H,
            "zachyceni commandem: obraz textury dostal rozmer framebufferu (" + std::to_string(color.width)
            + "x" + std::to_string(color.height) + ")");
        check(color.sameSize(expected) && color.pixels == expected.pixels,
            "zachyceni commandem: textura nese presne obraz sceny v miste commandu");
        check(s.grab().pixels != expected.pixels,
            "zachyceni commandem: co se nakreslilo az po commandu (osy), v texture neni, v obraze ano");

        const Image gray = imageOf(depthTexture);
        check(gray.width == W && gray.height == H, "zachyceni hloubky commandem: obraz textury dostal rozmer depth bufferu");
        if (gray.width == W && gray.height == H && !gray.pixels.empty())
        {
            const uint32_t nearGray = gray.at(160, 120);
            const uint32_t farGray = gray.at(230, 120);
            check(gray.at(5, 5) == 0u, "zachyceni hloubky commandem: pozadi je cerne");
            check(channel(nearGray, 0) > channel(farGray, 0) && channel(farGray, 0) > 0,
                "zachyceni hloubky commandem: blizsi krychle je svetlejsi nez vzdalenejsi a ta svetlejsi nez pozadi");
        }
        else
        {
            check(false, "zachyceni hloubky commandem: obraz textury nejde precist");
        }

        // c) po zmene velikosti framebufferu se textura dorovna pri dalsim zachyceni
        const uint32_t W2 = 160, H2 = 100;
        s.color = s.backend.targetResize(s.color, W2, H2);
        s.depth = s.backend.targetResize(s.depth, W2, H2);

        List resized{ 32 };
        resized.setFramebuffer(s.color);
        resized.setDepthbuffer(s.depth);
        resized.setViewport({ 0, 0, W2, H2 });
        resized.clear(kGreen);
        resized.copyColor(colorTexture);
        play(resized);

        const Image after = imageOf(colorTexture);
        const bool allGreen = !after.pixels.empty()
            && std::all_of(after.pixels.begin(), after.pixels.end(), [](uint32_t p) { return p == rgb(kGreen); });
        check(after.width == W2 && after.height == H2 && allGreen,
            "zachyceni commandem: po zmene velikosti framebufferu ma textura novy rozmer i novy obraz");

        // d) staticka textura (ma filtracni urovne): zachyceni se ji nedotkne
        TextureData fixed;
        fixed.width = 8;
        fixed.height = 8;
        fixed.pixels.assign(64, 0x00123456u);
        const TextureHandle staticTexture = s.add(std::move(fixed));

        List intoStatic{ 32 };
        intoStatic.setFramebuffer(s.color);
        intoStatic.setDepthbuffer(s.depth);
        intoStatic.copyColor(staticTexture);
        intoStatic.copyDepthGray(staticTexture);
        {
            // chyba hry (Stabilita-6): v Debug by zastavil assert, test chce videt Release
            GLibpp::Core::ScopedContractAssertsOff releaseBehaviour;
            play(intoStatic);
        }
        check(reports.wasReported(GLibpp::Render::SubmitMisuse::StaticCaptureTexture),
            "zachyceni commandem: zachyceni do staticke textury se nahlasi");

        const Image untouched = imageOf(staticTexture);
        const bool same = untouched.pixels.size() == 64
            && std::all_of(untouched.pixels.begin(), untouched.pixels.end(), [](uint32_t p) { return p == 0x123456u; });
        check(untouched.width == 8 && untouched.height == 8 && same,
            "zachyceni commandem: staticke texture zustane rozmer i obraz");
    }

    // ---- 13) pomocny kod testu: PNG se uklada a nacita beze ztraty ----
    void testPngRoundTrip()
    {
        Image img;
        img.width = 7;
        img.height = 5;
        img.pixels.resize(35);
        for (size_t i = 0; i < img.pixels.size(); ++i)
        {
            img.pixels[i] = (uint32_t(i * 37u) * 0x010305u) & kRgbMask;
        }

        const std::filesystem::path path = GLibppTests::failureDir() / "_kontrola-zapisu.png";
        Image loaded;
        const bool ok = GLibppTests::savePng(path, img) && GLibppTests::loadPng(path, loaded);
        std::error_code ec;
        std::filesystem::remove(path, ec);

        check(ok && loaded.sameSize(img) && loaded.pixels == img.pixels,
            "referencni obrazky: ulozeni do PNG a nacteni zpet vrati stejne pixely");
    }


    // ---- statistika trojuhelniku (FrameStats.h, GuardedBackend::frameStatsTake) ----
    // Projekce testu vidi ve vzdalenosti 6 rozsah |x| <= 4, |y| <= 3, near 1, far 33.
    void testTriangleStats()
    {
        using GLibpp::Render::FrameStats;
        Stage s;
        const MeshHandle quad = s.add(MeshFactory::CreateQuad(1.0f));   // 2 trojuhelniky
        const MeshHandle cube = s.add(MeshFactory::CreateCube(2.0f));   // 12 trojuhelniku

        const Mtx4 inside   = Mtx4::Translation(0.0f, 0.0f, -6.0f);    // cely v zornem jehlanu
        const Mtx4 leftOut  = Mtx4::Translation(-10.0f, 0.0f, -6.0f);  // cely za levou rovinou
        const Mtx4 straddle = Mtx4::Translation(-4.0f, 0.0f, -6.0f);   // pres levy okraj
        const Mtx4 behind   = Mtx4::Translation(0.0f, 0.0f, 6.0f);     // za kamerou
        const Mtx4 tooFar   = Mtx4::Translation(0.0f, 0.0f, -50.0f);   // za vzdalenou rovinou

        auto same = [](const FrameStats& f, uint64_t submitted, uint64_t drawn)
        {
            return f.trianglesSubmitted == submitted && f.trianglesDrawn == drawn;
        };
        auto text = [](const FrameStats& f)
        {
            return std::to_string(f.trianglesDrawn) + " / " + std::to_string(f.trianglesSubmitted);
        };

        // vychozi vypnuto: kresli se, ale nic se nepocita
        check(!s.backend.frameStatsEnabled(), "statistika trojuhelniku: vychozi je vypnuta");
        s.draw(quad, inside, kOrange);
        FrameStats f = s.backend.frameStatsTake();
        check(same(f, 0, 0), "statistika trojuhelniku: vypnuta vraci nuly (" + text(f) + ")");

        s.backend.frameStatsEnable(true);

        s.draw(quad, inside, kOrange);
        f = s.backend.frameStatsTake();
        check(same(f, 2, 2), "statistika trojuhelniku: ctverec uvnitr - 2 odeslane, 2 vykreslene (" + text(f) + ")");

        f = s.backend.frameStatsTake();
        check(same(f, 0, 0), "statistika trojuhelniku: take vynuluje pocitadla (" + text(f) + ")");

        s.draw(quad, leftOut, kOrange);
        s.draw(quad, behind, kOrange);
        s.draw(quad, tooFar, kOrange);
        f = s.backend.frameStatsTake();
        check(same(f, 6, 0), "statistika trojuhelniku: mimo jehlan (vlevo, za kamerou, za far) se odesle, ale nevykresli (" + text(f) + ")");

        s.draw(quad, straddle, kOrange);
        f = s.backend.frameStatsTake();
        check(same(f, 2, 2), "statistika trojuhelniku: ctverec pres okraj jehlanu se pocita jako vykresleny, kazdy trojuhelnik jednou (" + text(f) + ")");

        s.draw(quad, inside, kOrange, true);
        s.draw(quad, leftOut, kOrange, true);
        f = s.backend.frameStatsTake();
        check(same(f, 4, 2), "statistika trojuhelniku: draty uvnitr se pocitaji, mimo jehlan ne (" + text(f) + ")");

        // drateny model se neorezava - obrys trojuhelniku pres okraj se nekresli, takze se nepocita
        s.draw(quad, straddle, kOrange, true);
        f = s.backend.frameStatsTake();
        check(same(f, 2, 0), "statistika trojuhelniku: drat pres okraj jehlanu se nekresli ani nepocita (" + text(f) + ")");

        // prepnuti zahodi nevyzvednuta cisla - po zapnuti se pocita od nuly
        s.draw(quad, inside, kOrange);
        s.backend.frameStatsEnable(false);
        f = s.backend.frameStatsTake();
        check(same(f, 0, 0), "statistika trojuhelniku: vypnuti zahodi nevyzvednuta cisla (" + text(f) + ")");
        s.backend.frameStatsEnable(true);
        f = s.backend.frameStatsTake();
        check(same(f, 0, 0), "statistika trojuhelniku: po zapnuti se pocita od nuly (" + text(f) + ")");

        // davka: kazda instance zvlast
        const MeshDrawItem items[3] = { { inside, kOrange }, { leftOut, kOrange }, { straddle, kOrange } };
        s.backend.drawMeshBatch(s.drawingState, quad, items, 3, false);
        f = s.backend.frameStatsTake();
        check(same(f, 6, 4), "statistika trojuhelniku: davka pocita kazdou instanci (" + text(f) + ")");

        // vic draw callu se v jednom snimku secte
        s.draw(cube, inside, kOrange);
        s.draw(quad, inside, kOrange);
        f = s.backend.frameStatsTake();
        check(same(f, 14, 14), "statistika trojuhelniku: draw cally snimku se sectou (" + text(f) + ")");

        s.backend.frameStatsEnable(false);
        s.draw(cube, inside, kOrange);
        f = s.backend.frameStatsTake();
        check(same(f, 0, 0), "statistika trojuhelniku: po vypnuti se uz nepocita (" + text(f) + ")");

        // text do titulku okna
        check(std::string(GLibpp::Render::triangleStatsText(FrameStats{ 165628, 23410 }).text) == "Tri: 23 410 / 165 628",
            "statistika trojuhelniku: titulek oddeluje tisice mezerou (vykreslene / odeslane)");
        check(std::string(GLibpp::Render::triangleStatsText(FrameStats{ 1000, 999 }).text) == "Tri: 999 / 1 000"
            && std::string(GLibpp::Render::triangleStatsText(FrameStats{}).text) == "Tri: 0 / 0",
            "statistika trojuhelniku: titulek bez zbytecnych oddelovacu");
        check(std::string(GLibpp::Render::triangleStatsText(FrameStats{ 1234567, 0 }).text) == "Tri: 0 / 1 234 567",
            "statistika trojuhelniku: titulek s miliony");

        // radek titulku (Engine-7): jmeno aplikace zustava na zacatku, hned za
        // nim backend, ktery bezi
        GLibpp::Render::FrameTitleInput title;
        title.appName = "Tatry";
        title.backendName = "CUDA \u00b7 auto";
        title.fps = 100.4;
        title.low1 = 97.0;
        title.low01 = 95.0;
        title.minFps = 90.0;
        title.maxFps = 110.0;
        title.frameIndex = 42;
        check(std::string(GLibpp::Render::frameTitle(title).text) == "Tatry \u00b7 [CUDA \u00b7 auto] FPS: 100 ||| 1% Low: 97 ||| 0.1% Low: 95 ||| Min/Max: 90/110 [Frame: 42]",
            "titulek: jmeno aplikace, pak backend a statistiky");
        title.extra = "Tri: 1 / 2";
        check(std::string(GLibpp::Render::frameTitle(title).text).find("Min/Max: 90/110 ||| Tri: 1 / 2 [Frame: 42]") != std::string::npos,
            "titulek: pripojeny text za statistikami");
        title.appName = "";
        check(std::string(GLibpp::Render::frameTitle(title).text).rfind("[CUDA", 0) == 0, "titulek: bez jmena aplikace zacina backendem");
        const std::string longName(400, 'x');
        title.appName = longName;
        const GLibpp::Render::FrameTitleText cut = GLibpp::Render::frameTitle(title);
        check(std::strlen(cut.text) == sizeof(cut.text) - 1 && cut.text[sizeof(cut.text) - 1] == '\0',
            "titulek: dlouhy text se orizne na pevne pole a zustane ukonceny");
        check(std::string(GLibpp::Render::triangleStatsText(FrameStats{ UINT64_MAX, UINT64_MAX }).text)
              == "Tri: 18 446 744 073 709 551 615 / 18 446 744 073 709 551 615",
            "statistika trojuhelniku: vejde se i nejvetsi cislo");
    }
}

namespace GLibppTests
{

    void runBackendTests()
    {
        section("Backend DIB bez okna (mesh -> pixely)");

        try
        {
            testPngRoundTrip();
            testFrontFacingCube();
            testRotatedCube();
            testWorldLight();
            testDepth();
            testFloor();
            testWallThroughNearPlane();
            testTerrain();
            testLines();
            testViewport();
            testClearAndReuse();
            testHandles();
            testDepthTargetAsFramebuffer();
            testDepthOfOtherSize();
            testDynamicTextureSampling();
            testAlphaTest();
            testMeshUpdate();
            testMeshResidency();
            testFirstDrawNoHeap();
            testInvalidMeshUpload();
            testCapture();
            testBatching();
            testCaptureCommands();
            testTriangleStats();
        }
        catch (const std::exception& e)
        {
            check(false, std::string("vyjimka v testech backendu: ") + e.what());
        }
    }

}
