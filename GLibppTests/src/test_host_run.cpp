// Cely beh hostitele (Host::run) bez okna (backlog Engine-23, Test-12): misto
// Windows dostane platformu, ktera jen zapisuje, co po ni hostitel chce, a
// udalosti okna ji diktuje test. Vlakna, hodiny, vykreslovaci smycka a backend
// DIB jsou skutecne.
//
// Hlida: na kterem vlakne co vznika a zanika, poradi startu a konce, konec na
// zadost hry i zavrenim okna (i behem pripravy), vyjimky odevsad, vstup,
// zmenu velikosti, titulek, cteni obrazku, priority vlaken a vlakno ovladace.
//
// NEHLIDA: skutecne okno (HostPlatformWin32) - to overuje spusteni dema.
//
// Beh, ktery neskonci, test po kTimeout vzda a ukonci cely program chybou:
// jeho vlakna uz zastavit nejde.

#include <algorithm>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <exception>
#include <filesystem>
#include <fstream>
#include <functional>
#include <future>
#include <memory>
#include <mutex>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

#include "GuardedBackendDIB.h"
#include "Host.h"
#include "HostPlatform.h"

#include "ReferenceImage.h"
#include "TestRunner.h"
#include "Utf8Path.h"

using namespace GLibpp;
using GLibppTests::check;

namespace HostRunTest
{

    constexpr auto kTimeout = std::chrono::seconds(15);

    // Jeden beh: co se delo a co ma platforma, hra a backend udelat.
    struct World
    {
        struct Event
        {
            std::string what;
            std::thread::id thread;
        };

        uint32_t cores = 1;   // fyzickych jader; 1 = pri startu zadna pracovni vlakna

        std::mutex mutex;
        std::vector<Event> events;
        std::atomic<bool> fullscreen{ false };   // co hostitel chtel po okne

        // zapise jen prvni vyskyt
        void once(const std::string& what)
        {
            std::lock_guard lock(mutex);
            for (const Event& e : events)
            {
                if (e.what == what)
                {
                    return;
                }
            }
            events.push_back({ what, std::this_thread::get_id() });
        }

        void add(const std::string& what)
        {
            std::lock_guard lock(mutex);
            events.push_back({ what, std::this_thread::get_id() });
        }

        // poradi udalosti; -1 = nenastala
        int at(const std::string& what)
        {
            std::lock_guard lock(mutex);
            for (size_t i = 0; i < events.size(); ++i)
            {
                if (events[i].what == what)
                {
                    return static_cast<int>(i);
                }
            }
            return -1;
        }

        std::thread::id threadOf(const std::string& what)
        {
            const int i = at(what);
            return i < 0 ? std::thread::id{} : events[static_cast<size_t>(i)].thread;
        }

        // priorita, kterou si vlakno nastavilo; bez volani bezna
        struct Priority
        {
            std::thread::id thread;
            Host::ThreadPriority value;
        };

        std::vector<Priority> priorities;
        bool hasPriority(std::thread::id thread, Host::ThreadPriority value) const
        {
            return std::any_of(priorities.begin(), priorities.end(),
                [&](const Priority& p) { return p.thread == thread && p.value == value; });
        }

        std::string title;   // posledni postTitle
        std::vector<std::string> log;      // vypsana hlaseni
        std::thread::id logThread;         // kdo je vypsal

        bool hasTitle()
        {
            std::lock_guard lock(mutex);
            return !title.empty();
        }

        std::atomic<int> steps{ 0 };
        std::atomic<int> frames{ 0 };
        std::atomic<uint32_t> shownWidth{ 0 };

        // vlakno okna, opakovane behem cekani
        std::function<void(Host::WindowEvents&)> pump = [](Host::WindowEvents&) {};
        // vlakno logiky, na konci kroku / v setup
        std::function<void(Host::LogicStep&)> step = [](Host::LogicStep&) {};
        std::function<void(Host::SetupContext&)> setup = [](Host::SetupContext&) {};
        // render vlakno
        std::function<void()> draw = []() {};
        bool platformFails = false;
        bool backendFails = false;
        bool controllerFails = false;
        bool controllerRunFails = false;
        bool saveFails = false;
        bool hasFont = false;   // konzole ho potrebuje
        std::filesystem::path savedTo;   // cte se az po konci behu
    };

    World* world = nullptr;

    class FakePlatform
    {
        Host::WindowEvents* events = nullptr;
        std::atomic<bool> controllerStop{ false };
        std::atomic<bool> pumpedAfterStop{ false };   // vlakno okna po stopController jeste pumpovalo

    public:
        using Sleeper = Core::ThreadSleeper;

        class Signal
        {
            std::mutex mutex;
            std::condition_variable changed;
            bool isSet = false;
        public:
            void set() noexcept
            {
                // oznameni pod zamkem: cekajici vlakno smi signal hned zrusit
                std::lock_guard lock(mutex);
                isSet = true;
                changed.notify_all();
            }

            bool waitFor(std::chrono::milliseconds time)
            {
                std::unique_lock lock(mutex);
                return changed.wait_for(lock, time, [this]() { return isSet; });
            }
        };

        struct Presenter
        {
            void show(const Render::PresentImage& image) noexcept
            {
                if (!image.empty())
                {
                    world->shownWidth = image.width;
                }
            }

            double refreshHz() const noexcept
            {
                return 0.0;
            }

            // bez obrazovky
            bool waitForDisplay(uint32_t) const noexcept
            {
                return false;
            }
        };

        // Skonci, az vlakno okna po zadosti o konec pumpuje zpravy - jako
        // DirectInput, ktery na ne muze cekat. Hostitel, ktery by na ovladac
        // cekal bez pumpovani, by se tu zasekl.
        class Controller
        {
            const std::atomic<bool>& stop;
        public:
            explicit Controller(const std::atomic<bool>& stop) : stop(stop)
            {
                world->add("ovladac vznikl");
            }

            ~Controller()
            {
                world->add("ovladac zanikl");
            }

            void run()
            {
                if (world->controllerRunFails)
                {
                    throw std::runtime_error("ovladac za behu");
                }
                while (!stop)
                {
                    std::this_thread::sleep_for(std::chrono::milliseconds(1));
                }
            }
        };

        explicit FakePlatform(const Host::Settings&)
        {
            if (world->platformFails)
            {
                throw std::runtime_error("okno nejde");
            }
            world->add("okno vzniklo");
        }

        ~FakePlatform()
        {
            world->add("okno zaniklo");
        }

        FakePlatform(const FakePlatform&) = delete;
        FakePlatform& operator=(const FakePlatform&) = delete;

        void connect(Host::WindowEvents& e)
        {
            events = &e;
        }

        void pumpUntil(Signal& signal)
        {
            while (!signal.waitFor(std::chrono::milliseconds(1)))
            {
                world->pump(*events);
                if (controllerStop)
                {
                    pumpedAfterStop = true;
                }
            }
        }

        uint32_t clientWidth() const noexcept
        {
            return 32;
        }

        uint32_t clientHeight() const noexcept
        {
            return 16;
        }

        void hide() noexcept
        {
            world->once("okno schovano");
        }

        void setFullscreen(bool on) noexcept
        {
            world->fullscreen = on;
        }

        bool isFullscreen() const noexcept
        {
            return world->fullscreen;
        }

        void postTitle(const char* text)
        {
            std::lock_guard lock(world->mutex);
            world->title = text;
        }

        void copyText(const std::string&) {}
        void keepEscape(bool) noexcept {}

        Presenter presenter()
        {
            return {};
        }

        std::unique_ptr<Controller> createController(Input::ControllerState&, bool)
        {
            world->once("vlakno ovladace");
            if (world->controllerFails)
            {
                throw std::runtime_error("ovladac nejde");
            }
            return std::make_unique<Controller>(pumpedAfterStop);
        }

        void stopController() noexcept
        {
            controllerStop = true;
        }

        static Assets::FontData loadFont(const Assets::FontRequest& request)
        {
            if (!world->hasFont)
            {
                throw std::runtime_error("test pismo nema: " + request.family);
            }
            return Assets::FontData{
                .atlas = { .width = 1, .height = 1, .pixels = { 0xFFFFFFFFu } },
                .glyphs = { Assets::Glyph{ .character = U'?', .width = 1.0f, .height = 1.0f, .advance = 1.0f, .u1 = 1.0f, .v1 = 1.0f } },
                .lineHeight = 2.0f,
            };
        }

        static Assets::TextureData loadImage(const std::string& path)
        {
            world->once("obrazek " + path);
            throw std::runtime_error("test obrazky nema");
        }

        template <typename Pixel>
        static void saveImage(const std::filesystem::path& file, uint32_t width, uint32_t height, const Pixel*)
        {
            const std::string name = file.filename().string();
            world->add("ulozen " + name.substr(name.find('_') + 1) + " " + std::to_string(width) + "x" + std::to_string(height)
                + (sizeof(Pixel) == 2 ? " seda" : " barva"));
            world->savedTo = file.parent_path();
            if (world->saveFails)
            {
                throw std::runtime_error("disk plny");
            }
        }

        static std::filesystem::path executableDirectory()
        {
            world->once("slozka programu");
            return {};
        }

        static uint32_t physicalCoreCount() noexcept
        {
            return world->cores;
        }

        static void writeLog(Core::LogLevel, std::string_view line) noexcept
        {
            std::lock_guard lock(world->mutex);
            world->log.emplace_back(line);
            world->logThread = std::this_thread::get_id();
        }

        static void setThreadPriority(Host::ThreadPriority value) noexcept
        {
            std::lock_guard lock(world->mutex);
            world->priorities.push_back({ std::this_thread::get_id(), value });
        }
    };
    static_assert(Host::HostPlatform<FakePlatform>);

    // skutecny backend DIB, ktery jen hlasi svuj vznik a zanik
    class TestBackendDIB : public Render::GuardedBackendDIB
    {
    public:
        TestBackendDIB()
        {
            if (world->backendFails)
            {
                throw std::runtime_error("backend nejde");
            }
            world->add("backend vznikl");
        }

        ~TestBackendDIB()
        {
            world->add("backend zanikl");
        }
    };

    struct GameState
    {
        int step = 0;

        friend GameState Slerp(const GameState&, const GameState& b, float)
        {
            return b;
        }
    };

    struct TestGame
    {
        using State = GameState;

        size_t drawListCapacity() const
        {
            return 4;
        }

        void setup(Host::SetupContext& context, State&)
        {
            world->add("setup");
            world->setup(context);
        }

        void update(State& state, Host::LogicStep& step) const
        {
            world->once("prvni krok");
            ++state.step;
            ++world->steps;
            world->step(step);
        }

        void buildDrawList(Render::DrawList&, const State&, const Render::FrameInfo&) const
        {
            world->once("prvni snimek");
            ++world->frames;
            world->draw();
        }
    };

    struct Result
    {
        std::string error;          // text vyjimky z Host::run; prazdny = vratil se bez ni
        std::thread::id caller;
    };

    // Host::run na vlastnim vlakne, aby zaseknuty beh nezasekl testy
    Result run(World& w, const Host::Settings& changes = {})
    {
        world = &w;
        Host::Settings settings = changes;
        settings.logicHz = 200.0f;
        settings.render.vsync = false;
        settings.render.fpsLimit = 500.0;

        auto result = std::async(std::launch::async, [&settings]()
        {
            Result r;
            r.caller = std::this_thread::get_id();
            TestGame game;
            try
            {
                Host::run<TestBackendDIB, TestGame, FakePlatform>(game, settings);
            }
            catch (const std::exception& e)
            {
                r.error = e.what();
            }
            catch (...)
            {
                r.error = "jina vyjimka";
            }
            return r;
        });
        if (result.wait_for(kTimeout) != std::future_status::ready)
        {
            check(false, "Host::run: beh neskoncil - dal testovat nejde");
            std::fflush(stdout);
            std::_Exit(1);
        }
        return result.get();
    }

    // hra skonci sama, az probehlo dost kroku i snimku
    void quitWhenRunning(World& w)
    {
        w.step = [&w](Host::LogicStep& step)
        {
            if (w.steps >= 5 && w.frames >= 2)
            {
                step.requestQuit();
            }
        };
    }

    // events jsou v poradi a zadna nechybi
    bool inOrder(World& w, std::initializer_list<const char*> names)
    {
        int last = -1;
        for (const char* name : names)
        {
            const int i = w.at(name);
            if (i <= last)
            {
                std::printf("        poradi: '%s' je na miste %d po %d\n", name, i, last);
                return false;
            }
            last = i;
        }
        return true;
    }

    void testStartAndQuit()
    {
        World w;
        quitWhenRunning(w);
        const Result r = run(w);

        check(r.error.empty(), "Host::run: skonci na zadost hry (requestQuit) bez chyby");
        check(inOrder(w, { "okno vzniklo", "setup", "backend vznikl", "prvni krok" }) && w.at("backend vznikl") < w.at("prvni snimek"),
            "Host::run: start v poradi okno, setup, backend, prvni krok");
        check(inOrder(w, { "prvni krok", "okno schovano", "backend zanikl", "okno zaniklo" }),
            "Host::run: konec v poradi schovat okno, zrusit backend, zrusit okno");

        const auto logic = w.threadOf("setup"), render = w.threadOf("backend vznikl");
        check(w.threadOf("okno vzniklo") == r.caller && w.threadOf("okno zaniklo") == r.caller,
            "Host::run: okno vznika i zanika na volajicim vlakne");
        check(logic != r.caller && w.threadOf("prvni krok") == logic, "Host::run: setup i kroky bezi na vlastnim vlakne logiky");
        check(render != r.caller && render != logic && w.threadOf("prvni snimek") == render && w.threadOf("backend zanikl") == render,
            "Host::run: backend zije cele na render vlakne");
        check(w.shownWidth == 32, "Host::run: prezenter dostava obraz v rozmeru okna");
        check(w.hasPriority(logic, Host::ThreadPriority::Highest) && w.hasPriority(render, Host::ThreadPriority::AboveNormal)
            && std::count_if(w.priorities.begin(), w.priorities.end(), [](const World::Priority& p) { return p.value == Host::ThreadPriority::BelowNormal; }) == 2
            && w.priorities.size() == 4,
            "Host::run: priority - logika nejvyssi, vykreslovani nad beznou, streamovani a vypis pod beznou");
        check(!w.log.empty() && w.hasPriority(w.logThread, Host::ThreadPriority::BelowNormal)
            && w.logThread != r.caller && w.logThread != logic && w.logThread != render,
            "Host::run: hlaseni vypisuje platforma na vlastnim vlakne s nizkou prioritou");
        check(w.at("vlakno ovladace") < 0, "Host::run: bez racingWheel vlakno ovladace nevznikne");
    }

    void testClose()
    {
        {
            World w;
            w.pump = [&w](Host::WindowEvents& e)
            {
                if (w.steps >= 3)
                {
                    e.closeRequested();
                }
            };
            const Result r = run(w);
            check(r.error.empty() && w.steps >= 3 && inOrder(w, { "prvni krok", "okno schovano", "backend zanikl", "okno zaniklo" }),
                "Host::run: zavreni okna ukonci beh stejnym poradim");
        }
        {
            // zavreni behem setup: priprava dobehne, ale zadny krok
            World w;
            std::atomic<bool> closed{ false };
            w.pump = [&](Host::WindowEvents& e)
            {
                if (w.at("setup") >= 0)
                {
                    e.closeRequested();
                    closed = true;
                }
            };
            w.setup = [&](Host::SetupContext&)
            {
                while (!closed)
                {
                    std::this_thread::sleep_for(std::chrono::milliseconds(1));
                }
            };
            const Result r = run(w);
            check(r.error.empty() && w.steps == 0 && w.at("backend zanikl") >= 0,
                "Host::run: po zavreni behem pripravy uz hra neudela zadny krok");
        }
    }

    void testFailures()
    {
        {
            World w;
            w.platformFails = true;
            const Result r = run(w);
            check(r.error == "okno nejde" && w.events.empty(), "Host::run: bez okna se hra nespusti a chyba dojde volajicimu");
        }
        {
            World w;
            w.setup = [](Host::SetupContext&) { throw std::runtime_error("setup"); };
            const Result r = run(w);
            check(r.error == "setup" && w.at("backend vznikl") < 0 && w.at("okno zaniklo") >= 0,
                "Host::run: vyjimka ze setup dojde volajicimu, backend nevznikne");
        }
        {
            World w;
            w.backendFails = true;
            const Result r = run(w);
            check(r.error == "backend nejde" && w.steps == 0 && w.at("okno zaniklo") >= 0,
                "Host::run: vyjimka ze vzniku backendu dojde volajicimu, hra se nekrokuje");
        }
        {
            World w;
            w.step = [](Host::LogicStep&) { throw std::runtime_error("update"); };
            const Result r = run(w);
            check(r.error == "update" && inOrder(w, { "okno schovano", "backend zanikl", "okno zaniklo" }),
                "Host::run: vyjimka z update uklidi vykreslovani a dojde volajicimu");
        }
        {
            World w;
            w.draw = []() { throw std::runtime_error("draw"); };
            const Result r = run(w);
            check(r.error == "draw" && inOrder(w, { "prvni snimek", "backend zanikl", "okno zaniklo" }),
                "Host::run: vyjimka z buildDrawList ukonci hru a dojde volajicimu");
        }
        {
            // logika pocka, az vykreslovani opravdu selhalo
            World w;
            w.draw = []() { throw std::runtime_error("draw"); };
            w.step = [&w](Host::LogicStep&)
            {
                while (w.at("backend zanikl") < 0)
                {
                    std::this_thread::sleep_for(std::chrono::milliseconds(1));
                }
                throw std::runtime_error("update");
            };
            check(run(w).error == "update", "Host::run: selze-li logika i vykreslovani, plati vyjimka logiky");
        }
    }

    void testWindowEvents()
    {
        {
            World w;
            std::atomic<int> phase{ 0 };   // 0 stisk, 1 hra ho vidi, 2 fokus pryc, 3 hra vidi pusteni
            std::atomic<int> mouseX{ 0 };
            w.pump = [&](Host::WindowEvents& e)
            {
                if (phase == 0)
                {
                    e.key(Input::KEY_LEFT, true);
                    e.mouseButton(Input::MouseButton::Left, true, 7, 8);
                }
                if (phase == 1)
                {
                    e.focusLost();
                    phase = 2;
                }
            };
            w.step = [&](Host::LogicStep& step)
            {
                const bool key = step.input.keyboard.isDown(Input::KEY_LEFT), button = step.input.mouse.isDown(Input::MouseButton::Left);
                if (phase == 0 && key && button)
                {
                    mouseX = step.input.mouse.x();
                    phase = 1;
                }
                if (phase == 2 && !key && !button)
                {
                    phase = 3;
                    step.requestQuit();
                }
            };
            const Result r = run(w);
            check(r.error.empty() && phase == 3 && mouseX == 7, "Host::run: hra vidi klavesu i mys z okna, ztrata fokusu je pusti");
        }
        {
            World w;
            w.pump = [&w](Host::WindowEvents& e)
            {
                if (w.frames >= 2 && w.shownWidth == 32)
                {
                    e.resized(48, 24);
                }
            };
            w.step = [&w](Host::LogicStep& step)
            {
                if (w.shownWidth == 48)
                {
                    step.requestQuit();
                }
            };
            check(run(w).error.empty() && w.shownWidth == 48, "Host::run: po zmene velikosti okna ma novy rozmer i obraz");
        }
        {
            World w;
            std::atomic<int> presses{ 0 };
            std::atomic<bool> entered{ false };
            w.pump = [&](Host::WindowEvents& e)
            {
                if (presses < 2)
                {
                    e.key(Input::KEY_F11, true);
                    e.key(Input::KEY_F11, false);
                    ++presses;
                    entered = entered || w.fullscreen;
                }
            };
            w.step = [&](Host::LogicStep& step)
            {
                if (presses == 2)
                {
                    step.requestQuit();
                }
            };
            check(run(w).error.empty() && entered && !w.fullscreen, "Host::run: F11 zapne celou obrazovku a dalsi ji vypne");
        }
        {
            const std::filesystem::path commands = std::filesystem::temp_directory_path() / "glibpp_test_fullscreen.txt";
            std::ofstream(commands, std::ios::binary) << "set fullscreen toggle\nwait 0.05\nset fullscreen toggle\nwait 0.05\nset fullscreen toggle\n";
            World w;
            w.hasFont = true;
            int changes = 0;
            w.step = [&](Host::LogicStep& step)
            {
                // vlakno logiky okno meni samo, takze zadnou zmenu neprehledne
                if (w.fullscreen != (changes % 2 == 1))
                {
                    ++changes;
                }
                if (changes == 3 || w.steps > 1500)
                {
                    step.requestQuit();
                }
            };
            Host::Settings settings;
            settings.console.enabled = true;
            settings.console.commandFile = Core::pathToUtf8(commands);
            const Result r = run(w, settings);
            std::error_code ignored;
            std::filesystem::remove(commands, ignored);
            std::filesystem::remove(commands.string() + ".answers", ignored);
            check(r.error.empty() && changes == 3, "Host::run: prikaz konzole prepne celou obrazovku podle toho, jak je");
        }
    }

    // vlakna pro praci hry pri startu
    void testSetupTasks()
    {
        World w;
        uint32_t threads = 0;
        int sum = 0;
        w.setup = [&](Host::SetupContext& context)
        {
            threads = context.tasks.threadCount();
            std::atomic<int> total{ 0 };
            context.tasks.parallelFor(100, 1, [&](size_t begin, size_t end) { total += int(end - begin); });
            sum = total;
        };
        w.step = [](Host::LogicStep& step) { step.requestQuit(); };
        Host::Settings settings;
        w.cores = 2;
        check(run(w, settings).error.empty() && threads == 2 && sum == 100, "Host::run: pocet vlaken pro start je podle jader procesoru");

        // kolik vlaken ma prioritu pod beznou, kdyz smi pracovat workerThreads
        const auto lowWith = [&](uint32_t workerThreads)
        {
            World other;
            other.setup = w.setup;
            other.step = w.step;
            settings.workerThreads = workerThreads;
            const bool good = run(other, settings).error.empty() && threads == workerThreads && sum == 100;
            check(good, "Host::run: workerThreads urci pocet vlaken pro start");
            return std::count_if(other.priorities.begin(), other.priorities.end(),
                [](const World::Priority& p) { return p.value == Host::ThreadPriority::BelowNormal; });
        };
        const auto lowAlone = lowWith(1);
        check(lowWith(3) == lowAlone + 2, "Host::run: pracovni vlakna startu maji prioritu pod beznou");
    }

    // co hra a vykreslovani dostanou od platformy pres hostitele
    void testPlatformServices()
    {
        World w;
        Assets::TextureHandle slot;
        uint32_t width = 0, height = 0;
        w.setup = [&](Host::SetupContext& context)
        {
            width = context.width;
            height = context.height;
            slot = context.resources.textureRegisterStreamed(context.resources.textureRegister({ 1, 1, { 0xFFFFFFFFu } }));
        };
        w.step = [&](Host::LogicStep& step)
        {
            step.textures.load(slot, "test.png");
            if (w.at("obrazek test.png") >= 0 && w.hasTitle())
            {
                step.requestQuit();
            }
        };
        Host::Settings settings;
        settings.title = "Zkouska";
        settings.screenshotFolder.clear();   // na slozku programu se ma ptat jen hledani souboru hry
        const Result r = run(w, settings);
        check(r.error.empty() && width == 32 && height == 16, "Host::run: setup dostane rozmer okna");
        check(w.title.rfind("Zkouska \u00b7 [DIB]", 0) == 0, "Host::run: titulek zacina jmenem aplikace a backendem");
        const auto loader = w.threadOf("obrazek test.png");
        check(loader != r.caller && loader != w.threadOf("setup") && loader != w.threadOf("backend vznikl"),
            "Host::run: streamovany obrazek cte platforma na pracovnim vlakne");
        check(w.at("slozka programu") >= 0, "Host::run: soubory hry se hledaji i u programu");
    }

    // F9 (Funkce-48): jeden stisk = jeden snimek, i kdyz se drzena klavesa hlasi opakovane
    void testScreenshot()
    {
        const std::filesystem::path folder = GLibppTests::detail::repoRoot() / "work" / "test-f9";
        Host::Settings settings;
        settings.screenshotFolder = Core::pathToUtf8(folder);
        for (const bool fails : { false, true })
        {
            World w;
            w.saveFails = fails;
            std::atomic<int> pressed{ 0 };
            std::atomic<int> framesAtRepeat{ 0 };
            w.pump = [&](Host::WindowEvents& e)
            {
                if (w.frames < 2)
                {
                    return;
                }
                e.key(Input::KEY_F9, true);
                if (++pressed == 5)
                {
                    framesAtRepeat = w.frames.load();
                }
            };
            w.step = [&](Host::LogicStep& step)
            {
                const bool written = w.at(fails ? "ulozen barva.png 32x16 barva" : "ulozen hloubka.png 32x16 seda") >= 0;
                if (written && framesAtRepeat > 0 && w.frames > framesAtRepeat + 3)
                {
                    step.requestQuit();
                }
            };
            const Result r = run(w, settings);
            const auto writer = w.threadOf("ulozen barva.png 32x16 barva");
            int saved = 0, failures = 0;
            for (const World::Event& e : w.events)
            {
                saved += e.what.rfind("ulozen barva", 0) == 0;
            }
            for (const std::string& line : w.log)
            {
                failures += line.find("disk plny") != std::string::npos;
            }
            check(r.error.empty() && saved == 1, "Host::run: F9 ulozi snimek jednou, i kdyz klavesu drzim");
            if (fails)
            {
                check(failures == 1, "Host::run: nepovedene ulozeni snimku se nahlasi a hra jede dal");
                continue;
            }
            check(w.at("ulozen stiny.png 32x16 seda") < 0, "Host::run: bez stinu se mapa stinu neuklada");
            check(writer != r.caller && writer != w.threadOf("setup") && writer != w.threadOf("backend vznikl")
                      && w.hasPriority(writer, Host::ThreadPriority::BelowNormal),
                  "Host::run: snimek se zapisuje mimo vlakna hry s nizkou prioritou");
            check(w.savedTo.parent_path() == folder && w.savedTo.filename().string().size() == 8, "Host::run: snimek jde do podslozky podle dne");
        }
        {
            settings.screenshotFolder.clear();
            World w;
            w.pump = [](Host::WindowEvents& e) { e.key(Input::KEY_F9, true); };
            w.step = [&w](Host::LogicStep& step)
            {
                if (w.frames > 5 && step.input.keyboard.isDown(Input::KEY_F9))
                {
                    step.requestQuit();
                }
            };
            check(run(w, settings).error.empty() && w.at("ulozen barva.png 32x16 barva") < 0, "Host::run: bez slozky F9 nic neuklada");
        }
        std::error_code ignored;
        std::filesystem::remove_all(folder, ignored);
    }

    void testController()
    {
        Host::Settings settings;
        settings.racingWheel = true;
        {
            World w;
            w.step = [&w](Host::LogicStep& step)
            {
                if (w.at("ovladac vznikl") >= 0 && w.steps >= 3)
                {
                    step.requestQuit();
                }
            };
            const Result r = run(w, settings);
            const auto thread = w.threadOf("ovladac vznikl");
            check(r.error.empty() && inOrder(w, { "ovladac vznikl", "ovladac zanikl", "okno zaniklo" }),
                "Host::run: ovladac skonci pred oknem");
            check(thread != r.caller && thread != w.threadOf("setup") && thread != w.threadOf("backend vznikl") && thread == w.threadOf("ovladac zanikl"),
                "Host::run: ovladac zije na vlastnim vlakne");
            check(w.hasPriority(thread, Host::ThreadPriority::AboveNormal), "Host::run: ovladac ma prioritu nad beznou");
        }
        for (const bool atStart : { true, false })
        {
            World w;
            w.controllerFails = atStart;
            w.controllerRunFails = !atStart;
            w.step = [&](Host::LogicStep& step)
            {
                if (w.at(atStart ? "vlakno ovladace" : "ovladac zanikl") >= 0 && w.steps >= 3 && w.frames >= 2)
                {
                    step.requestQuit();
                }
            };
            check(run(w, settings).error.empty() && w.steps >= 3,
                std::string("Host::run: selhani ovladace ") + (atStart ? "pri vzniku" : "za behu") + " hru neukonci");
        }
    }
}

namespace GLibppTests
{

    void runHostRunTests()
    {
        section("Hostitel: cely beh bez okna (Host::run)");
        HostRunTest::testStartAndQuit();
        HostRunTest::testClose();
        HostRunTest::testFailures();
        HostRunTest::testWindowEvents();
        HostRunTest::testPlatformServices();
        HostRunTest::testSetupTasks();
        HostRunTest::testScreenshot();
        HostRunTest::testController();
    }

}
