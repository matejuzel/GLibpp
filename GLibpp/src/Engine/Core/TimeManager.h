#pragma once

#include "FrameRateWindow.h"
#include "Log.h"
#include "Sleeper.h"

#include <chrono>
#include <immintrin.h>   // _mm_pause ve waitUntilNextStep
#include <type_traits>

namespace GLibpp::Core
{

// Hodiny jednoho vlakna: pevny krok, statistika FPS a cekani na dalsi krok.
// Cas bere ze steady_clock; uspani vlakna dodava volajici (Core::Sleeper),
// takze na operacnim systemu nezavisi.
class TimeManager
{
public:

    using Clock = std::chrono::steady_clock;

    // Pocatek spolecny vsem hodinam procesu: prvni volani.
    static Clock::time_point getGlobalStart()
    {
        static const Clock::time_point globalStart = Clock::now();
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
    }

    // useGlobalStart = pocatek spolecny vsem hodinam procesu (getGlobalStart);
    // casy logiky a vykreslovani jdou pak porovnat
    TimeManager(double hz, bool useGlobalStart, double fpsWindowSeconds = 1.0)
        : TimeManager(hz, fpsWindowSeconds)
    {
        if (useGlobalStart)
        {
            m_absoluteStart = TimeManager::getGlobalStart();
            m_prev = m_absoluteStart;
        }
    }

    TimeManager(const TimeManager&) = delete;
    TimeManager& operator=(const TimeManager&) = delete;

    // Změří čas a aktualizuje historii pro FPS
    double tick(double limit = 0.25)
    {
        const Clock::time_point now = Clock::now();
        double frameTime = seconds(now - m_prev);
        m_prev = now;

        // Ochrana proti spirále smrti
        if (frameTime > limit)
        {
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
        while (m_accumulator >= m_fixedDelta)
        {
            m_accumulator -= m_fixedDelta;
            m_logicalTime += m_fixedDelta;
            if constexpr (std::is_invocable_v<F&, double, double>)
            {
                stepCallback(m_fixedDelta, m_logicalTime);
            }
            else
            {
                stepCallback(m_fixedDelta);
            }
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

    double getFps() const noexcept
    {
        return m_frameRate.fps();
    }

    double getLow1Percent() noexcept
    {
        return m_frameRate.lowPercentileFps(0.99);
    }

    double getLowPoint1Percent() noexcept
    {
        return m_frameRate.lowPercentileFps(0.999);
    }

    // nejkratsi snimek = nejvyssi FPS a naopak
    double getMinFrameTimeFps() const noexcept
    {
        return inverse(m_frameRate.minFrameTime());
    }

    double getMaxFrameTimeFps() const noexcept
    {
        return inverse(m_frameRate.maxFrameTime());
    }

    // --- Ostatní Gettery ---

    double getFixedDelta() const
    {
        return m_fixedDelta;
    }

    double getFrameDelta() const
    {
        return m_lastFrameTime;
    }

    double getInterpolationFactor() const
    {
        return m_accumulator / m_fixedDelta;
    }

    double getLastFrameTime() const
    {
        return m_lastFrameTime;
    }

    double sinceStart() const
    {
        return seconds(Clock::now() - m_absoluteStart);
    }

    void reset()
    {
        m_prev = Clock::now();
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
    // Čas od posledního tick() se přičte do akumulátoru.
    template <Sleeper S>
    void waitUntilNextStep(S& sleeper)
    {

        const double slack = sleeper.slack();
        const double timeToWait = m_fixedDelta - m_accumulator;

        // 1. FÁZE: OS spánek (uvolnění CPU pro ostatní procesy)
        if (timeToWait > slack)
        {
            sleeper.sleep(timeToWait - slack);

            // Po probuzení zjistíme, kde přesně jsme
            updateAccumulatorOnly();
        }

        // 2. FÁZE: Spin-lock (absolutní přesnost na mikrosekundy)
        // Tady už nesmíme usnout, zbytek času "protopíme" aktivním čekáním
        while (m_accumulator < m_fixedDelta)
        {
            // _mm_pause() řekne procesoru, že jde o spin-lock.
            // Drasticky to snižuje spotřebu a zahřívání CPU během prázdné smyčky.
            _mm_pause();

            updateAccumulatorOnly();
        }
    }

private:

    static double inverse(double seconds) noexcept
    {
        return seconds > 0.0 ? 1.0 / seconds : 0.0;
    }

    static double seconds(Clock::duration d) noexcept
    {
        return std::chrono::duration<double>(d).count();
    }

    // Pomocná metoda pro aktualizaci vnitřního času bez ovlivnění FPS historie
    void updateAccumulatorOnly()
    {
        const Clock::time_point now = Clock::now();
        m_accumulator += seconds(now - m_prev);
        m_prev = now;
    }

    Clock::time_point m_absoluteStart = Clock::now();
    Clock::time_point m_prev = m_absoluteStart;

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