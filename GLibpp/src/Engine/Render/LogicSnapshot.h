#pragma once

#include "DrawStorage.h"
#include "ZeroAllocTripleBuffer.h"

#include <algorithm>
#include <cstddef>
#include <memory>
#include <new>
#include <stdexcept>
#include <type_traits>
#include <utility>

namespace GLibpp::Render
{

// Stav hry je bud pevny (trivialne kopirovatelny, zadna halda), nebo rostouci:
// obsahuje std::vector a podobne, protoze pocet objektu se za behu meni
// (backlog Engine-18). Co musi umet ktery, rika DrawListSource.h.
template <typename State>
inline constexpr bool isGrowingState = !std::is_trivially_copyable_v<State>;

// Pracovni pamet, kterou s sebou nese snimek ROSTOUCIHO stavu. Vykreslovani za
// behu nesmi alokovat (cekalo by na haldu a zakoplo), a pritom potrebuje misto
// na slozeny stav a na draw list umerne poctu objektu. Pripravi mu je proto
// logika, kdyz snimek plni. Pevny stav nic takoveho nepotrebuje.
template <typename State, bool Growing = isGrowingState<State>>
struct SnapshotWorkspace {};

template <typename State>
struct SnapshotWorkspace<State, true>
{
    State blended{};                      // kopie stavu; vykreslovani do ni sklada SlerpInto
    std::unique_ptr<DrawStorage> draw;    // aspon drawListCapacity(state) commandu
};

// Stav sveta tak, jak ho logika predava vykreslovani: stav a cas kroku, ve
// kterem vznikl. Vykreslovani si poslednich par snimku drzi v historii a
// mezi dvema sousednimi interpoluje podle jejich casu (selectSnapshotPair).
//
// tickTime - LOGICKY cas kroku v sekundach od spolecneho pocatku hodin, tedy
//            druhy parametr callbacku TimeManager::dispatchAction, ne okamzik
//            vypoctu. Casy po sobe publikovanych stavu musi rust. Hodiny
//            logiky i vykreslovani musi mit spolecny pocatek
//            (TimeManager(hz, true)), jinak casy nejdou porovnat.
// state    - stav hry pro kresleni (Game::State); assety patri do uloziste a stav nese jen jejich
//            handly.
template <typename State>
struct LogicSnapshot
{
    double tickTime = 0.0;
    State state{};
    [[msvc::no_unique_address]] SnapshotWorkspace<State> work{};
};

// Prazdny snimek pri startu; nedostatek pameti = std::runtime_error s popisem.
template <typename State>
std::unique_ptr<LogicSnapshot<State>> createSnapshotAtStart()
{
    try
    {
        return std::make_unique<LogicSnapshot<State>>();
    }
    catch (const std::bad_alloc&)
    {
        throw std::runtime_error("stav hry: na snimek pro vykreslovani nestaci pamet");
    }
}

// Dokonci snimek, jehoz state uz je zapsany: prida cas a u rostouciho stavu
// pripravi i pamet, kterou bude potrebovat vykreslovani. Vola logika; VSECHNO zvetsovani se deje tady,
// na jejim vlakne a ve snimku, ktery vykreslovani jeste nevidi. Snimky obihaji,
// takze se alokuje jen pri rustu: draw list aspon na dvojnasobek. Snimku je
// sest a kazdy roste, az na nej dojde rada; pamet se behem hry nevraci. Kdo
// ceka skok na statisice objektu, at zvedne kapacitu (drawListCapacity i
// reserve pole ve stavu) uz na zacatku - velka alokace zdrzi krok logiky, a
// kdyz trva dele nez rezerva interpolace, obraz se na chvili zastavi.
// Vyhodi, co vyhodi kopie stavu nebo alokace; snimek pak neni pouzitelny,
// dokud se nenaplni znovu.
// drawCommands = RenderSettings::drawCommands, pro hru bez drawListCapacity.
template <typename Game>
void prepareSnapshot(LogicSnapshot<typename Game::State>& out, const Game& game, double tickTime,
                     size_t drawCommands = DrawList::kDefaultCapacity)
{
    out.tickTime = tickTime;

    if constexpr (isGrowingState<typename Game::State>)
    {
        out.work.blended = out.state;

        const size_t needed = drawListCapacityOf(game, std::as_const(out.state), drawCommands);
        const size_t have = out.work.draw ? out.work.draw->list.capacity() : 0;
        if (needed > have || !out.work.draw)
        {
            out.work.draw = std::make_unique<DrawStorage>((std::max)(needed, have * 2));
        }
    }
}

// Zapise do snimku kopii stavu a dokonci ho (prepareSnapshot).
template <typename Game>
void fillSnapshot(LogicSnapshot<typename Game::State>& out, const Game& game,
                  const typename Game::State& state, double tickTime,
                  size_t drawCommands = DrawList::kDefaultCapacity)
{
    out.state = state;
    prepareSnapshot(out, game, tickTime, drawCommands);
}

// Jediny sdileny stav mezi vlaknem logiky a vlaknem vykreslovani: logika je
// jediny zapisovatel (get_write_buffer + publish), vykreslovani jediny
// ctenar. Dokud logika nic nepublikovala, vykreslovani kresli vychozi stav
// hry; aby k tomu nedoslo, publikuje se prvni stav jeste pred startem
// render vlakna.
//
// Trojity buffer ukazatelu: vlakna si vymenuji cele snimky, nic se pri tom
// nekopiruje, nealokuje ani neuvolnuje. Snimky vzniknou v konstruktoru a pak
// obihaji mezi logikou, schrankou a historii vykreslovani (takeInto).
template <typename State>
class LogicSnapshotBuffer
{
public:

    using Snapshot = LogicSnapshot<State>;

    // Kdyz na snimky nestaci pamet, vyhodi std::runtime_error (chyba startu).
    LogicSnapshotBuffer()
        : slots(Slots::filledBy(&createSnapshotAtStart<State>))
    {
    }

    // --- logika ---
    Snapshot& get_write_buffer() noexcept
    {
        return *slots.get_write_buffer();
    }

    void publish() noexcept
    {
        slots.publish();
    }

    // --- vykreslovani ---
    // Prevezme nejnovejsi publikovany stav; false = od minula zadny neprisel.
    bool update_reader() noexcept
    {
        return slots.update_reader();
    }

    const Snapshot& get_read_buffer() const noexcept
    {
        return *slots.get_read_buffer();
    }

    // Prevzaty snimek vymeni za slot (ne nullptr): volajici ma novy, stary se
    // vrati logice k prepsani. get_read_buffer pak do dalsiho update_reader
    // vraci ten stary.
    void takeInto(std::unique_ptr<Snapshot>& slot) noexcept
    {
        slots.exchange_read_buffer(slot);
    }

private:
    using Slots = Core::ZeroAllocTripleBuffer<std::unique_ptr<Snapshot>>;
    Slots slots;
};

}
