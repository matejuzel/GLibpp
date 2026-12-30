#pragma once

#include "DrawConstants.h"
#include "FrameStats.h"
#include "GLApi.h"
#include "VertexProgramsGL.h"
#include "ShaderSourceGL.h"

#include <algorithm>
#include <cstdint>
#include <stdexcept>
#include <string>
#include <utility>

namespace GLibpp::Render
{

    // Statistika trojuhelniku (FrameStats.h). Odeslane scita procesor, nakreslene
    // compute shader z tychz bufferu a stejnym testem jako DIB; karta sama
    // takove cislo nema (jeji pocitadla scitaji i kousky po orezu). Bezi, jen
    // kdyz je statistika zapnuta.
    //
    // Konstruktor hazi, kdyz ovladac program neprijme. Zbytek nehazi a chyby GL
    // necha backendu.
    class TriangleCounterGL
    {
        const GLApi& api;

        VertexProgramsGL programs;
        uint32_t program = 0;      // pro prave kresleny vertex shader
        uint32_t counter = 0;      // jedno cislo uint
        uint64_t submitted = 0;    // od posledniho take / reset

    public:

        explicit TriangleCounterGL(const GLApi& api) : api(api), programs(api)
        {
            prepare(Assets::kVertexProgram<Assets::VertexTransform>);
            api.CreateBuffers(1, &counter);
            const uint32_t zero = 0;
            api.NamedBufferStorage(counter, sizeof(zero), &zero, gl::kDynamicStorageBit);
            if (const uint32_t error = api.takeError(); error != gl::kNoError)
            {
                release();
                throw std::runtime_error("OpenGL: priprava statistiky selhala, chyba " + std::to_string(error));
            }
        }

        ~TriangleCounterGL()
        {
            release();
        }

        TriangleCounterGL(const TriangleCounterGL&) = delete;
        TriangleCounterGL& operator=(const TriangleCounterGL&) = delete;

        // Pripravi pocitani pro vertex shader s kGlsl; hazi jako konstruktor.
        void prepare(const Assets::VertexProgram& shader)
        {
            programs.add(shader, [&]
            {
                return buildProgramGL(api, { { gl::kComputeShader, shaderTextGL(Assets::Glsl::TriangleCount_comp, *shader.glsl) } },
                                      (std::string("statistika, ") + shader.name).c_str());
            });
        }

        // Vertex shader (pripraveny) a uniformy dalsiho kresleni, tytez jako
        // dostane program meshe.
        void begin(const Assets::VertexProgram& shader, const float* u) noexcept
        {
            program = programs.find(shader);
            api.ProgramUniform4fv(program, 0, kMeshConstantRows, u);
        }

        // Pricte instances instanci meshe, jehoz buffery (a buffer instanci)
        // jsou navazane. Zmeni aktivni program.
        void count(int32_t indexCount, uint32_t instances) noexcept
        {
            const uint32_t triangles = uint32_t(indexCount) / 3u;
            submitted += uint64_t(triangles) * instances;
            api.UseProgram(program);
            api.BindBufferBase(gl::kShaderStorageBuffer, 5, counter);
            const uint32_t groups = (triangles + kTrianglesPerGroupGL - 1u) / kTrianglesPerGroupGL;
            api.DispatchCompute(std::min(groups, kMaxGroupsGL), instances, (groups + kMaxGroupsGL - 1u) / kMaxGroupsGL);
        }

        // Vyda a vynuluje; ceka na GPU.
        FrameStats take() noexcept
        {
            FrameStats out;
            out.trianglesSubmitted = std::exchange(submitted, 0);
            if (out.trianglesSubmitted == 0)
            {
                return out;
            }
            uint32_t drawn = 0;
            api.Barrier(gl::kBufferUpdateBarrierBit);
            api.GetNamedBufferSubData(counter, 0, sizeof(drawn), &drawn);
            out.trianglesDrawn = drawn;
            zero();
            return out;
        }

        void reset() noexcept
        {
            submitted = 0;
            api.Barrier(gl::kBufferUpdateBarrierBit);
            zero();
        }

    private:

        void zero() noexcept
        {
            const uint32_t value = 0;
            api.NamedBufferSubData(counter, 0, sizeof(value), &value);
        }

        void release() noexcept
        {
            if (counter)
            {
                api.DeleteBuffers(1, &counter);
            }
        }
    };

}
