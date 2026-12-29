#pragma once

#include "GLApi.h"
#include "MeshData.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <stdexcept>
#include <vector>

namespace GLibpp::Render {

    // Mesh v pameti GPU: buffer poloh (vec4), indexu a - kdyz je mesh ma - UV
    // (2 floaty na vrchol) a normal (3 floaty). Obsah se nemeni.
    // Konstruktor hazi, kdyz na mesh nestaci pamet nebo je vetsi, nez shader
    // umi cist; nic po sobe nenecha. Mesh bez trojuhelniku nema co drzet a
    // indexCount je 0. Zbylou chybu kontextu musi volajici vyzvednout predem
    // (jako u DeviceTargetGL); api musi mesh prezit.
    class MeshGL
    {
        const GLApi& api;

        static_assert(sizeof(Vec4) == 4 * sizeof(float));   // shader je cte jako vec4

    public:

        uint32_t positions = 0;
        uint32_t indices = 0;
        uint32_t uvs = 0;       // 0 = mesh je nema
        uint32_t normals = 0;
        int32_t indexCount = 0;

        MeshGL(const GLApi& api, const Geometry::MeshData& mesh, int64_t maxBufferBytes)
            : api(api)
        {
            if (mesh.indices.empty()) return;
            maxBufferBytes = std::min(maxBufferBytes, int64_t(INT32_MAX) * int64_t(sizeof(uint32_t)));   // pocet indexu je int32
            try {
                positions = upload(mesh.positions, maxBufferBytes);
                indices = upload(mesh.indices, maxBufferBytes);
                if (!mesh.uvs.empty()) uvs = upload(mesh.uvs, maxBufferBytes);
                if (!mesh.normals.empty()) normals = upload(mesh.normals, maxBufferBytes);
                indexCount = int32_t(mesh.indices.size());
            }
            catch (...) { release(); throw; }
        }

        ~MeshGL() { release(); }

        MeshGL(const MeshGL&) = delete;
        MeshGL& operator=(const MeshGL&) = delete;

    private:

        template <typename T>
        uint32_t upload(const std::vector<T>& data, int64_t maxBytes)
        {
            const int64_t bytes = int64_t(data.size() * sizeof(T));
            if (bytes > maxBytes) fail("je vetsi, nez ovladac dovoli", bytes, 0);

            uint32_t buffer = 0;
            api.CreateBuffers(1, &buffer);
            api.NamedBufferStorage(buffer, bytes, data.data(), 0);
            if (const uint32_t error = api.takeError(); error != gl::kNoError) {
                api.DeleteBuffers(1, &buffer);
                fail(error == gl::kOutOfMemory ? "nestaci pamet" : "ovladac odmitl", bytes, error);
            }
            return buffer;
        }

        void release() noexcept
        {
            for (const uint32_t* buffer : { &positions, &indices, &uvs, &normals })
                if (*buffer) api.DeleteBuffers(1, buffer);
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
