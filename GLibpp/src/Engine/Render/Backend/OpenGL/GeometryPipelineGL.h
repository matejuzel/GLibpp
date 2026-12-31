#pragma once

#include "Contract.h"
#include "DrawConstants.h"
#include "Overlay.h"
#include "DrawingState.h"
#include "SplitView.h"
#include "RenderTargetGL.h"
#include "GLApi.h"
#include "Log.h"
#include "MeshDrawItem.h"
#include "MeshGL.h"
#include "Mtx4.h"
#include "VertexProgramsGL.h"
#include "ShaderSourceGL.h"
#include "TriangleCounterGL.h"
#include "VertexProgram.h"

#include <algorithm>
#include <cassert>
#include <cstdint>
#include <stdexcept>
#include <string>
#include <vector>

namespace GLibpp::Render
{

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
    // nealokuje; chyby GL cte backend jednou za snimek.
    class GeometryPipelineGL
    {
        const GLApi& api;

        VertexProgramsGL meshPrograms;   // jeden na vertex shader
        bool missingShaderReported = false;   // hlasi se jednou
        uint32_t axisProgram = 0;
        uint32_t overlayProgram = 0;
        uint32_t depthGrayProgram = 0, depthGraySamplesProgram = 0;   // zdroj s jednim a s vic vzorky
        uint32_t depthPanelProgram = 0, depthPanelSamplesProgram = 0, shadowPanelProgram = 0;
        uint32_t instanceBuffer = 0;
        uint32_t lightBuffer = 0;     // bodova svetla; 0 = zadna se nepripravila
        uint32_t vertexArray = 0;     // prazdny; core profil bez nej nekresli
        uint32_t framebuffer = 0;     // barva a hloubka, do kterych se prave kresli
        uint32_t attachedColor = 0;   // textury v nem; 0 = zadna
        uint32_t attachedDepth = 0;

        static constexpr uint32_t kInstancesPerDraw = 256;   // delsi davka se rozdeli
        static constexpr uint32_t kQuadsPerDraw = kInstancesPerDraw * sizeof(InstanceData) / sizeof(OverlayQuad);   // do tehoz bufferu
        std::vector<InstanceData> instances;                 // priprava pro buffer; pevna delka

    public:

        explicit GeometryPipelineGL(const GLApi& api) : api(api), meshPrograms(api), instances(kInstancesPerDraw)
        {
            try
            {
                // norma dovoluje i nulu
                int64_t vertexBuffers = 0;
                api.GetInteger64v(gl::kMaxVertexShaderStorageBlocks, &vertexBuffers);
                if (vertexBuffers < 6)
                {
                    throw std::runtime_error("OpenGL: ovladac neumi ve vertex shaderu cist dost bufferu");
                }

                prepare(Assets::kVertexProgram<Assets::VertexTransform>);
                axisProgram = buildProgramGL(api, { { gl::kVertexShader, shaderTextGL(Assets::Glsl::Axis_vert) }, { gl::kFragmentShader, shaderTextGL(Assets::Glsl::Axis_frag) } }, "osy");
                overlayProgram = buildProgramGL(api, { { gl::kVertexShader, shaderTextGL(Assets::Glsl::Overlay_vert) }, { gl::kFragmentShader, shaderTextGL(Assets::Glsl::Overlay_frag) } }, "2D pres obraz");
                depthGrayProgram = buildProgramGL(api, { { gl::kVertexShader, shaderTextGL(Assets::Glsl::Fullscreen_vert) }, { gl::kFragmentShader, shaderTextGL(Assets::Glsl::DepthGray_frag) } }, "hloubka");
                depthGraySamplesProgram = buildProgramGL(api, { { gl::kVertexShader, shaderTextGL(Assets::Glsl::Fullscreen_vert) }, { gl::kFragmentShader, shaderTextGL(Assets::Glsl::DepthGraySamples_frag) } }, "hloubka s vic vzorky");
                depthPanelProgram = buildProgramGL(api, { { gl::kVertexShader, shaderTextGL(Assets::Glsl::Fullscreen_vert) }, { gl::kFragmentShader, shaderTextGL(Assets::Glsl::DepthPanel_frag) } }, "panel hloubky");
                depthPanelSamplesProgram = buildProgramGL(api, { { gl::kVertexShader, shaderTextGL(Assets::Glsl::Fullscreen_vert) }, { gl::kFragmentShader, shaderTextGL(Assets::Glsl::DepthPanelSamples_frag) } }, "panel hloubky s vic vzorky");
                shadowPanelProgram = buildProgramGL(api, { { gl::kVertexShader, shaderTextGL(Assets::Glsl::ShadowPanel_vert) }, { gl::kFragmentShader, shaderTextGL(Assets::Glsl::ShadowPanel_frag) } }, "panel mapy stinu");
                api.CreateBuffers(1, &instanceBuffer);
                api.NamedBufferStorage(instanceBuffer, int64_t(kInstancesPerDraw * sizeof(InstanceData)), nullptr, gl::kDynamicStorageBit);
                api.CreateVertexArrays(1, &vertexArray);
                api.CreateFramebuffers(1, &framebuffer);
                api.NamedFramebufferDrawBuffer(framebuffer, gl::kColorAttachment0);

                // stav, ktery se dal nemeni
                api.Disable(gl::kDither);   // vychozi je zapnute; barva ma vyjit presne
                api.ClipControl(gl::kUpperLeft, gl::kNegativeOneToOne);
                api.DepthFunc(gl::kLess);
                // blendOver (Blended.h); alfa obrazu zustava
                api.BlendFuncSeparate(gl::kSourceAlpha, gl::kOneMinusSourceAlpha, gl::kZero, gl::kOne);
                api.BindVertexArray(vertexArray);

                if (const uint32_t error = api.takeError(); error != gl::kNoError)
                {
                    throw std::runtime_error("OpenGL: priprava kresleni selhala, chyba " + std::to_string(error));
                }
            }
            catch (...)
            {
                release();
                throw;
            }
        }

        ~GeometryPipelineGL()
        {
            release();
        }

        GeometryPipelineGL(const GeometryPipelineGL&) = delete;
        GeometryPipelineGL& operator=(const GeometryPipelineGL&) = delete;

        // Pripravi program pro vertex shader; kdyz verzi pro OpenGL nema nebo ji
        // ovladac neprijme, vyhodi vyjimku. Znovu pro tentyz nic nedela.
        void prepare(const Assets::VertexProgram& shader)
        {
            if (!shader.glsl)
            {
                throw std::runtime_error(std::string("OpenGL: vertex shader '") + shader.name + "' nema verzi v GLSL");
            }
            meshPrograms.add(shader, [&]
            {
                return buildProgramGL(api, { { gl::kVertexShader, shaderTextGL(Assets::Glsl::Mesh_vert, *shader.glsl) },
                                             { gl::kFragmentShader, shaderTextGL(Assets::Glsl::Mesh_frag) } },
                                      (std::string("mesh, ") + shader.name).c_str());
            });
        }

        // Nektery target zanikl: jeho textura uz neplati a ovladac jeji cislo
        // muze dat jine. Volat po kazde zmene rozmeru a odebrani targetu.
        void forgetTargets() noexcept
        {
            attachedColor = attachedDepth = 0;
        }

        // GuardedBackend::pointLightsReserve a pointLightSet
        void reserveLights(uint32_t capacity)
        {
            if (lightBuffer)
            {
                api.DeleteBuffers(1, &lightBuffer);
            }
            api.CreateBuffers(1, &lightBuffer);
            api.NamedBufferStorage(lightBuffer, int64_t(capacity * sizeof(PointLightData)), nullptr, gl::kDynamicStorageBit);
            if (const uint32_t error = api.takeError(); error != gl::kNoError)
            {
                throw std::runtime_error("OpenGL: buffer pro " + std::to_string(capacity) + " bodovych svetel nejde vytvorit, chyba " + std::to_string(error));
            }
        }

        void setLight(uint32_t index, const PointLightData& light) noexcept
        {
            if (lightBuffer)
            {
                api.NamedBufferSubData(lightBuffer, int64_t(index * sizeof(light)), int64_t(sizeof(light)), &light);
            }
        }

        // Nakresli mesh jednou pro kazdou polozku. color nullptr = jen hloubka do
        // mapy stinu, orezana viewportem (DrawingState::shadowPass). depth nullptr = bez testu
        // hloubky, v poradi prikazu; jinak musi mit rozmer color. shadows a pointShadows = mapy stinu, 0 = zadna. Drateny model
        // hloubku ignoruje; mekky okraj (DrawingState::softDistance) ji cte. texture a normalMap = cislo textury, 0 = zadna; nesmi to byt
        // textura targetu, do ktereho se kresli. counter nullptr = nepocitat trojuhelniky.
        // behind = kopie obrazu pro zkresleni (DrawingState::distorts), jinak 0.
        // Vertex shader materialu musi byt pripraveny (prepare), i v counter; jinak se nekresli nic.
        void drawMesh(const DrawingState& drawingState, const RenderTargetGL* color, const RenderTargetGL* depth,
                      const MeshGL& mesh, uint32_t texture, uint32_t normalMap, uint32_t shadows, uint32_t pointShadows, uint32_t behind, const MeshDrawItem* items, uint32_t count, bool wired,
                      TriangleCounterGL* counter) noexcept
        {
            assert(color || depth);
            assert(!depth || !color || (depth->descriptor.width == color->descriptor.width && depth->descriptor.height == color->descriptor.height));
            const RenderTargetDescriptor& area = (color ? color : depth)->descriptor;
            const uint32_t meshProgram = meshPrograms.find(*drawingState.vertexShader);
            if (mesh.indexCount == 0)
            {
                return;
            }
            if (meshProgram == 0) [[unlikely]]
            {
                if (!missingShaderReported)
                {
                    Core::Log::error("OpenGL: vertex shader '%s' nebyl ohlasen pri startu - nekresli se", drawingState.vertexShader->name);
                }
                missingShaderReported = true;
                GLIBPP_CONTRACT_ASSERT(false, "kresleni s neohlasenym vertex shaderem");
                return;
            }
            if (color)
            {
                bindTargets(*color, wired ? nullptr : depth);
            }
            else
            {
                bindShadowMap(*depth, drawingState.getViewport());
            }
            MeshConstants constants = meshConstants(drawingState, area.width, area.height,
                                                          mesh.normals != 0, mesh.colors != 0, mesh.customCount, texture != 0, normalMap != 0, wired, area.samples);
            if (!depth)
            {
                constants.u[kSoftRow][0] = 0.0f;   // neni od ceho mizet
                constants.u[kDistortionRow][2] = 0.0f;
            }
            api.ProgramUniform4fv(meshProgram, 0, kMeshConstantRows, constants.u[0]);
            if (counter)
            {
                counter->begin(*drawingState.vertexShader, constants.u[0]);
            }

            api.UseProgram(meshProgram);
            // Kazdy blok shaderu musi mit buffer, i kdyz z nej nic necte (jinak je
            // vysledek podle normy nedefinovany). Misto chybejicich normal a barev polohy:
            // maji na vrchol vic bajtu, takze stacit budou vzdy.
            const uint32_t buffers[] = { mesh.positions, mesh.indices, mesh.uvs,
                                         mesh.normals ? mesh.normals : mesh.positions, instanceBuffer,
                                         mesh.colors ? mesh.colors : mesh.positions, lightBuffer ? lightBuffer : mesh.positions,
                                         mesh.custom ? mesh.custom : mesh.positions };
            for (uint32_t i = 0; i < std::size(buffers); ++i)
            {
                api.BindBufferBase(gl::kShaderStorageBuffer, i, buffers[i]);
            }
            api.BindTextureUnit(0, texture);
            api.BindTextureUnit(1, shadows);
            api.BindTextureUnit(2, pointShadows);
            api.BindTextureUnit(3, normalMap);
            api.BindTextureUnit(6, behind);
            const bool readsDepth = depth && (constants.u[kSoftRow][0] > 0.0f || behind);
            const uint32_t depthUnit = depth && depth->isMultisampled() ? 5 : 4;
            if (readsDepth)
            {
                // cte se hloubka, do ktere se prave nezapisuje; norma k tomu chce barieru
                api.BindTextureUnit(depthUnit, depth->texture);
                api.TextureBarrier();
            }

            // michani: hloubka "mensi nebo rovno" a nezapisuje se (Blended.h)
            const bool blend = drawingState.blend && !wired;
            if (blend)
            {
                api.Enable(gl::kBlend);
                api.DepthFunc(gl::kLessOrEqual);
                api.DepthMask(0);
            }
            if (wired)
            {
                api.PolygonMode(gl::kFrontAndBack, gl::kLine);
            }
            const bool cull = drawingState.cullBack && color && !wired;
            if (cull)   // vychozi nastaveni OpenGL: lic proti smeru hodin, vynechava se rub
            {
                api.Enable(gl::kCullFace);
            }
            for (uint32_t first = 0; first < count; first += kInstancesPerDraw)
            {
                const uint32_t part = std::min(count - first, kInstancesPerDraw);
                for (uint32_t i = 0; i < part; ++i)
                {
                    writeInstance(instances[i], drawingState, items[first + i]);
                }
                api.NamedBufferSubData(instanceBuffer, 0, int64_t(part * sizeof(InstanceData)), instances.data());
                if (counter)
                {
                    counter->count(mesh.indexCount, part);
                    api.UseProgram(meshProgram);
                    api.BindBufferBase(gl::kShaderStorageBuffer, 5, buffers[5]);   // pocitadlo si vzalo misto barev vrcholu
                }
                api.DrawArraysInstanced(gl::kTriangles, 0, mesh.indexCount, int32_t(part));
            }
            if (readsDepth)   // dalsi kresleni uz do ni zapisuje, nesmi zustat i mezi texturami
            {
                api.BindTextureUnit(depthUnit, 0);
            }
            if (wired)
            {
                api.PolygonMode(gl::kFrontAndBack, gl::kFill);
            }
            if (!color)
            {
                api.Disable(gl::kScissorTest);
            }
            if (cull)
            {
                api.Disable(gl::kCullFace);
            }
            if (blend)   // clear zakazany zapis hloubky dodrzuje
            {
                api.Disable(gl::kBlend);
                api.DepthFunc(gl::kLess);
                api.DepthMask(1);
            }
        }

        // Osy X, Y, Z (cervena, zelena, modra) delky 1; bez hloubky, orezane viewportem.
        void drawAxis(const DrawingState& drawingState, const RenderTargetGL& color, const Mtx4& transform) noexcept
        {
            bindTargets(color, nullptr);

            const AxisConstants axis = axisConstants(drawingState, color.descriptor.width, color.descriptor.height, transform);
            api.ProgramUniform4fv(axisProgram, 0, kAxisConstantRows, axis.u[0]);
            api.UseProgram(axisProgram);
            api.Enable(gl::kScissorTest);
            api.Scissor(axis.left, axis.top, axis.right - axis.left, axis.bottom - axis.top);
            api.DrawArrays(gl::kLines, 0, 6);
            api.Disable(gl::kScissorTest);   // clear by se jinak orezal taky
        }

        // 2D pres obraz (GuardedBackend::drawQuads); texture 0 = plna barva.
        void drawQuads(const RenderTargetGL& color, const Viewport& viewport, uint32_t texture, const OverlayQuad* quads, uint32_t count) noexcept
        {
            bindTargets(color, nullptr);
            const OverlayConstants constants = overlayConstants(viewport, color.descriptor.width, color.descriptor.height, texture != 0);
            api.ProgramUniform4fv(overlayProgram, 0, kOverlayConstantRows, constants.u[0]);
            api.UseProgram(overlayProgram);
            api.BindBufferBase(gl::kShaderStorageBuffer, 0, instanceBuffer);
            api.BindTextureUnit(0, texture);
            api.Enable(gl::kBlend);
            api.Enable(gl::kScissorTest);
            api.Scissor(int32_t(viewport.x), int32_t(viewport.y), int32_t(viewport.width), int32_t(viewport.height));
            for (uint32_t first = 0; first < count; first += kQuadsPerDraw)
            {
                const uint32_t part = std::min(count - first, kQuadsPerDraw);
                api.NamedBufferSubData(instanceBuffer, 0, int64_t(part * sizeof(OverlayQuad)), quads + first);
                api.DrawArraysInstanced(gl::kTriangles, 0, 6, int32_t(part));
            }
            api.Disable(gl::kScissorTest);   // clear by se jinak orezal taky
            api.Disable(gl::kBlend);
        }

        // Nakresli hloubku do barvy v odstinech sede (DepthToGray.h; z vic vzorku
        // prvni). Rozmer stejny, color jen s jednim vzorkem.
        void drawDepthGray(const RenderTargetGL& depth, const RenderTargetGL& color) noexcept
        {
            if (color.isMultisampled())
            {
                return;
            }
            bindTargets(color, nullptr);
            api.UseProgram(depth.isMultisampled() ? depthGraySamplesProgram : depthGrayProgram);
            api.BindTextureUnit(0, depth.texture);
            api.DrawArrays(gl::kTriangles, 0, 3);
        }

        // GuardedBackend::drawDepthPanel; barva smi mit i vic vzorku
        void drawDepthPanel(const RenderTargetGL& color, const RenderTargetGL& depth, const DepthPanel& panel) noexcept
        {
            bindTargets(color, nullptr);
            const uint32_t program = panel.shadowMap ? shadowPanelProgram : depth.isMultisampled() ? depthPanelSamplesProgram : depthPanelProgram;
            api.ProgramUniform4fv(program, 0, 3, panel.constants().u[0]);
            api.UseProgram(program);
            api.BindTextureUnit(0, depth.texture);
            api.Enable(gl::kScissorTest);
            api.Scissor(int32_t(panel.area.x), int32_t(panel.area.y), int32_t(panel.area.width), int32_t(panel.area.height));
            api.DrawArrays(gl::kTriangles, 0, 3);
            api.Disable(gl::kScissorTest);
        }

    private:

        void bindTargets(const RenderTargetGL& color, const RenderTargetGL* depth) noexcept
        {
            if (attachedColor != color.texture)
            {
                api.NamedFramebufferTexture(framebuffer, gl::kColorAttachment0, attachedColor = color.texture, 0);
            }

            // Bez hloubky se odpoji: jina velikost by zmensila oblast kresleni.
            const uint32_t depthTexture = depth ? depth->texture : 0;
            if (attachedDepth != depthTexture || depthTexture == 0)
            {
                api.NamedFramebufferTexture(framebuffer, gl::kDepthAttachment, attachedDepth = depthTexture, 0);
            }

            api.BindFramebuffer(gl::kDrawFramebuffer, framebuffer);
            api.Viewport(0, 0, int32_t(color.descriptor.width), int32_t(color.descriptor.height));
            if (depth)
            {
                api.Enable(gl::kDepthTest);
            }
            else
            {
                api.Disable(gl::kDepthTest);
            }
        }

        // Do mapy stinu se kresli jen hloubka, v jejim vlastnim framebufferu
        // bez barvy; viewport orezavaji nuzky, volajici je zase vypne.
        void bindShadowMap(const RenderTargetGL& map, const Viewport& tile) noexcept
        {
            api.BindFramebuffer(gl::kDrawFramebuffer, map.framebuffer);
            api.Viewport(0, 0, int32_t(map.descriptor.width), int32_t(map.descriptor.height));
            api.Enable(gl::kDepthTest);
            api.Enable(gl::kScissorTest);
            api.Scissor(int32_t(tile.x), int32_t(tile.y), int32_t(tile.width), int32_t(tile.height));
        }

        void release() noexcept
        {
            if (framebuffer)
            {
                api.DeleteFramebuffers(1, &framebuffer);
            }
            if (instanceBuffer)
            {
                api.DeleteBuffers(1, &instanceBuffer);
            }
            if (lightBuffer)
            {
                api.DeleteBuffers(1, &lightBuffer);
            }
            if (vertexArray)
            {
                api.DeleteVertexArrays(1, &vertexArray);
            }
            for (const uint32_t program : { depthPanelProgram, depthPanelSamplesProgram, shadowPanelProgram, overlayProgram })
            {
                if (program)
                {
                    api.DeleteProgram(program);
                }
            }
            if (depthGraySamplesProgram)
            {
                api.DeleteProgram(depthGraySamplesProgram);
            }
            if (depthGrayProgram)
            {
                api.DeleteProgram(depthGrayProgram);
            }
            if (axisProgram)
            {
                api.DeleteProgram(axisProgram);
            }
        }
    };

}
