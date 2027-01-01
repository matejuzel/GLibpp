// Jizda dema: fyzikalni model (Physics::BicycleModel), auto nad nim (Car,
// Examples/Auto/src) a kamera (Geometry::Camera) - backlog Test-5.
//
// Testy vychazeji z kontraktu u deklaraci, ne z toho, co kod dnes dela:
// - BicycleModel: rychlost bez mrtve zony (Chyba-7), brzda bez prestreleni,
//   meze rejdu, ICR v nekonecnu pri rovne jizde, jizda po kruznici kolem ICR
//   (vzdalenost i oblouk), smer zataceni, interpolace vcetne rejdu.
// - Car: paprsek ICR pri rovne jizde neni (Chyba-6), jinak lezi ve stredu
//   otaceni; osy prednich kol prochazeji ICR (Ackermann) i v interpolovanem
//   stavu (Chyba-10); kazde kolo se odvali o svou drahu kolem ICR;
//   interpolace otoceni kola pres hranici 0 / 2 pi; leva kola jsou z kamery
//   za autem vlevo a kladny rejd zataci doleva, vnitrni kolo se natoci vic
//   a odvali min (Chyba-24).
// - Camera a FreeLook: smer pohledu nezavisi na poloze ve svete
// - Camera: lookAtFrom, Lerp yaw po
//   nejkratsi ceste pres hranici +-pi.
//
// Volani Lerp/Slerp jsou zamerne nekvalifikovana (konvence ADL).

#include "TestRunner.h"

#include <cmath>
#include <string>

#include "BicycleModel.h"
#include "Camera.h"
#include "Car.h"
#include "FreeLook.h"
#include "Mathematics.h"
#include "Mtx4.h"
#include "Quaternion.h"
#include "Vec4.h"

using GLibppTests::check;
using GLibppTests::nearlyEqual;
using GLibpp::Physics::BicycleModel;
using GLibpp::Geometry::Camera;
using GLibpp::Geometry::FreeLook;

namespace
{

    constexpr float kPi = static_cast<float>(GLibpp::Math::pi);

    Vec4 originOf(const Mtx4& m)
    {
        return Vec4(m.data[3], m.data[7], m.data[11], 1.0f);
    }

    Vec4 axisXOf(const Mtx4& m)
    {
        return Vec4(m.data[0], m.data[4], m.data[8], 0.0f);
    }

    // vzdalenost bodu v rovine XZ (vse v testu lezi v jedne vodorovne rovine)
    float distXZ(const Vec4& a, const Vec4& b)
    {
        const float dx = a.x - b.x, dz = a.z - b.z;
        return std::sqrt(dx * dx + dz * dz);
    }

    // vzdalenost bodu p od primky (o, smer d) v rovine XZ
    float distToLineXZ(const Vec4& p, const Vec4& o, const Vec4& d)
    {
        const float len = std::sqrt(d.x * d.x + d.z * d.z);
        return std::fabs((p.x - o.x) * d.z - (p.z - o.z) * d.x) / len;
    }

    bool finiteMtx(const Mtx4& m)
    {
        for (int i = 0; i < 16; ++i)
        {
            if (!std::isfinite(m.data[i]))
            {
                return false;
            }
        }
        return true;
    }

    bool sameMtx(const Mtx4& a, const Mtx4& b, float eps = 1e-5f)
    {
        for (int i = 0; i < 16; ++i)
        {
            if (std::fabs(a.data[i] - b.data[i]) > eps)
            {
                return false;
            }
        }
        return true;
    }

    // ---- BicycleModel ----

    void testSpeed()
    {
        // Chyba-7: prirustek 3 m/s^2 pri 1000 Hz logiky je 0,003 m/s -
        // drive spadl do mrtve zony 0,01 a auto stalo
        BicycleModel m = BicycleModel::Basic();
        m.accelerate(3.0f / 1000.0f);
        check(m.getSpeed() > 0.0f && nearlyEqual(m.getSpeed(), 0.003f, 1e-7f),
            "BicycleModel::accelerate: i maly prirustek z klidu se projevi (1000 Hz logiky)");

        BicycleModel back = BicycleModel::Basic();
        back.accelerate(-2.0f / 1000.0f);
        check(back.getSpeed() < 0.0f && nearlyEqual(back.getSpeed(), -0.002f, 1e-7f),
            "BicycleModel::accelerate: i maly zaporny prirustek z klidu rozjede couvani");

        BicycleModel run = BicycleModel::Basic();
        for (int i = 0; i < 1000; ++i)
        {
            run.accelerate(3.0f / 1000.0f);
        }
        check(nearlyEqual(run.getSpeed(), 3.0f, 1e-3f),
            "BicycleModel::accelerate: 1000 kroku po 0,003 da 3 m/s");

        BicycleModel b1 = BicycleModel::Basic();
        b1.accelerate(1.0f);
        b1.brake(5.0f);
        check(b1.getSpeed() == 0.0f, "BicycleModel::brake: silne brzdeni zastavi presne na nule, neprestreli");

        BicycleModel b2 = BicycleModel::Basic();
        b2.accelerate(-1.0f);
        b2.brake(0.25f);
        check(nearlyEqual(b2.getSpeed(), -0.75f, 1e-6f), "BicycleModel::brake: pri couvani ubira smerem k nule");

        BicycleModel b3 = BicycleModel::Basic();
        b3.accelerate(0.5f);
        b3.brake(0.5f);
        check(b3.getSpeed() == 0.0f, "BicycleModel::brake: ubrani presne cele rychlosti da nulu");
    }

    void testSteer()
    {
        BicycleModel m = BicycleModel::Basic();
        const float maxSteer = m.params.maxSteerAngle;

        m.steer(10.0f);
        check(m.getSteerAngle() == maxSteer, "BicycleModel::steer: rejd se omezi na +maxSteerAngle");
        m.steer(-20.0f);
        check(m.getSteerAngle() == -maxSteer, "BicycleModel::steer: rejd se omezi na -maxSteerAngle");

        BicycleModel r = BicycleModel::Basic();
        r.steer(0.3f);
        const float dt = 1.0f / 60.0f;
        r.steerReset(dt);
        check(nearlyEqual(r.getSteerAngle(), 0.3f - 4.0f * maxSteer * dt, 1e-6f),
            "BicycleModel::steerReset: vraci rejd rychlosti 4 * maxSteerAngle za sekundu");
        bool neverNegative = true;
        for (int i = 0; i < 100; ++i)
        {
            r.steerReset(dt);
            neverNegative = neverNegative && r.getSteerAngle() >= 0.0f;
        }
        check(neverNegative && r.getSteerAngle() == 0.0f, "BicycleModel::steerReset: skonci presne na nule bez prestreleni");
    }

    void testIcrAndMotion()
    {
        BicycleModel straight = BicycleModel::Basic();
        check(!std::isfinite(straight.getIcr()), "BicycleModel::getIcr: pri nulovem rejdu neni konecny (ICR v nekonecnu)");

        BicycleModel s = BicycleModel::Basic();
        s.steer(0.2f);
        check(nearlyEqual(s.getIcr(), s.params.wheelBase / std::tan(0.2f), 1e-4f) && s.getIcr() > 0.0f,
            "BicycleModel::getIcr: wheelBase / tan(rejd), kladny rejd = ICR na +X");

        // rovne: posun podel headingu (vychozi +Z) o speed * dt
        straight.accelerate(2.0f);
        const Vec4 p0 = straight.getPosition();
        straight.update(0.5f);
        const Vec4 p1 = straight.getPosition();
        check(nearlyEqual(p1.x, p0.x) && nearlyEqual(p1.y, p0.y) && nearlyEqual(p1.z, p0.z + 1.0f),
            "BicycleModel::update: rovna jizda posune o speed * dt podel headingu");

        // v zatacce: po kruznici kolem ICR, oblouk speed * dt
        BicycleModel t = BicycleModel::Basic();
        t.steer(0.2f);
        t.accelerate(4.0f);
        const float R = t.getIcr();
        const Vec4 left = t.getHeading() * Vec4(1.0f, 0.0f, 0.0f, 0.0f);
        const Vec4 c = t.getPosition() + left * R;
        const Vec4 before = t.getPosition();
        const float dt = 0.25f;
        t.update(dt);
        const Vec4 after = t.getPosition();
        check(nearlyEqual(distXZ(after, c), std::fabs(R), 1e-3f),
            "BicycleModel::update: v zatacce zustava vzdalenost od ICR stejna");

        const Vec4 u = before - c, v = after - c;
        const float angle = std::atan2(u.x * v.z - u.z * v.x, u.x * v.x + u.z * v.z);
        check(nearlyEqual(std::fabs(angle) * std::fabs(R), 4.0f * dt, 1e-3f),
            "BicycleModel::update: oblouk po kruznici je speed * dt");
        check(after.x > before.x && after.z > before.z,
            "BicycleModel::update: kladny rejd pri jizde vpred otaci auto k +X");

        const Vec4 fwd = t.getHeading() * Vec4(0.0f, 0.0f, 1.0f, 0.0f);
        check(nearlyEqual(fwd.x * v.x + fwd.z * v.z, 0.0f, 1e-3f),
            "BicycleModel::update: heading po kroku je tecna ke kruznici kolem ICR");
    }

    void testModelSlerp()
    {
        BicycleModel a = BicycleModel::Basic();
        a.steer(0.1f);
        a.accelerate(1.0f);
        BicycleModel b = a;
        b.steer(0.2f);
        b.accelerate(2.0f);
        for (int i = 0; i < 10; ++i)
        {
            b.update(0.05f);
        }

        const BicycleModel m0 = Slerp(a, b, 0.0f);
        const BicycleModel m1 = Slerp(a, b, 1.0f);
        check(sameMtx(m0.getTransformation(), a.getTransformation()) && m0.getSteerAngle() == a.getSteerAngle()
            && m0.getSpeed() == a.getSpeed(), "Slerp(BicycleModel): t = 0 da stav a");
        check(sameMtx(m1.getTransformation(), b.getTransformation()) && nearlyEqual(m1.getSteerAngle(), b.getSteerAngle(), 1e-6f)
            && nearlyEqual(m1.getSpeed(), b.getSpeed(), 1e-6f), "Slerp(BicycleModel): t = 1 da stav b");

        const BicycleModel h = Slerp(a, b, 0.5f);
        check(nearlyEqual(h.getSteerAngle(), 0.5f * (a.getSteerAngle() + b.getSteerAngle()), 1e-6f),
            "Slerp(BicycleModel): rejd se interpoluje (Chyba-10)");
        check(nearlyEqual(h.getSpeed(), 2.0f, 1e-6f), "Slerp(BicycleModel): rychlost se interpoluje");
        const Vec4 mid = Lerp(a.getPosition(), b.getPosition(), 0.5f);
        check(nearlyEqual(h.getPosition().x, mid.x) && nearlyEqual(h.getPosition().z, mid.z),
            "Slerp(BicycleModel): poloha linearne");
    }

    // ---- Car ----

    // Prochazi osa kola (matice kola: pocatek a osa X) bodem icr?
    bool axleThrough(const Mtx4& wheel, const Vec4& icr, float eps = 1e-3f)
    {
        return distToLineXZ(icr, originOf(wheel), axisXOf(wheel)) <= eps;
    }

    std::string axleProblem(const Car& car)
    {
        const auto icr = car.getIcrTransformation();
        if (!icr)
        {
            return "paprsek ICR chybi";
        }
        const Vec4 c = originOf(*icr);
        std::string p;
        if (!axleThrough(car.getFrontLeft(), c))
        {
            p += " predni leve";
        }
        if (!axleThrough(car.getFrontRight(), c))
        {
            p += " predni prave";
        }
        if (!axleThrough(car.getBackLeft(), c))
        {
            p += " zadni leve";
        }
        if (!axleThrough(car.getBackRight(), c))
        {
            p += " zadni prave";
        }
        return p.empty() ? p : "osa mimo ICR:" + p;
    }

    void testIcrBeam()
    {
        Car straight;
        check(!straight.getIcrTransformation().has_value(),
            "Car::getIcrTransformation: pri rovne jizde paprsek neni (drive matice z NaN, Chyba-6)");

        Car turning;
        turning.steerFrontWheels(0.2f);
        turning.speedUp(4.0f);
        const auto icr = turning.getIcrTransformation();
        check(icr.has_value() && finiteMtx(*icr), "Car::getIcrTransformation: v zatacce konecna matice");
        if (!icr)
        {
            return;
        }

        // pocatek paprsku je stred otaceni: auto po kroku zustane stejne daleko
        const Vec4 c = originOf(*icr);
        const float r0 = distXZ(turning.model.getPosition(), c);
        turning.run(0.25f);
        const float r1 = distXZ(turning.model.getPosition(), c);
        check(r0 > 1.0f && nearlyEqual(r0, r1, 1e-3f),
            "Car::getIcrTransformation: pocatek paprsku je stred, kolem ktereho auto jede");

        Car ack;
        ack.steerFrontWheels(-0.3f);
        const std::string p = axleProblem(ack);
        check(p.empty(), "Car: osy vsech kol prochazeji ICR (Ackermann)" + (p.empty() ? std::string() : " - " + p));
    }

    void testCarSlerp()
    {
        Car a;
        a.steerFrontWheels(0.1f);
        a.speedUp(3.0f);
        Car b = a;
        b.steerFrontWheels(0.2f);
        for (int i = 0; i < 6; ++i)
        {
            b.run(1.0f / 60.0f);
        }

        const Car mid = Slerp(a, b, 0.5f);
        const std::string p = axleProblem(mid);
        check(p.empty(), "Slerp(Car): osy kol interpolovaneho auta prochazeji jeho ICR (Chyba-10)"
            + (p.empty() ? std::string() : " - " + p));
        check(nearlyEqual(mid.model.getIcr(), mid.model.params.wheelBase / std::tan(0.5f * (0.1f + 0.3f)), 1e-3f),
            "Slerp(Car): ICR interpolovaneho auta odpovida interpolovanemu rejdu");

        check(sameMtx(Slerp(a, b, 1.0f).getCarMatrix(), b.getCarMatrix())
            && sameMtx(*Slerp(a, b, 1.0f).getIcrTransformation(), *b.getIcrTransformation(), 1e-4f),
            "Slerp(Car): t = 1 da auto i paprsek ICR stavu b");
        check(sameMtx(Slerp(a, b, 0.0f).getCarMatrix(), a.getCarMatrix())
            && sameMtx(*Slerp(a, b, 0.0f).getIcrTransformation(), *a.getIcrTransformation(), 1e-4f),
            "Slerp(Car): t = 0 da auto i paprsek ICR stavu a");

        // rozjezd do zatacky z rovne jizdy: mezi kroky uz je rejd a paprsek
        Car flat;
        Car steered = flat;
        steered.steerFrontWheels(0.2f);
        const Car between = Slerp(flat, steered, 0.5f);
        check(between.getIcrTransformation().has_value() && axleProblem(between).empty(),
            "Slerp(Car): mezi rovnou jizdou a zataceni ma auto polovicni rejd a paprsek ICR");
    }

    void testWheelRoll()
    {
        const float dt = 0.01f;

        Car straight;
        straight.speedUp(2.0f);
        straight.run(dt);
        const float r = straight.model.params.wheelRadius;
        const float expected = 2.0f * dt / r;
        check(nearlyEqual(straight.wheelFrontLeft.rollAngle, expected, 1e-5f)
            && nearlyEqual(straight.wheelFrontRight.rollAngle, expected, 1e-5f)
            && nearlyEqual(straight.wheelBackLeft.rollAngle, expected, 1e-5f)
            && nearlyEqual(straight.wheelBackRight.rollAngle, expected, 1e-5f),
            "Car::run: rovne se vsechna kola odvali o speed * dt / polomer");

        // v zatacce na obe strany: kazde kolo ujede svou drahu kolem ICR -
        // uhel * vzdalenost, pri jizde vpred vzdy dopredu
        for (const float steer : { 0.25f, -0.25f })
        {
            const std::string side = steer > 0.0f ? " (kladny rejd)" : " (zaporny rejd)";
            Car t;
            t.steerFrontWheels(steer);
            t.speedUp(2.0f);
            const auto icr = t.getIcrTransformation();
            if (!icr)
            {
                check(false, "Car::run v zatacce: predpoklad testu - paprsek ICR");
                return;
            }
            const Vec4 c = originOf(*icr);
            const float omega = 2.0f / std::fabs(t.model.getIcr()); // rad/s kolem ICR
            const float dFL = distXZ(originOf(t.getFrontLeft()), c);
            const float dFR = distXZ(originOf(t.getFrontRight()), c);
            const float dBL = distXZ(originOf(t.getBackLeft()), c);
            const float dBR = distXZ(originOf(t.getBackRight()), c);
            t.run(dt);
            auto rolled = [&](const CarWheel& w, float d) { return nearlyEqual(w.rollAngle, omega * d * dt / r, 1e-5f); };
            check(rolled(t.wheelFrontLeft, dFL) && rolled(t.wheelFrontRight, dFR)
                && rolled(t.wheelBackLeft, dBL) && rolled(t.wheelBackRight, dBR),
                "Car::run: v zatacce se kazde kolo odvali dopredu podle sve vzdalenosti od ICR" + side);
            check(dBL != dBR && t.wheelBackLeft.rollAngle != t.wheelBackRight.rollAngle,
                "Car::run: vnitrni a vnejsi kolo se v zatacce odvali ruzne (predpoklad predchoziho)" + side);
        }
    }

    // Chyba-24: jmena stran odpovidaji obrazovce - kamera za autem, pohled
    // ve smeru jizdy; v prostoru kamery (hledi po -Z) je vlevo x < 0
    void testSides()
    {
        const Mtx4 view = Mtx4::LookAt(Vec4(0.0f, 3.0f, -12.0f, 1.0f), Vec4(0.0f, 0.0f, 0.0f, 1.0f), Vec4(0.0f, 1.0f, 0.0f, 0.0f));
        auto screenX = [&view](const Vec4& p) { return (view * p).x; };

        const Car car;
        check(screenX(originOf(car.getFrontLeft())) < 0.0f && screenX(originOf(car.getBackLeft())) < 0.0f
            && screenX(originOf(car.getFrontRight())) > 0.0f && screenX(originOf(car.getBackRight())) > 0.0f,
            "Car: leva kola jsou z kamery za autem vlevo, prava vpravo (Chyba-24)");

        // kladny rejd (sipka vlevo) zataci doleva
        Car turning;
        turning.steerFrontWheels(0.3f);
        turning.speedUp(5.0f);
        for (int i = 0; i < 30; ++i)
        {
            turning.run(1.0f / 60.0f);
        }
        check(screenX(turning.model.getPosition()) < -0.1f, "Car: kladny rejd zataci na obrazovce doleva (Chyba-24)");

        // doleva je vnitrnim kolem leve: natoci se vic a je blize ICR
        Car left;
        left.steerFrontWheels(0.3f);
        check(left.wheelFrontLeft.steerAngle > left.wheelFrontRight.steerAngle && left.wheelFrontRight.steerAngle > 0.0f,
            "Car: pri zataceni doleva se vnitrni (leve) predni kolo natoci vic (Ackermann)");
        check(left.model.getIcrBL() < left.model.getIcrBR() && left.model.getIcrFL() < left.model.getIcrFR(),
            "BicycleModel: pri zataceni doleva jsou leva kola blize ICR");
        Car right;
        right.steerFrontWheels(-0.3f);
        check(-right.wheelFrontRight.steerAngle > -right.wheelFrontLeft.steerAngle && right.wheelFrontLeft.steerAngle < 0.0f,
            "Car: pri zataceni doprava se vnitrni (prave) predni kolo natoci vic");
        check(right.model.getIcrBR() < right.model.getIcrBL(), "BicycleModel: pri zataceni doprava jsou prava kola blize ICR");

        // vnitrni kolo ujede kratsi drahu, tedy se odvali o mensi uhel
        // rollAngle je zabaleny do [0, 2 pi): porovnava se pootoceni za krok
        left.speedUp(5.0f);
        const float beforeL = left.wheelBackLeft.rollAngle, beforeR = left.wheelBackRight.rollAngle;
        left.run(0.1f);
        const float turnedL = std::fabs(std::remainder(left.wheelBackLeft.rollAngle - beforeL, 2.0f * kPi));
        const float turnedR = std::fabs(std::remainder(left.wheelBackRight.rollAngle - beforeR, 2.0f * kPi));
        check(turnedL > 0.0f && turnedL < turnedR, "Car: pri zataceni doleva se zadni leve kolo odvali min nez prave");
    }

    void testWheelLerp()
    {
        CarWheel a(0.0f, 0.0f), b(0.0f, 0.0f);
        a.doRoll(-0.1f);  // zabali se na 2 pi - 0,1
        b.doRoll(0.1f);
        check(a.rollAngle > 6.0f && b.rollAngle < 0.2f, "CarWheel::doRoll: uhel drzi v [0, 2 pi) (predpoklad)");

        const CarWheel mid = Lerp(a, b, 0.5f);
        check(nearlyEqual(std::cos(mid.rollAngle), 1.0f, 1e-5f) && nearlyEqual(std::sin(mid.rollAngle), 0.0f, 1e-4f),
            "Lerp(CarWheel): otoceni pres hranici 0 / 2 pi jde po nejkratsi ceste");
        const CarWheel q = Lerp(a, b, 0.25f);
        check(nearlyEqual(std::sin(q.rollAngle), std::sin(-0.05f), 1e-4f),
            "Lerp(CarWheel): ctvrtina cesty pres hranici je -0,05 rad");
    }

    // ---- Camera ----

    // Bod ve svete -> prostor kamery. Kamera se diva po -Z, nahoru je +Y
    // (konvence LookAt), takze bod ve smeru pohledu ve vzdalenosti k je (0, 0, -k).
    Vec4 toView(const Camera& cam, const Vec4& world)
    {
        return cam.calculateViewMatrix() * world;
    }

    bool nearVec(const Vec4& v, float x, float y, float z, float eps = 1e-4f)
    {
        return nearlyEqual(v.x, x, eps) && nearlyEqual(v.y, y, eps) && nearlyEqual(v.z, z, eps);
    }

    void testCamera()
    {
        Camera cam;
        cam.lookAtFrom(Vec4(1.0f, 2.0f, 3.0f, 1.0f), Vec4(1.0f, 2.0f, 8.0f, 1.0f));
        check(nearVec(toView(cam, Vec4(1.0f, 2.0f, 8.0f, 1.0f)), 0.0f, 0.0f, -5.0f),
            "Camera::lookAtFrom: cil lezi presne ve smeru pohledu");
        check(nearVec(toView(cam, Vec4(1.0f, 3.0f, 3.0f, 1.0f)), 0.0f, 1.0f, 0.0f),
            "Camera::lookAtFrom: nahoru ze svisle osy sveta");

        // Lerp: yaw pres hranici +-pi po nejkratsi ceste (pres pi, ne pres 0)
        Camera a, b;
        a.lookAtFrom(Vec4(0.0f, 0.0f, 0.0f, 1.0f), Vec4(-std::cos(0.1f), 0.0f, std::sin(0.1f), 1.0f));   // yaw pi - 0,1
        b.lookAtFrom(Vec4(0.0f, 0.0f, 0.0f, 1.0f), Vec4(-std::cos(0.1f), 0.0f, -std::sin(0.1f), 1.0f));  // yaw -pi + 0,1
        check(nearVec(toView(Lerp(a, b, 0.5f), Vec4(-3.0f, 0.0f, 0.0f, 1.0f)), 0.0f, 0.0f, -3.0f, 1e-3f),
            "Lerp(Camera): yaw pres hranici +-pi jde po nejkratsi ceste (pohled na -X, ne na +X)");
        check(sameMtx(Lerp(a, b, 0.0f).calculateViewMatrix(), a.calculateViewMatrix(), 1e-4f)
            && sameMtx(Lerp(a, b, 1.0f).calculateViewMatrix(), b.calculateViewMatrix(), 1e-4f),
            "Lerp(Camera): t = 0 da kameru a, t = 1 kameru b");
    }

    // Smer pohledu nesmi zaviset na tom, kde ve svete kamera stoji: 35 km od pocatku
    // ma float krok 4 mm a v priblizeni na 1 stupen je videt i desetina tisiciny radianu.
    void testCameraFarFromOrigin()
    {
        constexpr float kStep = 1e-4f;      // rad, asi pet bodu obrazu pri uhlu 1 stupen
        constexpr int kSteps = 50;
        FreeLook remote;
        remote.position = Vec4(-34860.0f, 2170.0f, 28831.0f, 1.0f);
        remote.yaw = 1.0f;
        remote.pitch = 0.1f;
        FreeLook central = remote;
        central.position = Vec4(0.0f, 0.0f, 0.0f, 1.0f);

        const auto sameDirections = [](const Camera& one, const Camera& other)
        {
            const Mtx4 a = one.calculateViewMatrix();
            const Mtx4 b = other.calculateViewMatrix();
            bool same = true;
            for (int row = 0; row < 3; ++row)
            {
                for (int column = 0; column < 3; ++column)
                {
                    same = same && nearlyEqual(a.at(row, column), b.at(row, column), 1e-6f);
                }
            }
            return same;
        };

        bool turnsSame = true;
        bool blendsSame = true;
        for (int i = 0; i < kSteps; ++i)
        {
            const Camera remoteBefore = remote.camera(1.0f, 1.0f, 1000.0f);
            const Camera centralBefore = central.camera(1.0f, 1.0f, 1000.0f);
            remote.turn(kStep, kStep);
            central.turn(kStep, kStep);
            const Camera remoteAfter = remote.camera(1.0f, 1.0f, 1000.0f);
            const Camera centralAfter = central.camera(1.0f, 1.0f, 1000.0f);
            turnsSame = turnsSame && sameDirections(remoteAfter, centralAfter);
            blendsSame = blendsSame && sameDirections(Lerp(remoteBefore, remoteAfter, 0.5f), Lerp(centralBefore, centralAfter, 0.5f));
        }
        check(turnsSame, "FreeLook: smer pohledu daleko od pocatku je pri otaceni stejny jako v pocatku");
        check(blendsSame, "Lerp(Camera): smer daleko od pocatku je stejny jako v pocatku");
    }
}

namespace GLibppTests
{

    void runCarTests()
    {
        section("Jizda: BicycleModel");
        testSpeed();
        testSteer();
        testIcrAndMotion();
        testModelSlerp();

        section("Jizda: Car");
        testIcrBeam();
        testCarSlerp();
        testWheelRoll();
        testSides();
        testWheelLerp();

        section("Jizda: Camera");
        testCamera();
        testCameraFarFromOrigin();
    }

}
