#pragma once
#include <type_traits>

//#pragma comment(lib, "winmm.lib")

#include "FrameRateWindow.h"
#include "Log.h"

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <cmath>
#include <thread>

#include <timeapi.h> // Potřeba pro timeBeginPeriod
#include <chrono>
#include <immintrin.h> // _mm_pause() ve waitUntilNextStep

#pragma comment(lib, "winmm.lib")

// Presny pacing pres high-resolution waitable timer (Windows 10 1803+): spanek
// prestreluje jen o desitky mikrosekund, takze staci maly dorovnavaci spin.
// Vypnout lze definici GLIB_TIMER_HIGHRES 0 pred includem; na starsich Windows
// selze vytvoreni timeru za behu a automaticky se pouzije fallback
// (sleep_for + vetsi slack = puvodni chovani).
#ifndef GLIB_TIMER_HIGHRES
#define GLIB_TIMER_HIGHRES 1
#endif

namespace GLibpp::Core {

class TimeManager {
public:

    static LONGLONG getGlobalStart() {
        static LONGLONG globalStart = []() {
            LARGE_INTEGER freq, start;
            QueryPerformanceFrequency(&freq);
            QueryPerformanceCounter(&start);
            return start.QuadPart;
        }();
        return globalStart;
	}

    // hz - frekvence fixního updatu
    // fpsWindowSeconds - jak dlouhé období se bere pro výpočet FPS (např. 1.0s)
    // pocatek hodin = okamzik vytvoreni
    explicit TimeManager(double hz = 60.0, double fpsWindowSeconds = 1.0)
        : m_fixedDelta(1.0 / hz)
        , m_accumulator(0.0)
        , m_frameRate(fpsWindowSeconds)
    {
        QueryPerformanceFrequency(&m_freq);
        QueryPerformanceCounter(&m_absoluteStart);
        m_prev = m_absoluteStart;

        timeBeginPeriod(1);
    }

    // useGlobalStart = pocatek spolecny vsem hodinam procesu (getGlobalStart);
    // casy logiky a vykreslovani jdou pak porovnat
    TimeManager(double hz, bool useGlobalStart, double fpsWindowSeconds = 1.0)
        : TimeManager(hz, fpsWindowSeconds)
    {
        if (useGlobalStart) {
            m_absoluteStart.QuadPart = TimeManager::getGlobalStart();
            m_prev = m_absoluteStart;
        }

        Log::debug("hodiny: frekvence citace %lld, pocatek %lld, spolecny pocatek: %s",
                   static_cast<long long>(m_freq.QuadPart), static_cast<long long>(m_absoluteStart.QuadPart),
                   useGlobalStart ? "ano" : "ne");
    }

    ~TimeManager() {
        if (m_waitTimer) CloseHandle(m_waitTimer);
        timeEndPeriod(1);
	}

    // instance vlastni HANDLE -> kopie by vedla na double-close
    TimeManager(const TimeManager&) = delete;
    TimeManager& operator=(const TimeManager&) = delete;

    // Změří čas a aktualizuje historii pro FPS
    double tick(double limit = 0.25) {
        LARGE_INTEGER now;
        QueryPerformanceCounter(&now);

        double frameTime = double(now.QuadPart - m_prev.QuadPart) / double(m_freq.QuadPart);
        m_prev = now;

        // Ochrana proti spirále smrti
        if (frameTime > limit) {
            // Zahozeny cas musime preskocit i v logickem case, jinak by
            // m_logicalTime po dlouhem zaseku trvale zaostal za wall-clockem
            m_logicalTime += frameTime - limit;
            frameTime = limit;
        }

        m_accumulator += frameTime;
        m_lastFrameTime = frameTime;

        // --- Aktualizace FPS historie ---
        m_frameRate.push(sinceStart());

        return frameTime;
    }

    // Zavola krok (callback(dt), nebo callback(dt, logickyCas)) za kazdy cely
    // fixni krok v akumulatoru. Sablona nad libovolnou volatelnou hodnotou -
    // zadne std::function: lambda se zachycenim by se do nej balila alokaci
    // na halde v kazdem snimku (render smycka pak cekala na zamek debugove
    // haldy, Chyba-22).
    // Druhy parametr = logicky cas kroku (presne nasobky fixedDelta od
    // epochy), ne wall-clock okamzik vypoctu - timestampy tak nenesou jitter
    // scheduleru.
    template <typename F>
    void dispatchAction(F&& stepCallback)
    {
        while (m_accumulator >= m_fixedDelta) {
            m_accumulator -= m_fixedDelta;
            m_logicalTime += m_fixedDelta;
            if constexpr (std::is_invocable_v<F&, double, double>) stepCallback(m_fixedDelta, m_logicalTime);
            else stepCallback(m_fixedDelta);
        }
    }

    template <typename F>
    void tickAndDispatchAction(F&& stepCallback, double limit = 0.25)
    {
        tick(limit);
        dispatchAction(stepCallback);
    }

    void tickAndFlush(double limit = 0.25) 
    {
        tick(limit);
        while (m_accumulator >= m_fixedDelta)
        {
            m_accumulator -= m_fixedDelta;
            m_logicalTime += m_fixedDelta;
        }
		//m_accumulator = 0.0;
    }

    // --- FPS Metriky ---

    double getFps() const noexcept { return m_frameRate.fps(); }
    double getLow1Percent() noexcept { return m_frameRate.lowPercentileFps(0.99); }
    double getLowPoint1Percent() noexcept { return m_frameRate.lowPercentileFps(0.999); }

    // nejkratsi snimek = nejvyssi FPS a naopak
    double getMinFrameTimeFps() const noexcept { return inverse(m_frameRate.minFrameTime()); }
    double getMaxFrameTimeFps() const noexcept { return inverse(m_frameRate.maxFrameTime()); }

    // --- Ostatní Gettery ---

    double getFixedDelta() const { return m_fixedDelta; }
    double getFrameDelta() const { return m_lastFrameTime; }
    double getInterpolationFactor() const { return m_accumulator / m_fixedDelta; }

	double getLastFrameTime() const { return m_lastFrameTime; }

    double sinceStart() const {
        LARGE_INTEGER now;
        QueryPerformanceCounter(&now);
        return double(now.QuadPart - m_absoluteStart.QuadPart) / double(m_freq.QuadPart);
    }

    void reset() {
        QueryPerformanceCounter(&m_prev);
        m_accumulator = 0.0;
        m_logicalTime = sinceStart();
        m_frameRate.clear();
    }

	double getAccumulator() const
    { 
        return m_accumulator; 
    }

    // Uspí vlákno do začátku dalšího kroku: nejdřív OS spánek s rezervou (slack),
    // zbytek dorovná krátký spin pro mikrosekundovou přesnost.
    void waitUntilNextStep() {

        // high-res timer přestřeluje o desítky µs -> stačí malá rezerva;
        // sleep_for s timeBeginPeriod(1) umí přestřelit až ~1,5 ms -> 2 ms
        const double slack = m_waitTimer ? 0.0005 : 0.002;

        double timeToWait = m_fixedDelta - m_accumulator;

        // 1. FÁZE: OS spánek (uvolnění CPU pro ostatní procesy)
        if (timeToWait > slack) {
            double sleepTime = timeToWait - slack;

            bool slept = false;
            if (m_waitTimer) {
                LARGE_INTEGER due;
                due.QuadPart = -static_cast<LONGLONG>(sleepTime * 1.0e7); // záporné = relativní čas, jednotky 100 ns
                if (SetWaitableTimer(m_waitTimer, &due, 0, nullptr, nullptr, FALSE)) {
                    // timeout = pojistka, kdyby timer nevystřelil (nemělo by nastat)
                    WaitForSingleObject(m_waitTimer, static_cast<DWORD>(sleepTime * 1000.0) + 5);
                    slept = true;
                }
            }
            if (!slept) {
                std::this_thread::sleep_for(
                    std::chrono::microseconds(static_cast<long long>(sleepTime * 1000000.0))
                );
            }

            // Po probuzení zjistíme, kde přesně jsme
            updateAccumulatorOnly();
        }

        // 2. FÁZE: Spin-lock (absolutní přesnost na mikrosekundy)
        // Tady už nesmíme usnout, zbytek času "protopíme" aktivním čekáním
        while (m_accumulator < m_fixedDelta) {
            // _mm_pause() řekne procesoru, že jde o spin-lock.
            // Drasticky to snižuje spotřebu a zahřívání CPU během prázdné smyčky.
            _mm_pause();

            updateAccumulatorOnly();
        }
    }

private:

    static double inverse(double seconds) noexcept { return seconds > 0.0 ? 1.0 / seconds : 0.0; }

    // high-res waitable timer pro presny pacing; nullptr (stare Windows nebo
    // GLIB_TIMER_HIGHRES=0) -> fallback na sleep_for ve waitUntilNextStep
    static HANDLE createHighResTimer() noexcept {
#if GLIB_TIMER_HIGHRES && defined(CREATE_WAITABLE_TIMER_HIGH_RESOLUTION)
        return CreateWaitableTimerExW(nullptr, nullptr, CREATE_WAITABLE_TIMER_HIGH_RESOLUTION, TIMER_ALL_ACCESS);
#else
        return nullptr;
#endif
    }

    // NSDMI -> inicializuje se ve vsech konstruktorech
    HANDLE m_waitTimer = createHighResTimer();

    // Pomocná metoda pro aktualizaci vnitřního času bez ovlivnění FPS historie
    void updateAccumulatorOnly() {
        LARGE_INTEGER now;
        QueryPerformanceCounter(&now);
        double dt = double(now.QuadPart - m_prev.QuadPart) / double(m_freq.QuadPart);
        m_prev = now;
        m_accumulator += dt;
    }

    LARGE_INTEGER m_freq;
    LARGE_INTEGER m_prev;
    LARGE_INTEGER m_absoluteStart;

    double m_fixedDelta;
    double m_accumulator;
    double m_lastFrameTime = 0.0;

    // logicky cas simulace (sekundy od m_absoluteStart) - postupuje presne
    // po fixedDelta krocich; m_prev startuje na m_absoluteStart, takze 0 sedi
    double m_logicalTime = 0.0;

    // casy poslednich snimku pro FPS
    FrameRateWindow m_frameRate;
};

}