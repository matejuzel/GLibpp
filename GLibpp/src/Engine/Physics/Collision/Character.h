#pragma once

#include "CollisionWorld.h"
#include "Vec4.h"

namespace GLibpp::Physics
{

    // Jak je postava velka a co dokaze. Metry, sekundy, stupne; osa Y miri nahoru.
    // Musi platit: radius, stepHeight, gravity a maxFallSpeed jsou kladne,
    // height >= stepHeight + 2 * radius, maxSlope 0 az 89 a
    // (stepHeight + radius) * cos(maxSlope) >= radius, jinak by telo narazelo do
    // svahu, na ktery ma vyjit. Kontroluje isValid.
    struct CharacterShape
    {
        float radius = 0.35f;
        float height = 1.8f;
        float stepHeight = 0.4f;     // nejvyssi schod, na ktery vyjde a ze ktereho sejde bez padu
        float maxSlope = 45.0f;      // nejprudsi svah, na kterem stoji; z prudsiho sjede
        float gravity = 9.81f;       // m/s2
        float maxFallSpeed = 50.0f;  // m/s

        bool isValid() const noexcept;
    };

    // Kde postava je. Obycejna hodnota, patri do stavu hry. Nova postava nestoji
    // (grounded = false) a na zem si spadne sama.
    struct CharacterState
    {
        Vec4 feet{ 0.0f, 0.0f, 0.0f, 1.0f };   // nejnizsi bod ve stredu postavy
        float fallSpeed = 0.0f;                // m/s dolu, na zemi 0, nikdy zaporna
        bool grounded = false;                 // stoji na necem, nebo se zaklinila a spadnout nemuze
    };

    // Jeden krok pohybu postavy pevnym svetem; vrati novy stav.
    //
    // walkVelocity = kam a jak rychle chce jit (m/s, slozka y se nebere), plati i
    // ve vzduchu. Do prekazky nevejde a klouze podel ni, vyjde a sejde schod do
    // stepHeight, na svah prudsi nez maxSlope nevyjde a sjede z nej, bez zeme pod
    // nohama pada. Schod smi byt i zkoseny nebo jen nizka stena
    // a hrana schodu je zaoblena: vyjde i na schod vyssi nejvys o 0,14
    // polomeru. Podel prekazky nizsi nez stepHeight nohy prochazeji tesne u ni.
    // Tenkou stenou ani podlahou neproleti, dlouhy krok se deli na kratke (nejvys
    // kMaxMotionSteps, zbytek hodne dlouheho kroku se zahodi). Kdo zacne
    // uvnitr steny, je z ni vytlacen, kdyz to jde;
    // z vodorovne desky, ktera telem prochazi, muze volne odejit.
    //
    // Bez vlakna a bez alokace: vola se z kroku logiky. Neplatny tvar, zaporne dt,
    // zaporny fallSpeed nebo nekonecne cislo = chyba programatora, stav se nezmeni.
    CharacterState moveCharacter(const CollisionWorld& world, const CharacterShape& shape, const CharacterState& state,
                                 const Vec4& walkVelocity, float dt) noexcept;

}
