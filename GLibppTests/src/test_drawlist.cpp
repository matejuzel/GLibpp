// Prehrani draw listu a slucovani do davek (backlog Test-6):
// Render::submitDrawList, funkce vytazena z Rendereru.
//
// Testuje se proti FALESNEMU backendu, ktery nic nekresli a jen zapisuje, co
// po nem kdo chtel a jaky stav pri tom videlo. Ocekavani se stavi nezavisle
// (trida Script), ne kopii testovane funkce.
//
// Testuje se KONTRAKT z DrawListSubmit.h. Zamerne se nefixuje to, co kontrakt
// neslibuje: poradi instanci uvnitr davky, zda osamoceny draw jde pres
// drawMesh nebo jako davka o jedne polozce, ani zda neplatny handle uprostred
// useku davku rozdeli.
//
// Zachyceni obrazu (CopyColor, CopyDepthGray; backlog Engine-2) se tu testuje
// stejne: falesny backend ma "obrazy" s rozmerem a vi, ktera textura ma
// ktery obraz, a zapisuje zmeny rozmeru a kopie. Ze se pri tom opravdu
// zkopiruji spravne pixely, hlida test_backend.cpp na skutecnem backendu.

#include "VertexEarthCurvature.h"
#include "TestRunner.h"

#include <cstdint>
#include "Viewport.h"
#include "DrawingState.h"
#include "DrawCommand.h"
#include "DrawListSubmit.h"
#include "MeshFactory.h"
#include "ResourceManager.h"
#include "StableRegistry.h"
#include "Contract.h"
#include "Log.h"

#include <cmath>
#include <cstring>
#include <string>
#include <algorithm>
#include <vector>

using namespace GLibpp;
using Assets::MeshHandle;
using Assets::MeshInstance;
using Assets::TextureHandle;
using Core::Color;
using Assets::FragmentShaderId;
using Render::MeshDrawItem;
using Render::Viewport;

namespace
{

    bool sameMtx(const Mtx4& a, const Mtx4& b)
    {
        for (int i = 0; i < 16; ++i)
        {
            if (std::fabs(a.data[i] - b.data[i]) > 1e-5f)
            {
                return false;
            }
        }
        return true;
    }

    bool sameColor(const Color& a, const Color& b)
    {
        return a.r == b.r && a.g == b.g && a.b == b.b && a.a == b.a;
    }

    // hlaseni chyb hry jdou do globalniho bufferu Core::Log (testy nemaji
    // vlakno vypisu): pred kontrolou ho vyprazdnit, pak spocitat
    void drainLog()
    {
        Core::LogRecord r;
        while (Core::Log::buffer().pop(r)) {}
        Core::Log::buffer().takeDropped();
    }

    int takeErrors(const char* text)
    {
        Core::LogRecord r;
        int count = 0;
        while (Core::Log::buffer().pop(r))
        {
            if (r.level == Core::LogLevel::Error && std::strstr(r.text, text))
            {
                ++count;
            }
        }
        return count;
    }

    // ---- falesny backend ----

    // obraz v backendu: z targetu se cte jen rozmer a druh (barva / hloubka)
    struct FakeTarget
    {
        struct
        {
            uint32_t width = 0;
            uint32_t height = 0;
                 Render::TextureFormat format = Render::TextureFormat::RGBA8;
        } descriptor;
    };

    struct RecordingBackend
    {
        void pointLightSet(uint32_t, const Render::PointLightData&) {}
        void shadowMapClear(Render::TargetHandle, const Render::Viewport&) {}

        void shadowMapBegin(Render::TargetHandle, bool) {}
        void shadowMapEnd(Render::TargetHandle) {}

        // stejne typy jako u skutecnych backendu (GuardedBackend)
        using TargetHandle = Render::TargetHandle;
        static constexpr TargetHandle TARGET_INVALID = Render::TARGET_INVALID;

        // textury, ktere maji v backendu obsah (streamovana mista; bezne
        // textury test neresi - prehravani se na ne nepta)
        std::vector<TextureHandle> resident;
        bool textureResident(TextureHandle t) const
        {
            for (const TextureHandle& r : resident)
            {
                if (r == t)
                {
                    return true;
                }
            }
            return false;
        }

        // stav pruchodu, jak ho backend videl v okamziku volani
        struct State
        {
            FragmentShaderId shader = FragmentShaderId::Lambert;
            TextureHandle texture = Assets::TEXTURE_HANDLE_INVALID;
            TargetHandle framebuffer = TARGET_INVALID;
            TargetHandle depthbuffer = TARGET_INVALID;
            Viewport viewport = { 0, 0, 0, 0 };
            Mtx4 viewProjection = Mtx4::Identity();
            Color clearColor = Color::Black();
            float light[3] = { 0.0f, 0.0f, 0.0f };   // smer ke svetlu ve svete
            uint32_t textureTint = 0xFFFFFFFFu;
            float ambient = Render::kDefaultAmbient;
            float bend = 0.0f;           // co dostane VertexEarthCurvature
            float fog[5] = { 0.0f, 0.0f, 0.0f, 0.0f, 0.0f };   // cervena, hustota, zakladna, falloff, pokles zeme
            const Assets::VertexProgram* vertexShader = &Assets::kVertexProgram<Assets::VertexTransform>;
            bool alphaTest = false;
            bool cullBack = false;
            TextureHandle normalMap = Assets::TEXTURE_HANDLE_INVALID;
            float normalStrength = 1.0f;
            float specular = 0.0f;
            float shininess = 32.0f;
            float softDistance = 0.0f;
            float distortion = 0.0f;
            float parallaxDepth = 0.0f;
            float displacement = 0.0f;
            TextureHandle displacementMap = Assets::TEXTURE_HANDLE_INVALID;
            float displacementTile = 1.0f;
            Assets::Material::MeasuredSurface measured;
            float displacementReach = Render::Displacement{}.reach;
            float displacementFinest = Render::Displacement{}.finest;
            float secondNormalScale = 0.0f;
            float nearFadeStart = 0.0f;
            float nearFadeEnd = 0.0f;
        };

        struct Call
        {
            enum class Type { Mesh, Axis, Clear, Resize, CopyColor, CopyDepthGray };
            Type type = Type::Mesh;
            MeshHandle mesh = Assets::MESH_HANDLE_INVALID;
            bool wired = false;
            std::vector<MeshDrawItem> items;
            Mtx4 axisWorld = Mtx4::Identity();
            State state;

            // Resize: ktery obraz a na jaky rozmer; kopie: odkud a kam
            TargetHandle source = TARGET_INVALID;
            TargetHandle destination = TARGET_INVALID;
            uint32_t width = 0;
            uint32_t height = 0;
            // kopie: mel cil v okamziku kopie stejny rozmer jako zdroj?
            bool sizesMatched = false;
        };

        std::vector<Call> calls;

        // ---- obrazy v backendu (jen pro zachyceni) ----

        std::vector<FakeTarget> targets;            // index = index handlu

        struct TextureImage
        {
            TextureHandle texture;
            TargetHandle target;
        };

        std::vector<TextureImage> textureImages;    // ktera textura ma ktery obraz
        bool resizeFails = false;                   // zmena rozmeru se nepovede

        // Nekdo se zeptal na obraz, ktery neexistuje (napr. TARGET_INVALID).
        // Skutecny backend by vyhodil vyjimku; tady se to jen zapise a
        // porovnani to ohlasi jako chybu.
        bool unknownTargetUsed = false;
        FakeTarget noTarget;

        bool known(TargetHandle h)
        {
            if (h.index < targets.size())
            {
                return true;
            }
            unknownTargetUsed = true;
            return false;
        }

        void addTarget(TargetHandle h, uint32_t width, uint32_t height)
        {
            if (targets.size() <= h.index)
            {
                targets.resize(h.index + 1);
            }
            targets[h.index].descriptor.width = width;
            targets[h.index].descriptor.height = height;
        }

        TargetHandle textureTargetGet(TextureHandle h) const
        {
            for (const TextureImage& t : textureImages)
            {
                if (t.texture == h)
                {
                    return t.target;
                }
            }
            return TARGET_INVALID;
        }

        bool targetIsValid(TargetHandle h) const
        {
            return h.index < targets.size() && h.generation == 0;
        }

        FakeTarget& targetGet(TargetHandle h)
        {
            return known(h) ? targets[h.index] : noTarget;
        }

        // prehrani meni rozmer jen obrazum zachyceni (captureTargetResize)
        TargetHandle captureTargetResize(TargetHandle h, uint32_t width, uint32_t height)
        {
            Call c;
            c.type = Call::Type::Resize;
            c.destination = h;
            c.width = width;
            c.height = height;
            calls.push_back(c);

            if (resizeFails || !known(h))
            {
                return TARGET_INVALID;
            }
            addTarget(h, width, height);
            return h;
        }

        void copy(Call::Type type, TargetHandle source, TargetHandle destination)
        {
            Call c;
            c.type = type;
            c.source = source;
            c.destination = destination;
            const auto& from = targetGet(source).descriptor;
            const auto& to = targetGet(destination).descriptor;
            c.sizesMatched = from.width == to.width && from.height == to.height;
            calls.push_back(c);
        }

        void targetCopyColor(TargetHandle source, TargetHandle destination)
        {
            copy(Call::Type::CopyColor, source, destination);
        }

        void targetCopyDepthGray(TargetHandle source, TargetHandle destination)
        {
            copy(Call::Type::CopyDepthGray, source, destination);
        }

        static State snapshot(const Render::DrawingState& drawingState)
        {
            State s;
            s.shader = drawingState.fragmentShader;
            s.texture = drawingState.texture;
            s.framebuffer = drawingState.framebufferHandle;
            s.depthbuffer = drawingState.depthbufferHandle;
            s.viewport = drawingState.getViewport();
            s.viewProjection = drawingState.getViewProjection();
            s.clearColor = drawingState.clearColor;
            s.light[0] = drawingState.lightX;
            s.light[1] = drawingState.lightY;
            s.light[2] = drawingState.lightZ;
            s.textureTint = drawingState.textureTint;
            s.ambient = drawingState.lightAmbient.g;
            s.bend = drawingState.vertexBlock(Assets::kVertexProgram<VertexEarthCurvature>).data[0];
            s.fog[0] = drawingState.fogColor.r;
            s.fog[1] = drawingState.fogDensity;
            s.fog[2] = drawingState.fogBase;
            s.fog[3] = drawingState.fogFalloff;
            s.fog[4] = drawingState.fogGroundBend;
            s.vertexShader = drawingState.vertexShader;
            s.alphaTest = drawingState.alphaTest;
            s.cullBack = drawingState.cullBack;
            s.normalMap = drawingState.normalMap;
            s.normalStrength = drawingState.normalStrength;
            s.specular = drawingState.specular;
            s.shininess = drawingState.shininess;
            s.softDistance = drawingState.softDistance;
            s.distortion = drawingState.distortion;
            s.parallaxDepth = drawingState.parallaxDepth;
            s.displacement = drawingState.displacement;
            s.displacementMap = drawingState.displacementMap;
            s.displacementTile = drawingState.displacementTile;
            s.measured = drawingState.measured;
            s.displacementReach = drawingState.displacementReach;
            s.displacementFinest = drawingState.displacementFinest;
            s.secondNormalScale = drawingState.secondNormalScale;
            s.nearFadeStart = drawingState.nearFadeStart;
            s.nearFadeEnd = drawingState.nearFadeEnd;
            return s;
        }

        void drawMesh(const Render::DrawingState& drawingState, MeshHandle h, const Mtx4& transform, const Color& color, bool wired)
        {
            Call c;
            c.type = Call::Type::Mesh;
            c.mesh = h;
            c.wired = wired;
            c.items.push_back(MeshDrawItem{ transform, color });
            c.state = snapshot(drawingState);
            calls.push_back(c);
        }

        void drawMeshBatch(const Render::DrawingState& drawingState, MeshHandle h, const MeshDrawItem* items, uint32_t count, bool wired)
        {
            Call c;
            c.type = Call::Type::Mesh;
            c.mesh = h;
            c.wired = wired;
            c.items.assign(items, items + count);
            c.state = snapshot(drawingState);
            calls.push_back(c);
        }

        void drawQuads(const Render::DrawingState&, const Render::OverlayQuad*, uint32_t) noexcept {}

        void drawAxis(const Render::DrawingState& drawingState, const Mtx4& world)
        {
            Call c;
            c.type = Call::Type::Axis;
            c.axisWorld = world;
            c.state = snapshot(drawingState);
            calls.push_back(c);
        }

        void clear(const Render::DrawingState& drawingState)
        {
            Call c;
            c.type = Call::Type::Clear;
            c.state = snapshot(drawingState);
            calls.push_back(c);
        }
    };

    using State = RecordingBackend::State;
    using Call = RecordingBackend::Call;
    using TargetHandle = RecordingBackend::TargetHandle;

    bool sameState(const State& a, const State& b)
    {
        return a.framebuffer == b.framebuffer
            && a.depthbuffer == b.depthbuffer
            && a.viewport.x == b.viewport.x && a.viewport.y == b.viewport.y
            && a.viewport.width == b.viewport.width && a.viewport.height == b.viewport.height
            && sameMtx(a.viewProjection, b.viewProjection)
            && sameColor(a.clearColor, b.clearColor)
            && a.light[0] == b.light[0] && a.light[1] == b.light[1] && a.light[2] == b.light[2]
            && a.bend == b.bend
            && std::equal(a.fog, a.fog + 5, b.fog);
    }

    // co kresleni meshe dostane z materialu sve instance; osy a clear material
    // nemaji, takze se u nich neporovnava
    bool sameMaterial(const State& a, const State& b)
    {
        return a.shader == b.shader && a.texture == b.texture && a.textureTint == b.textureTint
            && a.vertexShader == b.vertexShader && a.alphaTest == b.alphaTest && a.cullBack == b.cullBack
            && a.normalMap == b.normalMap && a.normalStrength == b.normalStrength
            && a.specular == b.specular && a.shininess == b.shininess
            && a.softDistance == b.softDistance
            && a.distortion == b.distortion && a.parallaxDepth == b.parallaxDepth
            && a.displacement == b.displacement && a.displacementMap == b.displacementMap && a.displacementTile == b.displacementTile
            && a.measured == b.measured
            && a.displacementReach == b.displacementReach && a.displacementFinest == b.displacementFinest
            && a.secondNormalScale == b.secondNormalScale
            && a.nearFadeStart == b.nearFadeStart
            && a.nearFadeEnd == b.nearFadeEnd;
    }

    // ---- assety pro testy ----

    // lokalni transformace instance: posun i rotace, aby zalezelo na poradi nasobeni
    Mtx4 localOf(int i)
    {
        return Mtx4::Identity().translate(3.0f + i, 2.0f, 1.0f).rotateY(0.7f + 0.1f * i);
    }

    // world matice k-teho drawu - kazda jina, aby sly instance rozlisit
    Mtx4 worldOf(int k)
    {
        return Mtx4::Identity().translate(10.0f * k + 1.0f, 0.5f, -2.0f).rotateY(0.3f);
    }

    // ladici odstin textury texStatic (ostatni zadny nemaji)
    constexpr uint32_t kStaticTint = 0xFF3366CCu;

    struct World
    {
        Assets::ResourceManager res;

        MeshHandle meshA, meshB;
        MeshInstance a[3];        // plnene instance meshe A, kazda jine barvy
        MeshInstance b[2];        // plnene instance meshe B
        MeshInstance aWire;       // drateny model meshe A
        MeshInstance bWire;

        // plnene instance meshe A s jinym nez vychozim materialem
        MeshInstance aSolid[2];   // spolecny material, shader Solid
        MeshInstance aTex[2];     // spolecny material s texturou texStatic
        MeshInstance aTexCopy;    // jiny material se stejnym obsahem jako aTex
        MeshInstance bTex;        // material aTex na meshi B
        MeshInstance aWireUv;     // drateny model se shaderem UvDebug a texturou

        // platna instance a instance s handlem na tentyz slot, ale s jinou generaci
        MeshHandle meshForeign, meshValid;
        MeshInstance foreignInst, validInst;

        // textury pro zachyceni obrazu
        TextureHandle texSame, texSmall;    // dynamicke, backend pro ne ma obraz
        TextureHandle texNoImage;           // dynamicka, ale backend ji nezna
        TextureHandle texStatic;            // NEdynamicka, backend pro ni obraz ma

        World()
        {
            meshA = res.meshRegister(Geometry::MeshFactory::CreateTriangle());
            meshB = res.meshRegister(Geometry::MeshFactory::CreateQuad());

            meshValid = res.meshRegister(Geometry::MeshFactory::CreateTriangle());
            validInst = MeshInstance{ meshValid, localOf(8), Color(80, 80, 80) };
            meshForeign = MeshHandle{ meshValid.index, meshValid.generation + 1u };
            foreignInst = MeshInstance{ meshForeign, localOf(7), Color(70, 70, 70) };

            // Slucovani, poradi a stav se tu testuji BEZ odrezani mimo pohled:
            // meshe vydane pres meshGetDynamic nemaji obalku, takze se podle
            // kontraktu neodrezavaji nikdy. Odrezani testuje testCulling.
            (void)res.meshGetDynamic(meshA);
            (void)res.meshGetDynamic(meshB);
            (void)res.meshGetDynamic(meshValid);

            for (int i = 0; i < 3; ++i)
            {
                a[i] = MeshInstance{ meshA, localOf(i), Color(static_cast<uint8_t>(10 + i), 20, 30) };
            }
            for (int i = 0; i < 2; ++i)
            {
                b[i] = MeshInstance{ meshB, localOf(3 + i), Color(40, static_cast<uint8_t>(50 + i), 60) };
            }
            const Assets::MaterialHandle wire = res.materialRegister({ .wireframe = true });
            aWire = MeshInstance{ meshA, localOf(5), Color(200, 0, 0), wire };
            bWire = MeshInstance{ meshB, localOf(6), Color(0, 200, 0), wire };

            auto texture = [&](bool dynamic)
            {
                Assets::TextureData t;
                t.width = 2;
                t.height = 2;
                t.pixels.assign(4, 0xFF000000u);
                t.dynamic = dynamic;
                return res.textureRegister(std::move(t));
            };
            texSame = texture(true);
            texSmall = texture(true);
            texNoImage = texture(true);
            texStatic = texture(false);
            res.textureSetDebugTint(texStatic, kStaticTint);

            const Assets::MaterialHandle solid = res.materialRegister({ .shader = FragmentShaderId::Solid,
                .vertexShader = &Assets::kVertexProgram<VertexEarthCurvature> });
            // s alfa testem: prehrani ho musi predat zarizeni stejne jako shader
            const Assets::MaterialHandle textured = res.materialRegister({ .shader = FragmentShaderId::TexturedLit,
                .texture = texStatic, .alphaTest = true, .cullBack = true, .normalMap = texSame, .normalStrength = 2.0f, .parallaxDepth = 0.0625f, .displacement = 0.375f, .displacementMap = texStatic, .displacementTile = 2.5f, .measured = { .map = texStatic, .heightRange = 5.0f, .x = 1.0f, .z = 2.0f, .width = 3.0f, .depth = 4.0f }, .specular = 0.25f, .shininess = 80.0f, .softDistance = 1.5f, .secondNormalScale = 1.75f, .distortion = 0.125f,
                .nearFadeStart = 1.25f, .nearFadeEnd = 0.5f });
            const Assets::MaterialHandle texturedCopy = res.materialRegister({ .shader = FragmentShaderId::TexturedLit,
                .texture = texStatic, .alphaTest = true, .cullBack = true });
            const Assets::MaterialHandle wireUv = res.materialRegister({ FragmentShaderId::UvDebug, texSame, true });
            for (int i = 0; i < 2; ++i)
            {
                aSolid[i] = MeshInstance{ meshA, localOf(9 + i), Color(static_cast<uint8_t>(90 + i), 1, 1), solid };
                aTex[i] = MeshInstance{ meshA, localOf(11 + i), Color(static_cast<uint8_t>(110 + i), 2, 2), textured };
            }
            aTexCopy = MeshInstance{ meshA, localOf(13), Color(130, 3, 3), texturedCopy };
            bTex = MeshInstance{ meshB, localOf(14), Color(140, 4, 4), textured };
            aWireUv = MeshInstance{ meshA, localOf(15), Color(150, 5, 5), wireUv };

            res.freeze();
        }
    };

    const TargetHandle kFb{ 0, 0 };
    const TargetHandle kDepth{ 1, 0 };
    const TargetHandle kOtherFb{ 2, 0 };

    // obrazy textur v backendu a textury, ktere je maji
    const TargetHandle kImageSame{ 3, 0 };      // stejny rozmer jako kFb a kDepth
    const TargetHandle kImageSmall{ 4, 0 };     // jiny rozmer nez kterykoli zdroj (lisi se jen vyskou od kFb)
    const TargetHandle kImageStatic{ 5, 0 };    // obraz staticke textury, take jineho rozmeru

    struct Size
    {
        uint32_t width;
        uint32_t height;

        bool operator==(const Size& o) const
        {
            return width == o.width && height == o.height;
        }
    };

    // rozmery obrazu na zacatku prehrani; index = index handlu
    const Size kInitialSizes[] = {
        { 640, 480 },   // kFb
        { 640, 480 },   // kDepth
        { 320, 480 },   // kOtherFb    - od kFb se lisi jen sirkou
        { 640, 480 },   // kImageSame
        { 640, 16 },    // kImageSmall - od kFb se lisi jen vyskou
        { 640, 16 },    // kImageStatic
    };

    // ktery obraz v backendu patri ktere texture (texNoImage zadny nema)
    TargetHandle imageOf(const World& w, TextureHandle t)
    {
        if (t == w.texSame)
        {
            return kImageSame;
        }
        if (t == w.texSmall)
        {
            return kImageSmall;
        }
        if (t == w.texStatic)
        {
            return kImageStatic;
        }
        return RecordingBackend::TARGET_INVALID;
    }

    void setupImages(const World& w, RecordingBackend& backend)
    {
        for (uint32_t i = 0; i < std::size(kInitialSizes); ++i)
        {
            backend.addTarget(TargetHandle{ i, 0 }, kInitialSizes[i].width, kInitialSizes[i].height);
        }
        backend.targets[kDepth.index].descriptor.format = Render::TextureFormat::Depth32F;
        backend.textureImages = { { w.texSame, kImageSame }, { w.texSmall, kImageSmall }, { w.texStatic, kImageStatic } };
    }

    // ---- scenar: plni skutecny DrawList a soucasne stavi ocekavani ----

    struct Event
    {
        enum class Type { Draw, Axis, Clear, Resize, CopyColor, CopyDepthGray };
        Type type = Type::Draw;
        MeshHandle mesh = Assets::MESH_HANDLE_INVALID;
        Assets::MaterialHandle material = Assets::MATERIAL_HANDLE_INVALID;
        bool wired = false;
        Mtx4 transform = Mtx4::Identity();   // Draw: world * local; Axis: world
        Color color = Color::Black();
        State state;                         // stav nastaveny PRED timto commandem

        // Resize: ktery obraz a na jaky rozmer; kopie: odkud a kam
        TargetHandle source = RecordingBackend::TARGET_INVALID;
        TargetHandle destination = RecordingBackend::TARGET_INVALID;
        Size size = { 0, 0 };

        // Cislo useku: zvysi se s kazdym commandem, ktery neni DrawMesh, a s
        // kazdym neplatnym DrawMesh. Dva drawy tehoz useku nic nedeli.
        int segment = 0;
    };

    class Script
    {

    public:

        static constexpr size_t kCapacity = 512;

        Render::DrawList list{ kCapacity };
        std::vector<Event> events;

        // scenar pocita s tim, ze se backendu zmena rozmeru obrazu nepovede
        bool resizeFails = false;

        explicit Script(const World& world) : world(world)
        {
            // vychozi stav kresleni, se kterym se scenar prehrava
            state = RecordingBackend::snapshot(Render::DrawingState{});
            sizes.assign(std::begin(kInitialSizes), std::end(kInitialSizes));
        }

        // Zachyceni barvy: zdrojem je framebuffer nastaveny v tu chvili.
        void copyColor(TextureHandle t)
        {
            ++segment;
            list.copyColor(t);
            expectCapture(Event::Type::CopyColor, state.framebuffer, t);
        }

        // Zachyceni hloubky: zdrojem je depth buffer nastaveny v tu chvili.
        void copyDepthGray(TextureHandle t)
        {
            ++segment;
            list.copyDepthGray(t);
            expectCapture(Event::Type::CopyDepthGray, state.depthbuffer, t);
        }

        void mesh(int k, const MeshInstance& inst)
        {
            const Mtx4 w = worldOf(k);
            list.drawMesh(w, inst);

            const bool known = inst.material == Assets::MATERIAL_HANDLE_INVALID || world.res.materialIsValid(inst.material);
            if (!world.res.meshIsValid(inst.mesh) || !known)
            {
                ++segment;
                return;
            }

            Event e;
            e.type = Event::Type::Draw;
            e.mesh = inst.mesh;
            e.material = inst.material;
            e.transform = w * inst.localTransform;
            e.color = inst.color;
            e.state = state;
            e.segment = segment;

            // vzhled dava material instance (bez materialu plny Lambert bez
            // textury), ladici odstin jen v ladicim rezimu
            const Assets::Material material = world.res.materialIsValid(inst.material)
                ? world.res.materialGet(inst.material)
                : Assets::Material{ FragmentShaderId::Lambert, Assets::TEXTURE_HANDLE_INVALID, false };
            e.wired = material.wireframe;
            e.state.shader = material.shader;
            e.state.vertexShader = material.vertexShader;
            e.state.alphaTest = material.alphaTest;
            e.state.cullBack = material.cullBack;
            e.state.normalMap = normalMaps ? material.normalMap : Assets::TEXTURE_HANDLE_INVALID;
            e.state.normalStrength = material.normalStrength;
            e.state.specular = specular ? material.specular : 0.0f;
            e.state.shininess = material.shininess;
            e.state.softDistance = material.softDistance;
            e.state.distortion = material.distortion;
            e.state.parallaxDepth = material.parallaxDepth * parallaxScale;
            e.state.displacement = material.displacement * displacement.scale;
            e.state.displacementMap = material.displacementMap;
            e.state.displacementTile = material.displacementTile;
            e.state.measured = material.measured;
            e.state.displacementReach = displacement.reach;
            e.state.displacementFinest = displacement.finest;
            e.state.secondNormalScale = material.secondNormalScale;
            e.state.nearFadeStart = material.nearFadeStart;
            e.state.nearFadeEnd = material.nearFadeEnd;
            e.state.texture = material.texture;
            e.state.textureTint = (debugTint && material.texture == world.texStatic) ? kStaticTint : 0xFFFFFFFFu;
            events.push_back(e);
        }

        void axis(int k)
        {
            ++segment;
            const Mtx4 w = worldOf(k);
            list.drawAxis(w);
            Event e;
            e.type = Event::Type::Axis;
            e.transform = w;
            e.state = state;
            e.segment = segment;
            events.push_back(e);
        }

        void clear(const Color& color)
        {
            ++segment;
            list.clear(color);
            state.clearColor = color;
            Event e;
            e.type = Event::Type::Clear;
            e.state = state;
            e.segment = segment;
            events.push_back(e);
        }

        // sloupcova konvence: bod se transformuje jako projection * view * model
        void setView(const Mtx4& m)
        {
            ++segment;
            list.setView(m);
            view = m;
            state.viewProjection = projection * view;
        }

        void setProjection(const Mtx4& m)
        {
            ++segment;
            list.setProjection(m);
            projection = m;
            state.viewProjection = projection * view;
        }

        void setViewport(const Viewport& v)
        {
            ++segment;
            list.setViewport(v);
            state.viewport = v;
        }

        void setFramebuffer(TargetHandle t)
        {
            ++segment;
            list.setFramebuffer(t);
            state.framebuffer = t;
        }

        void setDepthbuffer(TargetHandle t)
        {
            ++segment;
            list.setDepthbuffer(t);
            state.depthbuffer = t;
        }

        void setDebugTint(bool enabled)
        {
            ++segment;
            list.setDebugTint(enabled);
            debugTint = enabled;
        }

        void setNormalMaps(bool enabled)
        {
            ++segment;
            list.setNormalMaps(enabled);
            normalMaps = enabled;
        }

        void setSpecular(bool enabled)
        {
            ++segment;
            list.setSpecular(enabled);
            specular = enabled;
        }

        void setParallax(float scale)
        {
            ++segment;
            list.setParallax(scale);
            parallaxScale = scale >= 0.0f && std::isfinite(scale) ? scale : 0.0f;
        }

        void setDisplacement(const Render::Displacement& given, const Render::Displacement& expected)
        {
            ++segment;
            list.setDisplacement(given);
            displacement = expected;
        }

        void setBend(float bend)
        {
            ++segment;
            list.setVertexParams<VertexEarthCurvature>({ bend });
            state.bend = bend;
        }

        void setFog(uint32_t k)
        {
            ++segment;
            const Color color(uint8_t(10 * k), 0, 0);
            const float height = k == 2 ? 3.0f : 0.0f;
            if (height > 0.0f)
            {
                list.setHeightFog(color, float(k), 7.0f, height, 0.5f);
            }
            else
            {
                list.setFog(color, float(k));
            }
            state.fog[0] = 10.0f * k;
            state.fog[1] = float(k);
            state.fog[2] = height > 0.0f ? 7.0f : 0.0f;
            state.fog[3] = height;
            state.fog[4] = height > 0.0f ? 0.5f : 0.0f;
        }

        void setLight(float x, float y, float z)
        {
            ++segment;
            list.setLight(Vec4(x, y, z, 0.0f));
            state.light[0] = x;
            state.light[1] = y;
            state.light[2] = z;
        }

        // bezny zacatek pruchodu: targety vcetne hloubky, tedy podminky pro slucovani
        void beginPassWithDepth()
        {
            setFramebuffer(kFb);
            setDepthbuffer(kDepth);
        }

    private:

        // Co ma backend po zachyceni dostat, podle kontraktu: nic, kdyz neni
        // odkud nebo kam kopirovat nebo textura neni dynamicka; jinak nejdriv zmenu rozmeru cile (jen kdyz
        // se lisi od zdroje) a potom kopii.
        void expectCapture(Event::Type type, TargetHandle source, TextureHandle texture)
        {
            if (source == RecordingBackend::TARGET_INVALID)
            {
                return;
            }

            // zachytava se jen do dynamicke textury z uloziste
            if (!world.res.textureIsValid(texture) || !world.res.textureGet(texture).dynamic)
            {
                return;
            }

            const TargetHandle destination = imageOf(world, texture);
            if (destination == RecordingBackend::TARGET_INVALID || destination == source)
            {
                return;
            }

            if (!(sizes[destination.index] == sizes[source.index]))
            {
                Event r;
                r.type = Event::Type::Resize;
                r.destination = destination;
                r.size = sizes[source.index];
                r.state = state;
                r.segment = segment;
                events.push_back(r);

                if (resizeFails)
                {
                    return;
                }
                sizes[destination.index] = sizes[source.index];
            }

            Event e;
            e.type = type;
            e.source = source;
            e.destination = destination;
            e.state = state;
            e.segment = segment;
            events.push_back(e);
        }

        const World& world;
        State state;
        bool debugTint = false;
        bool normalMaps = true;
        float parallaxScale = 1.0f;
        Render::Displacement displacement;
        bool specular = true;
        Mtx4 view = Mtx4::Identity();
        Mtx4 projection = Mtx4::Identity();
        int segment = 0;
        std::vector<Size> sizes;    // rozmery obrazu, jak je scenar ocekava
    };

    // ---- prehrani a porovnani ----

    struct Played
    {
        RecordingBackend backend;
        std::string problem;            // prazdne = backend dostal presne to, co mel
        std::vector<size_t> meshCalls;  // pocty instanci v jednotlivych volanich kresleni meshe
        Render::SubmitState reports;  // ktere chyby hry prehrani nahlasilo
    };

    // Projde zaznam backendu proti ocekavani. Volani kresleni meshe s n
    // instancemi musi pokryt n PO SOBE JDOUCICH ocekavanych drawu; uvnitr
    // volani se instance paruji bez ohledu na poradi.
    std::string compare(const std::vector<Event>& events, const RecordingBackend& backend)
    {
        if (backend.unknownTargetUsed)
        {
            return "backend dostal handle obrazu, ktery neexistuje";
        }

        size_t e = 0;
        for (size_t c = 0; c < backend.calls.size(); ++c)
        {
            const Call& call = backend.calls[c];
            const std::string where = "volani " + std::to_string(c) + ": ";

            if (call.type == Call::Type::Mesh)
            {
                const size_t n = call.items.size();
                if (n == 0)
                {
                    return where + "davka bez instanci";
                }
                if (e + n > events.size())
                {
                    return where + "vic instanci, nez bylo commandu";
                }
                if (call.wired && n != 1)
                {
                    return where + "drateny model v davce";
                }
                if (n > 1 && call.state.depthbuffer == RecordingBackend::TARGET_INVALID)
                {
                    return where + "davka bez nastaveneho depth bufferu";
                }

                std::vector<bool> used(n, false);
                for (size_t k = 0; k < n; ++k)
                {
                    const Event& x = events[e + k];
                    if (x.type != Event::Type::Draw)
                    {
                        return where + "davka presahla pres jiny command nez DrawMesh";
                    }
                    if (!(x.mesh == call.mesh))
                    {
                        return where + "instance jineho meshe";
                    }
                    if (x.wired != call.wired)
                    {
                        return where + "nesouhlasi priznak drateneho modelu";
                    }
                    if (!sameState(x.state, call.state))
                    {
                        return where + "kresleni videlo jiny stav, nez byl nastaven";
                    }
                    if (!sameMaterial(x.state, call.state))
                    {
                        return where + "kresleni nedostalo material sve instance";
                    }

                    bool found = false;
                    for (size_t j = 0; j < n && !found; ++j)
                    {
                        if (used[j])
                        {
                            continue;
                        }
                        if (sameMtx(call.items[j].transform, x.transform) && sameColor(call.items[j].color, x.color))
                        {
                            used[j] = true;
                            found = true;
                        }
                    }
                    if (!found)
                    {
                        return where + "chybi instance se spravnou transformaci a barvou";
                    }
                }
                e += n;
                continue;
            }

            if (e >= events.size())
            {
                return where + "volani navic";
            }
            const Event& x = events[e];

            if (call.type == Call::Type::Resize)
            {
                if (x.type != Event::Type::Resize)
                {
                    return where + "zmena rozmeru obrazu, kterou seznam nepredepsal";
                }
                if (!(call.destination == x.destination))
                {
                    return where + "zmena rozmeru jineho obrazu";
                }
                if (!(Size{ call.width, call.height } == x.size))
                {
                    return where + "zmena na jiny rozmer, nez ma zdroj";
                }
                ++e;
                continue;
            }

            if (call.type == Call::Type::CopyColor || call.type == Call::Type::CopyDepthGray)
            {
                const Event::Type expected = (call.type == Call::Type::CopyColor)
                    ? Event::Type::CopyColor : Event::Type::CopyDepthGray;
                if (x.type != expected)
                {
                    return where + "zachyceni mimo poradi nebo jineho druhu";
                }
                if (!(call.source == x.source))
                {
                    return where + "zachyceni z jineho zdroje, nez byl nastaven";
                }
                if (!(call.destination == x.destination))
                {
                    return where + "zachyceni do jineho obrazu, nez ma textura";
                }
                if (!call.sizesMatched)
                {
                    return where + "cil nemel pri kopii rozmer zdroje";
                }
                ++e;
                continue;
            }

            if (call.type == Call::Type::Axis)
            {
                if (x.type != Event::Type::Axis)
                {
                    return where + "osy mimo poradi";
                }
                if (!sameMtx(call.axisWorld, x.transform))
                {
                    return where + "osy s jinou transformaci";
                }
            }
            else
            {
                if (x.type != Event::Type::Clear)
                {
                    return where + "clear mimo poradi";
                }
            }
            if (!sameState(x.state, call.state))
            {
                return where + "volani videlo jiny stav, nez byl nastaven";
            }
            ++e;
        }

        if (e != events.size())
        {
            return "nevykresleno " + std::to_string(events.size() - e) + " z " + std::to_string(events.size()) + " commandu";
        }
        return "";
    }

    // prehraje scenar pres testovanou funkci; arena ma za koncem hlidany okraj
    Played play(const World& world, const Script& script, size_t arenaCapacity = Script::kCapacity)
    {
        const size_t kGuard = 32;
        const MeshDrawItem sentinel{ Mtx4::Identity(), Color(1, 2, 3, 4) };
        std::vector<MeshDrawItem> arena(arenaCapacity + kGuard, sentinel);

        Played p;
        setupImages(world, p.backend);
        p.backend.resizeFails = script.resizeFails;
        Render::DrawingState drawingState;
        Render::submitDrawList(p.backend, drawingState, script.list.begin(), script.list.end(),
                               world.res, arena.data(), arenaCapacity, p.reports);

        p.problem = compare(script.events, p.backend);
        for (size_t i = arenaCapacity; i < arena.size(); ++i)
        {
            if (!sameColor(arena[i].color, sentinel.color))
            {
                p.problem = "zapis za konec areny davky";
                break;
            }
        }

        for (const Call& c : p.backend.calls)
        {
            if (c.type == Call::Type::Mesh)
            {
                p.meshCalls.push_back(c.items.size());
            }
        }
        return p;
    }

    bool sizesAre(const Played& p, std::initializer_list<size_t> expected)
    {
        return p.meshCalls == std::vector<size_t>(expected);
    }

    std::string sizesText(const Played& p)
    {
        std::string s = "[";
        for (size_t i = 0; i < p.meshCalls.size(); ++i)
        {
            s += (i ? "," : "") + std::to_string(p.meshCalls[i]);
        }
        return s + "]";
    }

    // ok = backend dostal presne to, co scenar predepsal
    void checkPlayed(const Played& p, const std::string& what)
    {
        GLibppTests::check(p.problem.empty(), what + (p.problem.empty() ? "" : " (" + p.problem + ")"));
    }

    // ---- testy ----

    void testMerging()
    {
        using GLibppTests::check;
        World w;

        {
            Script s(w);
            s.beginPassWithDepth();
            s.mesh(0, w.a[0]);
            s.mesh(1, w.a[1]);
            s.mesh(2, w.a[2]);
            s.mesh(3, w.a[0]);
            const Played p = play(w, s);
            checkPlayed(p, "davky: ctyri plnene instance tehoz meshe se vykresli spravne");
            check(sizesAre(p, { 4 }), "davky: ... a to jednim volanim backendu " + sizesText(p));
        }
        {
            // ruzne barvy a ruzne lokalni transformace davku nedeli - klicem je jen mesh
            Script s(w);
            s.beginPassWithDepth();
            s.mesh(0, w.a[0]);
            s.mesh(1, w.a[1]);
            s.mesh(2, w.b[0]);
            s.mesh(3, w.b[1]);
            s.mesh(4, w.a[2]);
            const Played p = play(w, s);
            checkPlayed(p, "davky: zmena meshe - kazda instance ma svou transformaci, barvu a mesh");
            check(sizesAre(p, { 2, 2, 1 }), "davky: zmena meshe davku ukonci " + sizesText(p));
        }
        {
            // handly na tentyz slot registru, lisi se jen generaci
            const bool precondition = w.meshForeign.index == w.meshValid.index
                && w.meshForeign.generation != w.meshValid.generation;
            // instance s neplatnym handlem je chyba hry (v Debug assert)
            Core::ScopedContractAssertsOff releaseBehaviour;
            Script s(w);
            s.beginPassWithDepth();
            s.mesh(0, w.foreignInst);
            s.mesh(1, w.validInst);
            s.mesh(2, w.foreignInst);
            const Played p = play(w, s);
            check(precondition, "davky (generace): predpoklad testu - dva handly sdili slot a lisi se generaci");
            checkPlayed(p, "davky (generace): instance s cizi generaci se nepripoji k meshi v tomtez slotu a nekresli se");
            check(p.reports.reported == (1u << static_cast<uint32_t>(Render::SubmitMisuse::UnknownMesh)),
                "davky (generace): instance s cizi generaci se nahlasi jako chyba hry");
        }
    }

    void testRunBoundaries()
    {
        using GLibppTests::check;
        World w;

        {
            Script s(w);
            s.beginPassWithDepth();
            s.setLight(1.0f, 0.0f, 0.0f);
            s.mesh(0, w.a[0]);
            s.mesh(1, w.a[1]);
            s.setLight(0.0f, 1.0f, 0.0f);
            s.mesh(2, w.a[2]);
            s.mesh(3, w.a[0]);
            const Played p = play(w, s);
            checkPlayed(p, "hranice useku: draw pred SetLight vidi stare svetlo, draw za nim nove");
            check(sizesAre(p, { 2, 2 }), "hranice useku: SetLight davku rozdeli " + sizesText(p));
        }
        {
            Script s(w);
            s.beginPassWithDepth();
            s.mesh(0, w.a[0]);
            s.mesh(1, w.a[1]);
            s.setDebugTint(true);
            s.mesh(2, w.a[0]);
            s.mesh(3, w.a[1]);
            s.axis(4);
            s.mesh(5, w.a[0]);
            s.mesh(6, w.a[1]);
            s.clear(Color(9, 8, 7));
            s.mesh(7, w.a[0]);
            s.mesh(8, w.a[1]);
            const Played p = play(w, s);
            checkPlayed(p, "hranice useku: SetDebugTint, DrawAxis a Clear zustavaji na svem miste v poradi");
            check(sizesAre(p, { 2, 2, 2, 2 }), "hranice useku: kazdy z nich davku rozdeli " + sizesText(p));
        }
    }

    // Instance je hodnota hry (Registr-3): vznika a meni se za behu, uloziste
    // je pritom zmrazene.
    void testInstanceAtRuntime()
    {
        using GLibppTests::check;
        World w;   // uz po freeze()

        Script s(w);
        s.beginPassWithDepth();
        {
            MeshInstance fresh{ .mesh = w.meshA, .color = Color(1, 2, 3) };
            s.mesh(0, fresh);
            fresh.color = Color(200, 100, 50);       // zmena po vlozeni predchozi command nemeni
            s.mesh(1, fresh);
            fresh.localTransform = Mtx4::Scaling(2.0f);
            s.mesh(2, fresh);
        }                                            // a instance uz ani nemusi existovat
        s.mesh(3, w.a[0]);
        const Played p = play(w, s);
        checkPlayed(p, "instance za behu: kazdy draw ma odstin a transformaci, jake mela v okamziku vlozeni");
        check(sizesAre(p, { 4 }), "instance za behu: slucuje se s ostatnimi tehoz meshe a materialu " + sizesText(p));
        // nezavisle na Scriptu
        check(p.backend.calls.size() == 1 && p.backend.calls[0].items.size() == 4
              && p.problem.empty() && p.reports.reported == 0, "instance za behu: nic se nehlasi jako chyba");
    }

    // Material instance (Registr-2): urcuje shader, texturu i dratovy rezim
    // sveho kresleni a je soucasti klice davky.
    void testMaterials()
    {
        using GLibppTests::check;
        World w;

        {
            Script s(w);
            s.beginPassWithDepth();
            s.mesh(0, w.a[0]);
            s.mesh(1, w.a[1]);
            s.mesh(2, w.aSolid[0]);
            s.mesh(3, w.aSolid[1]);
            s.mesh(4, w.a[2]);
            const Played p = play(w, s);
            checkPlayed(p, "material: kazda instance se kresli shaderem sveho materialu");
            check(sizesAre(p, { 2, 2, 1 }), "material: zmena materialu tehoz meshe davku ukonci " + sizesText(p));
        }
        {
            Script s(w);
            s.beginPassWithDepth();
            s.mesh(0, w.aTex[0]);
            s.mesh(1, w.aTex[1]);
            s.mesh(2, w.a[0]);
            const Played p = play(w, s);
            checkPlayed(p, "material: textura ani shader nezustanou navazane pro dalsi instanci bez materialu");
            check(sizesAre(p, { 2, 1 }), "material: instance ruzneho odstinu se spolecnym materialem jdou v jedne davce " + sizesText(p));
            // nezavisle na Scriptu
            const bool direct = p.backend.calls.size() == 2
                && p.backend.calls[0].state.shader == FragmentShaderId::TexturedLit && p.backend.calls[0].state.texture == w.texStatic
                && p.backend.calls[1].state.shader == FragmentShaderId::Lambert
                && p.backend.calls[1].state.texture == Assets::TEXTURE_HANDLE_INVALID && !p.backend.calls[1].wired;
            check(direct, "material: instance bez materialu = plny Lambert bez textury");
        }
        {
            Script s(w);
            s.beginPassWithDepth();
            s.mesh(0, w.aTex[0]);
            s.mesh(1, w.aTexCopy);
            s.mesh(2, w.bTex);
            const Played p = play(w, s);
            checkPlayed(p, "material: dva materialy se stejnym obsahem i jeden material na dvou meshich se vykresli spravne");
            check(sizesAre(p, { 1, 1, 1 }), "material: klicem davky je handle materialu a mesh " + sizesText(p));
        }
        {
            Script s(w);
            s.beginPassWithDepth();
            s.mesh(0, w.aWireUv);
            s.mesh(1, w.aTex[0]);
            s.mesh(2, w.aWire);
            const Played p = play(w, s);
            checkPlayed(p, "material: drateny model ma shader a texturu sveho materialu");
        }
        {
            // ladici odstin je stav pruchodu: plati od sveho mista v seznamu
            // a jen pro texturu, ktera ho ma
            Script s(w);
            s.beginPassWithDepth();
            s.mesh(0, w.aTex[0]);
            s.setDebugTint(true);
            s.mesh(1, w.aTex[0]);
            s.mesh(2, w.a[0]);
            s.setDebugTint(false);
            s.mesh(3, w.aTex[0]);
            const Played p = play(w, s);
            checkPlayed(p, "ladici odstin: plati od sveho mista v seznamu do vypnuti");
        }
        {
            // dalsi snimek zacina bez ladiciho odstinu, i kdyz ho predchozi
            // nechal zapnuty (SubmitState drzi volajici pres snimky)
            Render::DrawList on(4), next(4);
            on.setDebugTint(true);
            on.drawMesh(Mtx4::Identity(), w.aTex[0]);
            next.drawMesh(Mtx4::Identity(), w.aTex[0]);
            RecordingBackend backend;
            Render::SubmitState state;
            Render::DrawingState drawingState;
            MeshDrawItem arena[4];
            for (const Render::DrawList* l : { &on, &next })
            {
                Render::submitDrawList(backend, drawingState, l->begin(), l->end(), w.res, arena, std::size(arena), state);
            }
            check(backend.calls.size() == 2 && backend.calls[0].state.textureTint == kStaticTint
                  && backend.calls[1].state.textureTint == 0xFFFFFFFFu,
                "ladici odstin: dalsi snimek zacina bez nej, i kdyz ho predchozi nevypnul");
        }
    }

    void testWireframe()
    {
        using GLibppTests::check;
        World w;

        {
            Script s(w);
            s.beginPassWithDepth();
            s.mesh(0, w.aWire);
            s.mesh(1, w.aWire);
            s.mesh(2, w.aWire);
            const Played p = play(w, s);
            checkPlayed(p, "drateny model: kazdy se kresli zvlast, jako drateny a v poradi");
            check(sizesAre(p, { 1, 1, 1 }), "drateny model: tri draty = tri volani " + sizesText(p));
        }
        {
            // drat mezi dvema plnymi instancemi tehoz meshe: poradi je nosne
            // (drat hloubku ignoruje), takze se pres nej slucovat nesmi
            Script s(w);
            s.beginPassWithDepth();
            s.mesh(0, w.a[0]);
            s.mesh(1, w.aWire);
            s.mesh(2, w.a[1]);
            const Played p = play(w, s);
            checkPlayed(p, "drateny model: uprostred useku zustane na svem miste a neslouci se s plnymi");
            check(sizesAre(p, { 1, 1, 1 }), "drateny model: plny, drat, plny = tri volani " + sizesText(p));
        }
        {
            Script s(w);
            s.beginPassWithDepth();
            s.mesh(0, w.a[0]);
            s.mesh(1, w.a[1]);
            s.mesh(2, w.bWire);
            s.mesh(3, w.b[0]);
            s.mesh(4, w.b[1]);
            const Played p = play(w, s);
            checkPlayed(p, "drateny model: davky pred nim a za nim zustavaji spravne");
            check(sizesAre(p, { 2, 1, 2 }), "drateny model: davka, drat, davka " + sizesText(p));
        }
    }

    void testNoDepth()
    {
        using GLibppTests::check;
        World w;

        {
            // bez hloubky rozhoduje o vysledku poradi kresleni - neslucuje se nic
            Script s(w);
            s.setFramebuffer(kFb);
            s.mesh(0, w.a[0]);
            s.mesh(1, w.a[1]);
            s.mesh(2, w.a[2]);
            const Played p = play(w, s);
            checkPlayed(p, "bez depth bufferu: instance se kresli spravne a v poradi");
            check(sizesAre(p, { 1, 1, 1 }), "bez depth bufferu: neslucuje se " + sizesText(p));
        }
        {
            // hloubka odpojena uprostred pruchodu
            Script s(w);
            s.beginPassWithDepth();
            s.mesh(0, w.a[0]);
            s.mesh(1, w.a[1]);
            s.setDepthbuffer(RecordingBackend::TARGET_INVALID);
            s.mesh(2, w.a[0]);
            s.mesh(3, w.a[1]);
            s.setDepthbuffer(kDepth);
            s.mesh(4, w.a[0]);
            s.mesh(5, w.a[1]);
            const Played p = play(w, s);
            checkPlayed(p, "depth buffer: odpojeni a opetovne pripojeni vidi kazdy draw spravne");
            check(sizesAre(p, { 2, 1, 1, 2 }), "depth buffer: slucuje se jen tam, kde je pripojeny " + sizesText(p));
            check(p.reports.reported == 0, "depth buffer: odpojeni (TARGET_INVALID) neni chyba hry - nic se nehlasi");
        }
    }

    void testInvalidHandles()
    {
        using GLibppTests::check;
        World w;

        const MeshInstance never{};                           // vychozi = neplatny
        MeshInstance wrongGen = w.a[0];                             // mesh, ktery uz neni
        wrongGen.mesh.generation += 1;
        MeshInstance wrongMaterial = w.a[0];
        wrongMaterial.material = Assets::MaterialHandle{ 40, 0 };

        {
            // INVALID je bezny stav (prvni snimky): tise, bez hlaseni
            Script s(w);
            s.beginPassWithDepth();
            s.mesh(0, never);
            s.mesh(1, never);
            const Played p = play(w, s);
            check(p.problem.empty() && p.backend.calls.empty() && p.reports.reported == 0,
                "neplatny handle: INVALID nevyvola zadne volani backendu ani hlaseni");
        }

        // handle, ktery neni INVALID a nicemu nepatri, je chyba hry: v Debug
        // by zastavil assert, tady se overuje chovani z Release
        Core::ScopedContractAssertsOff releaseBehaviour;
        {
            Script s(w);
            s.beginPassWithDepth();
            s.mesh(0, wrongGen);
            const Played p = play(w, s);
            check(p.problem.empty() && p.backend.calls.empty(),
                "neplatny handle: cizi generace nevyvola zadne volani backendu");
            check(p.reports.reported == (1u << static_cast<uint32_t>(Render::SubmitMisuse::UnknownMesh)),
                "neplatny handle: cizi generace se nahlasi jako chyba hry (a nic jineho)");
        }
        {
            // material, ktery v ulozisti neni: nekresli se ani vychozim
            Script s(w);
            s.beginPassWithDepth();
            s.mesh(0, wrongMaterial);
            const Played p = play(w, s);
            check(p.problem.empty() && p.backend.calls.empty()
                  && p.reports.reported == (1u << static_cast<uint32_t>(Render::SubmitMisuse::UnknownMaterial)),
                "neplatny handle: cizi material se nekresli a nahlasi se svym druhem");
        }
        {
            // na zacatku, uprostred i na konci useku
            Script s(w);
            s.beginPassWithDepth();
            s.mesh(0, never);
            s.mesh(1, w.a[0]);
            s.mesh(2, wrongGen);
            s.mesh(3, w.a[1]);
            s.mesh(4, wrongMaterial);
            s.mesh(5, w.a[2]);
            s.mesh(6, never);
            s.setLight(0.0f, 1.0f, 0.0f);
            s.mesh(7, w.aWire);
            s.mesh(8, wrongGen);
            s.mesh(9, w.aWire);
            const Played p = play(w, s);
            checkPlayed(p, "neplatny handle: preskoci se a vsechny platne instance kolem nej se vykresli prave jednou");
        }
        {
            // Set* s neznamym targetem: nenavaze se, kresleni az do dalsiho
            // Set* jde do nicim (backend vidi TARGET_INVALID), pak normalne
            const TargetHandle unknown{ 40, 0 };
            Script s(w);
            s.beginPassWithDepth();
            s.list.setFramebuffer(unknown);
            s.list.setDepthbuffer(unknown);
            s.list.clear(Color(1, 2, 3));
            s.list.setFramebuffer(kFb);
            s.list.clear(Color(4, 5, 6));
            Played p = play(w, s);
            const bool unbound = p.backend.calls.size() == 2
                && p.backend.calls[0].state.framebuffer == RecordingBackend::TARGET_INVALID
                && p.backend.calls[0].state.depthbuffer == RecordingBackend::TARGET_INVALID
                && p.backend.calls[1].state.framebuffer == kFb;
            check(unbound && !p.backend.unknownTargetUsed,
                "neznamy target: nenavaze se (backend vidi TARGET_INVALID) a dalsi Set* plati normalne");
            check(p.reports.wasReported(Render::SubmitMisuse::UnknownFramebuffer)
                  && p.reports.wasReported(Render::SubmitMisuse::UnknownDepthbuffer),
                "neznamy target: framebuffer i depth buffer se nahlasi");
        }
        {
            // target druheho druhu: hloubkovy jako framebuffer, barevny jako
            // depth buffer (Chyba-17) - nenavaze se a kazdy druh se nahlasi
            Script s(w);
            s.beginPassWithDepth();
            s.list.setFramebuffer(kDepth);
            s.list.setDepthbuffer(kFb);
            s.list.clear(Color(1, 2, 3));
            const Played p = play(w, s);
            check(p.backend.calls.size() == 1
                && p.backend.calls[0].state.framebuffer == RecordingBackend::TARGET_INVALID
                && p.backend.calls[0].state.depthbuffer == RecordingBackend::TARGET_INVALID,
                "target druheho druhu: nenavaze se jako framebuffer ani jako depth buffer");
            check(p.reports.reported == ((1u << static_cast<uint32_t>(Render::SubmitMisuse::DepthAsFramebuffer))
                                       | (1u << static_cast<uint32_t>(Render::SubmitMisuse::ColorAsDepthbuffer))),
                "target druheho druhu: oba pripady se nahlasi jako chyba hry");

            Script onlyDepth(w);
            onlyDepth.beginPassWithDepth();
            onlyDepth.list.setFramebuffer(kDepth);
            check(play(w, onlyDepth).reports.reported == (1u << static_cast<uint32_t>(Render::SubmitMisuse::DepthAsFramebuffer)),
                "target druheho druhu: hloubkovy ve SetFramebuffer se hlasi svym druhem");
        }
        {
            // zachyceni do textury, ktera neni v ulozisti
            Script s(w);
            s.beginPassWithDepth();
            s.list.copyColor(TextureHandle{ 40, 0 });
            const Played p = play(w, s);
            check(p.backend.calls.empty()
                  && p.reports.reported == (1u << static_cast<uint32_t>(Render::SubmitMisuse::UnknownCaptureTexture)),
                "zachyceni do nezname textury: nic se nekopiruje a nahlasi se jako chyba hry");
        }
        {
            // tataz chyba v kazdem snimku se nahlasi jen jednou za beh:
            // SubmitState drzi volajici pres snimky
            drainLog();
            Script s(w);
            s.beginPassWithDepth();
            s.mesh(0, wrongGen);
            s.mesh(1, wrongGen);
            Render::SubmitState reports;
            RecordingBackend backend;
            setupImages(w, backend);
            MeshDrawItem arena[Script::kCapacity];
            for (int frame = 0; frame < 3; ++frame)
            {
                Render::DrawingState drawingState;
                Render::submitDrawList(backend, drawingState, s.list.begin(), s.list.end(), w.res, arena, std::size(arena), reports);
            }
            check(takeErrors("DrawMesh s meshem") == 1,
                "neplatny handle: hlaseni nese druh chyby a za tri snimky prijde jedno");
        }
    }

    void testState()
    {
        using GLibppTests::check;
        World w;

        // view a projekce, ktere spolu nekomutuji
        const Mtx4 view = Mtx4::Identity().translate(1.0f, 2.0f, 3.0f).rotateY(0.4f);
        const Mtx4 projection = Mtx4::Perspective(0.9f, 4.0f / 3.0f, 0.1f, 100.0f);
        const Mtx4 view2 = Mtx4::Identity().translate(-4.0f, 0.0f, 9.0f).rotateY(-1.1f);

        Script s(w);
        s.setFramebuffer(kFb);
        s.setDepthbuffer(kDepth);
        s.setView(view);
        s.setProjection(projection);
        s.setViewport(Viewport{ 0, 0, 640, 480 });
        s.clear(Color(10, 20, 30));
        s.mesh(0, w.aTex[0]);
        s.axis(1);

        // zmena kazde casti stavu zvlast, po kazde jeden draw
        s.setView(view2);
        s.mesh(2, w.a[0]);
        s.setViewport(Viewport{ 8, 16, 320, 200 });
        s.mesh(3, w.b[0]);
        s.setFramebuffer(kOtherFb);
        s.mesh(4, w.a[1]);
        s.setDebugTint(true);
        s.mesh(5, w.aTex[1]);
        s.setNormalMaps(false);
        s.mesh(5, w.aTex[1]);
        s.setNormalMaps(true);
        s.setSpecular(false);
        s.mesh(5, w.aTex[1]);
        s.setSpecular(true);
        s.mesh(5, w.aTex[1]);
        for (const float scale : { 2.5f, 0.0f, -1.0f, INFINITY, NAN, 1.0f })
        {
            s.setParallax(scale);
            s.mesh(5, w.aTex[1]);
        }
        const float most = Render::Displacement::kLargestScale;
        const float shortest = Render::Displacement::kShortestEdge;
        const std::pair<Render::Displacement, Render::Displacement> displacements[] = {
            { { 2.0f, 50.0f, 0.25f }, { 2.0f, 50.0f, 0.25f } },
            { { most + 1.0f, 50.0f, 0.0f }, { most, 50.0f, shortest } },
            { { -1.0f, 50.0f, 0.25f }, { 0.0f, 50.0f, 0.25f } },
            { { 2.0f, 0.0f, 0.25f }, { .scale = 0.0f } },
            { { INFINITY, 50.0f, 0.25f }, { .scale = 0.0f } },
            { { 1.0f, 30.0f, 0.5f }, { 1.0f, 30.0f, 0.5f } },
        };
        for (const auto& [given, expected] : displacements)
        {
            s.setDisplacement(given, expected);
            s.mesh(5, w.aTex[1]);
        }
        s.setDepthbuffer(RecordingBackend::TARGET_INVALID);
        s.mesh(6, w.b[1]);
        s.setLight(-0.4f, 0.6f, 0.7f);
        s.mesh(8, w.a[0]);
        s.clear(Color(200, 100, 50));
        s.axis(7);

        const Played p = play(w, s);
        checkPlayed(p, "stav: kazde kresleni i clear vidi presne stav nastaveny pred nim");
        check(p.reports.reported == 0, "stav: platny stav ani odpojeny depth buffer (INVALID) se nehlasi");

        // nezavisle na Scriptu: projekce * view, ne naopak
        bool vpOk = false;
        for (const Call& c : p.backend.calls)
        {
            if (c.type == Call::Type::Mesh)
            {
                vpOk = sameMtx(c.state.viewProjection, projection * view);
                break;
            }
        }
        check(vpOk, "stav: prvni draw vidi matici projection * view");

        bool clearOk = false;
        for (const Call& c : p.backend.calls)
        {
            if (c.type == Call::Type::Clear)
            {
                clearOk = sameColor(c.state.clearColor, Color(10, 20, 30));
                break;
            }
        }
        check(clearOk, "stav: Clear maze barvou ze sveho commandu");
    }

    void testArena()
    {
        using GLibppTests::check;
        World w;

        Script s(w);
        s.beginPassWithDepth();
        for (int k = 0; k < 8; ++k)
        {
            s.mesh(k, w.a[k % 3]);
        }

        {
            const Played p = play(w, s, 3);
            bool fits = true;
            for (const size_t n : p.meshCalls)
            {
                fits = fits && n <= 3;
            }
            checkPlayed(p, "arena: usek delsi nez arena se vykresli cely a nezapise se za jeji konec");
            check(fits && p.meshCalls.size() < 8,
                "arena: zadna davka neni vetsi nez arena a porad se slucuje " + sizesText(p));
        }
        {
            const Played p = play(w, s, 0);
            checkPlayed(p, "arena: s prazdnou arenou se vsechno vykresli po jednom");
        }
    }

    // pocet volani daneho druhu a index prvniho z nich
    size_t countCalls(const RecordingBackend& backend, Call::Type type)
    {
        size_t n = 0;
        for (const Call& c : backend.calls)
        {
            if (c.type == type)
            {
                ++n;
            }
        }
        return n;
    }

    size_t firstCall(const RecordingBackend& backend, Call::Type type)
    {
        for (size_t i = 0; i < backend.calls.size(); ++i)
        {
            if (backend.calls[i].type == type)
            {
                return i;
            }
        }
        return backend.calls.size();
    }

    void testCapture()
    {
        using GLibppTests::check;
        World w;

        {
            // zachyceni uprostred kresleni: pred nim dva drawy, za nim jeden
            Script s(w);
            s.beginPassWithDepth();
            s.mesh(0, w.a[0]);
            s.mesh(1, w.a[1]);
            s.copyColor(w.texSame);
            s.mesh(2, w.a[2]);
            s.copyDepthGray(w.texSame);
            const Played p = play(w, s);
            checkPlayed(p, "zachyceni: barva i hloubka se zkopiruji na svem miste v poradi");
            check(sizesAre(p, { 2, 1 }), "zachyceni: davka zachyceni neprekroci " + sizesText(p));

            // nezavisle na Scriptu: kdo, odkud, kam a kdy
            const size_t color = firstCall(p.backend, Call::Type::CopyColor);
            const size_t depth = firstCall(p.backend, Call::Type::CopyDepthGray);
            const bool found = color < p.backend.calls.size() && depth < p.backend.calls.size();
            check(found && p.backend.calls.size() == 4 && color == 1 && depth == 3,
                "zachyceni: barva prijde po prvnich dvou drawech a pred tretim, hloubka az po nem");
            check(found && p.backend.calls[color].source == kFb && p.backend.calls[color].destination == kImageSame,
                "zachyceni barvy: z nastaveneho framebufferu do obrazu textury");
            check(found && p.backend.calls[depth].source == kDepth && p.backend.calls[depth].destination == kImageSame,
                "zachyceni hloubky: z nastaveneho depth bufferu do obrazu textury");
            check(countCalls(p.backend, Call::Type::Resize) == 0,
                "zachyceni: obraz stejneho rozmeru jako zdroj se nemeni");
        }
        {
            // zdrojem je framebuffer nastaveny v okamziku commandu, ne prvni ani posledni
            Script s(w);
            s.setFramebuffer(kFb);
            s.copyColor(w.texSame);
            s.setFramebuffer(kOtherFb);
            s.copyColor(w.texSame);
            const Played p = play(w, s);
            checkPlayed(p, "zachyceni: zdrojem je framebuffer nastaveny pred commandem");

            std::vector<TargetHandle> sources;
            for (const Call& c : p.backend.calls)
            {
                if (c.type == Call::Type::CopyColor)
                {
                    sources.push_back(c.source);
                }
            }
            check(sources.size() == 2 && sources[0] == kFb && sources[1] == kOtherFb,
                "zachyceni: prvni kopie je z prvniho framebufferu, druha z druheho");
        }
        {
            // jiny rozmer nez zdroj: nejdriv zmena rozmeru, pak kopie; podruhe uz jen kopie
            Script s(w);
            s.beginPassWithDepth();
            s.copyColor(w.texSmall);
            s.copyColor(w.texSmall);
            const Played p = play(w, s);
            checkPlayed(p, "zachyceni (rozmer): obraz textury se pred kopii zmeni na rozmer zdroje");

            const size_t resize = firstCall(p.backend, Call::Type::Resize);
            const bool one = countCalls(p.backend, Call::Type::Resize) == 1 && resize == 0;
            check(one && p.backend.calls[0].destination == kImageSmall
                && p.backend.calls[0].width == 640 && p.backend.calls[0].height == 480,
                "zachyceni (rozmer): meni se obraz textury, a to na rozmer framebufferu 640x480");
            check(one && countCalls(p.backend, Call::Type::CopyColor) == 2,
                "zachyceni (rozmer): druhe zachyceni uz rozmer nemeni a kopiruje take");
        }
        {
            // hloubka se ridi rozmerem depth bufferu
            Script s(w);
            s.setFramebuffer(kOtherFb);     // 320x480
            s.setDepthbuffer(kDepth);       // 640x480
            s.copyDepthGray(w.texSmall);
            const Played p = play(w, s);
            checkPlayed(p, "zachyceni hloubky (rozmer): obraz textury dostane rozmer depth bufferu");
            check(!p.backend.calls.empty() && p.backend.calls[0].type == Call::Type::Resize
                && p.backend.calls[0].width == 640 && p.backend.calls[0].height == 480,
                "zachyceni hloubky (rozmer): 640x480 podle depth bufferu, ne 320x480 podle framebufferu");
        }
        {
            // neni odkud: zadny framebuffer ani depth buffer nastaveny
            Script s(w);
            s.copyColor(w.texSame);
            s.copyDepthGray(w.texSame);
            const Played p = play(w, s);
            check(p.problem.empty() && p.backend.calls.empty(),
                "zachyceni: bez nastaveneho zdroje se nic nekopiruje ani nemeni");
        }
        {
            // neni kam: textura bez obrazu v backendu, neplatny handle
            Script s(w);
            s.beginPassWithDepth();
            s.copyColor(w.texNoImage);
            s.copyDepthGray(w.texNoImage);
            s.copyColor(Assets::TEXTURE_HANDLE_INVALID);
            const Played p = play(w, s);
            check(p.problem.empty() && p.backend.calls.empty(),
                "zachyceni: do textury, kterou backend nezna, se nic nekopiruje ani nemeni");
            check(p.reports.reported == 0,
                "zachyceni: textura bez obrazu v backendu a INVALID nejsou chyba hry (bez hlaseni)");
        }
        {
            // staticka textura: backend pro ni obraz ma (a jineho rozmeru nez
            // zdroj), presto se do ni nezachytava a jeji obraz se nemeni
            Script s(w);
            s.beginPassWithDepth();
            s.copyColor(w.texStatic);
            s.copyDepthGray(w.texStatic);
            Core::ScopedContractAssertsOff releaseBehaviour;   // chyba hry: v Debug assert
            const Played p = play(w, s);
            check(p.problem.empty() && p.backend.calls.empty(),
                "zachyceni: do staticke textury se nic nekopiruje a jeji obraz se nemeni");
            check(p.reports.reported == (1u << static_cast<uint32_t>(Render::SubmitMisuse::StaticCaptureTexture)),
                "zachyceni: do staticke textury se nahlasi jako chyba hry");
        }
        {
            // textura navazana jako framebuffer a zachytavana do sebe same
            Script s(w);
            s.setFramebuffer(kImageSame);
            s.copyColor(w.texSame);
            Core::ScopedContractAssertsOff releaseBehaviour;   // chyba hry: v Debug assert
            const Played p = play(w, s);
            check(p.problem.empty() && p.backend.calls.empty(),
                "zachyceni: obraz textury se sam do sebe nekopiruje");
            check(p.reports.reported == (1u << static_cast<uint32_t>(Render::SubmitMisuse::CaptureIntoItself)),
                "zachyceni: do sebe sama se nahlasi jako chyba hry");
        }
        {
            // zmena rozmeru se nepovede -> kopie se neprovede
            Script s(w);
            s.resizeFails = true;
            s.beginPassWithDepth();
            s.copyColor(w.texSmall);
            const Played p = play(w, s);
            checkPlayed(p, "zachyceni: kdyz zmena rozmeru selze, nekopiruje se");
            check(countCalls(p.backend, Call::Type::CopyColor) == 0 && countCalls(p.backend, Call::Type::Resize) == 1,
                "zachyceni: ... backend dostal jen pokus o zmenu rozmeru");
        }
        {
            // Chyba-20: nepovedena zmena rozmeru se pri tomze rozmeru zdroje
            // neopakuje kazdy snimek - znovu az po zmene rozmeru zdroje;
            // po uspechu se zapomene. Stav drzi volajici pres snimky.
            Script s(w);
            s.beginPassWithDepth();
            s.copyColor(w.texSmall);                  // zdroj kFb 640x480, obraz 640x16

            RecordingBackend backend;
            setupImages(w, backend);
            Render::SubmitState state;
            MeshDrawItem arena[Script::kCapacity];
            auto frame = [&]()
            {
                Render::DrawingState drawingState;
                Render::submitDrawList(backend, drawingState, s.list.begin(), s.list.end(), w.res, arena, std::size(arena), state);
            };

            backend.resizeFails = true;
            frame();
            frame();
            frame();
            check(countCalls(backend, Call::Type::Resize) == 1 && countCalls(backend, Call::Type::CopyColor) == 0,
                "zachyceni: nepovedena zmena rozmeru se ve dalsich snimcich se stejnym zdrojem nezkousi");

            backend.addTarget(kFb, 320, 240);         // okno zmenilo velikost
            frame();
            check(countCalls(backend, Call::Type::Resize) == 2 && backend.calls.back().width == 320,
                "zachyceni: po zmene rozmeru zdroje se zkusi znovu");

            backend.resizeFails = false;
            backend.addTarget(kFb, 640, 480);
            frame();                                 // 3. pokus se povede: zaznam o selhani se zapomene
            backend.addTarget(kFb, 320, 240);         // zpet na rozmer, pri kterem uz jednou selhal
            frame();                                 // 4. pokus: zapomenuty zaznam nesmi blokovat
            check(countCalls(backend, Call::Type::Resize) == 4 && countCalls(backend, Call::Type::CopyColor) == 2,
                "zachyceni: po uspechu se nepovedeny pokus zapomene");
        }
        {
            // Chyba-20: pamet je na texturu - selhani jedne neblokuje druhou se
            // stejnym zdrojem a dve selhavajici textury se navzajem nevytlaci
            Script s(w);
            s.beginPassWithDepth();
            s.copyColor(w.texSame);
            s.copyColor(w.texSmall);

            RecordingBackend backend;
            setupImages(w, backend);
            backend.addTarget(kImageSame, 10, 10);    // obe textury se lisi od zdroje kFb
            Render::SubmitState state;
            MeshDrawItem arena[Script::kCapacity];
            auto frame = [&]()
            {
                Render::DrawingState drawingState;
                Render::submitDrawList(backend, drawingState, s.list.begin(), s.list.end(), w.res, arena, std::size(arena), state);
            };

            backend.resizeFails = true;
            frame();
            check(countCalls(backend, Call::Type::Resize) == 2,
                "zachyceni: selhani jedne textury neblokuje pokus druhe se stejnym zdrojem");
            frame();
            frame();
            check(countCalls(backend, Call::Type::Resize) == 2,
                "zachyceni: dve selhavajici textury si pamatuji kazda svuj nepovedeny pokus");
        }
        {
            // stav pruchodu zachyceni nemeni: draw pred nim i za nim vidi totez
            Script s(w);
            s.beginPassWithDepth();
            s.setLight(0.3f, 0.6f, 0.1f);
            s.setViewport(Viewport{ 4, 8, 300, 200 });
            s.clear(Color(11, 22, 33));
            s.mesh(0, w.a[0]);
            s.copyColor(w.texSmall);
            s.copyDepthGray(w.texSmall);
            s.mesh(1, w.b[0]);
            s.clear(Color(11, 22, 33));
            const Played p = play(w, s);
            checkPlayed(p, "zachyceni: stav pruchodu (targety, svetlo, viewport, barva clear) zustava");
        }
    }

    // Nahodne scenare: cokoli se da poskladat z commandu, musi backend dostat
    // spravne - a plnene instance tehoz meshe, ktere nic nedeli, slouceny.
    struct Lcg
    {
        uint32_t state;

        uint32_t next(uint32_t n)
        {
            state = state * 1664525u + 1013904223u;
            return (state >> 8) % n;
        }
    };

    // dve po sobe jdouci volani, ktera mela byt jednou davkou
    int missedMerges(const std::vector<Event>& events, const RecordingBackend& backend)
    {
        int missed = 0;
        size_t e = 0;
        const Call* prev = nullptr;
        size_t prevLast = 0;

        for (const Call& call : backend.calls)
        {
            const size_t n = (call.type == Call::Type::Mesh) ? call.items.size() : 1;
            if (e + n > events.size())
            {
                return -1;
            }

            if (call.type == Call::Type::Mesh && prev && prev->type == Call::Type::Mesh
                && !call.wired && !prev->wired
                && call.mesh == prev->mesh
                && events[prevLast].material == events[e].material
                && !(call.state.depthbuffer == RecordingBackend::TARGET_INVALID)
                && events[prevLast].segment == events[e].segment)
            {
                ++missed;
            }

            prev = &call;
            prevLast = e + n - 1;
            e += n;
        }
        return missed;
    }

    void testRandom()
    {
        using GLibppTests::check;
        World w;

        // scenare zachytavaji i do staticke textury (chyba hry, v Debug assert);
        // tady jde o prehrani, ne o hlaseni - ta se na konci zahodi
        Core::ScopedContractAssertsOff releaseBehaviour;

        const MeshInstance pool[] = {
            w.a[0], w.a[1], w.a[2], w.a[0], w.a[1],      // plnene A casteji, at vznikaji useky
            w.b[0], w.b[1], w.b[0],
            w.aWire, w.bWire,
            w.aSolid[0], w.aSolid[1], w.aTex[0], w.aTex[1], w.aTexCopy, w.bTex, w.aWireUv,
            MeshInstance{},
        };
        const size_t poolSize = sizeof(pool) / sizeof(pool[0]);

        int wrong = 0, missed = 0, batches = 0;
        std::string firstProblem;
        uint32_t reported = 0;   // co prehrani nahlasilo napric vsemi scenari

        for (uint32_t seed = 1; seed <= 300; ++seed)
        {
            Lcg rng{ seed * 2654435761u };
            Script s(w);
            s.setFramebuffer(kFb);
            if (rng.next(8) != 0)
            {
                s.setDepthbuffer(kDepth);
            }

            for (int k = 0; k < 200; ++k)
            {
                const uint32_t roll = rng.next(100);
                if (roll < 78)
                {
                    s.mesh(k, pool[rng.next(static_cast<uint32_t>(poolSize))]);
                }
                else if (roll < 80)
                {
                    s.setDebugTint(rng.next(2) != 0);
                    s.setNormalMaps(rng.next(4) != 0);
                    s.setSpecular(rng.next(4) != 0);
                    s.setParallax(float(rng.next(3)));
                }
                else if (roll < 81)
                {
                    s.setLight(float(rng.next(5)) - 2.0f, float(rng.next(5)), float(rng.next(5)) - 2.0f);
                }
                else if (roll < 82)
                {
                    s.setFog(rng.next(3));
                }
                else if (roll < 83)
                {
                    s.setBend(float(rng.next(3)) * 0.5f);
                }
                else if (roll < 85)
                {
                    s.axis(k);
                }
                else if (roll < 90)
                {
                    s.clear(Color(static_cast<uint8_t>(rng.next(255)), 0, 0));
                }
                else if (roll < 93)
                {
                    s.setView(worldOf(static_cast<int>(rng.next(50))));
                }
                else if (roll < 95)
                {
                    s.setProjection(Mtx4::Perspective(0.5f + 0.1f * rng.next(5), 1.5f, 0.1f, 50.0f));
                }
                else if (roll < 96)
                {
                    s.setViewport(Viewport{ 0, 0, 100 + rng.next(500), 100 + rng.next(500) });
                }
                else if (roll < 97)
                {
                    const TextureHandle captureInto[] = { w.texSame, w.texSmall, w.texNoImage, w.texStatic };
                    if (rng.next(2))
                    {
                        s.copyColor(captureInto[rng.next(4)]);
                    }
                    else
                    {
                        s.copyDepthGray(captureInto[rng.next(4)]);
                    }
                }
                else if (roll < 98)
                {
                    s.setFramebuffer(rng.next(2) ? kFb : kOtherFb);
                }
                else
                {
                    s.setDepthbuffer(rng.next(3) ? kDepth : RecordingBackend::TARGET_INVALID);
                }
            }

            const Played p = play(w, s);
            reported |= p.reports.reported;
            if (!p.problem.empty())
            {
                ++wrong;
                if (firstProblem.empty())
                {
                    firstProblem = "seed " + std::to_string(seed) + ": " + p.problem;
                }
            }
            else
            {
                const int m = missedMerges(s.events, p.backend);
                if (m != 0)
                {
                    ++missed;
                }
            }
            for (const size_t n : p.meshCalls)
            {
                if (n > 1)
                {
                    ++batches;
                }
            }
        }

        check(wrong == 0, "nahodne scenare (300): backend dostal vzdy presne to, co seznam predepsal"
            + (firstProblem.empty() ? std::string() : " (" + firstProblem + ")"));
        check(missed == 0, "nahodne scenare: zadne dva sousedni drawy tehoz meshe nezustaly zbytecne zvlast (scenaru: "
            + std::to_string(missed) + ")");
        check(batches > 1000, "nahodne scenare: test neni plany - davek vzniklo " + std::to_string(batches));
        check(reported == (1u << static_cast<uint32_t>(Render::SubmitMisuse::StaticCaptureTexture)),
            "nahodne scenare: jedina nahlasena chyba hry je zachyceni do staticke textury (platne commandy se nehlasi)");
        drainLog();
    }
}

namespace GLibppTests
{

    // Odrezani instanci mimo pohled (Funkce-16, kontrakt u submitDrawList):
    // instance, jejiz obalka je po transformaci cela mimo pohledove teleso,
    // se nekresli; castecne viditelna ano; mesh bez obalky nikdy.
    void testCulling()
    {
        using GLibppTests::check;
        Assets::ResourceManager res;
        // ctverec 2 x 2 kolem pocatku v rovine XY (z = 0)
        const MeshHandle quad = res.meshRegister(Geometry::MeshFactory::CreateQuad(2.0f));
        const MeshHandle dyn = res.meshRegister(Geometry::MeshFactory::CreateQuad(2.0f));
        const MeshHandle cube = res.meshRegister(Geometry::MeshFactory::CreateCube());
        const MeshInstance cubeInst = MeshInstance{ cube, Mtx4::Identity(), Color(6, 6, 6) };
        (void)res.meshGetDynamic(dyn);
        const MeshInstance atOrigin = MeshInstance{ quad, Mtx4::Identity(), Color(1, 1, 1) };
        const MeshInstance shiftedLocal = MeshInstance{ quad, Mtx4::Translation(5.0f, 0.0f, 0.0f), Color(2, 2, 2) };
        const Assets::MaterialHandle wired = res.materialRegister({ .wireframe = true });
        const MeshInstance wire = MeshInstance{ quad, Mtx4::Identity(), Color(3, 3, 3), wired };
        const MeshInstance wireShifted = MeshInstance{ quad, Mtx4::Translation(5.0f, 0.0f, 0.0f), Color(5, 5, 5), wired };
        const MeshInstance dynInst = MeshInstance{ dyn, Mtx4::Identity(), Color(4, 4, 4) };

        // projekce a pohled jednotkove: viditelne je -1 <= x, y, z <= 1
        struct Drawn
        {
            size_t calls = 0;
            size_t items = 0;
        };
        auto play = [&](const Render::DrawList& l, const Mtx4& projection = Mtx4::Identity())
        {
            RecordingBackend backend;
            Render::DrawingState drawingState;
            drawingState.setProjection(projection);
            drawingState.depthbufferHandle = kDepth;
            backend.addTarget(kDepth, 640, 480);
            MeshDrawItem arena[8];
            Render::SubmitState reports;
            Render::submitDrawList(backend, drawingState, l.begin(), l.end(), res, arena, std::size(arena), reports);
            Drawn d;
            for (const Call& c : backend.calls)
            {
                if (c.type == Call::Type::Mesh)
                {
                    ++d.calls;
                    d.items += c.items.size();
                }
            }
            return d;
        };
        auto one = [&](const MeshInstance& inst, const Mtx4& world, const Mtx4& projection = Mtx4::Identity())
        {
            Render::DrawList l(4);
            l.drawMesh(world, inst);
            return play(l, projection).items;
        };

        check(one(atOrigin, Mtx4::Identity()) == 1, "odrezani: instance v pohledu se kresli");
        check(one(atOrigin, Mtx4::Translation(5.0f, 0.0f, 0.0f)) == 0, "odrezani: instance cela vpravo mimo pohled se nekresli");
        check(one(atOrigin, Mtx4::Translation(0.0f, -5.0f, 0.0f)) == 0, "odrezani: instance cela dole mimo pohled se nekresli");
        check(one(atOrigin, Mtx4::Translation(0.0f, 0.0f, 5.0f)) == 0, "odrezani: instance za zadni rovinou se nekresli");
        check(one(atOrigin, Mtx4::Translation(1.5f, 0.0f, 0.0f)) == 1, "odrezani: castecne viditelna instance se kresli");
        check(one(shiftedLocal, Mtx4::Identity()) == 0, "odrezani: pocita se i lokalni transformace instance");
        check(one(shiftedLocal, Mtx4::Translation(-5.0f, 0.0f, 0.0f)) == 1, "odrezani: svet a lokalni transformace dohromady");
        check(one(wire, Mtx4::Translation(5.0f, 0.0f, 0.0f)) == 0 && one(wire, Mtx4::Identity()) == 1, "odrezani: plati i pro drateny model");
        // ctverec saha do 1, posun nejvys o 0.5 * 0.5 * kLargestDisplacementScale = 1
        const TextureHandle heights = res.textureRegister({ .width = 1, .height = 1, .pixels = { 0xFFFFFFFFu } });
        const Assets::MaterialHandle displaced = res.materialRegister({ .displacement = 0.5f, .displacementMap = heights });
        const MeshInstance moved = MeshInstance{ quad, Mtx4::Identity(), Color(7, 7, 7), displaced };
        const MeshInstance movedAside = MeshInstance{ quad, Mtx4::Translation(2.9f, 0.0f, 0.0f), Color(7, 7, 7), displaced };
        check(one(moved, Mtx4::Translation(2.9f, 0.0f, 0.0f)) == 1 && one(atOrigin, Mtx4::Translation(2.9f, 0.0f, 0.0f)) == 0
              && one(moved, Mtx4::Translation(3.1f, 0.0f, 0.0f)) == 0,
            "odrezani: posouvany povrch smi presahnout mesh o nejvetsi posun, dal uz ne");
        Render::DrawList still(2);
        still.drawStatic(res.staticSetRegister({ movedAside }));
        check(play(still).items == 1, "odrezani: totez ve staticke sade");
        MeshInstance veil = movedAside;
        veil.material = res.materialRegister({ .blend = true, .displacement = 0.5f, .displacementMap = heights });
        Render::DrawList veils(2);
        veils.drawStatic(res.staticSetRegister({ veil }));
        check(play(veils).items == 1, "odrezani: totez pro pruhlednou polozku sady");

        // dosah 30: ctverec 20 pred kamerou se posouva, 40 uz ne; pruhledne stejne
        const Assets::MaterialHandle surveyed = res.materialRegister({ .measured = { .map = heights, .heightRange = 2.0f, .width = 1.0f, .depth = 1.0f } });
        const Assets::MaterialHandle surveyedVeil = res.materialRegister({
            .blend = true,
            .measured = { .map = heights, .heightRange = 2.0f, .width = 1.0f, .depth = 1.0f },
        });
        check(one(MeshInstance{ quad, Mtx4::Translation(0.0f, 2.5f, 0.0f), Color(7, 7, 7), surveyed }, Mtx4::Identity()) == 1
              && one(MeshInstance{ quad, Mtx4::Translation(0.0f, 3.5f, 0.0f), Color(7, 7, 7), surveyed }, Mtx4::Identity()) == 0,
            "odrezani: namereny povrch smi presahnout mesh o pulku rozsahu");
        const auto displacementAt = [&](float away, Assets::MaterialHandle material)
        {
            MeshInstance placed = MeshInstance{ quad, Mtx4::Translation(0.0f, 0.0f, -away), Color(7, 7, 7), material };
            Render::DrawList l(4);
            l.setProjection(Mtx4::Perspective(0.9f, 4.0f / 3.0f, 0.5f, 100.0f));
            l.drawStatic(res.staticSetRegister({ placed }));
            RecordingBackend backend;
            Render::DrawingState drawingState;
            drawingState.depthbufferHandle = kDepth;
            backend.addTarget(kDepth, 640, 480);
            MeshDrawItem arena[8];
            Render::SubmitState reports;
            Render::submitDrawList(backend, drawingState, l.begin(), l.end(), res, arena, std::size(arena), reports);
            return backend.calls.size() == 1 ? backend.calls[0].state.displacement + backend.calls[0].state.measured.heightRange : -1.0f;
        };
        check(displacementAt(20.0f, surveyed) == 2.0f && displacementAt(40.0f, surveyed) == 0.0f
              && displacementAt(20.0f, surveyedVeil) == 2.0f && displacementAt(40.0f, surveyedVeil) == 0.0f, "namereny povrch ze sady se za dosahem nedeli");
        {
            // blizky kus mezi dvema vzdalenymi: at sada kresli odkudkoli, prijde po vzdalenem
            Render::DrawList l(4);
            l.setProjection(Mtx4::Perspective(0.9f, 4.0f / 3.0f, 0.5f, 100.0f));
            l.drawStatic(res.staticSetRegister({ MeshInstance{ quad, Mtx4::Translation(0.0f, 0.0f, -40.0f), Color(7, 7, 7), surveyed },
                                                 MeshInstance{ quad, Mtx4::Translation(0.0f, 0.0f, -20.0f), Color(7, 7, 7), surveyed },
                                                 MeshInstance{ quad, Mtx4::Translation(0.0f, 0.0f, -41.0f), Color(7, 7, 7), surveyed } }));
            RecordingBackend backend;
            Render::DrawingState drawingState;
            drawingState.depthbufferHandle = kDepth;
            backend.addTarget(kDepth, 640, 480);
            MeshDrawItem arena[8];
            Render::SubmitState reports;
            Render::submitDrawList(backend, drawingState, l.begin(), l.end(), res, arena, std::size(arena), reports);
            size_t right = 0;
            for (const auto& call : backend.calls)
            {
                for (const MeshDrawItem& item : call.items)
                {
                    const Vec4 center = item.transform * Vec4(0.0f, 0.0f, 0.0f, 1.0f);
                    const float expected = center.z > -30.0f ? 2.0f : 0.0f;
                    right += call.state.measured.heightRange == expected ? 1 : 0;
                }
            }
            check(right == 3, "namereny povrch: blizky kus sady se posouva i po vzdalenem");
        }
        check(displacementAt(20.0f, displaced) == 0.5f && displacementAt(40.0f, displaced) == 0.0f
              && displacementAt(20.0f, veil.material) == 0.5f && displacementAt(40.0f, veil.material) == 0.0f,
            "posunuti: co je cele za dosahem, se kresli bez nej");
        // Ve stinu muze shader materialu zastoupit VertexTransform, ktery posun dovoli:
        // rozhoduje proto uz prehrani listu, ne backend.
        static const Assets::VertexProgram allowing = Assets::kVertexProgram<VertexEarthCurvature>;
        static const Assets::VertexProgram refusing = []
        {
            Assets::VertexProgram program = Assets::kVertexProgram<VertexEarthCurvature>;
            program.displaceable = false;
            return program;
        }();
        const auto displacedWith = [&](const Assets::VertexProgram& program)
        {
            return displacementAt(20.0f, res.materialRegister({ .displacement = 0.5f, .displacementMap = heights, .vertexShader = &program }));
        };
        check(displacedWith(allowing) == 0.5f && displacedWith(refusing) == 0.0f,
            "posunuti: plati jen s vertex shaderem, ktery ho dovoli");
        check(one(wireShifted, Mtx4::Identity()) == 0 && one(wireShifted, Mtx4::Translation(-5.0f, 0.0f, 0.0f)) == 1,
            "odrezani: samostatny draw (drat) pocita i lokalni transformaci");
        check(one(atOrigin, Mtx4::Translation(-5.0f, 0.0f, 0.0f)) == 0 && one(atOrigin, Mtx4::Translation(0.0f, 5.0f, 0.0f)) == 0
              && one(atOrigin, Mtx4::Translation(0.0f, 0.0f, -5.0f)) == 0,
            "odrezani: leva, horni a predni (blizka) rovina");
        check(one(dynInst, Mtx4::Translation(5.0f, 0.0f, 0.0f)) == 1, "odrezani: mesh bez obalky (dynamicky) se neodrezava");

        // perspektiva: kamera v pocatku hledi po -Z; za kamerou nic
        const Mtx4 persp = Mtx4::Perspective(1.2f, 1.0f, 0.1f, 100.0f);
        check(one(atOrigin, Mtx4::Translation(0.0f, 0.0f, -5.0f), persp) == 1, "odrezani: pred kamerou se kresli");
        check(one(atOrigin, Mtx4::Translation(0.0f, 0.0f, 5.0f), persp) == 0, "odrezani: za kamerou se nekresli");
        check(one(atOrigin, Mtx4::Translation(0.0f, 0.0f, -500.0f), persp) == 0, "odrezani: za vzdalenou rovinou se nekresli");
        // kamera stoji uvnitr velke obalky (teren pod letadlem): rohy pred i za
        // kamerou - porovnava se v clip prostoru, bez deleni w
        check(one(cubeInst, Mtx4::Scaling(100.0f), persp) == 1, "odrezani: obalka, ve ktere stoji kamera, se kresli");
        // ... i kdyz sahá za vzdalenou rovinu: po deleni w by rohy pred i za
        // kamerou vysly "za vzdalenou rovinou" a obalka by zmizela
        check(one(cubeInst, Mtx4::Translation(0.0f, 0.0f, -200.0f) * Mtx4::Scaling(1000.0f), persp) == 1,
            "odrezani: obalka kolem kamery presahujici vzdalenou rovinu se kresli (clip prostor, ne NDC)");

        // pohled a projekce plati podle mista v seznamu: tataz instance se
        // pred zmenou pohledu kresli, po ni ne
        Render::DrawList views(8);
        views.drawMesh(Mtx4::Identity(), atOrigin);
        views.setView(Mtx4::Translation(10.0f, 0.0f, 0.0f));
        views.drawMesh(Mtx4::Identity(), atOrigin);
        views.setView(Mtx4::Identity());
        views.setProjection(Mtx4::Scaling(0.01f));
        views.drawMesh(Mtx4::Translation(50.0f, 0.0f, 0.0f), atOrigin);
        check(play(views).items == 2, "odrezani: rozhoduje pohled a projekce platne v miste commandu");

        // davka: odrezana instance uprostred useku ho nerozdeli, jen v nem chybi
        Render::DrawList batch(8);
        batch.drawMesh(Mtx4::Identity(), atOrigin);
        batch.drawMesh(Mtx4::Translation(9.0f, 0.0f, 0.0f), atOrigin);
        batch.drawMesh(Mtx4::Translation(0.5f, 0.0f, 0.0f), atOrigin);
        const Drawn d = play(batch);
        check(d.calls == 1 && d.items == 2, "odrezani: z davky tri instanci se odrezana vynecha, zbytek jde jednim volanim");
        Render::DrawList allOut(8);
        allOut.drawMesh(Mtx4::Translation(9.0f, 0.0f, 0.0f), atOrigin);
        allOut.drawMesh(Mtx4::Translation(-9.0f, 0.0f, 0.0f), atOrigin);
        check(play(allOut).calls == 0, "odrezani: davka cela mimo pohled backendu nic neposle");

        // obalka meshe
        const Geometry::MeshBounds& b = res.meshBounds(quad);
        check(b.bounded && b.min.x == -1.0f && b.max.x == 1.0f && b.min.y == -1.0f && b.max.y == 1.0f && b.min.z == 0.0f && b.max.z == 0.0f,
            "obalka: kvadr pres vsechny vrcholy meshe");
        const Geometry::MeshBounds t = Geometry::computeBounds({ Vec4(0, 0, 0, 1), Vec4(1, -2, 0, 1), Vec4(-3, 5, 4, 1) });
        check(t.bounded && t.min.x == -3.0f && t.max.x == 1.0f && t.min.y == -2.0f && t.max.y == 5.0f && t.min.z == 0.0f && t.max.z == 4.0f,
            "obalka: pocita se kazdy vrchol vcetne prvniho a posledniho");
        check(!Geometry::computeBounds({}).bounded, "obalka: prazdny mesh obalku nema");
        check(!res.meshBounds(dyn).bounded && !res.meshBounds(Assets::MESH_HANDLE_INVALID).bounded,
            "obalka: dynamicky mesh a neplatny handle obalku nemaji");
        // kvadr, ktery pres roh telesa presahuje do vic rovin, mimo neni (konzervativni)
        Geometry::MeshBounds big;
        big.min = Vec4(-3, -3, -3, 1);
        big.max = Vec4(3, 3, 3, 1);
        big.bounded = true;
        check(!Geometry::boundsOutsideClip(Mtx4::Identity(), big), "obalka: kvadr pres cele teleso neni mimo");
    }

    // Streamovane misto (Streaming-12): material s mistem bez obsahu v
    // backendu kresli jeho nahradni texturou, misto s obsahem samo sebe.
    void testStreamedFallback()
    {
        using GLibppTests::check;
        Assets::ResourceManager res;
        const MeshHandle mesh = res.meshRegister(Geometry::MeshFactory::CreateTriangle());
        Assets::TextureData data;
        data.width = 1;
        data.height = 1;
        data.pixels = { 0xFF000000u };
        const TextureHandle base = res.textureRegister(std::move(data));
        const TextureHandle slot = res.textureRegisterStreamed(base);

        // instance s materialem, ktery ma danou texturu
        auto withTexture = [&](TextureHandle t)
        {
            return MeshInstance{ mesh, Mtx4::Identity(), Color(1, 2, 3),
                res.materialRegister({ FragmentShaderId::TexturedLit, t }) };
        };
        const MeshInstance inst = withTexture(slot);

        Render::DrawList list(8);
        list.drawMesh(Mtx4::Identity(), inst);

        auto boundTexture = [&](bool resident)
        {
            RecordingBackend backend;
            if (resident)
            {
                backend.resident.push_back(slot);
            }
            Render::DrawingState drawingState;
            MeshDrawItem arena[8];
            Render::SubmitState reports;
            Render::submitDrawList(backend, drawingState, list.begin(), list.end(), res, arena, std::size(arena), reports);
            for (const Call& c : backend.calls)
            {
                if (c.type == Call::Type::Mesh)
                {
                    return c.state.texture;
                }
            }
            return Assets::TEXTURE_HANDLE_INVALID;
        };
        check(boundTexture(false) == base, "streamovane misto bez obsahu: kresli se jeho nahradni textura");
        check(boundTexture(true) == slot, "streamovane misto s obsahem: kresli se misto samo");

        // normalova mapa smi byt taky streamovana; bez obsahu nahradni, se silou 0 zadna
        {
            Assets::ResourceManager r;
            const auto texel = [&]
            {
                Assets::TextureData t;
                t.width = t.height = 1;
                t.pixels.assign(1, 0xFF8080FFu);
                return r.textureRegister(std::move(t));
            };
            const TextureHandle flat = texel(), streamed = r.textureRegisterStreamed(flat);
            const auto square = r.meshRegister(Geometry::MeshFactory::CreateQuad(1.0f));
            const auto bound = [&](float strength, bool resident)
            {
                const MeshInstance piece{ square, Mtx4::Identity(), Color(1, 2, 3),
                    r.materialRegister({ .shader = FragmentShaderId::TexturedLit, .normalMap = streamed, .normalStrength = strength }) };
                Render::DrawList l(4);
                l.drawMesh(Mtx4::Identity(), piece);
                RecordingBackend backend;
                if (resident)
                {
                    backend.resident.push_back(streamed);
                }
                Render::DrawingState drawingState;
                MeshDrawItem arena[4];
                Render::SubmitState reports;
                Render::submitDrawList(backend, drawingState, l.begin(), l.end(), r, arena, std::size(arena), reports);
                return drawingState.normalMap;
            };
            check(bound(1.0f, false) == flat && bound(1.0f, true) == streamed && bound(0.0f, true) == Assets::TEXTURE_HANDLE_INVALID,
                  "normalova mapa: streamovana bez obsahu kresli nahradni, se silou 0 zadnou");
        }

        // ladici odstin: textury, ktera se opravdu kresli (po retezu), jen s priznakem
        res.textureSetDebugTint(base, 0xFF0000FFu);
        res.textureSetDebugTint(slot, 0xFF00FF00u);
        auto drawnTint = [&](bool resident, bool debugTint)
        {
            Render::DrawList l(8);
            l.setDebugTint(debugTint);
            l.drawMesh(Mtx4::Identity(), inst);
            RecordingBackend backend;
            if (resident)
            {
                backend.resident.push_back(slot);
            }
            Render::DrawingState drawingState;
            MeshDrawItem arena[8];
            Render::SubmitState reports;
            Render::submitDrawList(backend, drawingState, l.begin(), l.end(), res, arena, std::size(arena), reports);
            for (const Call& c : backend.calls)
            {
                if (c.type == Call::Type::Mesh)
                {
                    return c.state.textureTint;
                }
            }
            return 0u;
        };
        check(drawnTint(false, true) == 0xFF0000FFu, "ladici odstin: misto bez obsahu ma odstin nahradni textury (co se kresli)");
        check(drawnTint(true, true) == 0xFF00FF00u, "ladici odstin: misto s obsahem ma svuj odstin");
        check(drawnTint(true, false) == 0xFFFFFFFFu, "ladici odstin: bez priznaku zadny odstin");

        // ambientni podlaha ze SetLight: prejde do stavu kresleni, orizne se na 0..1
        auto drawnAmbient = [&](bool set, float ambient)
        {
            Render::DrawList l(8);
            if (set)
            {
                l.setLight(Vec4(0.0f, 1.0f, 0.0f, 0.0f), ambient);
            }
            l.drawMesh(Mtx4::Identity(), inst);
            RecordingBackend backend;
            Render::DrawingState drawingState;
            MeshDrawItem arena[8];
            Render::SubmitState reports;
            Render::submitDrawList(backend, drawingState, l.begin(), l.end(), res, arena, std::size(arena), reports);
            for (const Call& c : backend.calls)
            {
                if (c.type == Call::Type::Mesh)
                {
                    return c.state.ambient;
                }
            }
            return -1.0f;
        };
        check(drawnAmbient(false, 0.0f) == Render::kDefaultAmbient, "ambient: bez SetLight vychozi");
        check(drawnAmbient(true, 0.45f) == 0.45f, "ambient: SetLight ho preda do stavu kresleni");
        check(drawnAmbient(true, 3.0f) == 1.0f && drawnAmbient(true, -1.0f) == 0.0f, "ambient: mimo 0..1 se orizne");

        // barevne svetlo (Funkce-39): barvy projdou po slozkach, orizly na 0..1;
        // bile svetlo ma ze smeru zbytek do plne barvy
        const auto lightAfter = [&](auto set)
        {
            Render::DrawList l(8);
            set(l);
            RecordingBackend backend;
            Render::DrawingState drawingState;
            MeshDrawItem arena[8];
            Render::SubmitState reports;
            Render::submitDrawList(backend, drawingState, l.begin(), l.end(), res, arena, std::size(arena), reports);
            return drawingState;
        };
        const auto isLight = [](const Render::LightColor& c, float r, float g, float b) { return c.r == r && c.g == g && c.b == b; };
        const Vec4 up(0.0f, 1.0f, 0.0f, 0.0f);
        const Render::DrawingState colored = lightAfter([&](Render::DrawList& l) { l.setLight(up, { 0.9f, 0.5f, 0.25f }, { 0.1f, 0.2f, 0.3f }); });
        check(isLight(colored.lightDiffuse, 0.9f, 0.5f, 0.25f) && isLight(colored.lightAmbient, 0.1f, 0.2f, 0.3f) && colored.lightY == 1.0f,
              "barevne svetlo: SetLight preda obe barvy po slozkach");
        const float nan = std::numeric_limits<float>::quiet_NaN();
        const Render::DrawingState wild = lightAfter([&](Render::DrawList& l) { l.setLight(up, { 2.0f, -1.0f, nan }, { nan, 7.0f, -0.5f }); });
        check(isLight(wild.lightDiffuse, 1.0f, 0.0f, 0.0f) && isLight(wild.lightAmbient, 0.0f, 1.0f, 0.0f),
              "barevne svetlo: slozky mimo 0..1 se oriznou, NaN = 0");
        const Render::DrawingState white = lightAfter([&](Render::DrawList& l) { l.setLight(up, 0.25f); });
        check(isLight(white.lightDiffuse, 0.75f, 0.75f, 0.75f) && isLight(white.lightAmbient, 0.25f, 0.25f, 0.25f),
              "barevne svetlo: bile svetlo ma ze smeru 1 - ambient");

        // retez kvalit: lepsi misto -> misto -> bezna textura
        const TextureHandle better = res.textureRegisterStreamed(slot);
        Render::DrawList chain(8);
        chain.drawMesh(Mtx4::Identity(), withTexture(better));
        auto boundChain = [&](std::initializer_list<TextureHandle> resident)
        {
            RecordingBackend backend;
            backend.resident.assign(resident.begin(), resident.end());
            Render::DrawingState drawingState;
            MeshDrawItem arena[8];
            Render::SubmitState reports;
            Render::submitDrawList(backend, drawingState, chain.begin(), chain.end(), res, arena, std::size(arena), reports);
            for (const Call& c : backend.calls)
            {
                if (c.type == Call::Type::Mesh)
                {
                    return c.state.texture;
                }
            }
            return Assets::TEXTURE_HANDLE_INVALID;
        };
        check(boundChain({}) == base, "retez kvalit: nic nenahrano - kresli se bezna textura na konci retezu");
        check(boundChain({ slot }) == slot, "retez kvalit: lepsi jeste neni - kresli se nejblizsi nahrana v retezu");
        check(boundChain({ slot, better }) == better, "retez kvalit: nejlepsi nahrana se kresli sama");
        check(boundChain({ better }) == better, "retez kvalit: nahrane nejlepsi misto nepotrebuje mezistupen");
    }

    void runDrawListTests()
    {
        section("Draw list: slucovani do davek");
        testMerging();
        testRunBoundaries();
        testMaterials();
        testInstanceAtRuntime();
        testWireframe();
        testNoDepth();

        section("Draw list: prehrani a stav");
        testInvalidHandles();
        testState();
        testStreamedFallback();
        testCulling();
        testCapture();
        testArena();
        testRandom();
    }

}
