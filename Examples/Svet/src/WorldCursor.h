#pragma once

// Prostorovy kurzor: misto a natoceni ve svete, kam se vkladaji modely
// (backlog Funkce-87).
//
// Po zapnuti lezi na povrchu uprostred obrazu. Jakmile s nim hrac pohne,
// zustane na miste a posouva se klavesami; Enter ho zase pusti za pohledem.

#include <algorithm>
#include <cmath>
#include <optional>

#include "CollisionWorld.h"
#include "DrawCommand.h"
#include "Keyboard.h"
#include "Keymap.h"
#include "Mathematics.h"
#include "MeshFactory.h"
#include "MeshInstance.h"
#include "Mtx4.h"
#include "ResourceManager.h"
#include "SphereMotion.h"
#include "Vec4.h"

struct WorldCursor
{
    bool shown = false;
    bool follows = true;    // lezi tam, kam se kamera diva; jinak drzi misto
    Vec4 position{ 0.0f, 0.0f, 0.0f, 1.0f };
    float yaw = 0.0f;       // stupne, kolem svisle osy
    float pitch = 0.0f;     // stupne, kolem osy X uz natoceneho kurzoru
    float roll = 0.0f;      // stupne, kolem osy Z uz natoceneho kurzoru

    friend WorldCursor Lerp(const WorldCursor& a, const WorldCursor& b, float t)
    {
        if (!a.shown)
        {
            return b;   // prave zapnuty nema odkud prijet
        }
        WorldCursor result = b;
        result.position = Lerp(a.position, b.position, t);
        result.yaw = a.yaw + (b.yaw - a.yaw) * t;
        result.pitch = a.pitch + (b.pitch - a.pitch) * t;
        result.roll = a.roll + (b.roll - a.roll) * t;
        return result;
    }

    // z prostoru vkladaneho modelu do sveta
    Mtx4 place() const
    {
        return Mtx4::Translation(position.x, position.y, position.z)
            * Mtx4::RotationY(GLibpp::Math::deg2rad(yaw))
            * Mtx4::RotationX(GLibpp::Math::deg2rad(pitch))
            * Mtx4::RotationZ(GLibpp::Math::deg2rad(roll));
    }

    // Jeden krok logiky. eye, ahead, right = kamera; ahead a right jednotkove.
    void update(const GLibpp::Input::Keyboard& keys, const GLibpp::Physics::CollisionWorld& solid,
                const Vec4& eye, const Vec4& ahead, const Vec4& right, float dt)
    {
        using GLibpp::Input::KeyMap;
        if (!shown)
        {
            return;
        }
        if (keys.wasPressed(KeyMap::KEY_ENTER) || keys.wasPressed(KeyMap::KEY_NUM5))
        {
            follows = !follows;
        }

        // numericky blok se zapnutym NumLockem ma vlastni klavesy, bez nej hlasi sipky
        const float sideways = axis(keys, KeyMap::KEY_LEFT, KeyMap::KEY_NUM4, KeyMap::KEY_RIGHT, KeyMap::KEY_NUM6);
        const float away = axis(keys, KeyMap::KEY_DOWN, KeyMap::KEY_NUM2, KeyMap::KEY_UP, KeyMap::KEY_NUM8);
        const float up = axis(keys, KeyMap::KEY_PAGE_DOWN, KeyMap::KEY_NUM3, KeyMap::KEY_PAGE_UP, KeyMap::KEY_NUM9);
        const float turn = axis(keys, KeyMap::KEY_NUM7, KeyMap::KEY_NUM7, KeyMap::KEY_NUM1, KeyMap::KEY_NUM1);
        float pace = 1.0f;
        if (keys.isDown(KeyMap::KEY_SHIFT))
        {
            pace = 4.0f;
        }
        else if (keys.isDown(KeyMap::KEY_CTRL))
        {
            pace = 0.2f;
        }

        yaw += turn * kTurnSpeed * pace * dt;
        if (keys.isDown(KeyMap::KEY_R))
        {
            const float angle = kTurnSpeed * pace * dt;
            yaw += sideways * angle;
            pitch -= away * angle;
            roll += up * angle;
        }
        else if (sideways != 0.0f || away != 0.0f || up != 0.0f)
        {
            follows = false;
            const Vec4 forward(right.z, 0.0f, -right.x, 0.0f);   // vodorovne od kamery
            const float distance = kMoveSpeed * pace * dt;
            position = position + (right * sideways + forward * away + Vec4(0.0f, up, 0.0f, 0.0f)) * distance;
            position.w = 1.0f;
        }

        aim(solid, eye, ahead);
    }

    // Kurzor, ktery jede za pohledem, presune tam, kam se kamera diva.
    void aim(const GLibpp::Physics::CollisionWorld& solid, const Vec4& eye, const Vec4& ahead)
    {
        if (follows)
        {
            position = aimedPlace(solid, eye, ahead);
        }
    }

private:

    static constexpr float kMoveSpeed = 1.5f;    // m/s
    static constexpr float kTurnSpeed = 90.0f;   // stupnu za sekundu
    static constexpr float kReach = 200.0f;      // m, dal se povrch nehleda
    static constexpr float kInAir = 10.0f;       // m pred kamerou, kdyz se diva do prazdna

    // -1, 0 nebo 1; kazdy smer ma dve klavesy
    static float axis(const GLibpp::Input::Keyboard& keys,
                      GLibpp::Input::KeyMap negative, GLibpp::Input::KeyMap negativeToo,
                      GLibpp::Input::KeyMap positive, GLibpp::Input::KeyMap positiveToo)
    {
        const float plus = keys.isDown(positive) || keys.isDown(positiveToo) ? 1.0f : 0.0f;
        const float minus = keys.isDown(negative) || keys.isDown(negativeToo) ? 1.0f : 0.0f;
        return plus - minus;
    }

    static Vec4 aimedPlace(const GLibpp::Physics::CollisionWorld& solid, const Vec4& eye, const Vec4& ahead)
    {
        const std::optional<GLibpp::Physics::SweepHit> hit = GLibpp::Physics::sweepSphere(solid, 0.0f, eye, ahead * kReach);
        Vec4 place = eye + ahead * (hit ? hit->fraction * kReach : kInAir);
        place.w = 1.0f;
        return place;
    }
};

// Jak kurzor vypada: osy (X cervena, Y zelena, Z modra) a kulicka v pocatku,
// zblizka i zdalky stejne velke.
class WorldCursorLook
{
public:

    static constexpr size_t kCommands = 2;

    void setup(GLibpp::Assets::ResourceManager& resources)
    {
        m_center.mesh = resources.meshRegister(GLibpp::Geometry::MeshFactory::CreateIcosphere(1.0f, 2));
        m_center.color = GLibpp::Core::Color(255, 210, 60);
        m_center.material = resources.materialRegister({ .shader = GLibpp::Assets::FragmentShaderId::Solid });
    }

    // Az po svete: osy jsou videt i skrz nej.
    void draw(GLibpp::Render::DrawList& out, const WorldCursor& cursor, const Vec4& eye) const
    {
        if (!cursor.shown)
        {
            return;
        }
        const Vec4 offset = cursor.position - eye;
        const float distance = std::max(0.5f, std::sqrt(offset.x * offset.x + offset.y * offset.y + offset.z * offset.z));
        const float center = 0.008f * distance;
        const float axes = 0.12f * distance;
        out.drawMesh(cursor.place() * Mtx4::Scaling(center), m_center);
        out.drawAxis(cursor.place() * Mtx4::Scaling(axes));
    }

private:

    GLibpp::Assets::MeshInstance m_center;
};
