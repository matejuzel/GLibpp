#pragma once

#include "IModelLoader.h"
#include "ObjLoader.h"
#include "GlmeshLoader.h"
#include <memory>
#include <stdexcept>
#include <string>
#include <vector>

namespace GLibpp::Assets {

	// Vstupni bod nacitani modelu: drzi registrovane loadery a podle pripony
	// souboru vybira ten spravny; novy format = nova implementace IModelLoader
	// + registerLoader() (nebo pridani mezi vestavene v konstruktoru).
	//
	// Vestavene jsou dva: ObjLoader (.obj) a GlmeshLoader (.glmesh). Kontrakt
	// formatu (UV, orientace, co je chyba) je u nich.
	//
	// Vlakna: nema sdileny stav krome seznamu loaderu - load() smi volat
	// kdokoli, kdo importer vlastni; registerLoader soubezne s load ne.
	// Pouziva se v Game::setup (nacitani je pomale, za behu se nevola).
	class ModelImporter {
	public:

		// importer s obema vestavenymi loadery; pri nedostatku pameti vyhodi
		ModelImporter()
		{
			// vestavene loadery
			loaders.push_back(std::make_unique<ObjLoader>());
			loaders.push_back(std::make_unique<GlmeshLoader>());
		}

		// Prida loader na KONEC seznamu. Loadery se zkousi v poradi
		// registrace a vyhrava prvni, ktery priponu umi - vestavene jsou
		// prvni, takze novy loader vestaveny format (.obj, .glmesh) nenahradi.
		// nullptr je chyba volajiciho (load by ho dereferencoval).
		void registerLoader(std::unique_ptr<IModelLoader> loader)
		{
			loaders.push_back(std::move(loader));
		}

		// Nacte model ze souboru (cesta v UTF-8). Loader vybira podle pripony od posledni
		// tecky v poslednim useku cesty, bez ohledu na velikost pismen
		// (".OBJ" = ".obj"). Nepodporovana nebo chybejici pripona vyhodi
		// std::runtime_error se jmenem souboru; chyby cteni a formatu hlasi
		// vybrany loader taky vyjimkou (selhani prostredi pri startu).
		ModelData load(const std::string& path) const
		{
			std::string ext = lowercaseExtension(path);
			for (const auto& loader : loaders) {
				if (loader->supportsExtension(ext)) {
					return loader->load(path);
				}
			}
			throw std::runtime_error("ModelImporter: nepodporovany format '" + ext + "': " + path);
		}

	private:

		// pripona od posledni tecky vcetne, ASCII lowercase (napr. ".obj"); bez pripony = ""
		static std::string lowercaseExtension(const std::string& path)
		{
			size_t dot = path.find_last_of('.');
			size_t sep = path.find_last_of("/\\");
			// tecka pred poslednim oddelovacem cesty neni pripona (napr. "data.v2/model")
			if (dot == std::string::npos || (sep != std::string::npos && dot < sep)) return {};

			std::string ext = path.substr(dot);
			for (char& c : ext) {
				if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
			}
			return ext;
		}

		std::vector<std::unique_ptr<IModelLoader>> loaders;
	};

}
