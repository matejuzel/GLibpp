#pragma once

#include "Mtx4.h"
#include "SceneDescription.h"
#include "SceneReader.h"

#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace GLibpp::Assets
{

    // Zapis sceny (format viz SceneDescription.h). Sklada se text, na disk ho da az
    // writeSceneFile. Nic se neprepisuje cele: ze stavajici sceny se vymeni jen to,
    // co se zmenilo.

    // Rozlozi matici na polohu, uhly a meritko. nullopt = tak zapsat nejde
    // (zkoseni, zrcadleni, nulove meritko); objekt pak dostane "matrix".
    std::optional<SceneTransform> sceneTransformOf(const Mtx4& matrix);

    // Text jednoho objektu na jeden radek: model, umisteni, svetlo a
    // "static": false (objekt, ktery program vlozil, smi za behu i odebrat).
    std::string sceneObjectText(std::string_view model, const Mtx4& transform, const std::optional<SceneLight>& light);

    // Scena "name" pro ulozeni: objects = texty objektu, ktere smi program menit
    // (SceneObject::source nebo sceneObjectText).
    //  - scene.editable (potrebuje scene.document): text sceny s vymenenym jmenem, startem a objekty; objekty
    //    bez "static": false v ni zustanou, i komentare a vsechno nezname.
    //    Objekt se "static": false, ktery v objects neni, ze sceny zmizi.
    //    Jen komentar mezi polozkami "objects" se ztrati, seznam se sklada znovu
    //  - jinak nova scena, ktera tu puvodni vklada (include)
    std::string sceneTextWith(const SceneDescription& scene, std::string_view name, const SceneStart& start,
        const std::vector<std::string>& objects);

    // Zapise text do souboru pres docasny soubor vedle, takze pri selhani zustane
    // puvodni. false = nejde zapsat (ohlaseno); nic nevyhazuje.
    bool writeSceneFile(const std::filesystem::path& file, std::string_view text) noexcept;

}
