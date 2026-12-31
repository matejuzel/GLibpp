#pragma once

#include "Json.h"
#include "Mtx4.h"
#include "SceneDescription.h"

#include <filesystem>
#include <initializer_list>
#include <string_view>

namespace GLibpp::Assets
{

    // Precte scenu i se vsim, co vklada (format viz SceneDescription.h). Chyba =
    // std::runtime_error se souborem a radkem: neplatny JSON, novejsi verze, cislo
    // mimo meze, odkaz na material, model nebo rodice, ktery neni.
    SceneDescription readScene(const std::filesystem::path& file);

    // "light" objektu; i pro klienty, kteri maji svetlo ve vlastni casti
    SceneLight readSceneLight(const Core::JsonValue& value);

    // Poloha, uhly ve stupnich a meritko -> matice do sveta (poradi viz SceneDescription.h).
    struct SceneTransform
    {
        float position[3] = { 0.0f, 0.0f, 0.0f };
        float rotation[3] = { 0.0f, 0.0f, 0.0f };   // kolem X, Y, Z
        float scale[3] = { 1.0f, 1.0f, 1.0f };

        Mtx4 matrix() const;
    };

    // Ohlasi do Core::Log cleny objektu, ktere nejsou mezi known, kazdy jednou a s
    // radkem: preklep se tak neztrati. where = ceho cleny to jsou.
    void warnUnknownMembers(const Core::JsonValue& object, std::string_view where,
        std::initializer_list<std::string_view> known);

    // Totez pro casti sceny a slozky objektu, ktere nezna ani engine, ani klient.
    void warnUnknownSections(const SceneDescription& scene, std::initializer_list<std::string_view> knownSections,
        std::initializer_list<std::string_view> knownComponents);

}
