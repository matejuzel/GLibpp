#pragma once

#include "Font.h"
#include "ModelImporter.h"
#include "NormalMap.h"
#include "ResourceHandles.h"
#include "ResourceManager.h"
#include "TextureData.h"
#include "Utf8Path.h"

#include <cmath>
#include <filesystem>
#include <functional>
#include <map>
#include <stdexcept>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

namespace GLibpp::Assets
{

    // Nacitani assetu ze souboru (backlog Registr-5): hra rekne cestu a
    // dostane handle. Jeden vstup pro modely i textury; vybira loader, hleda
    // slozku s daty a tentyz soubor nacte jen jednou.
    //
    // Vytvari ho hostitel a hra ho dostane v Game::setup (SetupContext::assets).
    // Plati jen behem setup a jen na vlakne logiky: registruje do
    // ResourceManageru, ktery se potom zmrazi. Obsah streamovanych textur
    // nenacita (to dela Render::TextureStreaming za behu) - hra si tu jen
    // vyzada jejich cestu (path) a zjisti, zda soubor existuje (exists).
    //
    // Cesty jsou v UTF-8. Relativni se vztahuji ke korenu assetu (setRoot),
    // absolutni plati tak, jak jsou.
    //
    // Handle znamena "asset je zaregistrovany", ne "data uz jsou v backendu".
    //
    // Selhani prostredi (slozka nebo soubor chybi, spatny format) hlasi
    // std::runtime_error s celou cestou; nic se pri tom nezaregistruje a dalsi
    // pokus o tentyz soubor ho cte znovu.
    class AssetLoader
    {
    public:

        // dekoder obrazku (cesta v UTF-8 -> data); dodava ho hostitel, aby
        // assety nezavisely na platforme. Selhani hlasi vyjimkou s cestou.
        using ImageLoad = std::function<TextureData(const std::string& path)>;

        // vykresleni systemoveho pisma, dodava ho hostitel ze stejneho duvodu.
        // Pismo, ktere v systemu neni, hlasi vyjimkou.
        using FontLoad = std::function<FontData(const FontRequest& request)>;

        // searchDirectories: kde findDirectory hleda relativni slozku, v tomto
        // poradi (viz defaultSearchDirectories). Prvni z nich je korenem,
        // dokud hra nezavola setRoot; bez nich pracovni slozka procesu.
        AssetLoader(ResourceManager& resources, ImageLoad imageLoad,
            std::vector<std::filesystem::path> searchDirectories, FontLoad fontLoad = {})
            : m_resources(resources)
            , m_imageLoad(std::move(imageLoad))
            , m_fontLoad(std::move(fontLoad))
            , m_searchDirectories(std::move(searchDirectories))
        {
            if (!m_searchDirectories.empty())
            {
                m_root = m_searchDirectories.front();
            }
        }

        AssetLoader(const AssetLoader&) = delete;
        AssetLoader& operator=(const AssetLoader&) = delete;

        // Kde hledat slozku s daty: pracovni slozka, jeji nadrazena (Visual
        // Studio spousti demo ze slozky projektu), slozka exe a tri nad ni
        // (exe lezi v <repo>/x64/<konfigurace>/). Prazdna slozka exe = jen
        // pracovni a jeji nadrazena. Jen sklada cesty, na disk nesaha.
        static std::vector<std::filesystem::path> defaultSearchDirectories(
            const std::filesystem::path& workingDirectory, const std::filesystem::path& executableDirectory)
        {
            std::vector<std::filesystem::path> directories{ workingDirectory };
            const auto add = [&directories](const std::filesystem::path& directory)
            {
                for (const auto& known : directories)
                {
                    if (known == directory)
                    {
                        return;
                    }
                }
                directories.push_back(directory);
            };
            add(workingDirectory.parent_path());
            std::filesystem::path directory = executableDirectory;
            for (int level = 0; level < 4 && !directory.empty(); ++level)
            {
                add(directory);
                directory = directory.parent_path();   // koren disku vrati sam sebe
            }
            return directories;
        }

        // Najde slozku s daty: prvni z prohledavanych slozek, ve ktere je
        // directory a v ni soubor marker (relativne k directory; podle nej se
        // pozna, ze jde o spravna data, ne o jinou slozku tehoz jmena).
        // Prazdny marker = staci, ze slozka existuje. Absolutni directory se
        // jen overi. Vraci celou cestu v UTF-8; nenalezena = std::runtime_error
        // se vsemi misty, kde se hledalo.
        std::string findDirectory(std::string_view directory, std::string_view marker) const
        {
            const std::filesystem::path wanted = Core::pathFromUtf8(directory);
            const std::filesystem::path markerPath = Core::pathFromUtf8(marker);

            std::vector<std::filesystem::path> candidates;
            if (wanted.is_absolute() || m_searchDirectories.empty())
            {
                candidates.push_back(wanted);
            }
            else
            {
                for (const auto& base : m_searchDirectories)
                {
                    candidates.push_back(base / wanted);
                }
            }

            std::string searched;
            for (const auto& candidate : candidates)
            {
                std::error_code ignored;   // nedostupna slozka = nenalezena
                const bool found = marker.empty()
                    ? std::filesystem::is_directory(candidate, ignored)
                    : std::filesystem::is_regular_file(candidate / markerPath, ignored);
                const std::string text = Core::pathToUtf8(candidate.lexically_normal());
                if (found)
                {
                    return text;
                }
                searched += "\n  " + text;
            }
            std::string what = "nenalezena slozka s daty '" + std::string(directory) + "'";
            if (!marker.empty())
            {
                what += " se souborem '" + std::string(marker) + "'";
            }
            throw std::runtime_error(what + "; hledalo se v:" + searched);
        }

        // Nastavi koren assetu na slozku, kterou najde findDirectory (stejne
        // parametry i selhani; pri selhani koren zustane puvodni). Uz vydane
        // handly plati dal.
        void setRoot(std::string_view directory, std::string_view marker)
        {
            m_root = Core::pathFromUtf8(findDirectory(directory, marker));
        }

        // Cela cesta k souboru assetu v UTF-8, at existuje, nebo ne.
        std::string path(std::string_view file) const
        {
            return Core::pathToUtf8(resolve(file));
        }

        // Je tam soubor (ne slozka)?
        bool exists(std::string_view file) const
        {
            std::error_code ignored;
            return std::filesystem::is_regular_file(resolve(file), ignored);
        }

        // Mesh ze souboru modelu (.obj, .glmesh - viz ModelImporter). Tentyz
        // soubor vraci tentyz handle, takze zmena meshe pres
        // ResourceManager::meshGetDynamic se projevi u vsech, kdo ho pouzivaji.
        MeshHandle mesh(std::string_view file)
        {
            const auto isValid = [this](MeshHandle h) { return m_resources.meshIsValid(h); };
            const auto load = [this](const std::string& path)
            {
                return m_resources.meshRegister(m_importer.load(path).mesh);
            };
            return cached(m_meshes, resolve(file), isValid, load);
        }

        // Textura z obrazku (formaty podle dekoderu hostitele: JPEG, PNG, BMP).
        // Tentyz soubor vraci tentyz handle; spolecny je tedy i ladici odstin
        // (ResourceManager::textureSetDebugTint).
        TextureHandle texture(std::string_view file)
        {
            const auto isValid = [this](TextureHandle h) { return m_resources.textureIsValid(h); };
            const auto load = [this](const std::string& path)
            {
                return m_resources.textureRegister(m_imageLoad(path));
            };
            return cached(m_textures, resolve(file), isValid, load);
        }

        // Normalova mapa z obrazku vysek (normalMapFromHeight). Tentyz soubor
        // se stejnou hloubkou vraci tentyz handle.
        TextureHandle normalMapFromHeight(std::string_view file, float depth)
        {
            if (!std::isfinite(depth))
            {
                return m_resources.textureRegister(TextureData{});   // ohlasi se jako neplatna textura
            }
            const auto isValid = [this](TextureHandle h) { return m_resources.textureIsValid(h); };
            const auto load = [this, depth](const std::string& path)
            {
                return m_resources.textureRegister(Assets::normalMapFromHeight(m_imageLoad(path), depth));
            };
            return cached(m_normalMaps[depth], resolve(file), isValid, load);
        }

        // Pismo ze systemu pro DrawList::drawText. Stejny pozadavek vraci tentyz
        // ukazatel; plati po celou dobu behu. Kdyz pismo v systemu neni,
        // vyhodi std::runtime_error s jeho jmenem.
        const Font* font(const FontRequest& request)
        {
            for (const LoadedFont& known : m_fonts)
            {
                if (known.request == request)
                {
                    return known.font;
                }
            }
            if (!m_fontLoad)
            {
                throw std::runtime_error("pismo '" + request.family + "' neni cim nacist (AssetLoader bez FontLoad)");
            }
            const Font* const loaded = m_resources.fontRegister(m_fontLoad(request));
            if (loaded)
            {
                m_fonts.push_back(LoadedFont{ request, loaded });
            }
            return loaded;
        }

    private:

        struct LoadedFont
        {
            FontRequest request;
            const Font* font;
        };

        // Klic cache: cesta bez "." a ".." a s jednotnymi oddelovaci. Velikost
        // pismen nesjednocuje - "Tex.jpg" a "tex.jpg" se nactou zvlast (jen
        // zbytecna kopie, ne chyba).
        std::filesystem::path resolve(std::string_view file) const
        {
            return (m_root / Core::pathFromUtf8(file)).lexically_normal();
        }

        template <typename HandleT, typename IsValid, typename Load>
        static HandleT cached(std::map<std::filesystem::path, HandleT>& cache, const std::filesystem::path& path,
                              IsValid&& isValid, Load&& load)
        {
            const auto known = cache.find(path);
            if (known != cache.end())
            {
                return known->second;
            }
            const HandleT handle = load(Core::pathToUtf8(path));
            if (isValid(handle))
            {
                cache.insert_or_assign(path, handle);
            }
            return handle;
        }

        ResourceManager& m_resources;
        ImageLoad m_imageLoad;
        FontLoad m_fontLoad;
        std::vector<std::filesystem::path> m_searchDirectories;
        std::filesystem::path m_root;
        ModelImporter m_importer;
        std::map<std::filesystem::path, MeshHandle> m_meshes;
        std::map<std::filesystem::path, TextureHandle> m_textures;
        std::vector<LoadedFont> m_fonts;   // je jich par, hleda se prochazenim
        std::map<float, std::map<std::filesystem::path, TextureHandle>> m_normalMaps;   // podle hloubky
    };

}
