#pragma once

#include <cmath>
#include <optional>

#include "Vec4.h"
#include "Mtx4.h"
#include "Quaternion.h"
#include "Mathematics.h"
#include "BicycleModel.h"

// auto a jeho kola - herni stav a chovani nad fyzikalnim BicycleModelem

struct CarWheel
{

    CarWheel(float zPos, float xPos)
        : position(Vec4(xPos, 0.0f, zPos, 1.0f))
    {
    }

    void doRoll(float dAngle)
    {
        // uhel drzime wrapnuty v [0, 2*pi) - neomezene rostouci rollAngle by po delsi
        // jizde ztratil float presnost a kola by viditelne jitterovala
        rollAngle = std::fmod(rollAngle + dAngle, kTwoPi);
        if (rollAngle < 0.0f)
        {
            rollAngle += kTwoPi;
        }
    }

    Mtx4 get() const
    {
        const Mtx4 place = Mtx4::Identity().translate(position.x, position.y, position.z);
        const Mtx4 steer = Mtx4::Identity().rotateY(steerAngle);
        const Mtx4 roll = Mtx4::Identity().rotateX(rollAngle);

        return place * steer * roll;
    }

    // skryty friend nalezeny pres ADL - viz konvence interpolace ve Vec4.h
    friend CarWheel Lerp(const CarWheel& a, const CarWheel& b, float t)
    {

        auto interpolated = b;

        interpolated.steerAngle = a.steerAngle + (b.steerAngle - a.steerAngle) * t;

        // rollAngle je wrapnuty -> interpolujeme po nejkratsi ceste pres hranici 0/2*pi
        float dRoll = std::remainder(b.rollAngle - a.rollAngle, kTwoPi);
        interpolated.rollAngle = a.rollAngle + dRoll * t;

        return interpolated;
    }

    float steerAngle = 0.0f; // rad
    float rollAngle = 0.0f;  // rad, wrapnuty v [0, 2*pi)

private:

    static constexpr float kTwoPi = static_cast<float>(2.0 * GLibpp::Math::pi);

    Vec4 position;
};


struct Car
{
    // fyzikální model – poloha = střed zadní nápravy
    GLibpp::Physics::BicycleModel model;

    // wheel transformace
    CarWheel wheelFrontLeft;
    CarWheel wheelFrontRight;
    CarWheel wheelBackLeft;
    CarWheel wheelBackRight;

    // geometrie uz zde neni - meshe jsou v ResourceManageru (registruje je DemoGame::setup),
    // Scene nese jen kameru a auto (objekty scenerie drzi DemoGame) -> kopie Scene nealokuji

    // Polomer kola, rozvor a rozchod (metry) jsou z modelu data/models/auto-*.obj
    // (radek "kola:" v jejich hlavicce); nejvetsi rejd 35 st. je volba dema.
    Car()
        : model(0.384f, 2.800f, 1.965f, GLibpp::Math::deg2rad(35.0f))
        // leva kola na +X: soustava je pravotociva, z kamery za autem je +X
        // vlevo (BicycleModel; do Chyba-24 nesla jmena "Left" kola na -X)
        , wheelFrontLeft(model.params.wheelBase, model.params.wheelTrack * 0.5f)
        , wheelFrontRight(model.params.wheelBase, -model.params.wheelTrack * 0.5f)
        , wheelBackLeft(0, model.params.wheelTrack * 0.5f)
        , wheelBackRight(0, -model.params.wheelTrack * 0.5f)
    {}

    void speedUp(float dSpeed)
    {
        model.accelerate(dSpeed);
    }

    void speedDown(float decrement)
    {
        model.brake(decrement);
    }

    void steerFrontWheels(float dAngle)
    {
        model.steer(dAngle);
        wheelFrontLeft.steerAngle = model.getSteerAngleLeft();
        wheelFrontRight.steerAngle = model.getSteerAngleRight();
    }

    void steerFrontWheelsReset(float dt)
    {
        model.steerReset(dt);
        wheelFrontLeft.steerAngle = model.getSteerAngleLeft();
        wheelFrontRight.steerAngle = model.getSteerAngleRight();
    }

    Mtx4 getCarMatrix() const
    {
        return model.getTransformation();
    }

    // Matice paprsku ICR: pocatek ve stredu otaceni auta (na prodlouzene
    // zadni naprave), osy jako auto. Pri nulovem rejdu je ICR v nekonecnu a
    // vraci se nic - drive se posilala matice z NaN (Chyba-6).
    std::optional<Mtx4> getIcrTransformation() const
    {

        const float icr = model.getIcr();
        if (!std::isfinite(icr))
        {
            return std::nullopt;
        }

        Mtx4 m = Mtx4::Identity();
        m.translate(icr, 0.0f, 0.0f);
        return model.getTransformation() * m;
    }

    void run(float dt)
    {
        // fyzika
        model.update(dt);

        // roll kol
        rollAllWheels(dt);

        // vizuální steer kol
        wheelFrontLeft.steerAngle = model.getSteerAngleLeft();
        wheelFrontRight.steerAngle = model.getSteerAngleRight();
    }

    void rollAllWheels(float dt)
    {
        const float speed = model.getSpeed();
        const float icr = model.getIcr();
        const float radius = model.params.wheelRadius;

        // rovná jízda (icr = inf pri nulovem rejdu)
        if (!std::isfinite(icr))
        {
            const float dAngle = speed / radius * dt;
            wheelFrontLeft.doRoll(dAngle);
            wheelFrontRight.doRoll(dAngle);
            wheelBackLeft.doRoll(dAngle);
            wheelBackRight.doRoll(dAngle);
            return;
        }

        // v zatáčce jede každé kolo po své kružnici kolem ICR
        const float turnSign = (icr > 0 ? +1.0f : -1.0f);
        const float turnRate = speed / icr;   // rad/s

        const float speedFrontLeft = turnSign * turnRate * model.getIcrFL();
        const float speedFrontRight = turnSign * turnRate * model.getIcrFR();
        const float speedBackLeft = turnSign * turnRate * model.getIcrBL();
        const float speedBackRight = turnSign * turnRate * model.getIcrBR();

        wheelFrontLeft.doRoll((speedFrontLeft / radius) * dt);
        wheelFrontRight.doRoll((speedFrontRight / radius) * dt);
        wheelBackLeft.doRoll((speedBackLeft / radius) * dt);
        wheelBackRight.doRoll((speedBackRight / radius) * dt);
    }

    Mtx4 getFrontLeft()  const
    {
        return getCarMatrix() * wheelFrontLeft.get();
    }

    Mtx4 getFrontRight() const
    {
        return getCarMatrix() * wheelFrontRight.get();
    }

    Mtx4 getBackLeft()   const
    {
        return getCarMatrix() * wheelBackLeft.get();
    }

    Mtx4 getBackRight()  const
    {
        return getCarMatrix() * wheelBackRight.get();
    }


    // Stav auta mezi dvema kroky logiky pro vykresleni. Fyzikalni model se
    // interpoluje cely (poloha, heading, rejd - viz Slerp(BicycleModel)),
    // kola Lerp (otoceni po nejkratsi ceste). Natoceni prednich kol se pak
    // dopocita z interpolovaneho rejdu, takze osy prednich kol prochazeji
    // ICR i mezi kroky. Drive se vychazelo ze stavu a a rejd modelu (tedy
    // ICR paprsek) se neinterpoloval (Chyba-10).
    friend Car Slerp(const Car& a, const Car& b, float t)
    {

        Car interpolated = b;

        // nekvalifikovana volani - spravnou funkci vybere ADL podle typu argumentu
        // (Slerp pro BicycleModel, Lerp pro CarWheel)
        interpolated.model = Slerp(a.model, b.model, t);
        interpolated.wheelFrontLeft = Lerp(a.wheelFrontLeft, b.wheelFrontLeft, t);
        interpolated.wheelFrontRight = Lerp(a.wheelFrontRight, b.wheelFrontRight, t);
        interpolated.wheelBackLeft = Lerp(a.wheelBackLeft, b.wheelBackLeft, t);
        interpolated.wheelBackRight = Lerp(a.wheelBackRight, b.wheelBackRight, t);
        interpolated.wheelFrontLeft.steerAngle = interpolated.model.getSteerAngleLeft();
        interpolated.wheelFrontRight.steerAngle = interpolated.model.getSteerAngleRight();

        return interpolated;
    }
};
