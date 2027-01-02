#pragma once

// Jak se na scenu divat na zacatku (backlog Funkce-94): kamera, rychlost letu a
// dosahy, ktere zalezi na velikosti sveta. Nepovinna cast sceny "view":
//
//   "view": { "fov": 60, "near": 5, "far": 200000, "speed": 150,
//             "shadowRange": 10000, "shadowSoftness": 0, "shadowReach": 12000,
//             "displacementRange": 600, "displacementDetail": 0.3, "originStep": 1024 }
//
// Metry, stupne a m/s. Co chybi, plati podle vychozich hodnot prohlizece; prepinac na
// prikazove radce ma prednost a konzole vsechno krome shadowReach meni za behu.
// shadowReach = jak daleko pred zaberem smerem ke slunci jeste neco vrha stin: hora 2
// km nad udolim pri slunci 10 stupnu 12 km.
// originStep = po kolika metrech se pocatek kresleni posouva za kamerou, 0 = stoji v nule.

#include <optional>

#include "Json.h"
#include "SceneReader.h"

struct SceneView
{
    static constexpr const char* kSection = "view";
    static constexpr float kNarrowestView = 0.1f;   // stupne
    static constexpr float kWidestView = 150.0f;
    static constexpr float kLongestOriginStep = 10000.0f;   // m
    static constexpr float kFarthestPlane = 600000.0f;   // m, nejvetsi vzdalena rovina
    static constexpr float kFastest = 20000.0f;   // m/s, zakladni rychlost letu i kurzoru

    std::optional<float> fov;
    std::optional<float> nearPlane;
    std::optional<float> farPlane;
    std::optional<float> speed;
    std::optional<float> shadowRange;
    std::optional<float> shadowSoftness;
    std::optional<float> shadowReach;
    std::optional<float> displacementRange;
    std::optional<float> displacementDetail;
    std::optional<float> originStep;

    static SceneView read(const GLibpp::Core::JsonValue& section)
    {
        GLibpp::Assets::warnUnknownMembers(section, kSection, { "fov", "near", "far", "speed", "shadowRange",
            "shadowSoftness", "shadowReach", "displacementRange", "displacementDetail", "originStep" });
        const auto between = [&section](const char* name, float lowest, float highest)
        {
            const GLibpp::Core::JsonValue value = section.find(name);
            return value ? std::optional<float>(value.realIn(lowest, highest)) : std::nullopt;
        };
        return SceneView{
            .fov = between("fov", kNarrowestView, kWidestView),
            .nearPlane = between("near", 0.02f, 9.0f),
            .farPlane = between("far", 10.0f, kFarthestPlane),
            .speed = between("speed", 1.0f, kFastest),
            .shadowRange = between("shadowRange", 0.0f, 15000.0f),
            .shadowSoftness = between("shadowSoftness", 0.0f, 8.0f),
            .shadowReach = between("shadowReach", 1.0f, 100000.0f),
            .displacementRange = between("displacementRange", 1.0f, 3000.0f),
            .displacementDetail = between("displacementDetail", 0.02f, 10.0f),
            .originStep = between("originStep", 0.0f, kLongestOriginStep),
        };
    }
};
