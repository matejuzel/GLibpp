#pragma once

#include "Scene.h"
#include "DrawCommand.h"
#include "DrawListSource.h"
#include "FragmentShaderId.h"
#include "Color.h"
#include "Mtx4.h"

#include <cstddef>

// Demo z pohledu vykreslovani: typ, kterym se parametrizuje
// Render::Renderer<Device, Game> (pozadavky viz DrawListSource.h).
//
// Rika, jaky stav sveta demo publikuje (Scene), kolik commandu ma nejvys
// jeden snimek a jak se ze stavu postavi draw list. Do Engine-3 tohle
// vsechno delal Renderer v enginu; engine ted o scene dema nevi nic.
//
// Objekt vlastni App, vznika pred Rendererem a po startu render vlakna se
// nemeni - buildDrawList bezi na render vlakne.
struct DemoGame {

    using State = Scene;

    using Color = GLibpp::Render::Color;
    using FragmentShaderId = GLibpp::Render::FragmentShaderId;

    // Kapacita draw listu: zakladni scena emituje ~40 commandu, zbytek se
    // odviji od meritka sveta (sloupy + scenerie - kazda instance je jeden
    // command). Meritko je runtime, takze se dimenzuje na KAPACITU poli ve
    // SceneRenderables (nejhorsi pripad), ne na aktualni pocet.
    static constexpr size_t kDrawListCapacity =
        128 + SceneRenderables::kColumnCapacity + SceneRenderables::kSceneryCapacity;

    // ---- vzhled sceny (plni App z configu) ----

    // odstin pozadi (clear)
    float clearGray = 0.4f;

    // shader assetoveho panelu a shader capture panelu (zrcadlo + hloubka).
    // Capture panely maji default nearest zamerne: u diagnostiky je
    // pixel-exaktni pohled spravnejsi nez vyhlazeny.
    FragmentShaderId panelShader = FragmentShaderId::TexturedAniso;
    FragmentShaderId capturePanelShader = FragmentShaderId::Textured;

    // Stavba snimku: interpolovana Scene -> linearni command list.
    // Vzajemne zakryti plnych trojuhelniku resi depth buffer, takze poradi
    // drawu uz neni nosne; drateny model a osy ale hloubku ignoruji (debug
    // overlay), tam poradi emitu porad rozhoduje. Budouci hierarchicky graf
    // nahradi prave tuhle metodu (flat uzly -> propagace worldu -> emit).
    //
    // Sablona nad zarizenim a kapacitou jen proto, ze DrawList je sablona
    // (backlog Engine-1); demo se preklada pro DIB i pro CUDA.
    template <typename Device, size_t N>
    void buildDrawList(GLibpp::Render::DrawList<Device, N>& out, const Scene& scene,
                       const GLibpp::Render::FrameInfo<Device>& frame) const
    {
        // stav framu - drawy nasleduji az za nim (viz poznamka o razeni v DrawCommand.h)
        out.setFramebuffer(frame.framebuffer);
        out.setDepthbuffer(frame.depthbuffer);
        out.setView(scene.camera.calculateViewMatrix());
        out.setProjection(Mtx4::Perspective(scene.camera.fovRad, frame.viewport.computeAspectRatio(), scene.camera.nearZ, scene.camera.farZ));
        out.setViewport(frame.viewport);
        out.clear(Color::Grayscale(clearGray));

        // world matice se pocitaji jednou a sdili je mesh i axis command
        const Mtx4 carM = scene.car.getCarMatrix();
        const Mtx4 wheelFL = scene.car.getFrontLeft();
        const Mtx4 wheelFR = scene.car.getFrontRight();
        const Mtx4 wheelBL = scene.car.getBackLeft();
        const Mtx4 wheelBR = scene.car.getBackRight();

        // --- pass 1: teren - texturovany a osvetleny (TexturedLit) ---
        // Anizotropni filtrace pres RIP-mapy: zem se dívá pod ostrym uhlem
        // az k horizontu, izotropni mip by do dalky dal rozmazanou kasi.
        // Kresli se prvni, ale poradi uz nerozhoduje - je to vyplnena
        // geometrie s hloubkou (drive drateny model, ktery hloubku ignoroval)
        out.setShader(FragmentShaderId::TexturedLit);
        out.setTexture(scene.renderables.terrainTexture);
        out.drawMesh(Mtx4::Identity(), scene.renderables.gridWave);

        // --- pass 2: texturovane panely (demonstrace SetShader + SetTexture) ---
        // staticky asset ma filtracni urovne (RIP-map), takze anizotropni
        // filtr - drzi detail i kdyz je panel v perspektive zkoseny
        out.setShader(panelShader);
        out.setTexture(scene.renderables.panelTexture);
        out.drawMesh(Mtx4::Identity(), scene.renderables.texPanel);

        // zrcadlo: framebuffer minuleho framu (kopie na konci framu, viz
        // zaver teto metody) - obsahuje i panel samotny, takze zrcadlo v zrcadle;
        // panely jedou s autem (world = carM, offset nad strechou je
        // v localTransform instance).
        //
        // Capture panely zamerne ZUSTAVAJI na nearest: jsou diagnosticke,
        // takze pixel-exaktni pohled na framebuffer je spravnejsi nez
        // vyhlazeny (a filtrace tri panelu naraz je v Debugu nad rozpoctem
        // framu - zmereno, 4 tapy na pixel stahly 60 -> 31 FPS)
        out.setShader(capturePanelShader);
        out.setTexture(scene.renderables.fbTexture);
        out.drawMesh(carM, scene.renderables.fbPanel);

        // vizualizace hloubky minuleho framu (near svetla, far cerna)
        out.setTexture(scene.renderables.depthTexture);
        out.drawMesh(carM, scene.renderables.depthPanel);

        // --- pass 3: zbytek sceny plochym Lambertem ---
        out.setShader(FragmentShaderId::Lambert);

        // drateny ram kolem zrcadla (jede s autem jako panel sam)
        out.drawMesh(carM, scene.renderables.fbPanelFrame);

        // alej sloupu z .obj (data/models) - jedna geometrie v residency
        // kreslena vickrat, pozice nesou localTransform instanci; poradi
        // vuci autu nehraje roli, vzajemne zakryti resi depth buffer.
        //
        // Iteruje se podle COUNTU, ne pres cele pole: meritko sveta je
        // runtime, takze za countem jsou INVALID handly. Ty by sice
        // drawInstance tise preskocil, ale kazdy by pritom prerusil
        // slucovaci run v submitMeshRun a rozbil davkovani.
        for (uint32_t i = 0; i < scene.renderables.columnCount; ++i)
            out.drawMesh(Mtx4::Identity(), scene.renderables.columns[i]);

        // kostel - dominanta u vozovky (pozice je v localTransform instance)
        out.drawMesh(Mtx4::Identity(), scene.renderables.church);

        // rozeseta scenerie rozsahleho sveta (koule + kvadry) - pri
        // scale == 1 je sceneryCount nula a smycka se nevykona
        for (uint32_t i = 0; i < scene.renderables.sceneryCount; ++i)
            out.drawMesh(Mtx4::Identity(), scene.renderables.scenery[i]);

        // Car
        out.drawMesh(carM, scene.renderables.carBody);

        // sphere
        out.drawMesh(Mtx4::Identity(), scene.renderables.icosphere);

        // ICR
        out.drawMesh(scene.car.getIcrTransformation(), scene.renderables.icrBeam);

        // wheels - jedna sdilena instance kreslena 4x s ruznymi world maticemi
        out.drawMesh(wheelFL, scene.renderables.wheel);
        out.drawMesh(wheelFR, scene.renderables.wheel);
        out.drawMesh(wheelBL, scene.renderables.wheel);
        out.drawMesh(wheelBR, scene.renderables.wheel);

        // osy lokalnich prostoru objektu (Mtx4::scale je mutujici builder -> skaluje se kopie)
        const float wheelR = scene.car.model.params.wheelRadius;
        out.drawAxis(carM);
        out.drawAxis(Mtx4::Identity());
        out.drawAxis(Mtx4(wheelFL).scale(wheelR));
        out.drawAxis(Mtx4(wheelFR).scale(wheelR));
        out.drawAxis(Mtx4(wheelBL).scale(wheelR));
        out.drawAxis(Mtx4(wheelBR).scale(wheelR));

        // --- zaver snimku: zachyceni hotoveho obrazu do capture textur ---
        // Barva framebufferu 1:1 (zrcadlo vcetne panelu samotneho - Droste
        // efekt) a hloubka jako odstiny sedi (near svetla, far cerna;
        // dratene cary hloubku nezapisuji, takze na depth panelu je jen
        // plnena geometrie). fbPanel a depthPanel je sampluji PRISTI
        // snimek: zivy framebuffer samplovat nejde, clear na zacatku
        // snimku by predchozi obraz znicil.
        // Rozmer textur po zmene velikosti okna dorovna prehrani commandu
        // (viz kontrakt u Render::submitDrawList).
        out.copyColor(scene.renderables.fbTexture);
        out.copyDepthGray(scene.renderables.depthTexture);
    }
};
