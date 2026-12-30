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

        // params = bajty Shader::Params, nullptr = vychozi
        VertexBlock (*prepare)(const void* params, const Mtx4& view, const Mtx4& projection) noexcept;

        // Polohy count vrcholu. Jeden neprimy skok na volani, uvnitr je shader
        // inlinovany - volat po vetsich usecich.
        void (*positions)(const Vec4* in, size_t count, const VertexUniforms& uni, const VertexBlock& block, VertexPosition* out) noexcept;

        // Shader::sweep; nullptr = neni znamo, kam posun saha
        Vec4 (*sweep)(const Vec4* viewCorners, const VertexBlock& block) noexcept;
    };

    namespace detail
    {

        template <VertexShader S>
        typename S::Block vertexBlockAs(const VertexBlock& block) noexcept
        {
            typename S::Block b;
            std::memcpy(&b, block.data, sizeof(b));
            return b;
        }

        template <VertexShader S>
        VertexBlock prepareVertexBlock(const void* params, const Mtx4& view, const Mtx4& projection) noexcept
        {
            typename S::Params p{};
            if (params)
            {
                std::memcpy(&p, params, sizeof(p));
            }
            const typename S::Block b = S::prepare(p, view, projection);
            VertexBlock out;
            std::memcpy(out.data, &b, sizeof(b));
            return out;
        }

        template <VertexShader S>
        void vertexPositions(const Vec4* in, size_t count, const VertexUniforms& uni, const VertexBlock& block, VertexPosition* out) noexcept
        {
            const typename S::Block b = vertexBlockAs<S>(block);
            for (size_t i = 0; i < count; ++i)
            {
                out[i] = S::position({ in[i].x, in[i].y, in[i].z, in[i].w }, uni, b);
            }
        }

        template <VertexShader S>
        Vec4 vertexSweep(const Vec4* viewCorners, const VertexBlock& block) noexcept
        {
            return S::sweep(viewCorners, vertexBlockAs<S>(block));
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
        S::kName, S::kGlsl, S::kHlsl, !std::is_same_v<S, VertexTransform>,
        &detail::prepareVertexBlock<S>, &detail::vertexPositions<S>, detail::vertexSweepOf<S>()
    };

}
