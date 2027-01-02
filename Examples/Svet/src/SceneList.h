#pragma once

// Sceny, ktere jde nacist prikazem import (Funkce-95). Nabidka vznikne sama:
// kazda slozka v data/ a o uroven hloub, ve ktere lezi scena.json, pod jmenem te slozky.
// Dalsi, treba data na jinem disku, prida soubor data/sceny.txt (neni v gitu); na radku
//   tatry = E:/data/tatry_podrobne
//   risen = data/risen/risen_svet/scena_teselace.json
// tedy slozka, nebo primo soubor sceny. Radek s # je poznamka.

#include <algorithm>
#include <cstddef>
#include <filesystem>
#include <fstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <system_error>
#include <vector>

#include "AssetLoader.h"
#include "Log.h"
#include "Utf8Path.h"

namespace SceneList
{

    namespace Assets = GLibpp::Assets;
    namespace Core = GLibpp::Core;

    // slozka a jmeno souboru bez pripony, jako --data a --scene
    struct Place
    {
        std::string folder;
        std::string scene;

        bool operator==(const Place&) const = default;
    };

    struct Entry
    {
        std::string name;
        Place place;
    };

    inline constexpr const char* kUsualScene = "scena";
    inline constexpr const char* kFolder = "data";
    inline constexpr const char* kListFile = "sceny.txt";

    // text = slozka, nebo soubor .json; jestli existuje, neresi
    inline Place placeOf(const std::string& text)
    {
        const std::filesystem::path path = Core::pathFromUtf8(text);
        if (path.extension() == ".json")
        {
            return { .folder = Core::pathToUtf8(path.parent_path()), .scene = Core::pathToUtf8(path.stem()) };
        }
        return { .folder = text, .scene = kUsualScene };
    }

    namespace detail
    {

        inline std::string trimmed(const std::string& text)
        {
            constexpr std::string_view kSpaces = " \t\r";
            const size_t first = text.find_first_not_of(kSpaces);
            if (first == std::string::npos)
            {
                return {};
            }
            return text.substr(first, text.find_last_not_of(kSpaces) - first + 1);
        }

        inline void addListed(const std::filesystem::path& file, std::vector<Entry>& scenes)
        {
            std::ifstream lines(file);
            std::string line;
            while (std::getline(lines, line))
            {
                if (line.starts_with("\xEF\xBB\xBF"))   // znacka UTF-8 z Poznamkoveho bloku
                {
                    line.erase(0, 3);
                }
                line = trimmed(line);
                if (line.empty() || line.starts_with('#'))
                {
                    continue;
                }
                const size_t equals = line.find('=');
                const std::string name = trimmed(line.substr(0, equals));
                const std::string path = equals == std::string::npos ? std::string() : trimmed(line.substr(equals + 1));
                if (name.empty() || path.empty())
                {
                    Core::Log::warning("Svet: v %s ma byt na radku jmeno = slozka, je tam: %s", kListFile, line.c_str());
                    continue;
                }
                scenes.push_back({ .name = name, .place = placeOf(path) });
            }
        }

        // Je slozka v seznamu uz pod jinym jmenem? Relativni se vztahuji k base.
        inline bool isListed(const std::vector<Entry>& scenes, const std::filesystem::path& folder, const std::filesystem::path& base)
        {
            return std::any_of(scenes.begin(), scenes.end(), [&folder, &base](const Entry& entry)
            {
                std::error_code ignored;
                return entry.place.scene == kUsualScene
                    && std::filesystem::equivalent(base / Core::pathFromUtf8(entry.place.folder), folder, ignored);
            });
        }

        inline void addFound(const std::filesystem::path& folder, int deeper, const std::filesystem::path& base, std::vector<Entry>& scenes)
        {
            std::error_code error;
            std::filesystem::directory_iterator items(folder, std::filesystem::directory_options::skip_permission_denied, error);
            const std::filesystem::directory_iterator end;
            while (!error && items != end)
            {
                const std::filesystem::path path = items->path();
                std::error_code ignored;
                if (items->is_directory(ignored))
                {
                    const bool hasScene = std::filesystem::exists(path / (std::string(kUsualScene) + ".json"), ignored);
                    if (hasScene && !isListed(scenes, path, base))
                    {
                        scenes.push_back({
                            .name = Core::pathToUtf8(path.filename()),
                            .place = { .folder = Core::pathToUtf8(path), .scene = kUsualScene },
                        });
                    }
                    if (deeper > 0)
                    {
                        addFound(path, deeper - 1, base, scenes);
                    }
                }
                items.increment(error);
            }
        }
    }

    // Serazene podle jmena, kazda scena i jmeno jednou; prednost ma sceny.txt. Kdyz data/ neni, prazdne.
    inline std::vector<Entry> find(const Assets::AssetLoader& assets)
    {
        std::vector<Entry> scenes;
        std::filesystem::path folder;
        try
        {
            folder = Core::pathFromUtf8(assets.findDirectory(kFolder, ""));
        }
        catch (const std::runtime_error&)
        {
            return scenes;
        }
        detail::addListed(folder / kListFile, scenes);
        detail::addFound(folder, 1, folder.parent_path(), scenes);
        std::stable_sort(scenes.begin(), scenes.end(), [](const Entry& a, const Entry& b) { return a.name < b.name; });
        const auto sameName = [](const Entry& a, const Entry& b) { return a.name == b.name; };
        scenes.erase(std::unique(scenes.begin(), scenes.end(), sameName), scenes.end());
        return scenes;
    }

}
