#pragma once

#include "Color.h"
#include "DeviceContext.h"
#include "DeviceTargetGL.h"
#include "FragmentShaderId.h"
#include "GLApi.h"
#include "MeshGL.h"
#include "Mtx4.h"
#include "ShaderSourceGL.h"
#include "VertexShaderId.h"
#include "Viewport.h"

#include <algorithm>
#include <cassert>
#include <cstdint>
#include <cstring>
#include <stdexcept>
#include <string>
#include <utility>

namespace GLibpp::Render {

    // Kresleni backendu OpenGL: programy, stav a uniformy. Handly nezna -
    // dostane hotove targety a mesh (jako GeometryPipelineDIB).
    //
    // Obraz ma radek 0 nahore (glClipControl), takze se pri cteni neprevraci.
    // Viewport hry neorezava (kontrakt Viewport): glViewport je vzdy cely
    // target a posun do obdelniku dela shader.
    //
    // Bez hloubky se geometrie za far rovinou orizne (DIB ji nakresli); drat je
    // siroky pixel, ale smi lezet o pixel jinde nez na DIB.
    //
    // Konstruktor hazi, kdyz ovladac program neprelozi. Kresleni nehazi a
    // nealokuje; chyby GL cte zarizeni jednou za snimek.
    class GeometryPipelineGL
    {
        const GLApi& api;

        uint32_t meshProgram = 0;
        uint32_t axisProgram = 0;
        uint32_t vertexArray = 0;     // prazdny; core profil bez nej nekresli
        uint32_t framebuffer = 0;     // barva a hloubka, do kterych se prave kresli
        uint32_t attachedColor = 0;   // textury v nem; 0 = zadna
        uint32_t attachedDepth = 0;

    public:

        explicit GeometryPipelineGL(const GLApi& api) : api(api)
        {
            try {
                // norma dovoluje i nulu
                int64_t vertexBuffers = 0;
                api.GetInteger64v(gl::kMaxVertexShaderStorageBlocks, &vertexBuffers);
                if (vertexBuffers < 2) throw std::runtime_error("OpenGL: ovladac neumi cist buffery ve vertex shaderu");

                meshProgram = buildProgram(kMeshVertexShaderGL, "mesh");
                axisProgram = buildProgram(kAxisVertexShaderGL, "osy");
                api.CreateVertexArrays(1, &vertexArray);
                api.CreateFramebuffers(1, &framebuffer);
                api.NamedFramebufferDrawBuffer(framebuffer, gl::kColorAttachment0);

                // stav, ktery se dal nemeni
                api.Disable(gl::kDither);   // vychozi je zapnute; barva ma vyjit presne
                api.ClipControl(gl::kUpperLeft, gl::kNegativeOneToOne);
                api.DepthFunc(gl::kLess);
                api.BindVertexArray(vertexArray);

                if (const uint32_t error = api.takeError(); error != gl::kNoError)
                    throw std::runtime_error("OpenGL: priprava kresleni selhala, chyba " + std::to_string(error));
            }
            catch (...) { release(); throw; }
        }

        ~GeometryPipelineGL() { release(); }

        GeometryPipelineGL(const GeometryPipelineGL&) = delete;
        GeometryPipelineGL& operator=(const GeometryPipelineGL&) = delete;

        // Nektery target zanikl: jeho textura uz neplati a ovladac jeji cislo
        // muze dat jine. Volat po kazde zmene rozmeru.
        void forgetTargets() noexcept { attachedColor = attachedDepth = 0; }

        // depth nullptr = bez testu hloubky, v poradi prikazu; jinak musi mit
        // rozmer color. Drateny model hloubku ignoruje.
        void drawMesh(const DeviceContext& ctx, const DeviceTargetGL& color, const DeviceTargetGL* depth,
                      const MeshGL& mesh, const Mtx4& transform, const Core::Color& tint, bool wired) noexcept
        {
            assert(!depth || (depth->descriptor.width == color.descriptor.width && depth->descriptor.height == color.descriptor.height));
            if (mesh.indexCount == 0) return;
            bindTargets(color, wired ? nullptr : depth);

            float u[kMeshUniformCountGL][4] = {};
            std::memcpy(u[0], ctx.getModelViewProjection(transform).getRawData(), 16 * sizeof(float));
            std::memcpy(u[4], ctx.getModelView(transform).getRawData(), 16 * sizeof(float));
            viewportToTarget(ctx.getViewport(), color, u[8]);
            ctx.lightDirectionView(u[9][0], u[9][1], u[9][2]);
            u[9][3] = ctx.lightAmbient;
            set(u[10], float(tint.r), float(tint.g), float(tint.b), float(tint.a));
            if (ctx.vertexShader == Assets::VertexShaderId::EarthCurvature) {
                const Geometry::EarthCurvature e = ctx.earthCurvature();
                set(u[11], e.upX, e.upY, e.upZ, e.bend);
                set(u[12], e.clipUpX, e.clipUpY, e.clipUpZ, e.clipUpW);
            }
            u[13][0] = isLit(ctx.fragmentShader) ? 1.0f : 0.0f;
            u[13][1] = wired ? 1.0f : 0.0f;

            api.ProgramUniform4fv(meshProgram, 0, kMeshUniformCountGL, u[0]);
            api.UseProgram(meshProgram);
            api.BindBufferBase(gl::kShaderStorageBuffer, 0, mesh.positions);
            api.BindBufferBase(gl::kShaderStorageBuffer, 1, mesh.indices);
            if (wired) api.PolygonMode(gl::kFrontAndBack, gl::kLine);
            api.DrawArrays(gl::kTriangles, 0, mesh.indexCount);
            if (wired) api.PolygonMode(gl::kFrontAndBack, gl::kFill);
        }

        // Osy X, Y, Z (cervena, zelena, modra) delky 1; bez hloubky, orezane viewportem.
        void drawAxis(const DeviceContext& ctx, const DeviceTargetGL& color, const Mtx4& transform) noexcept
        {
            bindTargets(color, nullptr);

            float u[kAxisUniformCountGL][4];
            std::memcpy(u[0], ctx.getModelViewProjection(transform).getRawData(), 16 * sizeof(float));
            const Viewport area = ctx.getViewport();
            viewportToTarget(area, color, u[4]);

            // obdelnik viewportu uvnitr targetu
            const int64_t width = color.descriptor.width, height = color.descriptor.height;
            const int64_t left = std::min<int64_t>(area.x, width), top = std::min<int64_t>(area.y, height);
            const int64_t right = std::min<int64_t>(int64_t(area.x) + area.width, width);
            const int64_t bottom = std::min<int64_t>(int64_t(area.y) + area.height, height);

            api.ProgramUniform4fv(axisProgram, 0, kAxisUniformCountGL, u[0]);
            api.UseProgram(axisProgram);
            api.Enable(gl::kScissorTest);
            api.Scissor(int32_t(left), int32_t(top), int32_t(right - left), int32_t(bottom - top));
            api.DrawArrays(gl::kLines, 0, 6);
            api.Disable(gl::kScissorTest);   // clear by se jinak orezal taky
        }

    private:

        // Co shader udela bez textury. Textury, hladke osvetleni a UvDebug
        // prijdou v dalsi etape; zatim je to barva instance, osvetlena plose
        // tam, kde shader svetlo pouziva.
        static constexpr bool isLit(Assets::FragmentShaderId id) noexcept
        {
            using Id = Assets::FragmentShaderId;
            return id == Id::Lambert || id == Id::TexturedLit || id == Id::SmoothLambert;
        }

        static void set(float (&row)[4], float x, float y, float z, float w) noexcept
        {
            row[0] = x; row[1] = y; row[2] = z; row[3] = w;
        }

        // NDC viewportu -> NDC celeho targetu: meritko x, y a posun x, y
        static void viewportToTarget(const Viewport& v, const DeviceTargetGL& target, float (&out)[4]) noexcept
        {
            const float width = float(target.descriptor.width), height = float(target.descriptor.height);
            out[0] = float(v.width) / width;
            out[1] = float(v.height) / height;
            out[2] = (2.0f * float(v.x) + float(v.width)) / width - 1.0f;
            out[3] = 1.0f - (2.0f * float(v.y) + float(v.height)) / height;   // y viewportu roste dolu
        }

        void bindTargets(const DeviceTargetGL& color, const DeviceTargetGL* depth) noexcept
        {
            if (attachedColor != color.texture)
                api.NamedFramebufferTexture(framebuffer, gl::kColorAttachment0, attachedColor = color.texture, 0);

            // Bez hloubky se odpoji: jina velikost by zmensila oblast kresleni.
            const uint32_t depthTexture = depth ? depth->texture : 0;
            if (attachedDepth != depthTexture || depthTexture == 0)
                api.NamedFramebufferTexture(framebuffer, gl::kDepthAttachment, attachedDepth = depthTexture, 0);

            api.BindFramebuffer(gl::kDrawFramebuffer, framebuffer);
            api.Viewport(0, 0, int32_t(color.descriptor.width), int32_t(color.descriptor.height));
            if (depth) api.Enable(gl::kDepthTest); else api.Disable(gl::kDepthTest);
        }

        uint32_t buildProgram(const char* vertexSource, const char* name) const
        {
            const uint32_t program = api.CreateProgram();
            std::string log;
            for (const auto& [kind, source] : { std::pair{ gl::kVertexShader, vertexSource },
                                                std::pair{ gl::kFragmentShader, kColorFragmentShaderGL } })
            {
                const uint32_t shader = api.CreateShader(kind);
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

        void release() noexcept
        {
            if (framebuffer) api.DeleteFramebuffers(1, &framebuffer);
            if (vertexArray) api.DeleteVertexArrays(1, &vertexArray);
            if (axisProgram) api.DeleteProgram(axisProgram);
            if (meshProgram) api.DeleteProgram(meshProgram);
        }
    };

}
