#pragma once

// Runtime konfigurace spuštění. Čte se z INI souboru, který NENÍ v gitu -
// každý stroj má svůj (viz skill glib-detect-machine: notebook a desktop mají
// jiný panel, jiný rozumný world scale i jiný smysl vsyncu).
//
// Když soubor neexistuje, vytvoří se s defaulty a komentáři. První spuštění po
// klonu tedy funguje bez zásahu a uživatel hned vidí, co lze nastavit. Smazání
// souboru = obnovení defaultů.
//
// Render backend ([render] backend = auto | dib | cuda | opengl | d3d12) vybírá jen to, KTERÝ
// z přeložených backendů poběží - volba proběhne jednou při startu
// (Host::runWithBackend), pod ní zůstává všechno šablonové (žádný vtable).
// Stejně tak prezentér ([render] present = auto | gdi | d3d11 | d3d12, Present-2).
//
// Parsování je záměrně bez závislostí (ruční INI) a locale-independentní přes
// std::from_chars - std::stof by na české locale spadlo na desetinné tečce.

#include "FragmentShaderId.h"
#include "Scene.h"
#include "BackendChoice.h"
#include "HostOptions.h"
#include "PresenterChoice.h"
#include "Utf8Path.h"
#include "WorldParams.h"

#include <charconv>
#include <cstdint>
#include <fstream>
#include <iostream>
#include <string>
#include <string_view>
#include <stdexcept>
#include <vector>

struct AppConfig
{

    // ---- [render] ----
    // auto | dib | cuda | opengl | d3d12 - ktery prelozeny backend pobezi (Host::runWithBackend);
    // prikazova radka --backend ho pro jedno spusteni prebije (applyArguments)
    GLibpp::Host::BackendRequest backend = GLibpp::Host::BackendRequest::Auto;
    // Neplatna hodnota backend z ini (prazdne = zadna). Vyjimka z pravidla,
    // ze config start nikdy nezastavi: preklep ve vyslovne volbe by jinak
    // tise pustil auto a s nim treba CUDA misto chteneho DIB - presne to,
    // cemu volba backendu brani. requireValidChoices z toho udela chybu.
    std::string backendInvalid;
    // auto | gdi | d3d11 | d3d12 - cim se obraz dostane do okna (Host::Settings::presenter,
    // backlog Present-2); prebije ho --present. Neplatna hodnota stejne jako u backendu.
    GLibpp::Host::PresenterRequest present = GLibpp::Host::PresenterRequest::Auto;
    std::string presentInvalid;
    // vyhlazovani hran: vzorku na pixel (Render::RenderSettings::samples)
    uint32_t msaa = 4;

    // ---- [window] ----
    uint32_t width = 800;
    uint32_t height = 600;

    // primary | secondary | <index> | jméno zařízení (\\.\DISPLAY1);
    // rozlišuje se až v App (potřebuje WindowWin32::getMonitorInfoList).
    // Default "smallest" = obrazovka s nejmenším rozlišením: demo okno tak po
    // prvním spuštění nezabere hlavní, typicky větší monitor.
    std::string monitor = "smallest";

    bool fullscreen = false;
    bool maximized = false;
    bool hideCursor = false;

    // ---- [timing] ----
    float logicHz = 60.0f;

    // false = render vlákno nečeká na DwmFlush. Bez vsync stropu je vidět
    // skutečný výkon backendu místo 60 / 200 FPS podle panelu.
    bool vsync = true;

    // strop snímkové frekvence, 0 = bez stropu; s vsync se zaokrouhlí na
    // nejbližší podíl obnovovací frekvence (viz Render::RenderSettings)
    float fpsLimit = 0.0f;

    // ---- [world] ----
    // 1..WorldParams::kScaleMax; určuje rozlohu terénu, délku aleje sloupů
    // a počet rozeseté scenérie.
    // Default je WorldParams::kScaleDefault (1 = původní malá scéna), aby se
    // čerstvý klon rozběhl svižně i na DIB backendu; 8 je zátěžový test.
    uint32_t worldScale = WorldParams::kScaleDefault;
    uint32_t terrainSeed = 20260829u;
    float terrainAmplitude = 6.0f;
    float terrainUvRepeat = 16.0f;

    // ---- [camera] ----
    float fovDeg = 45.0f;
    float nearZ = 0.01f;
    float farZ = 0.0f;   // 0 = dopočítat z world scale (WorldParams::cameraFarZ)

    // ---- [scene] ----
    float clearGray = 0.4f;
    // mlha v barve pozadi; vyznam u DemoGame::fogAtStart
    FogMode fog = FogMode::None;
    float fogDensity = 0.02f;
    float fogGroundDensity = 0.06f;
    float fogGroundFalloff = 3.0f;

    // ---- [diag] ----
    GLibpp::Assets::FragmentShaderId panelShader = GLibpp::Assets::FragmentShaderId::TexturedAniso;
    GLibpp::Assets::FragmentShaderId capturePanelShader = GLibpp::Assets::FragmentShaderId::Textured;
    bool cudaDiagnostics = true;
    bool interpClampLog = true;
    // statistika trojuhelniku v titulku okna (Render::RenderSettings::triangleStats)
    bool triangleStats = false;
    // telemetrie snimku a kroku logiky (Render::RenderSettings::telemetry,
    // telemetryCsv): souhrn 1x za sekundu a zaseky do vypisu; telemetryCsv =
    // soubor CSV snimku zapsany na konci behu, kroky logiky vedle s priponou
    // "-logika" (prazdne = bez souboru); cesta je v UTF-8 jako cely ini
    bool telemetry = false;
    float telemetrySpikeMs = 25.0f;   // snimek / krok delsi = zasek (DIB v Debugu ~30 ms - zvysit)
    std::string telemetryCsv;

    // ---- [wheel] ----
    // herni volant (Logitech G27 / G29); vypis = hlaseni pro prvni zapojeni
    // Vychozi vypnuto, dokud ho demo nepouzije k rizeni (Funkce-7); pro
    // prvni zapojeni zapnout spolu s log.
    bool wheelEnabled = false;
    bool wheelLog = false;

    // Načte config; když neexistuje, vytvoří ho s defaulty a vrátí je.
    // Hledá se stejným fallbackem jako assety (spuštění z korene repa i z GLibpp/).
    // fileName je v UTF-8 (Utf8Path.h), stejně jako obsah souboru.
    static AppConfig loadOrCreate(const char* fileName = "glibpp.ini")
    {
        AppConfig cfg;

        std::string path = fileName;
        if (!std::ifstream(GLibpp::Core::pathFromUtf8(path)).good())
        {
            const std::string up = std::string("../") + fileName;
            if (std::ifstream(GLibpp::Core::pathFromUtf8(up)).good())
            {
                path = up;
            }
        }

        std::ifstream in(GLibpp::Core::pathFromUtf8(path));
        if (!in.good())
        {
            // první spuštění (nebo uživatel config smazal) - vytvoř defaultní
            if (cfg.save(fileName))
            {
                std::cout << "config: vytvoren " << fileName << " s defaulty" << std::endl;
            }
            else
            {
                std::cout << "config: " << fileName << " nelze vytvorit, jedu na defaultech" << std::endl;
            }
            return cfg;
        }

        cfg.parse(in, path);
        std::cout << "config: nacten " << path << std::endl;
        return cfg;
    }

    // Prikazova radka (bez jmena programu): prepinace hostitele --backend
    // auto|dib|cuda|opengl|d3d12 a --present auto|gdi|d3d11|d3d12 (Host::applyHostOption), i ve
    // tvaru --backend=... a --present=..., prebiji [render] backend a present
    // pro toto spusteni (i neplatnou hodnotu z ini). Neznamy argument,
    // chybejici nebo neplatna hodnota = std::runtime_error - aplikace se
    // nespusti s necim, co nikdo nechtel.
    void applyArguments(const std::vector<std::string>& args)
    {
        for (size_t i = 0; i < args.size(); ++i)
        {
            std::string name = args[i];
            std::string value;
            const size_t equals = name.find('=');
            if (equals != std::string::npos && name.starts_with("--"))
            {
                value = name.substr(equals + 1);
                name = name.substr(0, equals);
            }
            else if (name == "--backend" || name == "--present")
            {
                if (i + 1 >= args.size())
                {
                    throw std::runtime_error(name + " bez hodnoty ("
                        + std::string(GLibpp::Host::kHostOptionsHelp) + ")");
                }
                ++i;
                value = args[i];
            }
            if (!GLibpp::Host::applyHostOption(name, value, backend, present))
            {
                throw std::runtime_error("neznamy argument prikazove radky: '" + args[i] + "' (zna jen "
                                         + std::string(GLibpp::Host::kHostOptionsHelp) + ")");
            }
            if (name == "--backend")
            {
                backendInvalid.clear();
            }
            else
            {
                presentInvalid.clear();
            }
        }
    }

    // Po nacteni a argumentech: neplatny backend nebo prezenter z ini, ktery
    // prikazova radka neprebila, je chyba pri startu (std::runtime_error).
    void requireValidChoices() const
    {
        if (!backendInvalid.empty())
        {
            throw std::runtime_error("glibpp.ini: [render] backend = '" + backendInvalid + "'"
                + " neni auto, dib, cuda, opengl ani d3d12");
        }
        if (!presentInvalid.empty())
        {
            throw std::runtime_error("glibpp.ini: [render] present = '" + presentInvalid + "'"
                + " neni auto, gdi, d3d11 ani d3d12");
        }
    }

    // Zapíše aktuální hodnoty i s komentáři (path v UTF-8). Vrací false při chybě I/O
    // (spuštění pak jede na defaultech - config je pohodlí, ne podmínka běhu).
    bool save(const std::string& path) const
    {
        std::ofstream out(GLibpp::Core::pathFromUtf8(path), std::ios::trunc);
        if (!out.good())
        {
            return false;
        }

        out << "# GLibpp - konfigurace spusteni. Soubor NENI v gitu.\n"
            << "# Smazani = obnoveni defaultu (pri dalsim spusteni se vytvori znovu).\n"
            << "#\n"
            << "\n"
            << "[render]\n"
            << "# backend: auto (nejlepsi dostupny, titulek pak ukaze 'auto') | dib | cuda | opengl | d3d12\n"
            << "# opengl kresli grafickou kartou (OpenGL 4.6); auto ho zatim nevybira.\n"
            << "# d3d12 (Direct3D 12) je rozpracovany: zatim jen pozadi.\n"
            << "# cuda jen v binarce prelozene s CUDA Toolkitem; vyslovna volba, ktera\n"
            << "# nejde spustit, skonci chybou. Prebije ji prepinac --backend.\n"
            << "backend = " << backendText(backend) << "\n"
            << "# present: cim se obraz dostane do okna - auto (D3D11, kdyz jde, jinak GDI)\n"
            << "# | gdi | d3d11 | d3d12 (d3d12 prave s backendem d3d12, d3d11 s ostatnimi).\n"
            << "# D3D11 a D3D12 = swap chain flip, umi G-Sync / FreeSync (v ovladaci\n"
            << "# zapnout i pro okno). Vyslovna volba, ktera nejde, skonci chybou. Prebije ji --present.\n"
            << "present = " << presentText(present) << "\n"
            << "# msaa: vyhlazeni hran, vzorku na pixel (1 = bez, 2, 4, 8); jen opengl a d3d12\n"
            << "msaa = " << msaa << "\n"
            << "\n"
            << "[window]\n"
            << "width = " << width << "\n"
            << "height = " << height << "\n"
            << "# monitor: smallest (obrazovka s nejmensim rozlisenim) | primary | secondary\n"
            << "#          | <index 0,1,..> | jmeno zarizeni (\\\\.\\DISPLAY1)\n"
            << "monitor = " << monitor << "\n"
            << "fullscreen = " << boolText(fullscreen) << "\n"
            << "maximized = " << boolText(maximized) << "\n"
            << "hideCursor = " << boolText(hideCursor) << "\n"
            << "\n"
            << "[timing]\n"
            << "logicHz = " << logicHz << "\n"
            << "# vsync = false -> render vlakno neceka na DwmFlush; teprve pak je\n"
            << "# videt skutecny vykon backendu misto stropu panelu (60 / 200 FPS)\n"
            << "vsync = " << boolText(vsync) << "\n"
            << "# fpsLimit = strop snimkove frekvence (napr. 60); 0 = bez stropu.\n"
            << "# S vsync = true se zaokrouhli na nejblizsi podil obnovovaci frekvence\n"
            << "# (120 na 200Hz monitoru = 100), aby se pohyb netrhal; s vsync = false\n"
            << "# plati presne. Bez stropu i bez vsync toci naplno.\n"
            << "fpsLimit = " << fpsLimit << "\n"
            << "\n"
            << "[world]\n"
            << "# 1..8 - rozloha terenu, delka aleje sloupu, pocet scenerie. 1 = puvodni mala scena.\n"
            << "# Roste kvadraticky: 8 je stress test pro CUDA, DIB v Debugu na nem poleze.\n"
            << "scale = " << worldScale << "\n"
            << "terrainSeed = " << terrainSeed << "\n"
            << "terrainAmplitude = " << terrainAmplitude << "\n"
            << "terrainUvRepeat = " << terrainUvRepeat << "\n"
            << "\n"
            << "[camera]\n"
            << "fovDeg = " << fovDeg << "\n"
            << "nearZ = " << nearZ << "\n"
            << "# farZ = 0 -> dopocita se z world scale\n"
            << "farZ = " << farZ << "\n"
            << "\n"
            << "[scene]\n"
            << "# odstin pozadi (clear), 0..1\n"
            << "clearGray = " << clearGray << "\n"
            << "# mlha pri startu (klavesa F ji prepina): none | distance | ground\n"
            << "fog = " << fogName(fog) << "\n"
            << "# hustota oparu v dalce, na jednotku sveta\n"
            << "fogDensity = " << fogDensity << "\n"
            << "# hustota mlhy pri zemi a o kolik vys je 2.7x ridsi\n"
            << "fogGroundDensity = " << fogGroundDensity << "\n"
            << "fogGroundFalloff = " << fogGroundFalloff << "\n"
            << "\n"
            << "[diag]\n"
            << "# shader: Solid | Lambert | UvDebug | Textured | TexturedBilinear | TexturedAniso | TexturedLit | SmoothLambert\n"
            << "panelShader = " << shaderName(panelShader) << "\n"
            << "# capture panely (zrcadlo + hloubka) - nearest je u diagnostiky spravnejsi\n"
            << "capturePanelShader = " << shaderName(capturePanelShader) << "\n"
            << "cudaDiagnostics = " << boolText(cudaDiagnostics) << "\n"
            << "interpClampLog = " << boolText(interpClampLog) << "\n"
            << "# pocet trojuhelniku v titulku: vykreslene (po orezu pohledem) / odeslane\n"
            << "triangleStats = " << boolText(triangleStats) << "\n"
            << "# telemetrie snimku: souhrn usek smycky 1x za s a zaseky do vypisu\n"
            << "telemetry = " << boolText(telemetry) << "\n"
            << "# snimek delsi nez tolik ms se hlasi jako zasek (DIB v Debugu bezi ~30 ms - zvysit)\n"
            << "telemetrySpikeMs = " << telemetrySpikeMs << "\n"
            << "# soubor CSV vsech snimku zapsany na konci behu (prazdne = zadny), napr. work/telemetrie.csv\n"
            << "telemetryCsv = " << telemetryCsv << "\n"
            << "\n"
            << "[wheel]\n"
            << "# herni volant (Logitech G27 / G29): hledat a cist ho\n"
            << "enabled = " << boolText(wheelEnabled) << "\n"
            << "# vypis pro prvni zapojeni: nalezena zarizeni, osy, kazde tlacitko\n"
            << "log = " << boolText(wheelLog) << "\n";

        return out.good();
    }

    // ---- parsování ----
    // Oddělené od I/O, aby šlo testovat nad std::istringstream bez souboru.
    void parse(std::istream& in, const std::string& origin = "<stream>")
    {
        std::string section;
        std::string line;
        uint32_t lineNo = 0;

        while (std::getline(in, line))
        {
            ++lineNo;

            // UTF-8 BOM na prvním řádku: editory (i PowerShell `Set-Content
            // -Encoding utf8`) ho přidávají samy. Bez tohoto ořezu by po
            // odstranění komentáře zůstaly tři bajty BOM, což není prázdný
            // řádek ani `klic = hodnota` -> hláška "radek bez =".
            if (lineNo == 1 && line.starts_with("\xEF\xBB\xBF"))
            {
                line.erase(0, 3);
            }

            // komentář od # nebo ; do konce řádku
            const size_t hash = line.find_first_of("#;");
            if (hash != std::string::npos)
            {
                line.erase(hash);
            }

            const std::string_view content = trim(line);
            if (content.empty())
            {
                continue;
            }

            if (content.front() == '[')
            {
                const size_t end = content.find(']');
                if (end == std::string_view::npos)
                {
                    warn(origin, lineNo, "sekce bez ]");
                    continue;
                }
                section = std::string(trim(content.substr(1, end - 1)));
                continue;
            }

            const size_t equals = content.find('=');
            if (equals == std::string_view::npos)
            {
                warn(origin, lineNo, "radek bez =");
                continue;
            }

            const std::string_view key = trim(content.substr(0, equals));
            const std::string_view val = trim(content.substr(equals + 1));

            if (!apply(section, key, val))
            {
                warn(origin, lineNo, "neznamy klic [" + section + "] " + std::string(key));
            }
        }

        validate();
    }

private:

    // true = klíč rozpoznán (i když hodnota byla vadná - to hlásí readXxx samo)
    bool apply(const std::string& section, std::string_view key, std::string_view val)
    {
        if (section == "render")
        {
            return applyRender(key, val);
        }
        if (section == "window")
        {
            return applyWindow(key, val);
        }
        if (section == "timing")
        {
            return applyTiming(key, val);
        }
        if (section == "world")
        {
            return applyWorld(key, val);
        }
        if (section == "camera")
        {
            return applyCamera(key, val);
        }
        if (section == "scene")
        {
            return applyScene(key, val);
        }
        if (section == "diag")
        {
            return applyDiag(key, val);
        }
        if (section == "wheel")
        {
            return applyWheel(key, val);
        }
        return false;
    }

    bool applyRender(std::string_view key, std::string_view val)
    {
        if (key == "backend")
        {
            const auto request = GLibpp::Host::parseBackendRequest(val);
            if (request)
            {
                backend = *request;
                backendInvalid.clear();
            }
            else
            {
                backendInvalid = std::string(val);
            }
            return true;
        }
        if (key == "present")
        {
            const auto request = GLibpp::Host::parsePresenterRequest(val);
            if (request)
            {
                present = *request;
                presentInvalid.clear();
            }
            else
            {
                presentInvalid = std::string(val);
            }
            return true;
        }
        if (key == "msaa")
        {
            return readUint(val, msaa, "msaa");
        }
        return false;
    }

    bool applyWindow(std::string_view key, std::string_view val)
    {
        if (key == "width")
        {
            return readUint(val, width, "width");
        }
        if (key == "height")
        {
            return readUint(val, height, "height");
        }
        if (key == "monitor")
        {
            monitor = std::string(val);
            return true;
        }
        if (key == "fullscreen")
        {
            return readBool(val, fullscreen, "fullscreen");
        }
        if (key == "maximized")
        {
            return readBool(val, maximized, "maximized");
        }
        if (key == "hideCursor")
        {
            return readBool(val, hideCursor, "hideCursor");
        }
        return false;
    }

    bool applyTiming(std::string_view key, std::string_view val)
    {
        if (key == "logicHz")
        {
            return readFloat(val, logicHz, "logicHz");
        }
        if (key == "vsync")
        {
            return readBool(val, vsync, "vsync");
        }
        if (key == "fpsLimit")
        {
            return readFloat(val, fpsLimit, "fpsLimit");
        }
        return false;
    }

    bool applyWorld(std::string_view key, std::string_view val)
    {
        if (key == "scale")
        {
            return readUint(val, worldScale, "scale");
        }
        if (key == "terrainSeed")
        {
            return readUint(val, terrainSeed, "terrainSeed");
        }
        if (key == "terrainAmplitude")
        {
            return readFloat(val, terrainAmplitude, "terrainAmplitude");
        }
        if (key == "terrainUvRepeat")
        {
            return readFloat(val, terrainUvRepeat, "terrainUvRepeat");
        }
        return false;
    }

    bool applyCamera(std::string_view key, std::string_view val)
    {
        if (key == "fovDeg")
        {
            return readFloat(val, fovDeg, "fovDeg");
        }
        if (key == "nearZ")
        {
            return readFloat(val, nearZ, "nearZ");
        }
        if (key == "farZ")
        {
            return readFloat(val, farZ, "farZ");
        }
        return false;
    }

    bool applyScene(std::string_view key, std::string_view val)
    {
        if (key == "clearGray")
        {
            return readFloat(val, clearGray, "clearGray");
        }
        if (key == "fogDensity")
        {
            return readFloat(val, fogDensity, "fogDensity");
        }
        if (key == "fogGroundDensity")
        {
            return readFloat(val, fogGroundDensity, "fogGroundDensity");
        }
        if (key == "fogGroundFalloff")
        {
            return readFloat(val, fogGroundFalloff, "fogGroundFalloff");
        }
        if (key == "fog")
        {
            return readFog(val);
        }
        return false;
    }

    bool applyDiag(std::string_view key, std::string_view val)
    {
        if (key == "panelShader")
        {
            return readShader(val, panelShader, "panelShader");
        }
        if (key == "capturePanelShader")
        {
            return readShader(val, capturePanelShader, "capturePanelShader");
        }
        if (key == "cudaDiagnostics")
        {
            return readBool(val, cudaDiagnostics, "cudaDiagnostics");
        }
        if (key == "interpClampLog")
        {
            return readBool(val, interpClampLog, "interpClampLog");
        }
        if (key == "triangleStats")
        {
            return readBool(val, triangleStats, "triangleStats");
        }
        if (key == "telemetry")
        {
            return readBool(val, telemetry, "telemetry");
        }
        if (key == "telemetrySpikeMs")
        {
            return readFloat(val, telemetrySpikeMs, "telemetrySpikeMs");
        }
        if (key == "telemetryCsv")
        {
            telemetryCsv = val;
            return true;
        }
        return false;
    }

    bool applyWheel(std::string_view key, std::string_view val)
    {
        if (key == "enabled")
        {
            return readBool(val, wheelEnabled, "[wheel] enabled");
        }
        if (key == "log")
        {
            return readBool(val, wheelLog, "[wheel] log");
        }
        return false;
    }

    // Vadná hodnota nechá pole na defaultu a řekne to - spuštění nikdy nepadá
    // na configu (radši default a hlášku než neběžící demo).
    static bool readUint(std::string_view text, uint32_t& target, const char* name)
    {
        if (!parseNumber(text, target))
        {
            reportBadValue(name, text, "cele cislo");
        }
        return true;
    }

    static bool readFloat(std::string_view text, float& target, const char* name)
    {
        if (!parseNumber(text, target))
        {
            reportBadValue(name, text, "cislo");
        }
        return true;
    }

    // Zapíše jen číslo, které zabírá celý text; jinak target nechá být.
    template <typename Number>
    static bool parseNumber(std::string_view text, Number& target)
    {
        Number number{};
        const char* const end = text.data() + text.size();
        const auto result = std::from_chars(text.data(), end, number);
        if (result.ec != std::errc{} || result.ptr != end)
        {
            return false;
        }
        target = number;
        return true;
    }

    static void reportBadValue(const char* name, std::string_view text, const char* expected)
    {
        std::cout << "config: " << name << " = '" << text << "' neni " << expected << ", nechavam default" << std::endl;
    }

    static bool readBool(std::string_view text, bool& target, const char* name)
    {
        if (text == "true" || text == "1" || text == "yes" || text == "on")
        {
            target = true;
            return true;
        }
        if (text == "false" || text == "0" || text == "no" || text == "off")
        {
            target = false;
            return true;
        }
        reportBadValue(name, text, "true/false");
        return true;
    }

    static const char* fogName(FogMode mode)
    {
        switch (mode)
        {
        case FogMode::Distance: return "distance";
        case FogMode::Ground:   return "ground";
        default:                return "none";
        }
    }

    bool readFog(std::string_view text)
    {
        for (const FogMode mode : { FogMode::None, FogMode::Distance, FogMode::Ground })
        {
            if (text == fogName(mode))
            {
                fog = mode;
                return true;
            }
        }
        reportBadValue("fog", text, "none, distance ani ground");
        return true;
    }

    static bool readShader(std::string_view text, GLibpp::Assets::FragmentShaderId& target, const char* name)
    {
        using Id = GLibpp::Assets::FragmentShaderId;
        static constexpr Id kShaders[] = {
            Id::Solid,
            Id::Lambert,
            Id::UvDebug,
            Id::Textured,
            Id::TexturedBilinear,
            Id::TexturedAniso,
            Id::TexturedLit,
            Id::SmoothLambert,
        };
        for (const Id id : kShaders)
        {
            if (text == shaderName(id))
            {
                target = id;
                return true;
            }
        }
        reportBadValue(name, text, "znamy shader");
        return true;
    }

    static const char* backendText(GLibpp::Host::BackendRequest request)
    {
        using Request = GLibpp::Host::BackendRequest;
        switch (request)
        {
        case Request::DIB:    return "dib";
        case Request::CUDA:   return "cuda";
        case Request::OpenGL: return "opengl";
        case Request::D3D12:  return "d3d12";
        default:              return "auto";
        }
    }

    static const char* presentText(GLibpp::Host::PresenterRequest request)
    {
        using Request = GLibpp::Host::PresenterRequest;
        switch (request)
        {
        case Request::GDI:   return "gdi";
        case Request::D3D11: return "d3d11";
        case Request::D3D12: return "d3d12";
        default:             return "auto";
        }
    }

    static const char* shaderName(GLibpp::Assets::FragmentShaderId id)
    {
        using Id = GLibpp::Assets::FragmentShaderId;
        switch (id)
        {
        case Id::Solid:            return "Solid";
        case Id::Lambert:          return "Lambert";
        case Id::UvDebug:          return "UvDebug";
        case Id::Textured:         return "Textured";
        case Id::TexturedBilinear: return "TexturedBilinear";
        case Id::TexturedAniso:    return "TexturedAniso";
        case Id::TexturedLit:      return "TexturedLit";
        case Id::SmoothLambert:    return "SmoothLambert";
        default:                   return "Lambert";
        }
    }

    // Ořeže hodnoty do rozsahů, ve kterých engine nepadne. Meze jsou tady,
    // ne v readXxx, protože závisí na vztahu mezi klíči (např. nearZ < farZ).
    void validate()
    {
        clampUint(width, 64u, 16384u, "width");
        clampUint(height, 64u, 16384u, "height");
        clampUint(msaa, 1u, 16u, "msaa");
        clampUint(worldScale, 1u, WorldParams::kScaleMax, "world scale");
        clampFloat(logicHz, 1.0f, 1000.0f, "logicHz");
        clampFloat(fpsLimit, 0.0f, 1000.0f, "fpsLimit");
        // 0 znamena vypnuto; mezi 0 a 1 by byl snimek delsi nez sekunda
        if (fpsLimit > 0.0f && fpsLimit < 1.0f)
        {
            fpsLimit = 1.0f;
        }
        clampFloat(fovDeg, 10.0f, 170.0f, "fovDeg");
        clampFloat(nearZ, 0.0001f, 1000.0f, "nearZ");
        clampFloat(clearGray, 0.0f, 1.0f, "clearGray");
        clampFloat(fogDensity, 0.0f, 100.0f, "fogDensity");
        clampFloat(fogGroundDensity, 0.0f, 100.0f, "fogGroundDensity");
        clampFloat(fogGroundFalloff, 0.001f, 10000.0f, "fogGroundFalloff");
        clampFloat(terrainAmplitude, 0.0f, 1000.0f, "terrainAmplitude");
        clampFloat(terrainUvRepeat, 0.01f, 10000.0f, "terrainUvRepeat");

        // farZ == 0 je platná hodnota se zvláštním významem (dopočítat z world
        // scale), takže se clampuje jen nenulové zadání
        if (farZ != 0.0f)
        {
            clampFloat(farZ, nearZ * 2.0f, 1000000.0f, "farZ");
        }
    }

    static void clampUint(uint32_t& value, uint32_t lowest, uint32_t highest, const char* name)
    {
        if (value < lowest || value > highest)
        {
            std::cout << "config: " << name << " = " << value << " mimo rozsah "
                      << lowest << ".." << highest << ", orezano" << std::endl;
            value = (value < lowest) ? lowest : highest;
        }
    }

    static void clampFloat(float& value, float lowest, float highest, const char* name)
    {
        // zaporne podminky zachyti i NaN (skonci na dolni mezi)
        const bool belowRange = !(value >= lowest);
        const bool aboveRange = !(value <= highest);
        if (belowRange || aboveRange)
        {
            std::cout << "config: " << name << " = " << value << " mimo rozsah "
                      << lowest << ".." << highest << ", orezano" << std::endl;
            value = belowRange ? lowest : highest;
        }
    }

    static const char* boolText(bool value)
    {
        return value ? "true" : "false";
    }

    static std::string_view trim(std::string_view text)
    {
        const char* const whitespace = " \t\r\n";
        const size_t first = text.find_first_not_of(whitespace);
        if (first == std::string_view::npos)
        {
            return {};
        }
        const size_t last = text.find_last_not_of(whitespace);
        return text.substr(first, last - first + 1);
    }

    static void warn(const std::string& origin, uint32_t line, const std::string& what)
    {
        std::cout << "config: " << origin << ":" << line << " - " << what << " (ignoruji)" << std::endl;
    }
};
