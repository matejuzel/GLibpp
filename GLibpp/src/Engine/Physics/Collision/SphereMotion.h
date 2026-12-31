#pragma once

#include "CollisionWorld.h"
#include "Vec4.h"

#include <optional>

namespace GLibpp::Physics
{

    // Kde koule narazila.
    struct SweepHit
    {
        float fraction = 0.0f;                  // jakou cast posunu urazila, 0 az 1
        Vec4 normal{ 0.0f, 0.0f, 0.0f, 0.0f };  // jednotkovy smer od prekazky ke stredu koule
    };

    // Kam az koule volne dojede, kdyz se ze stredu from posune rovne o
    // displacement: prvni naraz, nebo nic, kdyz je cela cesta volna. Polomer 0 =
    // paprsek. Do prekazky se narazi z obou stran.
    //
    // Hodi se na kameru za postavou (od hlavy ke kamere), na to, kam se nekdo
    // diva, i na zjisteni, jestli je nekam volno. Kdo se prekazky dotyka uz na
    // zacatku, narazi s fraction 0, jen kdyz miri do ni; plocha, na ktere
    // zacina paprsek (v ramci zaokrouhleni souradnic), se nepocita.
    //
    // Smi se volat z kterehokoli vlakna, nealokuje. Polomer nesmi byt zaporny a
    // vsechna cisla musi byt konecna, jinak je to chyba programatora a cesta
    // plati za zavrenou (fraction 0, nulova normala).
    std::optional<SweepHit> sweepSphere(const CollisionWorld& world, float radius, const Vec4& from,
                                        const Vec4& displacement) noexcept;

    // Posune kouli pevnym svetem o displacement a vrati novy stred. Do prekazky
    // nevejde a klouze podel ni; tihu ani zem nezna. Hodi se na letici kameru i
    // na cokoli, co se ma vyhybat stenam.
    //
    // Od prekazek zustane nejmene 0,98 polomeru; presny odstup rekne distanceToNearest.
    // Stred se nikdy nedostane na druhou stranu plochy, ani tenke a ani dlouhym
    // posunem: ten se deli na kratke (nejvys kMaxMotionSteps po 0,4 polomeru,
    // zbytek se zahodi). Kdo zacne bliz stene nez radius, je od ni odsunut, kdyz
    // je kam; kdo zacne uvnitr uzavreneho telesa, zustane v nem.
    //
    // Bez vlakna a bez alokace: vola se z kroku logiky. Polomer musi byt kladny a
    // vsechna cisla konecna, jinak je to chyba programatora a stred se nezmeni.
    Vec4 moveSphere(const CollisionWorld& world, float radius, const Vec4& position, const Vec4& displacement) noexcept;

}
