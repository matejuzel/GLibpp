#pragma once

#include "DxilShader.h"
#include "GlslFile.h"
#include "HostDevice.h"
#include "Mtx4.h"
#include "Vec4.h"

#include <concepts>
#include <cstddef>
#include <type_traits>

namespace GLibpp::Assets
{

    // ---- vertex shader: kam se vrchol meshe dostane ----
    //
    // Pise ho engine i klient (backlog Funkce-26); material na nej ukazuje
    // popisem (Assets::Material::vertexShader, VertexProgram.h). Je to
    // BEZSTAVOVA struct:
    //
    //     struct MujShader {
    //         struct Params { ... };   // co nastavuje hra; vychozi hodnoty = bez prikazu
    //         struct Block { ... };    // konstanty pripravene pro shader
    //
    //         static Block prepare(const Params&, const Mtx4& view, const Mtx4& projection) noexcept;
    //         static GLIB_HD VertexPosition position(const VertexInput&, const VertexUniforms&, const Block&) noexcept;
    //
    //         static Vec4 sweep(const Vec4* viewCorners, const Block&) noexcept;   // nepovinne
    //
    //         static constexpr const char* kName = "muj shader";   // do hlaseni
    //         static constexpr const GlslFile* kGlsl = &Glsl::MujShader_glsl;   // nullptr = na OpenGL nepujde
    //         static constexpr const DxilVertexProgram* kHlsl = &Hlsl::MujShader_hlsl;   // nullptr = na Direct3D 12 nepujde
    //     };
    //
    // Params nastavuje DrawList::setVertexParams, i kazdy snimek jinak. Drzi se
    // jen posledni: hra, ktera strida dva shadery s parametry, je musi nastavit
    // pred kreslenim kazdeho znovu, jinak kresli ten druhy s vychozimi. prepare
    // z nich a z pohledu jednou na kresleni spocita Block (nejvys
    // kMaxVertexBlock). Kazde jeho pole musi mit 4 bajty: GLSL cte Block jako
    // floaty (cele cislo pres floatBitsToInt), mensi typ by precetl spatne a
    // prekladac to nepozna.
    //
    // position se vola jednou na vrchol; vysledek musi zaviset JEN na
    // argumentech - orezavani si ho spocita znovu a sousedni trojuhelniky se na
    // nem musi shodnout na bit, jinak vznikne prasklina. clip a view v nem musi
    // popisovat tentyz bod.
    //
    // sweep rika, kam az posun saha, aby slo vynechat objekty mimo zaber: pro
    // osm rohu obalky (ve view space) vrati vektor s v clip space takovy, ze se
    // kazdy bod obalky posune o t * s, 0 <= t <= 1. Bez sweep se objekty s timhle
    // shaderem nevynechavaji - obraz je spravne, jen pomalejsi.
    //
    // Kdo ma i v pohybu vrhat stin slunce a bodovych svetel, prida
    //     static constexpr bool kCastsShadow = true;
    // a tim slibuje, ze posun zavisi jen na poloze bodu ve svete a na Params,
    // ne na kamere: stin se kresli s pohledem svetla. Bez toho objekt stin
    // nevrha. Pasma stinu, ktera zustavaji v mape vic snimku
    // (ShadowSettings::farInterval), maji objekt v klidu, bez posunu: stin tam
    // o posun nesouhlasi s obrazem a na hranici pasem preskoci. Co lezi v klidu
    // tesne za okrajem pasma, do nej stin nevrhne, ani kdyz ho posun prisune.
    //
    // Normaly vrcholu shader nemeni: jdou jen maticemi. Plocha normala se
    // pocita z posunutych vrcholu.
    //
    // kGlsl je tyz vypocet pro OpenGL, soubor MujShader.glsl vedle hlavicky (v
    // projektu jako CustomBuild) a #include "MujShader.glsl.h"; konstanta je v
    // GLibpp::Assets::Glsl. Soubor je ASCII bez BOM a bez #version, jmeno nesmi
    // mit stejne jako shader enginu. Je v nem funkce presne s touhle hlavickou
    //     Vertex vertexPosition(vec4 p, uint instance)
    // K dispozici ma transformed(p, instance) = VertexTransform a block(i) =
    // i-tou ctverici floatu z Block. Shodu s position musi hlidat test.
    //
    // kHlsl je totez pro Direct3D 12, soubor MujShader.hlsl (taky CustomBuild) a
    // #include "MujShader.hlsl.h"; konstanta je v GLibpp::Assets::Hlsl. Funkce:
    //     Vertex vertexPosition(float4 p, uint instance)
    // Pomocne funkce jsou tytez. Preklada se uz pri sestaveni, takze chyba v
    // nem sestaveni zastavi.
    //
    // CUDA: klient prida maly soubor .cu (Backend/CUDA/VertexKernelCUDA.h).
    // Co backend neumi, ohlasi pri startu.

    // vrchol v souradnicich meshe
    struct VertexInput
    {
        float x;
        float y;
        float z;
        float w;
    };

    // Matice jednoho kresleni po radcich (Mtx4::getRawData).
    struct VertexUniforms
    {
        const float* mvp;   // projekce * view * model
        const float* mv;    // view * model
    };

    struct VertexPosition
    {
        // pred perspektivnim delenim
        float clipX;
        float clipY;
        float clipZ;
        float clipW;
        // view space (plocha normala)
        float viewX;
        float viewY;
        float viewZ;
    };

    inline constexpr size_t kMaxVertexBlock = 48;    // bajtu Block
    inline constexpr size_t kMaxVertexParams = 64;   // bajtu Params

    template <typename S>
    concept VertexShader = requires(const VertexInput& in, const VertexUniforms& uni, const typename S::Params& params,
                                    const typename S::Block& block, const Mtx4& m)
    {
        { S::prepare(params, m, m) } noexcept -> std::same_as<typename S::Block>;
        { S::position(in, uni, block) } noexcept -> std::same_as<VertexPosition>;
        { S::kName } -> std::convertible_to<const char*>;
        { S::kGlsl } -> std::convertible_to<const GlslFile*>;
        { S::kHlsl } -> std::convertible_to<const DxilVertexProgram*>;
    }
        && std::is_default_constructible_v<typename S::Params>
        && std::is_trivially_copyable_v<typename S::Params> && sizeof(typename S::Params) <= kMaxVertexParams
        && std::is_trivially_copyable_v<typename S::Block> && sizeof(typename S::Block) <= kMaxVertexBlock
        && alignof(typename S::Block) <= alignof(float);

}
