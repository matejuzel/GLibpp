#pragma once

#include "BicycleParams.h"
#include "Vec4.h"
#include "Quaternion.h"
#include "Mathematics.h"

namespace GLibpp::Physics
{

    // Kinematicky model jizdy ("bicycle model"): auto jede bez smyku po
    // kruznici kolem stredu otaceni (ICR), ktery lezi na prodlouzene zadni
    // naprave. Poloha je stred zadni napravy, heading otoceni auta (zacina
    // jednotkovy: dopredu +Z, nahoru +Y). Soustava je pravotociva
    // (Mtx4::LookAt), takze pri pohledu podel +Z (z kamery za autem) je
    // lokalni +X VLEVO: Left v jmenech nize je kolo na +X, Right kolo na -X.
    // Kladny rejd posune ICR na +X a pri jizde vpred otaci auto doleva
    // (demo: sipka vlevo); vnitrnim kolem je pak to leve (do Chyba-24 se
    // jmena stran pletla, chovani bylo stejne). Jednotky: metry,
    // sekundy, radiany. Obycejna hodnota bez vlakna a bez alokace - drzi ji
    // stav hry a kopiruje se s nim.
    class BicycleModel
    {

    public:
        BicycleParams params;

        Vec4 position;        // svetova poloha stredu zadni napravy (w = 1)
        Quaternion heading;   // otoceni auta (jednotkovy)

    private:

        float speed = 0.0f;
        float steerAngle = 0.0f;

    public:

        BicycleModel(float wheelRadius, float wheelBase, float wheelTrack, float maxSteerAngle)
            : params(wheelRadius, wheelBase, wheelTrack, maxSteerAngle)
            , heading(Quaternion::Identity())
            , position(0.0f, wheelRadius, 0.0f)
        {
        }

        static BicycleModel Basic()
        {
            return BicycleModel(0.6f, 3.0f, 3.0f, Math::deg2rad(35.0f));
        }

        // Vzdalenost ICR od stredu zadni napravy podel lokalni osy X:
        // wheelBase / tan(rejd); znamenko podle strany (kladny rejd = +X,
        // vlevo).
        // Pri nulovem rejdu NENI KONECNA (+-inf - ICR je v nekonecnu, auto
        // jede rovne); volajici to musi osetrit (std::isfinite).
        float getIcr() const
        {
            return params.wheelBase / tan(steerAngle);
        }

        // Getry nize: vzdalenost jednotlivych kol od ICR (kladna) a natoceni
        // prednich kol podle Ackermanna - osa kazdeho predniho kola prochazi
        // ICR. Leva kola lezi na +X (wheelTrack / 2), prava na -X. Pri
        // nulovem rejdu jsou vzdalenosti nekonecne a natoceni nula.

        float getIcrBL() const
        {
            return fabs(getIcr() - params.wheelTrack * 0.5f);
        }

        float getIcrBR() const
        {
            return fabs(getIcr() + params.wheelTrack * 0.5f);
        }

        float getIcrFL() const
        {
            const float rearDistance = getIcrBL();
            return sqrtf(rearDistance * rearDistance + params.wheelBase * params.wheelBase);
        }

        float getIcrFR() const
        {
            const float rearDistance = getIcrBR();
            return sqrtf(rearDistance * rearDistance + params.wheelBase * params.wheelBase);
        }

        float getSteerAngleLeft() const
        {
            return atan(params.wheelBase / (getIcr() - params.wheelTrack * 0.5f));
        }

        float getSteerAngleRight() const
        {
            return atan(params.wheelBase / (getIcr() + params.wheelTrack * 0.5f));
        }


        // Posune auto o dt sekund: pri rejdu pod 0,0001 rad rovne podel
        // heading o speed * dt, jinak po kruznici kolem ICR o oblouk
        // speed * dt (heading se otoci o stejny uhel). Vzdalenost od ICR se
        // zachova.
        void update(float dt)
        {
            Vec4 forward = heading * Vec4(0, 0, 1, 0);
            Vec4 left = heading * Vec4(1, 0, 0, 0);   // lokalni +X = vlevo

            // rovná jízda
            if (fabs(steerAngle) < 0.0001f)
            {
                position = position + (forward * (speed * dt));
                return;
            }

            // ICR leží na lokální ose X (kladný rejd = vlevo)
            const float icrDistance = getIcr();
            const Vec4 icr = position + left * icrDistance;

            // rotace kolem Y
            const float turn = (speed * dt) / icrDistance;
            const Quaternion delta = Quaternion::FromAxisAngle(Vec4(0, 1, 0, 0), turn);

            // otočíme heading
            heading = (delta * heading).normalized();

            // otočíme pozici kolem ICR
            position = icr + delta * (position - icr);
        }

        // Pricte dv k rychlosti (zaporne = zpomaluje, pres nulu do couvani).
        // Zadna mrtva zona: i maly prirustek se projevi, takze auto se
        // rozjede pri libovolne frekvenci logiky (drivejsi zona 0,01 m/s
        // nad 300 Hz nepustila auto vpred a nad 200 Hz vzad - Chyba-7).
        // Zastaveni presne na nule zarucuje brake.
        void accelerate(float dv)
        {
            speed += dv;
        }

        // ubere absolutni prirustek rychlosti smerem k nule, bez prestreleni
        // (drive dva nezavisle ify: prvni mohl prehodit znamenko a druhy
        // ubrani vratil zpet -> silne brzdeni bylo no-op; navic deadzone 0.1
        // nechavala auto vecne dojizdet ~0.1 m/s)
        void brake(float decrement)
        {
            if (fabs(speed) <= decrement)
            {
                speed = 0.0f;
            }
            else
            {
                speed -= copysign(decrement, speed);
            }
        }

        // Pricte dAngle k rejdu a omezi ho na +-params.maxSteerAngle.
        void steer(float dAngle)
        {
            steerAngle += dAngle;

            if (steerAngle > params.maxSteerAngle)
            {
                steerAngle = params.maxSteerAngle;
            }

            if (steerAngle < -params.maxSteerAngle)
            {
                steerAngle = -params.maxSteerAngle;
            }
        }

        // Vraci rejd k nule rychlosti 4 * maxSteerAngle za sekundu, bez
        // prestreleni (posledni krok skonci presne na nule).
        void steerReset(float dt)
        {
            float delta = 4.0f * params.maxSteerAngle * dt;

            if (fabs(steerAngle) <= delta)
            {
                steerAngle = 0.0f;
            }
            else
            {
                steerAngle -= copysign(delta, steerAngle);
            }
        }

        // m/s, zaporna = couvani
        float getSpeed() const
        {
            return speed;
        }

        // rad, +-maxSteerAngle (cte ho test_car)
        float getSteerAngle() const
        {
            return steerAngle;
        }

        Quaternion getHeading() const
        {
            return heading;
        }

        Vec4 getPosition() const
        {
            return position;
        }

        // Matice auta (lokalni -> svet): posun do polohy krat otoceni.
        Mtx4 getTransformation() const
        {
            return Mtx4::Identity().translate(position.x, position.y, position.z) * heading.toMatrix();
        }

        // Stav mezi dvema kroky logiky pro vykresleni (skryty friend, ADL):
        // poloha linearne, heading sfericky, rejd a rychlost linearne;
        // params z b. t = 0 da a, t = 1 da b. Interpoluje se i rejd, takze
        // ICR a natoceni kol interpolovaneho stavu sedi k jeho poloze
        // (Chyba-10).
        friend BicycleModel Slerp(const BicycleModel& a, const BicycleModel& b, float t)
        {
            BicycleModel result = b;
            result.position = Lerp(a.position, b.position, t);
            result.heading = Slerp(a.heading, b.heading, t);
            result.steerAngle = a.steerAngle + (b.steerAngle - a.steerAngle) * t;
            result.speed = a.speed + (b.speed - a.speed) * t;
            return result;
        }

    };
}