// Snimek jako krok s casem na vstupu (backlog Engine-4, Test-10):
// publikovane stavy -> FramePipeline::step(cas) -> pixely.
//
// Je to napojeni, ktere driv bezelo jen uvnitr Renderer::runLoop a dalo se
// overit jedine pohledem na bezici aplikaci: prijem stavu od logiky, historie,
// vyber dvojice stavu, Slerp, stavba draw listu hrou a jeho prehrani do
// backendu. Tady bezi cele se skutecnym backendem DIB, bez okna, bez hodin a bez cekani - cas kroku
// urcuje test.
//
// Hra v testu je ctverec, ktery se posouva po ose X; jeho poloha je cely
// stav sveta. Posledni cast k tomu pripoji i logiku (Host::LogicPipeline):
// stavy nepublikuje test, ale kroky logiky, a snimek je cte pres tentyz
// buffer - tak, jak to za behu dela hostitel, jen na jednom vlakne.
// Kde ma ctverec na obrazovce lezet, pocita test vlastnim modelem
// promitani z kontraktu kroku (vizualni cas = cas kroku - rezerva; mezi dvema
// stavy linearne podle casu), ne kodem enginu. Druhy, nehybny ctverec s
// texturou hlida, ze se do backendu nahraly i textury.
//
// Vsechny polohy, casy i alfy jsou zvolene jako presne zobrazitelna cisla a
// hrany ctvercu padaji na hranice pixelu, takze se obraz kontroluje presne.
//
// Co z kontraktu kroku tento test NEHLIDA:
//  - ze uploadResources uloziste assetu zmrazi - uloziste se na to neda
//    zeptat (pozdni registraci hlida jen jeho assert v Debug);
//  - smycku kolem kroku (Renderer::runLoop) - tu hlida test_renderer.cpp.

#define NOMINMAX          // jinak makra min/max z windows.h rozbiji std::min/std::max
#include <windows.h>

#include <cmath>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "FramePipeline.h"
#include "GuardedBackendDIB.h"
#include "LogicPipeline.h"
#include "MeshFactory.h"

#include "HeapOps.h"
#include "ReferenceImage.h"
#include "TestRunner.h"

using GLibpp::Assets::MeshHandle;
using GLibpp::Assets::MeshInstance;
using GLibpp::Assets::ResourceManager;
using GLibpp::Assets::TextureData;
using GLibpp::Assets::TextureHandle;
using GLibpp::Geometry::MeshFactory;
using GLibpp::Core::Color;
using GLibpp::Render::GuardedBackendDIB;
using GLibpp::Render::DrawList;
using GLibpp::Assets::FragmentShaderId;
using GLibpp::Render::FrameInfo;
using GLibpp::Render::FramePipeline;
using GLibpp::Render::FrameStepInfo;
using GLibppTests::Image;
using GLibppTests::check;
using GLibppTests::kRgbMask;

namespace
{

    constexpr uint32_t W = 320;
    constexpr uint32_t H = 240;

    constexpr Color kBackground(16, 24, 64);
    constexpr Color kOrange(200, 120, 40);
    constexpr Color kGreen(60, 170, 80);
    constexpr Color kMagenta(220, 40, 200);   // barva instance znacky - nesmi byt videt

    constexpr uint32_t rgb(const Color& c)
    {
        return c.toRGBA() & kRgbMask;
    }

    // ---- hra: posuvny ctverec ----

    // Vychozi poloha je schvalne jina nez vsechny polohy pouzite ve stavech,
    // aby bylo poznat, ze se kresli vychozi stav (nebo ze se s nim micha).
    constexpr float kDefaultX = -0.25f;

    struct SlideState
    {
        float x = kDefaultX;

        friend SlideState Slerp(const SlideState& a, const SlideState& b, float t)
        {
            SlideState r;
            r.x = a.x + (b.x - a.x) * t;
            return r;
        }
    };

    // Ctverce maji hranu 0.5 a lezi ve vzdalenosti 4 pred kamerou.
    constexpr float kSquareSize = 0.5f;
    constexpr float kDistance = 4.0f;

    // nehybna znacka s texturou, vlevo nahore mimo drahu posuvneho ctverce
    constexpr float kMarkerX = -2.0f;
    constexpr float kMarkerY = 1.5f;

    // Projekce zadana rucne (stejny tvar jako Mtx4::Perspective, bez tan):
    // ohnisko 2 svisle, pomer stran 4:3, near 1, far 33.
    constexpr double kProjX = 1.5;
    constexpr double kProjY = 2.0;

    Mtx4 projection()
    {
        return Mtx4(
            1.5f, 0.0f, 0.0f, 0.0f,
            0.0f, 2.0f, 0.0f, 0.0f,
            0.0f, 0.0f, -1.0625f, -2.0625f,
            0.0f, 0.0f, -1.0f, 0.0f);
    }

    struct SlideGame
    {

        using State = SlideState;

        // Snimek ma 8 commandu. Kapacita je schvalne mnohem vetsi: kdyby se
        // seznam mezi snimky nemazal, nesmi to skoncit pretečenim (assert),
        // ale kontrolou "hra dostala prazdny seznam".
        static constexpr size_t kCapacity = 256;

        // Kapacitu draw listu si krok snimku vyzada prave jednou, pri svem
        // vzniku (kontrakt DrawListSource) - pocita se, kolikrat se ptal.
        mutable int capacityQueries = 0;
        size_t drawListCapacity() const
        {
            ++capacityQueries;
            return kCapacity;
        }

        MeshInstance square;
        MeshInstance marker;

        // co hra pri poslednim volani dostala (jen pro kontroly v testu)
        mutable size_t seenListSize = 0;
        mutable size_t seenListCapacity = 0;
        mutable FrameInfo seenFrame{};

        void registerAssets(ResourceManager& resources)
        {
            const MeshHandle quad = resources.meshRegister(MeshFactory::CreateQuad(kSquareSize));
            square = MeshInstance{ quad, Mtx4::Identity(), kOrange,
                resources.materialRegister({ FragmentShaderId::Solid }) };

            TextureData texture;
            texture.width = 4;
            texture.height = 4;
            texture.pixels.assign(16, kGreen.toRGBA());
            const TextureHandle markerTexture = resources.textureRegister(std::move(texture));
            marker = MeshInstance{ quad, Mtx4::Identity(), kMagenta,
                resources.materialRegister({ FragmentShaderId::Textured, markerTexture }) };
        }

        // ---- logika (pro cast s Host::LogicPipeline) ----
        // ctverec vyjede z x = -1 a jede rychlosti 4 jednotky za sekundu,
        // tedy o 1 za krok logiky

        void setup(GLibpp::Host::SetupContext& context, SlideState& initial)
        {
            registerAssets(context.resources);
            initial.x = -1.0f;
        }

        void update(SlideState& state, GLibpp::Host::LogicStep& step) const
        {
            state.x += 4.0f * step.dt;
        }

        void buildDrawList(DrawList& out, const SlideState& state,
                           const FrameInfo& frame) const
        {
            seenListSize = out.size();
            seenListCapacity = out.capacity();
            seenFrame = frame;

            out.setFramebuffer(frame.framebuffer);
            out.setDepthbuffer(frame.depthbuffer);
            out.setViewport(frame.viewport);
            out.setView(Mtx4::Identity());
            out.setProjection(projection());
            out.clear(kBackground);

            out.drawMesh(Mtx4::Translation(state.x, 0.0f, -kDistance), square);
            out.drawMesh(Mtx4::Translation(kMarkerX, kMarkerY, -kDistance), marker);
        }
    };

    using Pipeline = FramePipeline<GuardedBackendDIB, SlideGame>;

    // ---- cas ----
    // 4 kroky logiky za sekundu: krok 0.25 s je presne zobrazitelny, stejne
    // jako rezerva interpolace.
    constexpr double kLogicHz = 4.0;
    constexpr double kTick = 1.0 / kLogicHz;
    constexpr double kDelay = GLibpp::Render::InterpolationDelay::kDefault * kTick;

    // ---- model promitani v testu ----

    // vcetne obou kraju
    struct PixelRect
    {
        int x0, y0, x1, y1;
    };

    bool inRect(const PixelRect& r, int x, int y)
    {
        return x >= r.x0 && x <= r.x1 && y >= r.y0 && y <= r.y1;
    }

    // Pixely, jejichz STRED lezi ve ctverci se stredem (x, y) ve view space -
    // pravidlo pokryti rasterizeru (stred pixelu, leva a horni hrana patri
    // dovnitr). Obraz ma rozmer w x h.
    PixelRect squareRect(double x, double y, uint32_t w, uint32_t h)
    {
        const double half = kSquareSize * 0.5;
        const double left = (kProjX * (x - half) / kDistance * 0.5 + 0.5) * w;
        const double right = (kProjX * (x + half) / kDistance * 0.5 + 0.5) * w;
        const double top = (-(kProjY * (y + half) / kDistance) * 0.5 + 0.5) * h;
        const double bottom = (-(kProjY * (y - half) / kDistance) * 0.5 + 0.5) * h;
        return { int(std::ceil(left - 0.5)), int(std::ceil(top - 0.5)),
                 int(std::ceil(right - 0.5)) - 1, int(std::ceil(bottom - 0.5)) - 1 };
    }

    // ---- jeviste: backend bez okna, hra, buffer stavu a krok snimku ----
    struct Rig
    {
        GuardedBackendDIB backend;
        ResourceManager resources;
        SlideGame game;
        GLibpp::Render::LogicSnapshotBuffer<SlideState> states;
        GLibpp::Input::InputState input;
        GLibpp::Render::TextureStreaming streaming{ resources, {} };
        GLibpp::Render::MeshStreaming meshStreaming{ resources };
        std::unique_ptr<GLibpp::Host::LogicPipeline<SlideGame>> logic;   // jen s withLogic
        std::unique_ptr<Pipeline> pipeline;

        // withLogic = false: stavy publikuje test sam (publish)
        // withLogic = true:  assety i stavy dodava logika, poradi je stejne
        //                    jako v Host::run (start logiky -> nahrani assetu)
        explicit Rig(bool withLogic = false)
        {
            if (withLogic)
            {
                logic = std::make_unique<GLibpp::Host::LogicPipeline<SlideGame>>(game, input, streaming, meshStreaming, states);
                GLibpp::Assets::AssetLoader assets(resources, {}, {});
                GLibpp::Core::TaskSystem tasks(1);
                GLibpp::Host::SetupContext context{ resources, W, H, assets, tasks };
                logic->start(context);
            }
            else
            {
                game.registerAssets(resources);
            }

            pipeline = std::make_unique<Pipeline>(backend, resources, game, states, kLogicHz, W, H);
            pipeline->uploadResources();
        }

        // logika publikuje stav kroku s casem tickTime
        void publish(double tickTime, float x)
        {
            auto& snapshot = states.get_write_buffer();
            snapshot.tickTime = tickTime;
            snapshot.state.x = x;
            states.publish();
        }

        // krok snimku v okamziku, kteremu odpovida vizualni cas visualTime
        FrameStepInfo stepAtVisual(double visualTime)
        {
            return pipeline->step(visualTime + kDelay);
        }

        Image grab()
        {
            const FrameInfo info = pipeline->frameInfo();
            const auto& target = backend.targetGet(info.framebuffer);
            Image img;
            img.width = target.descriptor.width;
            img.height = target.descriptor.height;
            img.pixels.resize(size_t(img.width) * img.height);
            for (size_t i = 0; i < img.pixels.size(); ++i)
            {
                img.pixels[i] = target.framebuffer[i] & kRgbMask;
            }
            return img;
        }
    };

    // Obraz ma rozmer w x h, posuvny ctverec lezi v poloze x, znacka na svem
    // miste a ma barvu textury, vsude jinde je pozadi.
    void expectPicture(Rig& rig, double x, const std::string& label, uint32_t w = W, uint32_t h = H)
    {
        const Image img = rig.grab();
        const bool sizeOk = img.width == w && img.height == h;
        check(sizeOk, label + ": obraz ma rozmer " + std::to_string(w) + " x " + std::to_string(h));
        if (!sizeOk)
        {
            return;
        }

        const PixelRect square = squareRect(x, 0.0, w, h);
        const PixelRect marker = squareRect(kMarkerX, kMarkerY, w, h);

        int wrongSquare = 0, wrongMarker = 0, wrongOutside = 0;
        for (int y = 0; y < int(h); ++y)
        {
            for (int px = 0; px < int(w); ++px)
            {
                const uint32_t p = img.at(px, y);
                if (inRect(square, px, y))
                {
                    if (p != rgb(kOrange))
                    {
                        ++wrongSquare;
                    }
                }
                else if (inRect(marker, px, y))
                {
                    if (p != rgb(kGreen))
                    {
                        ++wrongMarker;
                    }
                }
                else if (p != rgb(kBackground))
                {
                    ++wrongOutside;
                }
            }
        }

        check(wrongSquare == 0, label + ": ctverec lezi ve sloupcich " + std::to_string(square.x0) + ".."
            + std::to_string(square.x1) + " (spatne pixelu " + std::to_string(wrongSquare) + ")");
        check(wrongMarker == 0, label + ": znacka ma barvu textury (spatne pixelu " + std::to_string(wrongMarker) + ")");
        check(wrongOutside == 0, label + ": jinde je pozadi (spatne pixelu " + std::to_string(wrongOutside) + ")");
    }

    bool sameFrame(const FrameInfo& a, const FrameInfo& b)
    {
        return a.framebuffer == b.framebuffer && a.depthbuffer == b.depthbuffer
            && a.viewport.x == b.viewport.x && a.viewport.y == b.viewport.y
            && a.viewport.width == b.viewport.width && a.viewport.height == b.viewport.height;
    }

    // Co hra pri poslednim kroku dostala: prazdny seznam a totez, co o
    // targetech a rozmeru rika frameInfo().
    void expectGameInput(Rig& rig, const std::string& label)
    {
        check(rig.game.seenListSize == 0, label + ": hra dostala prazdny seznam (melo v nem byt 0 commandu, bylo "
            + std::to_string(rig.game.seenListSize) + ")");
        check(sameFrame(rig.game.seenFrame, rig.pipeline->frameInfo()),
            label + ": hra dostala targety a viewport z frameInfo()");
        check(rig.game.seenListCapacity == SlideGame::kCapacity,
            label + ": seznam ma kapacitu, kterou rekla hra (" + std::to_string(rig.game.seenListCapacity)
            + " proti " + std::to_string(SlideGame::kCapacity) + ")");
        check(rig.game.capacityQueries == 1,
            label + ": na kapacitu se krok zeptal prave jednou (ptal se " + std::to_string(rig.game.capacityQueries) + "x)");
    }

    // ---- 0) model promitani ----
    void testModel()
    {
        const PixelRect a = squareRect(-1.0, 0.0, W, H);
        check(a.x0 == 85 && a.x1 == 114 && a.y0 == 105 && a.y1 == 134,
            "model promitani: ctverec v x = -1 zabira pixely 85..114 x 105..134");
        const PixelRect m = squareRect(kMarkerX, kMarkerY, W, H);
        check(m.x0 == 25 && m.x1 == 54 && m.y0 == 15 && m.y1 == 44,
            "model promitani: znacka zabira pixely 25..54 x 15..44");
    }

    // ---- 1) od logiky jeste nic neprislo ----
    void testNoState()
    {
        Rig rig;

        const FrameStepInfo first = rig.pipeline->step(100.0);
        check(first.alphaRaw == 1.0, "bez stavu: alfa se nehlasi jako orez");
        check(first.frameIndex == 1, "bez stavu: prvni krok ma poradi 1");
        expectPicture(rig, kDefaultX, "bez stavu: kresli se vychozi stav hry");
        expectGameInput(rig, "prvni krok");

        const FrameStepInfo second = rig.pipeline->step(100.5);
        check(second.frameIndex == 2, "bez stavu: druhy krok ma poradi 2");
        expectPicture(rig, kDefaultX, "bez stavu, druhy krok");
        expectGameInput(rig, "druhy krok");
    }

    // ---- 2) jediny stav: pouzije se tak, jak je ----
    void testSingleState()
    {
        Rig rig;
        rig.publish(1.0, 1.0f);

        // vizualni cas dlouho pred stavem i dlouho po nem - s cim michat neni
        const FrameStepInfo before = rig.stepAtVisual(0.25);
        check(before.alphaRaw == 1.0, "jediny stav: alfa se nehlasi jako orez");
        expectPicture(rig, 1.0, "jediny stav, vizualni cas pred nim: nemicha se s vychozim stavem");

        rig.stepAtVisual(5.0);
        expectPicture(rig, 1.0, "jediny stav, vizualni cas po nem");
    }

    // ---- 3) interpolace mezi stavy podle casu ----
    void testInterpolation()
    {
        Rig rig;

        // stav A: cas 1.0, poloha -1
        rig.publish(1.0, -1.0f);
        rig.stepAtVisual(1.0);
        expectPicture(rig, -1.0, "stav A sam");

        // stav B: cas 1.25, poloha 0
        rig.publish(1.25, 0.0f);

        // ctvrtina cesty z A do B (nesymetricka alfa - pozna prohozene stavy)
        FrameStepInfo info = rig.stepAtVisual(1.0625);
        check(info.alphaRaw == 0.25, "mezi A a B: krok hlasi alfu 0.25");
        expectPicture(rig, -0.75, "mezi A a B, ctvrtina cesty");

        rig.stepAtVisual(1.0);
        expectPicture(rig, -1.0, "vizualni cas presne na A");

        rig.stepAtVisual(1.25);
        expectPicture(rig, 0.0, "vizualni cas presne na B");

        // dalsi stav neprisel vcas: drzi se nejnovejsi a krok to ohlasi
        info = rig.stepAtVisual(2.0);
        check(info.alphaRaw > 1.0, "za nejnovejsim stavem: krok hlasi alfu > 1");
        expectPicture(rig, 0.0, "za nejnovejsim stavem: presne nejnovejsi stav");

        info = rig.stepAtVisual(0.5);
        check(info.alphaRaw < 0.0, "pred nejstarsim stavem: krok hlasi alfu < 0");
        expectPicture(rig, -1.0, "pred nejstarsim stavem: presne nejstarsi stav");

        // kroky bez noveho stavu historii nemeni (bylo jich uz pet)
        rig.stepAtVisual(1.0625);
        expectPicture(rig, -0.75, "po krocich bez noveho stavu je historie stejna");

        // stav C: cas 1.5, poloha 1 - nejnovejsi dvojice je B, C
        rig.publish(1.5, 1.0f);
        info = rig.stepAtVisual(1.3125);
        check(info.alphaRaw == 0.25, "mezi B a C: krok hlasi alfu 0.25");
        expectPicture(rig, 0.25, "mezi B a C, ctvrtina cesty");
    }

    // ---- 4) zmena velikosti ----
    void testResize()
    {
        Rig rig;
        rig.publish(1.0, 1.0f);
        rig.stepAtVisual(1.0);
        expectPicture(rig, 1.0, "pred zmenou velikosti");

        const FrameInfo before = rig.pipeline->frameInfo();
        check(before.viewport.x == 0 && before.viewport.y == 0
            && before.viewport.width == W && before.viewport.height == H,
            "po vytvoreni: viewport je cely obraz");

        constexpr uint32_t W2 = 640, H2 = 480;
        rig.pipeline->resize(W2, H2);

        const FrameInfo after = rig.pipeline->frameInfo();
        const bool handlesOk = after.framebuffer == before.framebuffer && after.depthbuffer == before.depthbuffer;
        check(handlesOk, "zmena velikosti: handly targetu zustavaji stejne");
        if (!handlesOk)
        {
            return;   // kresleni do zamenenych targetu by cetlo mimo pamet
        }
        check(after.viewport.x == 0 && after.viewport.y == 0
            && after.viewport.width == W2 && after.viewport.height == H2,
            "zmena velikosti: viewport je cely novy obraz");

        const auto& color = rig.backend.targetGet(after.framebuffer);
        const auto& depth = rig.backend.targetGet(after.depthbuffer);
        const bool targetsOk = color.descriptor.width == W2 && color.descriptor.height == H2
            && depth.descriptor.width == W2 && depth.descriptor.height == H2;
        check(targetsOk, "zmena velikosti: barevny i hloubkovy target maji novy rozmer");
        if (!targetsOk)
        {
            return;   // kresleni do nesouhlasnych targetu by cetlo mimo pamet
        }

        rig.stepAtVisual(1.0);
        expectPicture(rig, 1.0, "po zmene velikosti", W2, H2);
        expectGameInput(rig, "po zmene velikosti");

        // stejny rozmer (obnoveni minimalizovaneho okna): nic se nestavi znovu
        bool sameOk = false;
        long sameOps = -1;
        {
            GLibppTests::HeapOpsScope heap;
            sameOk = rig.pipeline->resize(W2, H2);
            sameOps = heap.ops();
        }
        check(sameOk && sameOps == 0, "stejny rozmer: resize vrati true a na halde nic nealokuje ani neuvolni");

        // nulovy rozmer (minimalizovane okno) se ignoruje
        rig.pipeline->resize(0, H);
        rig.pipeline->resize(W, 0);
        const FrameInfo kept = rig.pipeline->frameInfo();
        const bool keptOk = kept.framebuffer == after.framebuffer && kept.depthbuffer == after.depthbuffer
            && kept.viewport.width == W2 && kept.viewport.height == H2;
        check(keptOk, "nulovy rozmer: targety i viewport zustavaji");
        if (!keptOk)
        {
            return;
        }

        rig.stepAtVisual(1.0);
        expectPicture(rig, 1.0, "po ignorovane zmene velikosti", W2, H2);

        // rozmer, ktery backend nevytvori: nic se nezmeni a kresli se dal
        // (podrobne viz test_backend_failures.cpp)
        check(!rig.pipeline->resize(0xFFFFFFFFu, 0xFFFFFFFFu), "nemozny rozmer: resize vrati false");
        const FrameInfo survived = rig.pipeline->frameInfo();
        const bool survivedOk = survived.framebuffer == after.framebuffer && survived.depthbuffer == after.depthbuffer
            && survived.viewport.width == W2 && survived.viewport.height == H2;
        check(survivedOk, "nemozny rozmer: targety i viewport zustavaji");
        if (!survivedOk)
        {
            return;
        }

        rig.stepAtVisual(1.0);
        expectPicture(rig, 1.0, "po nemoznem rozmeru", W2, H2);
    }

    // ---- 5) logika a snimek dohromady ----
    //
    // Stavy publikuji kroky logiky (LogicPipeline), snimek je cte pres tentyz
    // buffer. Hlida, ze si obe poloviny rozumeji: pocatecni stav ze setup je
    // venku driv, nez snimek zacne cist, a casy kroku logiky jsou tytez casy,
    // podle kterych snimek interpoluje.
    void testLogicToFrame()
    {
        Rig rig(true);

        // logika zatim jen odstartovala: stav ze setup (x = -1) s casem 0
        rig.stepAtVisual(0.0);
        expectPicture(rig, -1.0, "logika + snimek: prvni snimek kresli pocatecni stav ze setup");

        // prvni krok logiky: cas 0.25, x = 0
        rig.logic->step(kTick, 1.0 * kTick);
        FrameStepInfo info = rig.stepAtVisual(0.0625);
        check(info.alphaRaw == 0.25, "logika + snimek: mezi pocatecnim stavem a prvnim krokem je alfa 0.25");
        expectPicture(rig, -0.75, "logika + snimek: ctvrtina cesty k prvnimu kroku");

        // druhy krok logiky: cas 0.5, x = 1
        rig.logic->step(kTick, 2.0 * kTick);
        rig.stepAtVisual(0.375);
        expectPicture(rig, 0.5, "logika + snimek: v pulce mezi prvnim a druhym krokem");
    }
}

namespace GLibppTests
{

    void runFramePipelineTests()
    {
        section("FramePipeline: model promitani");
        testModel();

        section("FramePipeline: bez stavu a s jedinym stavem");
        testNoState();
        testSingleState();

        section("FramePipeline: interpolace podle casu");
        testInterpolation();

        section("FramePipeline: zmena velikosti");
        testResize();

        section("LogicPipeline + FramePipeline");
        testLogicToFrame();
    }
}
