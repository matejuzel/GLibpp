#pragma once

#include "GlslFile.h"
#include "VertexShader.h"
#include "VertexTransform.h"

#include <cstddef>
#include <cstring>
#include <type_traits>

namespace GLibpp::Assets
{

    // Hodnota Shader::Block, jak ji nesou ti, kdo shader neznaji.
    struct VertexBlock
    {
        float data[kMaxVertexBlock / sizeof(float)] = {};
    };

    // Popis vertex shaderu pro ty, kdo jeho typ neznaji: material, draw list a
    // backend. Vznika prekladem, jeden na shader (kVertexProgram nize); jeho
    // adresa je zaroven identita shaderu. Klic davky ho porovnava, backend si
    // k nemu pri startu pripravi svou verzi (GuardedBackend::vertexShaderRegister).
    struct VertexProgram
    {
        const char* name;
        const GlslFile* glsl;   // nullptr = shader verzi pro OpenGL nema
        const DxilVertexProgram* hlsl; // nullptr = nema verzi pro Direct3D 12

        // meni polohu? false jen u VertexTransform
        bool moves;

        // vrha objekt stin, i kdyz se hybe? (Shader::kCastsShadow)
        bool castsShadow;

        // posouva se ve stinu i v pasmech, ktera zustavaji v mape vic snimku? (Shader::kSteady)
        bool steady;

        // smi se povrch s nim posouvat? (Shader::kDisplaceable, Material::displacement)
        bool displaceable;

        // params = bajty Shader::Params, nullptr = vychozi. view je vzdy ze souradnic sveta,
        // i kdyz se kresli od jineho pocatku (Render::DrawList::setOrigin) - posun v nem ma
        // presnost floatu, staci na faze a vzdalenosti, ne na polohu vrcholu.
        VertexBlock (*prepare)(const void* params, const Mtx4& view, const Mtx4& projection) noexcept;

        // Polohy count vrcholu. Jeden neprimy skok na volani, uvnitr je shader
        // inlinovany - volat po vetsich usecich.
        void (*positions)(const VertexStream& in, size_t count, const VertexUniforms& uni, const VertexBlock& block,
            VertexPosition* out) noexcept;

        // Shader::sweep; nullptr = neni znamo, kam posun saha
        Vec4 (*sweep)(const Vec4* viewCorners, const VertexBlock& block) noexcept;
    };

    namespace detail
    {

        template <VertexShader S>
        typename S::Block vertexBlockAs(const VertexBlock& block) noexcept
        {
            typename S::Block typed;
            std::memcpy(&typed, block.data, sizeof(typed));
            return typed;
        }

        template <VertexShader S>
        VertexBlock prepareVertexBlock(const void* params, const Mtx4& view, const Mtx4& projection) noexcept
        {
            typename S::Params typedParams{};
            if (params)
            {
                std::memcpy(&typedParams, params, sizeof(typedParams));
            }
            const typename S::Block typed = S::prepare(typedParams, view, projection);
            VertexBlock block;
            std::memcpy(block.data, &typed, sizeof(typed));
            return block;
        }

        template <VertexShader S>
        void vertexPositions(const VertexStream& in, size_t count, const VertexUniforms& uni, const VertexBlock& block,
            VertexPosition* out) noexcept
        {
            const typename S::Block typed = vertexBlockAs<S>(block);
            for (size_t i = 0; i < count; ++i)
            {
                out[i] = S::position(in.at(i), uni, typed);
            }
        }

        template <VertexShader S>
        Vec4 vertexSweep(const Vec4* viewCorners, const VertexBlock& block) noexcept
        {
            return S::sweep(viewCorners, vertexBlockAs<S>(block));
        }

        template <VertexShader S>
        constexpr bool vertexCastsShadow() noexcept
        {
            if constexpr (requires { S::kCastsShadow; })
            {
                return S::kCastsShadow;
            }
            else
            {
                return std::is_same_v<S, VertexTransform>;
            }
        }

        template <VertexShader S>
        constexpr bool vertexSteady() noexcept
        {
            if constexpr (requires { S::kSteady; })
            {
                return S::kSteady;
            }
            else
            {
                return std::is_same_v<S, VertexTransform>;
            }
        }

        template <VertexShader S>
        constexpr bool vertexDisplaceable() noexcept
        {
            if constexpr (requires { S::kDisplaceable; })
            {
                return S::kDisplaceable;
            }
            else
            {
                return std::is_same_v<S, VertexTransform>;
            }
        }

        template <VertexShader S>
        constexpr auto vertexSweepOf() noexcept -> decltype(VertexProgram::sweep)
        {
            if constexpr (requires { &S::sweep; })
            {
                return &vertexSweep<S>;
            }
            else
            {
                return nullptr;
            }
        }

    }

    // Popis shaderu S; tataz adresa v celem programu.
    template <VertexShader S>
    inline constexpr VertexProgram kVertexProgram{
        .name = S::kName,
        .glsl = S::kGlsl,
        .hlsl = S::kHlsl,
        .moves = !std::is_same_v<S, VertexTransform>,
        .castsShadow = detail::vertexCastsShadow<S>(),
        .steady = detail::vertexSteady<S>(),
        .displaceable = detail::vertexDisplaceable<S>(),
        .prepare = &detail::prepareVertexBlock<S>,
        .positions = &detail::vertexPositions<S>,
        .sweep = detail::vertexSweepOf<S>(),
    };

}
