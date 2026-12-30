#pragma once

#include "MeshData.h"
#include <string>
#include <string_view>
#include <vector>

namespace GLibpp::Assets
{

    // vysledek nacteni modelu - dnes jen geometrie; pozdeji sem pribudou
    // materialy (.mtl), submeshe/usemtl range apod.
    struct ModelData
    {
        Geometry::MeshData mesh;
    };

    // spolecne rozhrani loaderu modelu; implementace registruje ModelImporter,
    // ktery podle pripony souboru vybira spravny loader
    // (virtualy jsou tady v poradku - loading bezi jen v setup fazi, ne v hot path)
    class IModelLoader
    {
    public:
        virtual ~IModelLoader() = default;

        // umi loader danou priponu? (vcetne tecky, lowercase - napr. ".obj")
        virtual bool supportsExtension(std::string_view ext) const = 0;

        // nacte model ze souboru; cesta je v UTF-8 (jako vsude v enginu, viz
        // ImageLoaderWin32::Load); chyby hlasi std::runtime_error
        virtual ModelData load(const std::string& path) const = 0;
    };

}
