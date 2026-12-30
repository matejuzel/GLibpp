#pragma once

#include "GLApi.h"
#include "MeshData.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <stdexcept>
#include <vector>

namespace GLibpp::Render
{

    // Mesh v pameti GPU: buffer poloh (vec4), indexu, UV (2 floaty na vrchol; mesh
    // bez nich ma nuly) a - kdyz je ma - normal (3 floaty) a barev (ARGB). Vrcholy jde prepsat
    // (update), pocty a indexy se nemeni.
    // Konstruktor hazi, kdyz na mesh nestaci pamet nebo je vetsi, nez shader
    // umi cist; nic po sobe nenecha. Mesh bez trojuhelniku nema co drzet a
    // indexCount je 0. Zbylou chybu kontextu musi volajici vyzvednout predem
    // (jako u RenderTargetGL); api musi mesh prezit.
    class MeshGL
    {
        const GLApi& api;

        static_assert(sizeof(Vec4) == 4 * sizeof(float));   // shader je cte jako vec4

    public:

        uint32_t positions = 0;
        uint32_t indices = 0;
        uint32_t uvs = 0;
        uint32_t normals = 0;   // 0 = mesh je nema
        uint32_t colors = 0;    // totez
        uint32_t custom = 0;    // totez; customCount cisel na vrchol
        uint32_t customCount = 0;
        int32_t indexCount = 0;
        size_t vertexCount = 0;

        MeshGL(const GLApi& api, const Geometry::MeshData& mesh, int64_t maxBufferBytes)
            : api(api)
        {
            if (mesh.indices.empty())
            {
                return;
            }
            maxBufferBytes = std::min(maxBufferBytes, int64_t(INT32_MAX) * int64_t(sizeof(uint32_t)));   // pocet indexu je int32
            try
            {
                positions = upload(mesh.positions, maxBufferBytes, gl::kDynamicStorageBit);
                indices = upload(mesh.indices, maxBufferBytes, 0);
                uvs = upload(mesh.uvs.empty() ? std::vector<float>(mesh.positions.size() * 2, 0.0f) : mesh.uvs, maxBufferBytes, gl::kDynamicStorageBit);
                if (!mesh.normals.empty())
                {
                    normals = upload(mesh.normals, maxBufferBytes, gl::kDynamicStorageBit);
                }
                if (!mesh.colors.empty())
                {
                    colors = upload(mesh.colors, maxBufferBytes, gl::kDynamicStorageBit);
                }
                if (!mesh.custom.empty())
                {
                    custom = upload(mesh.custom, maxBufferBytes, gl::kDynamicStorageBit);
                    customCount = mesh.customCount;
                }
                indexCount = int32_t(mesh.indices.size());
                vertexCount = mesh.positions.size();
            }
            catch (...)
            {
                release();
                throw;
            }
        }

        ~MeshGL()
        {
            release();
        }

        MeshGL(const MeshGL&) = delete;
        MeshGL& operator=(const MeshGL&) = delete;

        // Prepise vrcholy; pravidla jako MeshResidency::update: jiny pocet
        // vrcholu = nic, UV, normaly, barvy a vlastni hodnoty nevhodne delky zustanou puvodni.
        // Rozpracovane kresleni dobehne se starymi daty.
        void update(const Geometry::MeshData& mesh) noexcept
        {
            if (vertexCount == 0 || mesh.positions.size() != vertexCount)
            {
                return;
            }
            write(positions, mesh.positions);
            if (mesh.uvs.size() == vertexCount * 2)
            {
                write(uvs, mesh.uvs);
            }
            if (normals && mesh.normals.size() == vertexCount * 3)
            {
                write(normals, mesh.normals);
            }
            if (colors && mesh.colors.size() == vertexCount)
            {
                write(colors, mesh.colors);
            }
            if (custom && mesh.customCount == customCount && mesh.custom.size() == vertexCount * customCount)
            {
                write(custom, mesh.custom);
            }
        }

    private:

        template <typename T>
        void write(uint32_t buffer, const std::vector<T>& data) noexcept
        {
            api.NamedBufferSubData(buffer, 0, int64_t(data.size() * sizeof(T)), data.data());
        }

        template <typename T>
        uint32_t upload(const std::vector<T>& data, int64_t maxBytes, uint32_t flags)
        {
            const int64_t bytes = int64_t(data.size() * sizeof(T));
            if (bytes > maxBytes)
            {
                fail("je vetsi, nez ovladac dovoli", bytes, 0);
            }

            uint32_t buffer = 0;
            api.CreateBuffers(1, &buffer);
            api.NamedBufferStorage(buffer, bytes, data.data(), flags);
            if (const uint32_t error = api.takeError(); error != gl::kNoError)
            {
                api.DeleteBuffers(1, &buffer);
                fail(error == gl::kOutOfMemory ? "nestaci pamet" : "ovladac odmitl", bytes, error);
            }
            return buffer;
        }

        void release() noexcept
        {
            for (const uint32_t* buffer : { &positions, &indices, &uvs, &normals, &colors, &custom })
            {
                if (*buffer)
                {
                    api.DeleteBuffers(1, buffer);
                }
            }
        }

        [[noreturn]] static void fail(const char* reason, int64_t bytes, uint32_t code)
        {
            char text[128];
            std::snprintf(text, sizeof(text), "OpenGL: mesh nejde nahrat: %s (%lld B, chyba 0x%04X)",
                          reason, static_cast<long long>(bytes), static_cast<unsigned>(code));
            throw std::runtime_error(text);
        }
    };

}
