#pragma once

#include "DrawCommand.h"
#include "MeshData.h"
#include "NormalMap.h"
#include "ResourceManager.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <utility>

// Vlneni horkeho vzduchu nad plameny (backlog Funkce-70).
//
// Nad kazdym mihotavym svetlem stoji neviditelny sloupec otoceny ke kamere. Sam
// barvu nema, engine podle jeho normalove mapy jen rozvlni obraz za nim
// (Material::distortion); mapa ve dvou vrstvach jede nahoru jako teply vzduch. Jen OpenGL a
// Direct3D 12.
class HeatHaze
{
    using MeshData = GLibpp::Geometry::MeshData;
    using TextureData = GLibpp::Assets::TextureData;

public:

    static constexpr float kReach = 25.0f;   // m, dal uz neni videt

    static constexpr float kStrongest = 5.0f;   // nejvetsi nasobek sily (= kLevels)

    void setup(GLibpp::Assets::ResourceManager& resources)
    {
        GLibpp::Assets::Material air{
            .shader = GLibpp::Assets::FragmentShaderId::TexturedLitColored,
            .blend = true,
            .normalMap = resources.textureRegister(ripples()),
            .secondNormalScale = kSecondScale,
            .secondNormalMotion = { .scrollU = kSecondDrift, .scrollV = kSecondRise },
            .distortion = kShift,
            .nearFadeStart = 1.2f,
            .nearFadeEnd = 0.4f,
            .motion = { .scrollV = kRiseSpeed },
        };
        // v ruce je plamen porad tesne u kamery, tam se ztracet nesmi
        GLibpp::Assets::Material airInHand = air;
        airInHand.nearFadeStart = 0.0f;
        airInHand.nearFadeEnd = 0.0f;
        const GLibpp::Assets::MeshHandle mesh = resources.meshRegister(column());
        for (size_t i = 0; i < kLevels; ++i)
        {
            air.distortion = kShift * float(i + 1);
            m_columns[i].mesh = mesh;
            m_columns[i].material = resources.materialRegister(air);
            airInHand.distortion = air.distortion * kHandScale;
            m_handColumns[i].mesh = mesh;
            m_handColumns[i].material = resources.materialRegister(airInHand);
        }
    }

    // phase = o kolik sekund je vlneni tohoto plamene napred, at se nevlni
    // vsechny stejne (MeshInstance::motionPhase).
    // Jeden sloupec nad plamenem; kreslit az po vsem ostatnim, vsechny po sobe
    // (sdili pak jednu kopii obrazu). Daleko a za zady se nekresli nic.
    // strength = nasobek sily, 0 az kStrongest.
    void draw(GLibpp::Render::DrawList& out, const Vec4& flame, const Vec4& eye, const Vec4& ahead, float phase, float strength) const
    {
        const float x = flame.x - eye.x;
        const float y = flame.y - eye.y;
        const float z = flame.z - eye.z;
        const float distance = std::sqrt(x * x + y * y + z * z);
        const float along = x * ahead.x + y * ahead.y + z * ahead.z;
        if (distance >= kReach || along < -kHeight)
        {
            return;
        }
        const float fading = std::min(1.0f, 2.0f - 2.0f * distance / kReach);   // od pulky dosahu slabne
        GLibpp::Assets::MeshInstance instance = columnOf(m_columns, strength, fading);
        instance.motionPhase = phase;
        out.drawMesh(facing(flame, eye, 1.0f), instance);
    }

    // Mensi sloupec nad plamenem pochodne v ruce; patri k ostatnim, hned za ne.
    void drawInHand(GLibpp::Render::DrawList& out, const Vec4& flame, const Vec4& eye, float strength) const
    {
        out.drawMesh(facing(flame, eye, kHandScale), columnOf(m_handColumns, strength, 1.0f));
    }

private:

    static constexpr float kWidth = 1.0f;         // m
    static constexpr float kHeight = 2.4f;        // m, vys uz by vlneni nebylo poznat
    static constexpr float kBelowFlame = 0.2f;    // o kolik zacina pod stredem plamene
    static constexpr float kOnset = 0.35f;        // m, na teto vysce vlneni naroste do plne sily
    static constexpr float kCooling = 1.0f;       // m, na teto vysce zbude asi tretina sily, na dvojnasobku dve setiny
    static constexpr float kShift = 0.0275f;      // m, posun obrazu pri nejvetsim sklonu mapy
    static constexpr float kRiseSpeed = 0.55f;    // opakovani mapy za sekundu
    static constexpr float kTilesPerMeter = 0.9f;

    // Druha, hustsi vrstva stoupa rychleji (0,85 m/s proti 0,6) a trochu do
    // strany: vlnky se prelevaji a opakovani neni poznat.
    static constexpr float kSecondScale = 1.7f;
    static constexpr float kSecondRise = 1.3f;
    static constexpr float kSecondDrift = 0.12f;
    static constexpr float kHandScale = 0.42f;    // jako model pochodne v ruce

    // Silu drzi material a ten se za behu nemeni: je jich proto pet s nasobkem
    // 1 az kStrongest a zbytek doladi alfa instance.
    static constexpr size_t kLevels = 5;
    using Columns = std::array<GLibpp::Assets::MeshInstance, kLevels>;

    static GLibpp::Assets::MeshInstance columnOf(const Columns& columns, float strength, float fading)
    {
        const float level = std::clamp(std::ceil(strength), 1.0f, float(kLevels));
        GLibpp::Assets::MeshInstance instance = columns[size_t(level) - 1];
        const float opacity = std::clamp(strength / level, 0.0f, 1.0f) * fading;
        instance.color = GLibpp::Core::Color(255, 255, 255, static_cast<uint8_t>(255.0f * opacity));
        return instance;
    }

    // Sloupec nad plamenem, svisly a celem ke kamere.
    static Mtx4 facing(const Vec4& flame, const Vec4& eye, float scale)
    {
        const float turn = std::atan2(eye.x - flame.x, eye.z - flame.z);
        return Mtx4::Translation(flame.x, flame.y - kBelowFlame * scale, flame.z)
            * Mtx4::RotationY(turn)
            * Mtx4::Scaling(scale, scale, scale);
    }

    // Svisly obdelnik ve stredu dole. Alfa vrcholu = sila vlneni: ke krajum
    // plynule mizi, tesne nad plamenem je plna a s vyskou rychle slabne, jak
    // vzduch chladne (kCooling).
    static MeshData column()
    {
        constexpr uint32_t kAcross = 8;
        constexpr uint32_t kUp = 24;
        MeshData mesh;
        for (uint32_t row = 0; row <= kUp; ++row)
        {
            const float up = float(row) / float(kUp);
            const float height = up * kHeight;
            const float onset = smooth(height / kOnset);
            const float cooled = height / kCooling;
            const float cooling = std::exp(-cooled * cooled);
            const float rise = onset * cooling;
            for (uint32_t i = 0; i <= kAcross; ++i)
            {
                const float side = 2.0f * float(i) / float(kAcross) - 1.0f;   // -1 az 1
                const float x = 0.5f * kWidth * side;
                const float y = height;
                mesh.positions.push_back(Vec4(x, y, 0.0f, 1.0f));
                mesh.uvs.push_back(x * kTilesPerMeter);
                mesh.uvs.push_back(-y * kTilesPerMeter);
                const float strength = rise * smooth(1.0f - std::fabs(side));
                mesh.colors.push_back(static_cast<uint32_t>(255.0f * strength + 0.5f) << 24 | 0xFFFFFFu);
            }
        }
        for (uint32_t row = 0; row < kUp; ++row)
        {
            for (uint32_t i = 0; i < kAcross; ++i)
            {
                const uint32_t a = row * (kAcross + 1) + i;
                const uint32_t b = a + 1;
                const uint32_t c = b + kAcross + 1;
                const uint32_t d = a + kAcross + 1;
                for (const uint32_t index : { a, b, c, c, d, a })
                {
                    mesh.indices.push_back(index);
                }
            }
        }
        return mesh;
    }

    // Nahodne vlnky, ktere na krajich navazuji.
    static TextureData ripples()
    {
        constexpr uint32_t kSize = 128;
        constexpr float kTwoPi = 6.2831853f;
        // kolikrat se vlna vejde vodorovne a svisle, a kde zacina
        struct Wave
        {
            float across;
            float down;
            float start;
        };
        constexpr std::array<Wave, 7> kWaves{ {
            { 1.0f, 2.0f, 0.3f },
            { -2.0f, 1.0f, 1.9f },
            { 2.0f, 3.0f, 4.1f },
            { -3.0f, 2.0f, 2.6f },
            { 3.0f, -4.0f, 5.2f },
            { 4.0f, 3.0f, 0.9f },
            { -1.0f, 5.0f, 3.7f },
        } };
        TextureData height;
        height.width = kSize;
        height.height = kSize;
        for (uint32_t y = 0; y < kSize; ++y)
        {
            for (uint32_t x = 0; x < kSize; ++x)
            {
                float sum = 0.0f;
                for (const Wave& wave : kWaves)
                {
                    const float turns = (wave.across * float(x) + wave.down * float(y)) / float(kSize);
                    sum += std::sin(kTwoPi * turns + wave.start);
                }
                const float level = std::clamp(0.5f + 0.5f * sum / float(kWaves.size()), 0.0f, 1.0f);
                const uint32_t gray = static_cast<uint32_t>(255.0f * level + 0.5f);
                height.pixels.push_back(0xFF000000u | gray << 16 | gray << 8 | gray);
            }
        }
        constexpr float kDepth = 0.12f;
        return GLibpp::Assets::normalMapFromHeight(height, kDepth);
    }

    static float smooth(float t)
    {
        const float clamped = std::clamp(t, 0.0f, 1.0f);
        return clamped * clamped * (3.0f - 2.0f * clamped);
    }

    Columns m_columns;
    Columns m_handColumns;
};
