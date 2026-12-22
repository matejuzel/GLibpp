#pragma once

#include "ZeroAllocTripleBuffer.h"

namespace GLibpp::Render {

// Stav sveta tak, jak ho logika predava vykreslovani: stav a cas kroku, ve
// kterem vznikl. Vykreslovani si poslednich par snimku drzi v historii a
// mezi dvema sousednimi interpoluje podle jejich casu (selectSnapshotPair).
//
// tickTime - LOGICKY cas kroku v sekundach od spolecneho pocatku hodin, tedy
//            druhy parametr callbacku TimeManager::dispatchAction, ne okamzik
//            vypoctu. Casy po sobe publikovanych stavu musi rust. Hodiny
//            logiky i vykreslovani musi mit spolecny pocatek
//            (TimeManager(hz, true)), jinak casy nejdou porovnat.
// state    - stav sveta. Kopiruje se pri kazdem publikovani a v historii,
//            proto ma byt trivialne kopirovatelny (zadna halda; assety patri
//            do uloziste a stav nese jen jejich handly).
template <typename State>
struct LogicSnapshot {
    double tickTime = 0.0;
    State state{};
};

// Jediny sdileny stav mezi vlaknem logiky a vlaknem vykreslovani: logika je
// jediny zapisovatel (get_write_buffer + publish), vykreslovani jediny
// ctenar. Dokud logika nic nepublikovala, vykreslovani kresli vychozi stav
// hry; aby k tomu nedoslo, publikuje se prvni stav jeste pred startem
// render vlakna.
template <typename State>
using LogicSnapshotBuffer = Core::ZeroAllocTripleBuffer<LogicSnapshot<State>>;

}
