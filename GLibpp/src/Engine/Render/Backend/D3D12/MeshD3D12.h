#pragma once

#include "CommandQueueD3D12.h"
#include "D3D12Api.h"
#include "MeshData.h"

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <stdexcept>
#include <string>
#include <vector>

namespace GLibpp::Render {

    // Mesh v pameti karty: jeden buffer, v nem za sebou polohy (float4), indexy,
    // UV (2 floaty na vrchol; mesh bez nich ma nuly) a normaly (3 floaty, kdyz je
    // ma). Jeden proto, ze kazdy zabere aspon 64 KB.
    // Konstruktor data nahraje a pocka na kartu (jen pri startu); hazi, kdyz na
    // mesh nestaci pamet. Mesh bez trojuhelniku nema co drzet, indexCount je 0.
    class MeshD3D12
    {
        ComPtr<ID3D12Resource> buffer;

        static_assert(sizeof(Vec4) == 4 * sizeof(float));   // shader je cte jako float4

    public:

        D3D12_GPU_VIRTUAL_ADDRESS positions = 0;
        D3D12_GPU_VIRTUAL_ADDRESS indices = 0;
        D3D12_GPU_VIRTUAL_ADDRESS uvs = 0;
        D3D12_GPU_VIRTUAL_ADDRESS normals = 0;   // 0 = mesh je nema
        uint32_t indexCount = 0;

        MeshD3D12(ID3D12Device& device, CommandQueueD3D12& commands, const Geometry::MeshData& mesh)
        {
            if (mesh.indices.empty()) return;
            if (mesh.indices.size() > UINT32_MAX) throw std::runtime_error("Direct3D 12: mesh ma vic indexu, nez jde nakreslit");

            const std::vector<float> zeros(mesh.uvs.empty() ? mesh.positions.size() * 2 : 0, 0.0f);
            const std::vector<float>& uvData = mesh.uvs.empty() ? zeros : mesh.uvs;
            size_t bytes = 0;
            const size_t positionsAt = reserve(bytes, mesh.positions);
            const size_t indicesAt = reserve(bytes, mesh.indices);
            const size_t uvsAt = reserve(bytes, uvData);
            const size_t normalsAt = reserve(bytes, mesh.normals);

            const std::string what = "mesh o " + std::to_string(bytes) + " B nejde nahrat";
            ComPtr<ID3D12Resource> upload;
            verifyD3D12(createBufferD3D12(device, D3D12_HEAP_TYPE_DEFAULT, bytes, buffer), what);
            verifyD3D12(createBufferD3D12(device, D3D12_HEAP_TYPE_UPLOAD, bytes, upload), what);
            void* mapped = nullptr;
            const D3D12_RANGE nothing{ 0, 0 };
            verifyD3D12(upload->Map(0, &nothing, &mapped), what);
            write(mapped, positionsAt, mesh.positions);
            write(mapped, indicesAt, mesh.indices);
            write(mapped, uvsAt, uvData);
            write(mapped, normalsAt, mesh.normals);
            upload->Unmap(0, nullptr);

            // buffer si stav (kopie, cteni) meni sam, mezi seznamy prikazu se vraci
            if (ID3D12GraphicsCommandList* const list = commands.list()) list->CopyBufferRegion(buffer.Get(), 0, upload.Get(), 0, bytes);
            verifyD3D12(commands.submitAndWait(), what);

            const D3D12_GPU_VIRTUAL_ADDRESS start = buffer->GetGPUVirtualAddress();
            positions = start + positionsAt;
            indices = start + indicesAt;
            uvs = start + uvsAt;
            if (!mesh.normals.empty()) normals = start + normalsAt;
            indexCount = uint32_t(mesh.indices.size());
        }

        MeshD3D12(const MeshD3D12&) = delete;
        MeshD3D12& operator=(const MeshD3D12&) = delete;

    private:

        // misto pro data na konci bufferu
        template <typename T>
        static size_t reserve(size_t& bytes, const std::vector<T>& data) noexcept
        {
            constexpr size_t kAlign = 16;   // float4
            const size_t at = (bytes + kAlign - 1) / kAlign * kAlign;
            bytes = at + data.size() * sizeof(T);
            return at;
        }

        template <typename T>
        static void write(void* to, size_t at, const std::vector<T>& data) noexcept
        {
            if (!data.empty()) std::memcpy(static_cast<uint8_t*>(to) + at, data.data(), data.size() * sizeof(T));
        }
    };

}
