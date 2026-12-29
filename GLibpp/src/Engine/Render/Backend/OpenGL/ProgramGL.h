#pragma once

#include "GLApi.h"

#include <cstdint>
#include <initializer_list>
#include <stdexcept>
#include <string>

namespace GLibpp::Render {

    struct ShaderStageGL {
        uint32_t kind;        // gl::kVertexShader, ...
        std::string source;
    };

    // Prelozi a sestavi program. Kdyz ho ovladac neprijme, vyhodi vyjimku s
    // jeho zpravou a nic nezustane. name = jmeno do hlaseni.
    inline uint32_t buildProgramGL(const GLApi& api, std::initializer_list<ShaderStageGL> stages, const char* name)
    {
        const uint32_t program = api.CreateProgram();
        std::string log;
        for (const ShaderStageGL& stage : stages)
        {
            const uint32_t shader = api.CreateShader(stage.kind);
            const char* source = stage.source.c_str();
            api.ShaderSource(shader, 1, &source, nullptr);
            api.CompileShader(shader);
            int32_t compiled = 0;
            api.GetShaderiv(shader, gl::kCompileStatus, &compiled);
            if (!compiled && log.empty()) {
                char text[512] = {};
                api.GetShaderInfoLog(shader, sizeof(text), nullptr, text);
                log = std::string("preklad: ") + text;
            }
            api.AttachShader(program, shader);
            api.DeleteShader(shader);   // zanikne s programem
        }
        api.LinkProgram(program);
        int32_t linked = 0;
        api.GetProgramiv(program, gl::kLinkStatus, &linked);
        if (linked) return program;

        if (log.empty()) {
            char text[512] = {};
            api.GetProgramInfoLog(program, sizeof(text), nullptr, text);
            log = std::string("sestaveni: ") + text;
        }
        api.DeleteProgram(program);
        throw std::runtime_error(std::string("OpenGL: shader '") + name + "' ovladac neprijal, " + log);
    }

}
