#pragma once

#include "CommandQueueD3D12.h"
#include "D3D12Api.h"
#include "MeshData.h"
#include "MeshMemoryD3D12.h"

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <memory>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace GLibpp::Render
{

    // Mesh v pameti karty: jeden kousek MeshMemoryD3D12, v nem za sebou polohy (float4), indexy,
    // UV (2 floaty na vrchol; mesh bez nich ma nuly) a kdyz je ma, normaly
    // (3 floaty) a barvy (ARGB).
    // Konstruktor (jen pri startu) nahrani jen zapise do seznamu prikazu, karta
    // ho provede s nim; kreslit s meshem jde hned po nem, i v temze seznamu.
    // Hazi, kdyz na mesh nestaci pamet nebo neni kam zapisovat (ztracena karta).
    // Mesh bez trojuhelniku nema co drzet, indexCount je 0.
    class MeshD3D12
    {
        ComPtr<ID3D12Resource> newPositions, newUvs, newNormals, newColors, newCustom;   // po update misto puvodnich dat
        ComPtr<ID3D12Resource> own;   // jen streamovana sit
        size_t vertexCount = 0;

        static_assert(sizeof(Vec4) == 4 * sizeof(float));   // shader je cte jako float4

    public:

        D3D12_GPU_VIRTUAL_ADDRESS positions = 0;
        D3D12_GPU_VIRTUAL_ADDRESS indices = 0;
        D3D12_GPU_VIRTUAL_ADDRESS uvs = 0;
        D3D12_GPU_VIRTUAL_ADDRESS normals = 0;   // 0 = mesh je nema
        D3D12_GPU_VIRTUAL_ADDRESS colors = 0;    // totez
        D3D12_GPU_VIRTUAL_ADDRESS custom = 0;    // totez; customCount cisel na vrchol
        uint32_t customCount = 0;
        uint32_t indexCount = 0;

        MeshD3D12(MeshMemoryD3D12& memory, CommandQueueD3D12& commands, const Geometry::MeshData& mesh)
        {
            fill(mesh, [&](size_t bytes, const std::string& what)
            {
                return memory.place(commands, bytes, what);
            });
        }

        // Streamovana sit: ma vlastni pamet, kterou se zanikem vrati, a vznika mimo kreslici
        // vlakno s jeho vlastni frontou. Vrati se, az karta kopii dokonci; selhani hazi.
        MeshD3D12(ID3D12Device& device, CommandQueueD3D12& commands, const Geometry::MeshData& mesh)
        {
            ComPtr<ID3D12Resource> copy;
            size_t size = 0;
            std::string what;
            fill(mesh, [&](size_t bytes, const std::string& text)
            {
                size = bytes;
                what = text;
                const D3D12_RANGE nothing{ 0, 0 };   // procesor z ni necte
                void* mapped = nullptr;
                verifyD3D12(createBufferD3D12(device, D3D12_HEAP_TYPE_DEFAULT, bytes, own), what);
                verifyD3D12(createBufferD3D12(device, D3D12_HEAP_TYPE_UPLOAD, bytes, copy), what);
                verifyD3D12(copy->Map(0, &nothing, &mapped), what);
                return MeshMemoryD3D12::Piece{ mapped, own->GetGPUVirtualAddress() };
            });
            if (size == 0)
            {
                return;
            }
            copy->Unmap(0, nullptr);
            ID3D12GraphicsCommandList* const list = commands.list();
            if (!list)
            {
                verifyD3D12(E_FAIL, what);
            }
            // kdyby karta nedokoncila kopii, drzi pamet fronta, i kdyz sit vyjimkou zanikne
            commands.keep(std::make_shared<ComPtr<ID3D12Resource>>(own));
            commands.keep(std::make_shared<ComPtr<ID3D12Resource>>(copy));
            // do cteni prejde buffer ze stavu COMMON v kreslici fronte sam
            list->CopyBufferRegion(own.Get(), 0, copy.Get(), 0, size);
            verifyD3D12(commands.submitAndWait(), what);
        }

        // kolik pameti karty sit zabere (bez zarovnani)
        static uint64_t bytesOf(const Geometry::MeshData& mesh) noexcept
        {
            const size_t floats = mesh.positions.size() * 2 + mesh.normals.size() + mesh.custom.size();   // UV ma kazdy mesh
            return mesh.positions.size() * sizeof(Vec4) + mesh.indices.size() * sizeof(uint32_t) + floats * sizeof(float)
                + mesh.colors.size() * sizeof(uint32_t);
        }

        // pamet jen teto site; prazdna = lezi ve spolecne (MeshMemoryD3D12)
        ID3D12Resource* ownMemory() const noexcept
        {
            return own.Get();
        }

        // Nove polohy, UV, normaly, barvy a vlastni hodnoty; jine pocty nez pri vzniku se preskoci,
        // indexy se nemeni. Data karta cte rovnou z pameti, kam je napsal
        // procesor: kopie do pameti karty by se vyplatila, az kdyby je cetla
        // vickrat. Co je uz zapsane ke kresleni, cte dal stara data. Hazi, kdyz
        // dojde pamet; zmena pak muze byt jen castecna.
        void update(ID3D12Device& device, CommandQueueD3D12& commands, const Geometry::MeshData& mesh)
        {
            if (vertexCount == 0 || mesh.positions.size() != vertexCount)
            {
                return;
            }
            replace(device, commands, newPositions, positions, mesh.positions);
            if (mesh.uvs.size() == vertexCount * 2)
            {
                replace(device, commands, newUvs, uvs, mesh.uvs);
            }
            if (normals && mesh.normals.size() == vertexCount * 3)
            {
                replace(device, commands, newNormals, normals, mesh.normals);
            }
            if (colors && mesh.colors.size() == vertexCount)
            {
                replace(device, commands, newColors, colors, mesh.colors);
            }
            if (custom && mesh.customCount == customCount && mesh.custom.size() == vertexCount * customCount)
            {
                replace(device, commands, newCustom, custom, mesh.custom);
            }
        }

        MeshD3D12(const MeshD3D12&) = delete;
        MeshD3D12& operator=(const MeshD3D12&) = delete;

    private:

        // Zapise sit do mista, ktere da placeFor(bajtu, text pro selhani), a zapamatuje si, kde co je.
        template <typename PlaceFor>
        void fill(const Geometry::MeshData& mesh, PlaceFor&& placeFor)
        {
            if (mesh.indices.empty())
            {
                return;
            }
            if (mesh.indices.size() > UINT32_MAX)
            {
                throw std::runtime_error("Direct3D 12: mesh ma vic indexu, nez jde nakreslit");
            }

            const std::vector<float> zeros(mesh.uvs.empty() ? mesh.positions.size() * 2 : 0, 0.0f);
            const std::vector<float>& uvData = mesh.uvs.empty() ? zeros : mesh.uvs;
            size_t bytes = 0;
            const size_t positionsAt = reserve(bytes, mesh.positions);
            const size_t indicesAt = reserve(bytes, mesh.indices);
            const size_t uvsAt = reserve(bytes, uvData);
            const size_t normalsAt = reserve(bytes, mesh.normals);
            const size_t colorsAt = reserve(bytes, mesh.colors);
            const size_t customAt = reserve(bytes, mesh.custom);

            const std::string what = "mesh o " + std::to_string(bytes) + " B nejde nahrat";
            const MeshMemoryD3D12::Piece place = placeFor(bytes, what);
            void* const mapped = place.data;
            write(mapped, positionsAt, mesh.positions);
            write(mapped, indicesAt, mesh.indices);
            write(mapped, uvsAt, uvData);
            write(mapped, normalsAt, mesh.normals);
            write(mapped, colorsAt, mesh.colors);
            write(mapped, customAt, mesh.custom);

            const D3D12_GPU_VIRTUAL_ADDRESS start = place.address;
            positions = start + positionsAt;
            indices = start + indicesAt;
            uvs = start + uvsAt;
            if (!mesh.normals.empty())
            {
                normals = start + normalsAt;
            }
            if (!mesh.colors.empty())
            {
                colors = start + colorsAt;
            }
            if (!mesh.custom.empty())
            {
                custom = start + customAt;
                customCount = mesh.customCount;
            }
            indexCount = uint32_t(mesh.indices.size());
            vertexCount = mesh.positions.size();
        }

        template <typename T>
        static void replace(ID3D12Device& device, CommandQueueD3D12& commands, ComPtr<ID3D12Resource>& current,
                            D3D12_GPU_VIRTUAL_ADDRESS& address, const std::vector<T>& data)
        {
            const auto old = std::make_shared<ComPtr<ID3D12Resource>>(current);
            ComPtr<ID3D12Resource> fresh;
            void* mapped = nullptr;
            const D3D12_RANGE nothing{ 0, 0 };
            verifyD3D12(createBufferD3D12(device, D3D12_HEAP_TYPE_UPLOAD, data.size() * sizeof(T), fresh), "zmena meshe");
            verifyD3D12(fresh->Map(0, &nothing, &mapped), "zmena meshe");
            write(mapped, 0, data);
            fresh->Unmap(0, nullptr);
            current = std::move(fresh);
            address = current->GetGPUVirtualAddress();
            commands.keep(old);
        }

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
            if (!data.empty())
            {
                std::memcpy(static_cast<uint8_t*>(to) + at, data.data(), data.size() * sizeof(T));
            }
        }
    };

}
