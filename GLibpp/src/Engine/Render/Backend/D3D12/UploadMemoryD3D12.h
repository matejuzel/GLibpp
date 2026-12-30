#pragma once

#include "D3D12Api.h"

#include <cassert>
#include <cstddef>
#include <cstdint>
#include <utility>
#include <vector>

namespace GLibpp::Render
{

    // Pamet, kam procesor pise data prave zapisovanych kresleni (konstanty,
    // instance) a karta je pak cte. Kousky plati do pristiho reset(), ktery se
    // smi volat, az karta prikazy dokonci. Kdyz blok nestaci, prida se dalsi a
    // uz zustane - ustaleny snimek nic nealokuje.
    class UploadMemoryD3D12
    {
        struct Block
        {
            ComPtr<ID3D12Resource> buffer;
            uint8_t* data = nullptr;
        };

        ID3D12Device& device;
        std::vector<Block> blocks;
        size_t current = 0;   // blok, ze ktereho se prave dava
        size_t used = 0;      // bajtu v nem

    public:

        static constexpr size_t kBlockBytes = size_t(1) << 20;   // nejvetsi kousek

        struct Piece
        {
            void* data = nullptr;                // nullptr = nedostatek pameti
            D3D12_GPU_VIRTUAL_ADDRESS address = 0;
        };

        explicit UploadMemoryD3D12(ID3D12Device& device) : device(device)
        {
            verifyD3D12(addBlock(), "pamet pro data kresleni nejde vytvorit");
        }

        UploadMemoryD3D12(const UploadMemoryD3D12&) = delete;
        UploadMemoryD3D12& operator=(const UploadMemoryD3D12&) = delete;

        // bytes nejvys kBlockBytes
        Piece allocate(size_t bytes) noexcept
        {
            assert(bytes <= kBlockBytes);
            // zarovnani, ktere Direct3D chce od konstant
            constexpr size_t kAlign = D3D12_CONSTANT_BUFFER_DATA_PLACEMENT_ALIGNMENT;
            bytes = (bytes + kAlign - 1) / kAlign * kAlign;
            if (used + bytes > kBlockBytes)
            {
                if (current + 1 == blocks.size())
                {
                    try
                    {
                        if (FAILED(addBlock()))
                        {
                            return {};
                        }
                    }
                    catch (...)
                    {
                        return {};
                    }   // vector
                }
                ++current;
                used = 0;
            }
            const Block& block = blocks[current];
            const Piece piece{ block.data + used, block.buffer->GetGPUVirtualAddress() + used };
            used += bytes;
            return piece;
        }

        size_t blockCount() const noexcept
        {
            return blocks.size();
        }

        void reset() noexcept
        {
            current = used = 0;
        }

    private:

        HRESULT addBlock()
        {
            Block block;
            HRESULT result = createBufferD3D12(device, D3D12_HEAP_TYPE_UPLOAD, kBlockBytes, block.buffer);
            const D3D12_RANGE nothing{ 0, 0 };   // procesor z ni necte
            void* data = nullptr;
            if (SUCCEEDED(result))
            {
                result = block.buffer->Map(0, &nothing, &data);
            }
            if (FAILED(result))
            {
                return result;
            }
            block.data = static_cast<uint8_t*>(data);   // zustane namapovana az do zaniku
            blocks.push_back(std::move(block));
            return S_OK;
        }
    };

}
