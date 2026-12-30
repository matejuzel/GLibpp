#pragma once

#include <cstdint>

namespace GLibpp::Assets
{

    // Identita fragment shaderu - backend-agnosticka, stejna filozofie jako
    // mesh handly: engine zna jen identitu, backend rozhoduje, co znamena
    // (DIB: ukazatel na instanciaci rasterizacni smycky, budouci GL: program).
    //
    // Vedome enum, ne StableRegistry::Handle: shadery jsou KOD - mnozina
    // uzavrena v compile time bez zivotniho cyklu (neni co registrovat ani
    // rusit, generace by lhala). Enum + static_assert na Count dava uz pri
    // prekladu garanci, ze kazde id ma implementaci (viz kFragmentDispatch
    // v RasterizerDIB). Handle system se shadery potka az o vrstvu vys:
    // Material (Material.h) = DATA (id shaderu + textura + priznaky) v registru
    // - proto je identita shaderu tady u assetu a ne ve vykreslovani.
    enum class FragmentShaderId : uint8_t
    {
        Solid,    // passthrough - zakladni barva instance
        Lambert,  // ploche Lambertovo stinovani (vychozi vzhled dema)
        UvDebug,  // vizualizace normalizovanych souradnic obrazovky (r = u, g = v)
        Textured, // nearest vzorkovani bindnute textury na perspektivnich UV
        TexturedBilinear, // bilinearni filtr urovne 0 (4 tapy)
        TexturedAniso,    // anizotropni filtr: vyber RIP-map urovne + bilinearne
        TexturedLit,      // anizotropni filtr NASOBENY Lambertem (zem/teren)
        SmoothLambert,    // Lambert nad normalou interpolovanou mezi vrcholy (obla telesa)
        TexturedLitColored, // TexturedLit nasobeny barvou vrcholu; alfa = textura x vrchol (vrstvy terenu)
        Count     // pocet - neni to shader
    };

    // Cte shader normaly vrcholu (MeshData::normals)? Backend je jinak
    // netransformuje.
    constexpr bool usesVertexNormals(FragmentShaderId id) noexcept
    {
        return id == FragmentShaderId::SmoothLambert;
    }

    // Pouzije shader normalovou mapu materialu (Material::normalMap)? Jen ty,
    // ktere pocitaji se svetlem.
    constexpr bool usesNormalMap(FragmentShaderId id) noexcept
    {
        return id == FragmentShaderId::Lambert || id == FragmentShaderId::SmoothLambert
            || id == FragmentShaderId::TexturedLit || id == FragmentShaderId::TexturedLitColored;
    }

    // Cte shader barvy vrcholu (MeshData::colors)? Backend je jinak
    // shaderu nepredava.
    constexpr bool usesVertexColors(FragmentShaderId id) noexcept
    {
        return id == FragmentShaderId::TexturedLitColored;
    }

}
