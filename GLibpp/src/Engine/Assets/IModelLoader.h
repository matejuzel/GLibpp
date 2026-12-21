#pragma once

#include "Mesh.h"
#include <string>
#include <string_view>
#include <vector>

namespace GLibpp::Assets {

	// vysledek nacteni modelu - dnes jen geometrie; pozdeji sem pribudou
	// materialy (.mtl), submeshe/usemtl range apod.
	struct ModelData {
		Geometry::Mesh mesh;
	};

	// jediny friend Meshe za vsechny loadery - novy format uz Mesh.h needituje;
	// loader si naparsuje lokalni buffery a tady je presune do Meshe (zadne kopie)
	struct MeshAccess {
		static Geometry::Mesh Create(std::vector<Vec4>&& positions, std::vector<uint32_t>&& indices)
		{
			Geometry::Mesh msh;
			msh.vertexBuffer = std::move(positions);
			msh.indexBuffer = std::move(indices);
			return msh;
		}

		// s UV: uvs je prokladane [u0, v0, u1, v1, ...], 2 hodnoty na vrchol
		// (konvence Mesh::uvBuffer: v = 0 je horni radek textury)
		static Geometry::Mesh Create(std::vector<Vec4>&& positions, std::vector<uint32_t>&& indices, std::vector<float>&& uvs)
		{
			Geometry::Mesh msh = Create(std::move(positions), std::move(indices));
			msh.uvBuffer = std::move(uvs);
			return msh;
		}
	};

	// spolecne rozhrani loaderu modelu; implementace registruje ModelImporter,
	// ktery podle pripony souboru vybira spravny loader
	// (virtualy jsou tady v poradku - loading bezi jen v setup fazi, ne v hot path)
	class IModelLoader {
	public:
		virtual ~IModelLoader() = default;

		// umi loader danou priponu? (vcetne tecky, lowercase - napr. ".obj")
		virtual bool supportsExtension(std::string_view ext) const = 0;

		// nacte model ze souboru; cesta je v UTF-8 (jako vsude v enginu, viz
		// ImageLoaderWin32::Load); chyby hlasi std::runtime_error
		virtual ModelData load(const std::string& path) const = 0;
	};

}
