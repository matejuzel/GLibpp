#pragma once

#include "ButtonStates.h"
#include "MouseButton.h"

#include <atomic>
#include <cstddef>
#include <cstdint>

namespace GLibpp::Input
{

    // Stav mysi pro logiku s pevnym krokem: poloha kurzoru v okne a tlacitka.
    //
    // Okno zapisuje, co se prave deje (setPosition, setButtonState,
    // releaseAll), logika si jednou na zacatku kroku stav zmrazi (update) a
    // po cely krok cte nemenny snimek.
    //
    // Poloha je v pixelech klientske plochy okna, pocatek vlevo nahore, x
    // doprava, y dolu. Pri tazeni s drzenym tlacitkem chodi i poloha mimo
    // okno, takze souradnice mohou byt zaporne nebo vetsi nez okno.
    // deltaX/deltaY je posun mezi timto a predchozim krokem; kolik pohybu
    // mezi kroky probehlo, se nerozlisuje. Dokud okno zadnou polohu
    // neohlasilo, je poloha (0, 0) a posun nulovy; prvni ohlasena poloha se
    // jako posun nepocita (kurzor "neskocil" z rohu okna).
    //
    // Tlacitka se chovaji jako klavesy (ButtonStates.h): kliknuti kratsi nez
    // krok logiky je videt prave jeden krok.
    //
    // Rozhlizeni mysi (Host::Settings::mouseLook, backlog Funkce-14): kurzor je
    // v okne zamceny a skryty a okno hlasi pohyb mysi samotne (raw input, bez
    // zrychleni Windows), ne polohu kurzoru. motionX/motionY je soucet pohybu
    // od predchoziho kroku v jednotkach mysi (counts), x doprava, y dolu;
    // nic se neztrati ani nezapocita dvakrat, i kdyz zprav prijde mezi kroky
    // vic. Okno pohyb sbira jen se zamcenym kurzorem; v kroku, kdy se zamek
    // pustil, muze byt pohyb nenulovy i pri isLocked() == false (pohyb pred
    // pustenim). Hra, ktera nechce otacet bez zamku, se ma ptat isLocked.
    // Kolecko (wheel) hlasi okno vzdy: soucet otoceni od predchoziho kroku ve
    // "zarazkach" (120 jednotek Windows = 1,0), dopredu kladne.
    //
    // Vlakna: prave DVE, stejne jako u klavesnice - vlakno okna ZAPISUJE,
    // vlakno logiky CTE (update a dotazy). Mezi nimi jdou jen atomicke
    // hodnoty, bez zamku. Kvuli nim nejde objekt kopirovat.
    class Mouse
    {
    public:

        // --- ZAPIS (vlakno okna) ---

        // Okno hlasi polohu kurzoru v klientske plose.
        void setPosition(int x, int y)
        {
            m_rawPosition.store(pack(x, y), std::memory_order_release);
            m_rawPositionKnown.store(true, std::memory_order_release);
        }

        // Okno hlasi stisk nebo pusteni tlacitka.
        void setButtonState(MouseButton button, bool isDown)
        {
            m_buttons.set(static_cast<size_t>(button), isDown);
        }

        // Okno hlasi relativni pohyb mysi (jen se zamcenym kurzorem).
        void addMotion(int dx, int dy)
        {
            m_rawMotionX.fetch_add(dx, std::memory_order_relaxed);
            m_rawMotionY.fetch_add(dy, std::memory_order_relaxed);
        }

        // Okno hlasi otoceni kolecka v jednotkach Windows (WHEEL_DELTA = 120).
        void addWheel(int delta)
        {
            m_rawWheel.fetch_add(delta, std::memory_order_relaxed);
        }

        // Okno hlasi zamceni (true) nebo uvolneni (false) kurzoru.
        void setLocked(bool locked)
        {
            m_rawLocked.store(locked, std::memory_order_release);
        }

        // Ztrata fokusu nebo zachyceni mysi: vsechna tlacitka se pusti, jejich
        // uvolneni uz okno nedostane. Poloha zustava.
        void releaseAll()
        {
            m_buttons.releaseAll();
        }

        // --- CTENI (vlakno logiky) ---

        // Zahodi pohyb a kolecko, ktere se nasbiraly, zatimco se nekrokovalo (nacitani
        // sceny). Poloha, tlacitka i zamceni zustanou.
        void dropMotion()
        {
            m_rawMotionX.store(0, std::memory_order_relaxed);
            m_rawMotionY.store(0, std::memory_order_relaxed);
            m_rawWheel.store(0, std::memory_order_relaxed);
        }

        // Zmrazi polohu a tlacitka pro tento krok; JEDNOU na zacatku kazdeho kroku.
        void update()
        {
            m_buttons.update();

            // vymena za nulu: co okno pricte po ni, patri do dalsiho kroku
            m_motionX = m_rawMotionX.exchange(0, std::memory_order_relaxed);
            m_motionY = m_rawMotionY.exchange(0, std::memory_order_relaxed);
            m_wheel = static_cast<float>(m_rawWheel.exchange(0, std::memory_order_relaxed)) / kWheelDelta;
            m_locked = m_rawLocked.load(std::memory_order_acquire);

            if (!m_rawPositionKnown.load(std::memory_order_acquire))
            {
                return;
            }

            int x = 0;
            int y = 0;
            unpack(m_rawPosition.load(std::memory_order_acquire), x, y);
            if (!m_positionKnown)
            {
                // prvni ohlasena poloha: neni odkud merit posun
                m_positionKnown = true;
                m_x = x;
                m_y = y;
            }
            m_previousX = m_x;
            m_previousY = m_y;
            m_x = x;
            m_y = y;
        }

        // Zatajit hre tlacitka, pohyb i kolecko v tomto kroku
        // (ButtonStates::hide); poloha zustava.
        void hide()
        {
            m_buttons.hide();
            m_motionX = 0;
            m_motionY = 0;
            m_wheel = 0.0f;
            m_previousX = m_x;
            m_previousY = m_y;
        }

        // poloha kurzoru v tomto kroku
        int x() const
        {
            return m_x;
        }

        int y() const
        {
            return m_y;
        }

        // posun kurzoru proti predchozimu kroku
        int deltaX() const
        {
            return m_x - m_previousX;
        }

        int deltaY() const
        {
            return m_y - m_previousY;
        }

        // pohyb mysi od predchoziho kroku (jen se zamcenym kurzorem, jinak 0)
        int motionX() const
        {
            return m_motionX;
        }

        int motionY() const
        {
            return m_motionY;
        }

        // otoceni kolecka od predchoziho kroku v zarazkach (dopredu kladne)
        float wheel() const
        {
            return m_wheel;
        }

        // je kurzor v tomto kroku zamceny pro rozhlizeni?
        bool isLocked() const
        {
            return m_locked;
        }

        // Je tlacitko v tomto kroku drzene?
        bool isDown(MouseButton button) const
        {
            return m_buttons.isDown(static_cast<size_t>(button));
        }

        // Bylo tlacitko stisknuto presne v tomto kroku?
        bool wasPressed(MouseButton button) const
        {
            return m_buttons.wasPressed(static_cast<size_t>(button));
        }

        // Bylo tlacitko uvolneno presne v tomto kroku?
        bool wasReleased(MouseButton button) const
        {
            return m_buttons.wasReleased(static_cast<size_t>(button));
        }

    private:
        // x v hornich 32 bitech, y v dolnich; oboji se znamenkem
        static uint64_t pack(int x, int y)
        {
            return (static_cast<uint64_t>(static_cast<uint32_t>(x)) << 32) | static_cast<uint32_t>(y);
        }

        static void unpack(uint64_t packed, int& x, int& y)
        {
            x = static_cast<int32_t>(static_cast<uint32_t>(packed >> 32));
            y = static_cast<int32_t>(static_cast<uint32_t>(packed));
        }

        // zapisuje vlakno okna, cte update(); poloha jednim atomikem, aby se
        // x a y nikdy neprecetly ze dvou ruznych zprav
        std::atomic<uint64_t> m_rawPosition{ 0 };
        std::atomic<bool> m_rawPositionKnown{ false };

        // soucty od posledniho update (zapisuje okno, nuluje update)
        static constexpr float kWheelDelta = 120.0f; // WHEEL_DELTA ve Windows
        std::atomic<int> m_rawMotionX{ 0 };
        std::atomic<int> m_rawMotionY{ 0 };
        std::atomic<int> m_rawWheel{ 0 };
        std::atomic<bool> m_rawLocked{ false };

        ButtonStates<static_cast<size_t>(MouseButton::Count)> m_buttons;

        // zmrazena poloha - jen vlakno logiky
        bool m_positionKnown = false;
        int m_x = 0;
        int m_y = 0;
        int m_previousX = 0;
        int m_previousY = 0;
        int m_motionX = 0;
        int m_motionY = 0;
        float m_wheel = 0.0f;
        bool m_locked = false;
    };

}
