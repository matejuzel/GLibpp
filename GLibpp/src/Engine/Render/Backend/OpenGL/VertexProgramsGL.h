#pragma once

#include "GLApi.h"
#include "ShaderSourceGL.h"
#include "VertexProgram.h"

#include <cstdint>
#include <initializer_list>
#include <stdexcept>
#include <string>
#include <vector>

namespace GLibpp::Render
{

    struct ShaderStageGL
    {
        uint32_t kind;        // gl::kVertexShader, ...
        ShaderTextGL source;
    };

    // Prelozi a sestavi program. Kdyz ho ovladac neprijme, vyhodi vyjimku s
    // jeho zpravou (se jmenem souboru a radkem) a nic nezustane. name = jmeno do hlaseni.
    inline uint32_t buildProgramGL(const GLApi& api, std::initializer_list<ShaderStageGL> stages, const char* name)
    {
        const uint32_t program = api.CreateProgram();
        std::string log;
        for (const ShaderStageGL& stage : stages)
        {
            const uint32_t shader = api.CreateShader(stage.kind);
            const char* source = stage.source.text.c_str();
            api.ShaderSource(shader, 1, &source, nullptr);
            api.CompileShader(shader);
            int32_t compiled = 0;
            api.GetShaderiv(shader, gl::kCompileStatus, &compiled);
            if (!compiled && log.empty())
            {
                char text[1024] = {};
                api.GetShaderInfoLog(shader, sizeof(text), nullptr, text);
                log = "preklad: " + shaderLogWithFilesGL(text, stage.source.files);
            }
            api.AttachShader(program, shader);
            api.DeleteShader(shader);   // zanikne s programem
        }
        api.LinkProgram(program);
        int32_t linked = 0;
        api.GetProgramiv(program, gl::kLinkStatus, &linked);
        if (linked)
        {
            return program;
        }

        if (log.empty())
        {
            char text[512] = {};
            api.GetProgramInfoLog(program, sizeof(text), nullptr, text);
            log = std::string("sestaveni: ") + text;
        }
        api.DeleteProgram(program);
        throw std::runtime_error(std::string("OpenGL: shader '") + name + "' ovladac neprijal, " + log);
    }

    // Programy, ktere se lisi jen vertex shaderem materialu. Je jich par, hleda
    // se prochazenim. Programy vlastni.
    class VertexProgramsGL
    {
        struct Entry
        {
            const Assets::VertexProgram* shader;
            uint32_t program;
        };

        const GLApi& api;
        std::vector<Entry> entries;

    public:

        explicit VertexProgramsGL(const GLApi& api) noexcept : api(api) {}

        ~VertexProgramsGL()
        {
            for (const Entry& e : entries)
            {
                api.DeleteProgram(e.program);
            }
        }

        VertexProgramsGL(const VertexProgramsGL&) = delete;
        VertexProgramsGL& operator=(const VertexProgramsGL&) = delete;

        // 0 = nepripraveny
        uint32_t find(const Assets::VertexProgram& shader) const noexcept
        {
            for (const Entry& e : entries)
            {
                if (e.shader == &shader)
                {
                    return e.program;
                }
            }
            return 0;
        }

        // build() vrati novy program nebo hodi; pak se nezmeni nic
        template <typename Build>
        void add(const Assets::VertexProgram& shader, Build&& build)
        {
            if (find(shader) != 0)
            {
                return;
            }
            entries.reserve(entries.size() + 1);
            entries.push_back({ &shader, build() });
        }
    };

}
