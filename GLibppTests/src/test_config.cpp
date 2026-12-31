// Testy AppConfig - parser INI a odvozeni WorldParams z runtime meritka.
//
// Testuje se SKUTECNY AppConfig::parse (nad std::istringstream, proto je
// parsovani oddelene od I/O) a skutecny WorldParams::ForScale. Zadne kopie
// algoritmu.
//
// Proc to stoji za testy: config je jediny vstup, ktery prijde od uzivatele
// a muze byt libovolne vadny. Kontrakt je "vadna hodnota nechá default a
// spusteni nepadne" - to je presne to, co se tady pinuje.
//
// Zapis a zpetne nacteni (Test-9): save -> parse vrati vsechny hodnoty,
// chybejici soubor loadOrCreate vytvori s defaulty. Prevod prikazove radky
// do UTF-8 (Platform::commandLineToUtf8, Chyba-11) - z nej bere
// applyArguments argumenty.

#include "TestRunner.h"

#include "AppConfig.h"
#include "CommandLineWin32.h"
#include "FatalErrorWin32.h"
#include "Utf8Path.h"
#include "ReferenceImage.h"
#include "WorldParams.h"

#include <cstdio>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <stdexcept>
#include <vector>
#include <string>

namespace GLibppTests
{

    namespace
    {
        void applyArguments(AppConfig& config, const std::vector<std::string>& withoutProgram)
        {
            GLibpp::Host::Arguments arguments(withoutProgram);
            config.applyArguments(arguments);
        }


        AppConfig parseText(const std::string& text)
        {
            AppConfig cfg;
            std::istringstream in(text);
            cfg.parse(in, "<test>");
            return cfg;
        }

        // Vsechna pole, ktera save zapisuje, s hodnotami jinymi nez default.
        // Floaty jsou presne binarni zlomky, aby je zapis na 6 platnych cislic
        // neposunul.
        AppConfig nonDefault()
        {
            using Id = GLibpp::Assets::FragmentShaderId;
            AppConfig c;
            c.backend = GLibpp::Host::BackendRequest::DIB;
            c.present = GLibpp::Host::PresenterRequest::GDI;
            c.width = 1024;
            c.height = 768;
            c.monitor = "\\\\.\\DISPLAY2";
            c.fullscreen = true;
            c.maximized = true;
            c.hideCursor = true;
            c.logicHz = 120.0f;
            c.vsync = false;
            c.fpsLimit = 72.5f;
            c.worldScale = 3;
            c.terrainSeed = 12345u;
            c.terrainAmplitude = 2.5f;
            c.terrainUvRepeat = 8.0f;
            c.fovDeg = 60.5f;
            c.nearZ = 0.125f;
            c.farZ = 300.0f;
            c.clearGray = 0.75f;
            c.fog = FogMode::Ground;
            c.fogDensity = 0.125f;
            c.fogGroundDensity = 0.25f;
            c.fogGroundFalloff = 2.5f;
            c.panelShader = Id::SmoothLambert;
            c.capturePanelShader = Id::UvDebug;
            c.cudaDiagnostics = false;
            c.interpClampLog = false;
            c.triangleStats = true;
            c.msaa = 8;
            c.telemetry = true;
            c.telemetrySpikeMs = 40.0f;
            c.telemetryCsv = "work/telemetrie.csv";
            c.wheelEnabled = true;
            c.wheelLog = true;
            return c;
        }

        // jmena poli, ve kterych se a a b lisi (prazdne = shodne)
        std::string differences(const AppConfig& a, const AppConfig& b)
        {
            std::string d;
            auto field = [&d](bool same, const char* name)
            {
                if (!same)
                {
                    d += std::string(" ") + name;
                }
            };
            field(a.backend == b.backend, "backend");
            field(a.width == b.width && a.height == b.height, "width/height");
            field(a.monitor == b.monitor, "monitor");
            field(a.fullscreen == b.fullscreen && a.maximized == b.maximized && a.hideCursor == b.hideCursor, "fullscreen/maximized/hideCursor");
            field(a.logicHz == b.logicHz && a.vsync == b.vsync && a.fpsLimit == b.fpsLimit, "logicHz/vsync/fpsLimit");
            field(a.worldScale == b.worldScale && a.terrainSeed == b.terrainSeed, "worldScale/terrainSeed");
            field(a.terrainAmplitude == b.terrainAmplitude && a.terrainUvRepeat == b.terrainUvRepeat, "terrainAmplitude/terrainUvRepeat");
            field(a.fovDeg == b.fovDeg && a.nearZ == b.nearZ && a.farZ == b.farZ, "fovDeg/nearZ/farZ");
            field(a.clearGray == b.clearGray, "clearGray");
            field(a.fog == b.fog && a.fogDensity == b.fogDensity && a.fogGroundDensity == b.fogGroundDensity
                && a.fogGroundFalloff == b.fogGroundFalloff, "fog*");
            field(a.panelShader == b.panelShader && a.capturePanelShader == b.capturePanelShader, "shadery panelu");
            field(a.cudaDiagnostics == b.cudaDiagnostics && a.interpClampLog == b.interpClampLog && a.triangleStats == b.triangleStats, "diag");
            field(a.telemetry == b.telemetry && a.telemetrySpikeMs == b.telemetrySpikeMs && a.telemetryCsv == b.telemetryCsv, "telemetrie");
            field(a.wheelEnabled == b.wheelEnabled && a.wheelLog == b.wheelLog, "volant");
            field(a.msaa == b.msaa, "msaa");
            field(a.backendInvalid == b.backendInvalid, "backendInvalid");
            field(a.present == b.present && a.presentInvalid == b.presentInvalid, "present");
            return d;
        }

        void testSaveAndLoad()
        {
            section("AppConfig - zapis a zpetne nacteni (Test-9)");
            const std::filesystem::path dir = detail::repoRoot() / "work" / GLibpp::Core::pathFromUtf8("test-config-\xC4\x8D\xE2\x82\xAC");   // c s hackem a euro: cesty jsou v UTF-8
            std::error_code ec;
            std::filesystem::create_directories(dir, ec);

            // save -> parse: vsechna pole se vrati
            const std::filesystem::path written = dir / "zapis.ini";
            const AppConfig original = nonDefault();
            check(!differences(original, AppConfig{}).empty() && differences(original, AppConfig{}).find("backend") != std::string::npos,
                "predpoklad: testovaci hodnoty se od defaultu lisi");
            check(original.save(GLibpp::Core::pathToUtf8(written)), "save zapise soubor");
            AppConfig back;
            {
                std::ifstream in(written);
                back.parse(in, GLibpp::Core::pathToUtf8(written));
            }
            const std::string diff = differences(original, back);
            check(diff.empty(), "save -> parse vrati vsechny hodnoty" + (diff.empty() ? std::string() : " (lisi se:" + diff + ")"));

            // defaulty taky projdou tam a zpet (napr. prazdne telemetryCsv)
            const std::filesystem::path defaults = dir / "defaulty.ini";
            check(AppConfig{}.save(GLibpp::Core::pathToUtf8(defaults)), "save zapise defaulty");
            AppConfig backDefaults = nonDefault();
            {
                std::ifstream in(defaults);
                backDefaults.parse(in, GLibpp::Core::pathToUtf8(defaults));
            }
            const std::string diffDefaults = differences(AppConfig{}, backDefaults);
            check(diffDefaults.empty(), "zapsane defaulty se nactou zpet jako defaulty"
                + (diffDefaults.empty() ? std::string() : " (lisi se:" + diffDefaults + ")"));

            // chybejici soubor: loadOrCreate vrati defaulty a soubor vytvori
            const std::filesystem::path missing = dir / "chybi.ini";
            std::filesystem::remove(missing, ec);
            const AppConfig created = AppConfig::loadOrCreate(GLibpp::Core::pathToUtf8(missing).c_str());
            check(differences(created, AppConfig{}).empty(), "loadOrCreate bez souboru vrati defaulty");
            check(std::filesystem::exists(missing), "loadOrCreate bez souboru ho vytvori");
            AppConfig reread = nonDefault();
            {
                std::ifstream in(missing);
                reread.parse(in, GLibpp::Core::pathToUtf8(missing));
            }
            check(differences(reread, AppConfig{}).empty(), "vytvoreny soubor obsahuje defaulty");

            // existujici soubor: loadOrCreate ho nacte a neprepise
            auto content = [](const std::filesystem::path& file)
            {
                std::ifstream in(file, std::ios::binary);
                return std::string(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
            };
            {
                std::ofstream(written, std::ios::app) << "# vlastni poznamka\n";
            }
            const std::string before = content(written);
            const AppConfig loaded = AppConfig::loadOrCreate(GLibpp::Core::pathToUtf8(written).c_str());
            check(differences(loaded, original).empty(), "loadOrCreate existujici soubor nacte");
            check(!before.empty() && content(written) == before, "loadOrCreate existujici soubor neprepise");
        }

        void testUtf8Path()
        {
            section("Cesty v UTF-8 (Chyba-11)");
            using GLibpp::Core::pathFromUtf8;
            using GLibpp::Core::pathToUtf8;
            check(pathFromUtf8("C:/a\xC4\x8D\xC5\xBE").native() == L"C:/a\u010D\u017E", "pathFromUtf8: dvoubajtove znaky (c s hackem, z s hackem)");
            check(pathFromUtf8("\xE2\x82\xAC").native() == L"\u20AC", "pathFromUtf8: tribajtovy znak (euro)");
            check(pathFromUtf8("\xF0\x9F\x98\x80").native() == std::wstring{ wchar_t(0xD83D), wchar_t(0xDE00) },
                "pathFromUtf8: znak mimo BMP se zapise jako dvojice nahradnich polovin");
            const std::string samples[] = { "C:/a\xC4\x8D", "\xE2\x82\xAC/x", "\xF0\x9F\x98\x80.obj" };
            bool roundTrip = true;
            for (const std::string& s : samples)
            {
                roundTrip = roundTrip && pathToUtf8(pathFromUtf8(s)) == s;
            }
            check(roundTrip, "pathToUtf8(pathFromUtf8(x)) == x pro platne UTF-8");

            // neplatne UTF-8 nehazi, nahradi se U+FFFD
            bool threw = false;
            std::wstring bad, truncated, overlong, surrogate;
            try
            {
                bad = pathFromUtf8("\xE8x").native();             // bajt cp1250 (c s hackem)
                truncated = pathFromUtf8("a\xC4").native();       // useknuty znak na konci
                overlong = pathFromUtf8("\xC0\xAF").native();     // '/' zapsane dvema bajty
                surrogate = pathFromUtf8("\xED\xA0\x80").native(); // nahradni polovina U+D800
            }
            catch (...)
            {
                threw = true;
            }
            check(!threw && bad == L"\uFFFDx" && truncated == L"a\uFFFD", "pathFromUtf8: cizi bajt a useknuty znak = U+FFFD, bez vyjimky");
            check(!threw && overlong == L"\uFFFD", "pathFromUtf8: zbytecne dlouhy zapis neprojde jako '/'");
            check(!threw && surrogate == L"\uFFFD", "pathFromUtf8: nahradni polovina zapsana v UTF-8 = U+FFFD");

            check(pathFromUtf8("\xF4\x8F\xBF\xBF").native() == std::wstring{ wchar_t(0xDBFF), wchar_t(0xDFFF) }
                && pathFromUtf8("\xF4\x90\x80\x80").native().find(wchar_t(0xFFFD)) == 0,
                "pathFromUtf8: U+10FFFF je posledni platny kod, vyssi = U+FFFD");

            std::string lone;
            try
            {
                lone = pathToUtf8(std::filesystem::path(std::wstring{ L'x', wchar_t(0xD800), L'y' }));
            }
            catch (...)
            {
                lone = "vyjimka";
            }
            check(lone == "x\xEF\xBF\xBDy", "pathToUtf8: osamela nahradni polovina = U+FFFD, bez vyjimky");
        }

        void testCommandLine()
        {
            section("Prikazova radka v UTF-8 (Chyba-11)");
            using GLibpp::Platform::commandLineToUtf8;
            const std::vector<std::string> args =
                commandLineToUtf8(L"C:\\x64\\Tatry.exe --data \"C:\\Data\\\u010Ctverec \u017Elut\u00FD\" --stats");
            check(args.size() == 4, "commandLineToUtf8: program + 3 argumenty, uvozovky drzi mezery");
            check(args.size() == 4 && args[0] == "C:\\x64\\Tatry.exe" && args[1] == "--data" && args[3] == "--stats",
                "commandLineToUtf8: prvni je program, poradi zustane");
            check(args.size() == 4 && args[2] == "C:\\Data\\\xC4\x8Ctverec \xC5\xBElut\xC3\xBD",
                "commandLineToUtf8: diakritika prijde v UTF-8 (ne v ANSI kodove strance)");
            check(commandLineToUtf8(nullptr).empty() && commandLineToUtf8(L"").empty(),
                "commandLineToUtf8: prazdna radka = zadne argumenty");
            const std::vector<std::string> empty = commandLineToUtf8(L"p.exe \"\" x");
            check(empty.size() == 3 && empty[1].empty() && empty[2] == "x",
                "commandLineToUtf8: prazdny argument v uvozovkach zustane prazdny (bez koncove nuly)");

            // applyArguments dostane argumenty bez programu
            AppConfig cfg;
            const std::vector<std::string> cmd = commandLineToUtf8(L"GLibpp.exe --backend dib");
            GLibpp::Host::Arguments arguments(std::vector<std::string>(cmd.begin() + 1, cmd.end()));
            cfg.applyArguments(arguments);
            check(cfg.backend == GLibpp::Host::BackendRequest::DIB, "applyArguments z prevedene prikazove radky");
        }

        void testErrorText()
        {
            section("Text fatalni chyby pro Windows (Engine-17)");
            using GLibpp::Platform::errorTextToWide;
            check(errorTextToWide("soubor \xC5\xBElut\xC3\xBD chyb\xC3\xAD") == L"soubor \u017Elut\u00FD chyb\u00ED",
                "errorTextToWide: text enginu je UTF-8, bez koncove nuly");
            check(errorTextToWide(nullptr).empty() && errorTextToWide("").empty(), "errorTextToWide: zadny text = prazdny");
            // 0xE9 samo neni platne UTF-8: hlaska Windows v ANSI. Znak zavisi na
            // kodove strance stroje (cp1250 i cp1252: e s carkou), text se neztrati
            const std::wstring ansi = errorTextToWide("chyba \xE9.");
            check(ansi.size() == 8 && ansi.rfind(L"chyba ", 0) == 0 && ansi.back() == L'.' && ansi.find(L'\uFFFD') == std::wstring::npos,
                "errorTextToWide: text mimo UTF-8 se prevede z ANSI, ne na nahradni znak");
        }

    }

    void runConfigTests()
    {
        using Id = GLibpp::Assets::FragmentShaderId;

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
            check(parseText("[window]\nwidth = 1024 ; koncovy komentar\n").width == 1024,
                "strednik zacina komentar i za hodnotou");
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

            const AppConfig h = parseText("[window]\nwidth = 1024px\n");
            check(h.width == def.width, "zbytek za celym cislem hodnotu zneplatni, zustava default");
        }

        section("AppConfig - clamp do bezpecnych rozsahu");
        {
            const AppConfig a = parseText("[world]\nscale = 99\n");
            check(a.worldScale == WorldParams::kScaleMax,
                "world scale nad strop se orizne na kScaleMax");

            const AppConfig b = parseText("[world]\nscale = 0\n");
            check(b.worldScale == 1, "world scale 0 se orizne na 1");

            const AppConfig c = parseText("[window]\nwidth = 1\nheight = 999999\n");
            check(c.width == 64, "prilis male rozliseni se orizne na minimum");
            check(c.height == 16384, "prilis velke rozliseni se orizne na maximum");

            const AppConfig d = parseText("[scene]\nclearGray = 5.0\n");
            check(nearlyEqual(d.clearGray, 1.0f), "clearGray se orizne do 0..1");
            const AppConfig fog = parseText("[scene]\nfog = distance\nfogDensity = -1\nfogGroundDensity = -1\nfogGroundFalloff = 0\n");
            check(fog.fog == FogMode::Distance && fog.fogDensity == 0.0f && fog.fogGroundDensity == 0.0f && fog.fogGroundFalloff > 0.0f,
                "mlha: druh se precte, zaporne hodnoty se oriznou");
            check(AppConfig{}.fog == FogMode::None && parseText("[scene]\nfog = husta\n").fog == FogMode::None,
                "mlha: vychozi i neznamy druh = bez mlhy");

            const AppConfig e = parseText("[timing]\nlogicHz = 0\n");
            check(nearlyEqual(e.logicHz, 1.0f), "logicHz 0 se orizne (deleni nulou v TimeManageru)");

            const AppConfig f = parseText("[timing]\nfpsLimit = -30\n");
            check(f.fpsLimit == 0.0f, "zaporny fpsLimit znamena vypnuto");

            const AppConfig g = parseText("[timing]\nfpsLimit = 0.25\n");
            check(nearlyEqual(g.fpsLimit, 1.0f), "fpsLimit mezi 0 a 1 se zvedne na 1");

            const AppConfig h = parseText("[timing]\nfpsLimit = 99999\n");
            check(nearlyEqual(h.fpsLimit, 1000.0f), "fpsLimit se orizne shora");

            const AppConfig i = parseText("[timing]\nlogicHz = nan\n");
            check(nearlyEqual(i.logicHz, 1.0f), "NaN se orizne na dolni mez, dal neprojde");

            const AppConfig j = parseText("[camera]\nnearZ = 1\nfarZ = 0\n");
            check(j.farZ == 0.0f, "farZ 0 zustane 0 (dopocitat z meritka), neorezava se");
            const AppConfig k = parseText("[camera]\nnearZ = 1\nfarZ = 0.5\n");
            check(k.farZ > k.nearZ, "nenulove farZ se zvedne za nearZ");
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
            try
            {
                typo.requireValidChoices();
            }
            catch (const std::runtime_error&)
            {
                threw = true;
            }
            check(typo.backendInvalid == "dbi" && threw, "backend: neplatna hodnota v ini je chyba pri startu");

            // prikazova radka prebije ini - i neplatne
            applyArguments(typo, { "--backend", "dib" });
            threw = false;
            try
            {
                typo.requireValidChoices();
            }
            catch (const std::runtime_error&)
            {
                threw = true;
            }
            check(typo.backend == Request::DIB && !threw, "backend: --backend prebije (i neplatnou) hodnotu z ini");

            AppConfig eq = parseText("[render]\nbackend = dib\n");
            applyArguments(eq, { "--backend=cuda" });
            check(eq.backend == Request::CUDA, "backend: --backend=hodnota funguje taky");

            auto rejects = [](std::vector<std::string> args)
            {
                AppConfig c;
                try
                {
                    applyArguments(c, args);
                }
                catch (const std::runtime_error&)
                {
                    return true;
                }
                return false;
            };
            check(rejects({ "--backend" }) && rejects({ "--backend", "gl" }) && rejects({ "--fullscreen" }),
                "backend: chybejici nebo neplatna hodnota a neznamy argument jsou chyba");
            AppConfig none;
            applyArguments(none, {});
            check(none.backend == Request::Auto, "backend: bez argumentu se nic nemeni");

            // zapis a zpetne nacteni (vychozi soubor ma radek backend)
            for (const Request request : { Request::CUDA, Request::OpenGL, Request::D3D12 })
            {
                AppConfig saved;
                saved.backend = request;
                const std::string path = "work_test_backend.ini";
                const bool wrote = saved.save(path);
                std::ifstream in(path);
                AppConfig loaded;
                loaded.parse(in, path);
                in.close();
                std::remove(path.c_str());
                check(wrote && loaded.backend == request,
                    std::string("backend: zapsany config se nacte zpet se stejnym backendem ") + (request == Request::CUDA ? "cuda" : request == Request::OpenGL ? "opengl" : "d3d12"));
            }
        }

        section("AppConfig - prezenter ([render] present, --present)");
        {
            using Present = GLibpp::Host::PresenterRequest;
            const AppConfig def;
            check(def.present == Present::Auto && def.presentInvalid.empty(), "present: vychozi je auto");
            check(parseText("[render]\npresent = d3d11\n").present == Present::D3D11
                && parseText("[render]\npresent = d3d12\n").present == Present::D3D12
                && parseText("[render]\npresent = GDI\n").present == Present::GDI,
                "present: [render] present se nacte (bez ohledu na velikost pismen)");
            check(parseText("[window]\npresent = gdi\n").present == Present::Auto,
                "present: klic present v jine sekci se nepouzije");

            // preklep ve vyslovne volbe nesmi tise pustit auto
            AppConfig typo = parseText("[render]\npresent = d3d13\n");
            bool threw = false;
            try
            {
                typo.requireValidChoices();
            }
            catch (const std::runtime_error&)
            {
                threw = true;
            }
            check(typo.presentInvalid == "d3d13" && threw, "present: neplatna hodnota v ini je chyba pri startu");

            // prikazova radka prebije ini - i neplatne; backend z ini zustane
            applyArguments(typo, { "--present", "gdi" });
            threw = false;
            try
            {
                typo.requireValidChoices();
            }
            catch (const std::runtime_error&)
            {
                threw = true;
            }
            check(typo.present == Present::GDI && !threw, "present: --present prebije (i neplatnou) hodnotu z ini");

            AppConfig both = parseText("[render]\nbackend = dbi\npresent = gdi\n");
            applyArguments(both, { "--present=d3d11" });
            threw = false;
            try
            {
                both.requireValidChoices();
            }
            catch (const std::runtime_error&)
            {
                threw = true;
            }
            check(both.present == Present::D3D11 && threw,
                "present: --present=hodnota funguje a neopravi neplatny backend z ini");

            AppConfig rejected;
            threw = false;
            try
            {
                applyArguments(rejected, { "--present", "vulkan" });
            }
            catch (const std::runtime_error&)
            {
                threw = true;
            }
            check(threw && rejected.present == Present::Auto, "present: neplatna hodnota na prikazove radce je chyba");
            threw = false;
            try
            {
                applyArguments(rejected, { "--present" });
            }
            catch (const std::runtime_error&)
            {
                threw = true;
            }
            check(threw, "present: chybejici hodnota je chyba");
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

            // ForScale musi clampovat i pri programovem volani
            check(WorldParams::ForScale(0).scale == 1, "ForScale(0) clampuje na 1");
            check(WorldParams::ForScale(1000).scale == WorldParams::kScaleMax, "ForScale(1000) clampuje na kScaleMax");

            testSaveAndLoad();
            testUtf8Path();
            testCommandLine();
            testErrorText();
        }
    }

}
