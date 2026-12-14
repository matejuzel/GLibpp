// Testy AppConfig - parser INI a odvozeni WorldParams z runtime meritka.
//
// Testuje se SKUTECNY AppConfig::parse (nad std::istringstream, proto je
// parsovani oddelene od I/O) a skutecny WorldParams::ForScale. Zadne kopie
// algoritmu.
//
// Proc to stoji za testy: config je jediny vstup, ktery prijde od uzivatele
// a muze byt libovolne vadny. Kontrakt je "vadna hodnota nechá default a
// spusteni nepadne" - to je presne to, co se tady pinuje.

#include "TestRunner.h"

#include "AppConfig.h"
#include "WorldParams.h"

#include <cstdio>
#include <fstream>
#include <sstream>
#include <stdexcept>
#include <vector>
#include <string>

namespace GLibppTests {

    namespace {

        AppConfig parseText(const std::string& text)
        {
            AppConfig cfg;
            std::istringstream in(text);
            cfg.parse(in, "<test>");
            return cfg;
        }

    }

    void runConfigTests()
    {
        using Id = GLibpp::Render::FragmentShaderId;

        section("AppConfig - defaulty a zakladni parsovani");
        {
            const AppConfig def;
            check(def.width == 800 && def.height == 600, "default rozliseni je 800x600");
            check(def.monitor == "smallest", "default monitor je smallest (obrazovka s nejmensim rozlisenim)");
            // schvalne bez literalu: default jde posunout pres -D GLIB_WORLD_SCALE
            check(def.worldScale == WorldParams::kScaleDefault,
                "default world scale se bere z WorldParams::kScaleDefault");
            check(def.vsync, "vsync je defaultne zapnuty");
            check(def.fpsLimit == 0.0f, "strop snimkove frekvence je defaultne vypnuty");
            check(def.farZ == 0.0f, "farZ 0 = dopocitat z world scale");

            const AppConfig cfg = parseText(
                "[window]\n"
                "width = 1280\n"
                "height = 720\n"
                "monitor = secondary\n"
                "fullscreen = true\n"
                "[timing]\n"
                "logicHz = 120\n"
                "vsync = false\n"
                "fpsLimit = 60\n");

            check(cfg.width == 1280 && cfg.height == 720, "rozliseni se nacte ze sekce [window]");
            check(cfg.monitor == "secondary", "monitor se nacte jako string");
            check(cfg.fullscreen, "fullscreen = true");
            check(nearlyEqual(cfg.logicHz, 120.0f), "logicHz se nacte ze sekce [timing]");
            check(cfg.vsync == false, "vsync = false");
            check(nearlyEqual(cfg.fpsLimit, 60.0f), "fpsLimit se nacte ze sekce [timing]");
        }

        section("AppConfig - tolerance formatu");
        {
            // komentare, prazdne radky, mezery kolem = a ; jako komentar
            const AppConfig cfg = parseText(
                "# cely radek je komentar\n"
                "\n"
                "   [window]   \n"
                "  width   =   1024   # koncovy komentar\n"
                "height=480\n"
                "; strednik je taky komentar\n"
                "monitor = \\\\.\\DISPLAY2\n");

            check(cfg.width == 1024, "mezery kolem = a koncovy komentar neprekazi");
            check(cfg.height == 480, "klic bez mezer kolem = funguje");
            check(cfg.monitor == "\\\\.\\DISPLAY2", "jmeno zarizeni se nacte i s zpetnymi lomitky");

            // UTF-8 BOM na prvnim radku: pridava ho vetsina editoru i
            // PowerShell (Set-Content -Encoding utf8). Bez oreza zbyly po
            // odstraneni komentare tri bajty BOM a parser hlasil "radek bez ="
            // - nalezeno za behu, ne teoreticky.
            const AppConfig bom = parseText("\xEF\xBB\xBF# komentar\n[window]\nwidth = 1600\n");
            check(bom.width == 1600, "UTF-8 BOM na prvnim radku parser neprekazi");

            const AppConfig bomKey = parseText("\xEF\xBB\xBF[window]\nwidth = 1600\n");
            check(bomKey.width == 1600, "BOM rovnou pred [sekci] taky projde");
        }

        section("AppConfig - bool varianty");
        {
            const AppConfig a = parseText("[window]\nfullscreen = 1\nmaximized = yes\nhideCursor = on\n");
            check(a.fullscreen && a.maximized && a.hideCursor, "1 / yes / on jsou true");

            const AppConfig b = parseText("[timing]\nvsync = 0\n");
            check(b.vsync == false, "0 je false");

            const AppConfig c = parseText("[timing]\nvsync = mozna\n");
            check(c.vsync == true, "nesmyslny bool nechava default (true)");
        }

        section("AppConfig - vadne vstupy nechavaji default");
        {
            const AppConfig def;

            const AppConfig a = parseText("[window]\nwidth = abc\n");
            check(a.width == def.width, "necislo v uint klici nechava default");

            // locale-independentni parsovani: desetinna TECKA musi projit,
            // ceska carka nesmi zmenit hodnotu na necekanou (nechava default)
            const AppConfig b = parseText("[camera]\nfovDeg = 60.5\n");
            check(nearlyEqual(b.fovDeg, 60.5f), "desetinna tecka se parsuje spravne");

            const AppConfig c = parseText("[camera]\nfovDeg = 60,5\n");
            check(nearlyEqual(c.fovDeg, def.fovDeg), "desetinna carka je odmitnuta, zustava default");

            const AppConfig d = parseText("[window]\nneznamyKlic = 5\n");
            check(d.width == def.width, "neznamy klic nic nerozbije");

            const AppConfig e = parseText("[neznamaSekce]\nwidth = 4242\n");
            check(e.width == def.width, "klic v nezname sekci se neaplikuje");

            const AppConfig f = parseText("[window\nwidth = 4242\n");
            check(f.width == def.width, "sekce bez ] se ignoruje vcetne svych klicu");

            const AppConfig g = parseText("[window]\nwidth 1234\n");
            check(g.width == def.width, "radek bez = se ignoruje");
        }

        section("AppConfig - clamp do bezpecnych rozsahu");
        {
            const AppConfig a = parseText("[world]\nscale = 99\n");
            check(a.worldScale == WorldParams::kScaleMax,
                "world scale nad strop se orizne na kScaleMax (jinak by pretekla pole ve SceneRenderables)");

            const AppConfig b = parseText("[world]\nscale = 0\n");
            check(b.worldScale == 1, "world scale 0 se orizne na 1");

            const AppConfig c = parseText("[window]\nwidth = 1\nheight = 999999\n");
            check(c.width == 64, "prilis male rozliseni se orizne na minimum");
            check(c.height == 16384, "prilis velke rozliseni se orizne na maximum");

            const AppConfig d = parseText("[scene]\nclearGray = 5.0\n");
            check(nearlyEqual(d.clearGray, 1.0f), "clearGray se orizne do 0..1");

            const AppConfig e = parseText("[timing]\nlogicHz = 0\n");
            check(nearlyEqual(e.logicHz, 1.0f), "logicHz 0 se orizne (deleni nulou v TimeManageru)");

            const AppConfig f = parseText("[timing]\nfpsLimit = -30\n");
            check(f.fpsLimit == 0.0f, "zaporny fpsLimit znamena vypnuto");

            const AppConfig g = parseText("[timing]\nfpsLimit = 0.25\n");
            check(nearlyEqual(g.fpsLimit, 1.0f), "fpsLimit mezi 0 a 1 se zvedne na 1");

            const AppConfig h = parseText("[timing]\nfpsLimit = 99999\n");
            check(nearlyEqual(h.fpsLimit, 1000.0f), "fpsLimit se orizne shora");
        }

        section("AppConfig - volant");
        {
            const AppConfig def;
            check(!def.wheelEnabled && !def.wheelLog, "volant je defaultne vypnuty i s vypisem (demo ho zatim nepouziva)");

            const AppConfig cfg = parseText("[wheel]\nenabled = true\nlog = yes\n");
            check(cfg.wheelEnabled && cfg.wheelLog, "[wheel] enabled a log se nactou");

            const AppConfig other = parseText("[window]\nenabled = true\nlog = true\n");
            check(!other.wheelEnabled && !other.wheelLog, "enabled a log v jine sekci volant nezapnou");
        }

        section("AppConfig - backend ([render], --backend)");
        {
            using Request = GLibpp::Host::BackendRequest;
            const AppConfig def;
            check(def.backend == Request::Auto && def.backendInvalid.empty(), "backend: vychozi je auto");

            check(parseText("[render]\nbackend = cuda\n").backend == Request::CUDA
                && parseText("[render]\nbackend = DIB\n").backend == Request::DIB,
                "backend: [render] backend se nacte (bez ohledu na velikost pismen)");
            check(parseText("[window]\nbackend = cuda\n").backend == Request::Auto,
                "backend: klic backend v jine sekci se nepouzije");

            // preklep ve vyslovne volbe nesmi tise pustit auto
            AppConfig typo = parseText("[render]\nbackend = dbi\n");
            bool threw = false;
            try { typo.requireValidBackend(); } catch (const std::runtime_error&) { threw = true; }
            check(typo.backendInvalid == "dbi" && threw, "backend: neplatna hodnota v ini je chyba pri startu");

            // prikazova radka prebije ini - i neplatne
            typo.applyArguments({ "--backend", "dib" });
            threw = false;
            try { typo.requireValidBackend(); } catch (const std::runtime_error&) { threw = true; }
            check(typo.backend == Request::DIB && !threw, "backend: --backend prebije (i neplatnou) hodnotu z ini");

            AppConfig eq = parseText("[render]\nbackend = dib\n");
            eq.applyArguments({ "--backend=cuda" });
            check(eq.backend == Request::CUDA, "backend: --backend=hodnota funguje taky");

            auto rejects = [](std::vector<std::string> args) {
                AppConfig c;
                try { c.applyArguments(args); } catch (const std::runtime_error&) { return true; }
                return false;
            };
            check(rejects({ "--backend" }) && rejects({ "--backend", "gl" }) && rejects({ "--fullscreen" }),
                "backend: chybejici nebo neplatna hodnota a neznamy argument jsou chyba");
            AppConfig none;
            none.applyArguments({});
            check(none.backend == Request::Auto, "backend: bez argumentu se nic nemeni");

            // zapis a zpetne nacteni (vychozi soubor ma radek backend)
            AppConfig saved;
            saved.backend = Request::CUDA;
            const std::string path = "work_test_backend.ini";
            const bool wrote = saved.save(path);
            std::ifstream in(path);
            AppConfig loaded;
            loaded.parse(in, path);
            in.close();
            std::remove(path.c_str());
            check(wrote && loaded.backend == Request::CUDA, "backend: zapsany config se nacte zpet se stejnym backendem");
        }

        section("AppConfig - shadery podle jmena");
        {
            const AppConfig a = parseText("[diag]\npanelShader = Lambert\ncapturePanelShader = TexturedBilinear\n");
            check(a.panelShader == Id::Lambert, "panelShader = Lambert");
            check(a.capturePanelShader == Id::TexturedBilinear, "capturePanelShader = TexturedBilinear");

            const AppConfig def;
            const AppConfig b = parseText("[diag]\npanelShader = NeexistujiciShader\n");
            check(b.panelShader == def.panelShader, "neznamy shader nechava default");
        }

        section("WorldParams - runtime odvozeni z meritka");
        {
            const WorldParams w1 = WorldParams::ForScale(1);
            check(w1.scale == 1, "scale 1 se propise");
            check(nearlyEqual(w1.terrainExtent, 60.0f), "scale 1: rozloha terenu 60");
            check(w1.columnCount == 10, "scale 1: 10 sloupu");
            check(w1.sceneryCount == 0, "scale 1: zadna rozeseta scenerie (puvodni scena)");
            check(nearlyEqual(w1.cameraFarZ, 100.0f), "scale 1: farZ 100 = default kamery");

            const WorldParams w8 = WorldParams::ForScale(8);
            check(nearlyEqual(w8.terrainExtent, 480.0f), "scale 8: rozloha terenu 480");
            check(w8.terrainGrid == 241, "scale 8: mrizka je zastropovana na 241");
            check(w8.columnCount == 80, "scale 8: 80 sloupu");
            check(w8.sceneryCount == 384, "scale 8: 384 objektu scenerie");

            // rozestup musi odpovidat rozloze a mrizce, jinak by teren nesedel
            check(nearlyEqual(w8.terrainSpacing, 480.0f / 240.0f), "scale 8: rozestup = rozloha / (mrizka - 1)");

            section("WorldParams - kapacity poli musi pokryt nejhorsi pripad");
            const WorldParams wMax = WorldParams::ForScale(WorldParams::kScaleMax);
            check(wMax.columnCount <= WorldParams::kColumnCapacity,
                "columnCount pri kScaleMax se vejde do kColumnCapacity");
            check(wMax.sceneryCount <= WorldParams::kSceneryCapacity,
                "sceneryCount pri kScaleMax se vejde do kSceneryCapacity");

            // ForScale musi clampovat i pri programovem volani - na tom stoji
            // bezpecnost zapisu do poli ve SceneRenderables
            check(WorldParams::ForScale(0).scale == 1, "ForScale(0) clampuje na 1");
            check(WorldParams::ForScale(1000).scale == WorldParams::kScaleMax, "ForScale(1000) clampuje na kScaleMax");
            check(WorldParams::ForScale(1000).sceneryCount <= WorldParams::kSceneryCapacity,
                "i po clampu zustava sceneryCount v kapacite");
        }
    }

}
