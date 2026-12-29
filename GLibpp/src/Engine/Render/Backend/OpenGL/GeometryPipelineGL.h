#pragma once

#include "Color.h"
#include "Contract.h"
#include "DrawingState.h"
#include "RenderTargetGL.h"
#include "Fog.h"
#include "GLApi.h"
#include "Log.h"
#include "MeshDrawItem.h"
#include "MeshGL.h"
#include "Mtx4.h"
#include "VertexProgramsGL.h"
#include "ShaderSourceGL.h"
#include "TriangleCounterGL.h"
#include "VertexProgram.h"
#include "Viewport.h"

#include <algorithm>
#include <cassert>
#include <cstdint>
#include <cstring>
#include <stdexcept>
#include <string>
#include <vector>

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

        VertexProgramsGL meshPrograms;   // jeden na vertex shader
        bool missingShaderReported = false;   // hlasi se jednou
        uint32_t axisProgram = 0;
        uint32_t depthGrayProgram = 0;
        uint32_t instanceBuffer = 0;
        uint32_t vertexArray = 0;     // prazdny; core profil bez nej nekresli
        uint32_t framebuffer = 0;     // barva a hloubka, do kterych se prave kresli
        uint32_t attachedColor = 0;   // textury v nem; 0 = zadna
        uint32_t attachedDepth = 0;

        // struct Instance v Shaders/MeshGeometry.glsl
        struct Instance { float mvp[16]; float modelView[16]; float color[4]; };
        static_assert(sizeof(Instance) == 36 * sizeof(float));
        static constexpr uint32_t kInstancesPerDraw = 256;   // delsi davka se rozdeli
        std::vector<Instance> instances;                     // priprava pro buffer; pevna delka

    public:

        explicit GeometryPipelineGL(const GLApi& api) : api(api), meshPrograms(api), instances(kInstancesPerDraw)
        {
            try {
                // norma dovoluje i nulu
                int64_t vertexBuffers = 0;
                api.GetInteger64v(gl::kMaxVertexShaderStorageBlocks, &vertexBuffers);
                if (vertexBuffers < 5) throw std::runtime_error("OpenGL: ovladac neumi ve vertex shaderu cist dost bufferu");

                prepare(Assets::kVertexProgram<Assets::VertexTransform>);
                axisProgram = buildProgramGL(api, { { gl::kVertexShader, shaderTextGL(Assets::Glsl::Axis_vert) }, { gl::kFragmentShader, shaderTextGL(Assets::Glsl::Axis_frag) } }, "osy");
                depthGrayProgram = buildProgramGL(api, { { gl::kVertexShader, shaderTextGL(Assets::Glsl::Fullscreen_vert) }, { gl::kFragmentShader, shaderTextGL(Assets::Glsl::DepthGray_frag) } }, "hloubka");
                api.CreateBuffers(1, &instanceBuffer);
                api.NamedBufferStorage(instanceBuffer, int64_t(kInstancesPerDraw * sizeof(Instance)), nullptr, gl::kDynamicStorageBit);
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

        // Pripravi program pro vertex shader; kdyz verzi pro OpenGL nema nebo ji
        // ovladac neprijme, vyhodi vyjimku. Znovu pro tentyz nic nedela.
        void prepare(const Assets::VertexProgram& shader)
        {
            if (!shader.glsl) throw std::runtime_error(std::string("OpenGL: vertex shader '") + shader.name + "' nema verzi v GLSL");
            meshPrograms.add(shader, [&] {
                return buildProgramGL(api, { { gl::kVertexShader, shaderTextGL(Assets::Glsl::Mesh_vert, *shader.glsl) },
                                             { gl::kFragmentShader, shaderTextGL(Assets::Glsl::Mesh_frag) } },
                                      (std::string("mesh, ") + shader.name).c_str());
            });
        }

        // Nektery target zanikl: jeho textura uz neplati a ovladac jeji cislo
        // muze dat jine. Volat po kazde zmene rozmeru a odebrani targetu.
        void forgetTargets() noexcept { attachedColor = attachedDepth = 0; }

        // Nakresli mesh jednou pro kazdou polozku. depth nullptr = bez testu
        // hloubky, v poradi prikazu; jinak musi mit rozmer color. Drateny model
        // hloubku ignoruje. texture = cislo textury, 0 = zadna; nesmi to byt
        // textura targetu, do ktereho se kresli. counter nullptr = nepocitat trojuhelniky.
        // Vertex shader materialu musi byt pripraveny (prepare), i v counter; jinak se nekresli nic.
        void drawMesh(const DrawingState& drawingState, const RenderTargetGL& color, const RenderTargetGL* depth,
                      const MeshGL& mesh, uint32_t texture, const MeshDrawItem* items, uint32_t count, bool wired,
                      TriangleCounterGL* counter) noexcept
        {
            assert(!depth || (depth->descriptor.width == color.descriptor.width && depth->descriptor.height == color.descriptor.height));
            const uint32_t meshProgram = meshPrograms.find(*drawingState.vertexShader);
            if (mesh.indexCount == 0) return;
            if (meshProgram == 0) [[unlikely]] {
                if (!missingShaderReported)
                    Core::Log::error("OpenGL: vertex shader '%s' nebyl ohlasen pri startu - nekresli se", drawingState.vertexShader->name);
                missingShaderReported = true;
                GLIBPP_CONTRACT_ASSERT(false, "kresleni s neohlasenym vertex shaderem");
                return;
            }
            bindTargets(color, wired ? nullptr : depth);
            setMeshUniforms(meshProgram, drawingState, color, mesh, texture != 0, wired, counter);

            api.UseProgram(meshProgram);
            // Kazdy blok shaderu musi mit buffer, i kdyz z nej nic necte (jinak je
            // vysledek podle normy nedefinovany). Misto chybejicich normal polohy:
            // maji na vrchol vic bajtu, takze stacit budou vzdy.
            const uint32_t buffers[] = { mesh.positions, mesh.indices, mesh.uvs,
                                         mesh.normals ? mesh.normals : mesh.positions, instanceBuffer };
            for (uint32_t i = 0; i < 5; ++i) api.BindBufferBase(gl::kShaderStorageBuffer, i, buffers[i]);
            api.BindTextureUnit(0, texture);

            if (wired) api.PolygonMode(gl::kFrontAndBack, gl::kLine);
            for (uint32_t first = 0; first < count; first += kInstancesPerDraw)
            {
                const uint32_t part = std::min(count - first, kInstancesPerDraw);
                Instance* out = instances.data();
                for (uint32_t i = 0; i < part; ++i, ++out)
                {
                    const MeshDrawItem& item = items[first + i];
                    std::memcpy(out->mvp, drawingState.getModelViewProjection(item.transform).getRawData(), sizeof(out->mvp));
                    std::memcpy(out->modelView, drawingState.getModelView(item.transform).getRawData(), sizeof(out->modelView));
                    set(out->color, float(item.color.r), float(item.color.g), float(item.color.b), float(item.color.a));
                }
                api.NamedBufferSubData(instanceBuffer, 0, int64_t(part * sizeof(Instance)), instances.data());
                if (counter) {
                    counter->count(mesh.indexCount, part);
                    api.UseProgram(meshProgram);
                }
                api.DrawArraysInstanced(gl::kTriangles, 0, mesh.indexCount, int32_t(part));
            }
            if (wired) api.PolygonMode(gl::kFrontAndBack, gl::kFill);
        }

        // Osy X, Y, Z (cervena, zelena, modra) delky 1; bez hloubky, orezane viewportem.
        void drawAxis(const DrawingState& drawingState, const RenderTargetGL& color, const Mtx4& transform) noexcept
        {
            bindTargets(color, nullptr);

            float u[kAxisUniformCountGL][4];
            std::memcpy(u[0], drawingState.getModelViewProjection(transform).getRawData(), 16 * sizeof(float));
            const Viewport area = drawingState.getViewport();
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

        // Nakresli hloubku do barvy v odstinech sede (DepthToGray.h). Rozmer stejny.
        void drawDepthGray(const RenderTargetGL& depth, const RenderTargetGL& color) noexcept
        {
            bindTargets(color, nullptr);
            api.UseProgram(depthGrayProgram);
            api.BindTextureUnit(0, depth.texture);
            api.DrawArrays(gl::kTriangles, 0, 3);
        }

    private:

        // co maji vsechny instance spolecne; rozlozeni viz ShaderSourceGL.h
        void setMeshUniforms(uint32_t meshProgram, const DrawingState& drawingState, const RenderTargetGL& color, const MeshGL& mesh,
                             bool textured, bool wired, TriangleCounterGL* counter) const noexcept
        {
            const Viewport area = drawingState.getViewport();
            float u[kMeshUniformCountGL][4] = {};
            viewportToTarget(area, color, u[0]);
            drawingState.lightDirectionView(u[1][0], u[1][1], u[1][2]);
            u[1][3] = drawingState.lightAmbient;
            const Assets::VertexBlock block = drawingState.vertexBlock(*drawingState.vertexShader);
            std::memcpy(u[kVertexBlockRowGL], block.data, sizeof(block.data));
            set(u[4], float(drawingState.fragmentShader), wired ? 1.0f : 0.0f, 0.0f, mesh.normals ? 1.0f : 0.0f);
            set(u[5], 1.0f / float(area.width), 1.0f / float(area.height), textured ? 1.0f : 0.0f, 0.0f);
            setRgb(u[6], drawingState.textureTint, 0.0f);
            if (const Fog fog = drawingState.fog(); fogEnabled(fog)) {
                setRgb(u[7], fog.color, fog.density);
                set(u[8], fog.rayX0, fog.rayDX, fog.rayY0, fog.rayDY);
                set(u[2], fog.invFalloff, fog.cameraLevel, fog.cameraExp, fog.groundBend);
                set(u[3], fog.rise0, fog.riseDX, fog.riseDY, 0.0f);
            }
            api.ProgramUniform4fv(meshProgram, 0, kMeshUniformCountGL, u[0]);
            if (counter) counter->begin(*drawingState.vertexShader, u[0]);
        }

        static void set(float (&row)[4], float x, float y, float z, float w) noexcept
        {
            row[0] = x; row[1] = y; row[2] = z; row[3] = w;
        }

        // slozky ARGB barvy 0..255
        static void setRgb(float (&row)[4], uint32_t argb, float w) noexcept
        {
            set(row, float((argb >> 16) & 0xFFu), float((argb >> 8) & 0xFFu), float(argb & 0xFFu), w);
        }

        // NDC viewportu -> NDC celeho targetu: meritko x, y a posun x, y
        static void viewportToTarget(const Viewport& v, const RenderTargetGL& target, float (&out)[4]) noexcept
        {
            const float width = float(target.descriptor.width), height = float(target.descriptor.height);
            out[0] = float(v.width) / width;
            out[1] = float(v.height) / height;
            out[2] = (2.0f * float(v.x) + float(v.width)) / width - 1.0f;
            out[3] = 1.0f - (2.0f * float(v.y) + float(v.height)) / height;   // y viewportu roste dolu
        }

        void bindTargets(const RenderTargetGL& color, const RenderTargetGL* depth) noexcept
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

        void release() noexcept
        {
            if (framebuffer) api.DeleteFramebuffers(1, &framebuffer);
            if (instanceBuffer) api.DeleteBuffers(1, &instanceBuffer);
            if (vertexArray) api.DeleteVertexArrays(1, &vertexArray);
            if (depthGrayProgram) api.DeleteProgram(depthGrayProgram);
            if (axisProgram) api.DeleteProgram(axisProgram);
        }
    };

}
