#pragma once

#include "CommandQueueD3D12.h"
#include "D3D12Api.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace GLibpp::Render
{

    // Pamet karty pro data meshu. Meshe si berou misto ze spolecnych bloku:
    // zalozit buffer trva asi milisekundu a kazdy mesh potreboval dva, u
    // velkeho sveta to byly vteriny. Misto se nevraci, mesh zije stejne dlouho jako
    // backend.
    //
    // Jen pro start: place se nesmi volat, kdyz seznam prikazu uz z bloku kresli.
    // Vsechno z jednoho vlakna (render).
    class MeshMemoryD3D12
    {
        struct Block
        {
            ComPtr<ID3D12Resource> buffer;
            uint8_t* data = nullptr;   // jen u kopii; zustane namapovana az do zaniku
            size_t size = 0;
            size_t used = 0;
            bool readable = false;     // rozepsany seznam uz blok prevedl do stavu pro cteni
        };

        ID3D12Device& device;
        std::vector<Block> onCard;
        std::vector<Block> copies;   // odsud si karta data vezme s rozepsanym seznamem
        size_t cardBytes = 0;
        size_t copyBytes = 0;
        size_t waiting = 0;

        static constexpr size_t kAlign = 16;   // float4
        static constexpr size_t kSmallestBlock = size_t(256) << 10;
        static constexpr size_t kLargestBlock = size_t(32) << 20;

    public:

        struct Piece
        {
            void* data = nullptr;   // sem procesor zapise obsah, nez seznam preda karte
            D3D12_GPU_VIRTUAL_ADDRESS address = 0;
        };

        explicit MeshMemoryD3D12(ID3D12Device& device) : device(device) {}

        MeshMemoryD3D12(const MeshMemoryD3D12&) = delete;
        MeshMemoryD3D12& operator=(const MeshMemoryD3D12&) = delete;

        // Misto pro bytes bajtu (vic nez 0) a zapsana kopie do nej; cist ho smi
        // uz dalsi prikaz tehoz seznamu. Hazi s textem what, kdyz dojde pamet
        // nebo neni kam zapisovat (ztracena karta); nic zapsaneho pak nezbude.
        Piece place(CommandQueueD3D12& commands, size_t bytes, const std::string& what)
        {
            Block& target = blockFor(onCard, cardBytes, D3D12_HEAP_TYPE_DEFAULT, bytes, what);
            const size_t copiesBefore = copies.size();
            Block& copy = blockFor(copies, copyBytes, D3D12_HEAP_TYPE_UPLOAD, bytes, what);
            if (copies.size() != copiesBefore)
            {
                // kopie pusti submitted(); keep je drzi dal, kdyz se na kartu pockat nepovedlo
                commands.keep(std::make_shared<ComPtr<ID3D12Resource>>(copy.buffer));
            }
            ID3D12GraphicsCommandList* const list = commands.list();
            if (!list)
            {
                verifyD3D12(E_FAIL, what);
            }

            // Do stavu pro kopii prejde buffer sam a mezi seznamy prikazu se
            // vraci; uvnitr jednoho seznamu se musi prevadet.
            if (target.readable)
            {
                transitionD3D12(*list, *target.buffer.Get(), D3D12_RESOURCE_STATE_GENERIC_READ, D3D12_RESOURCE_STATE_COPY_DEST);
            }
            list->CopyBufferRegion(target.buffer.Get(), target.used, copy.buffer.Get(), copy.used, bytes);
            transitionD3D12(*list, *target.buffer.Get(), D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_GENERIC_READ);
            target.readable = true;

            const Piece piece{ copy.data + copy.used, target.buffer->GetGPUVirtualAddress() + target.used };
            target.used = aligned(target.used + bytes);
            copy.used = aligned(copy.used + bytes);
            waiting += bytes;
            return piece;
        }

        // Kolik bajtu ceka v kopiich na predani karte.
        size_t waitingBytes() const noexcept
        {
            return waiting;
        }

        size_t cardBlockCount() const noexcept
        {
            return onCard.size();
        }

        // Seznam uz je u karty: kopie nejsou potreba. I kdyz neprosel - data
        // meshu pak chybi a neuspech musi ohlasit, kdo seznam predaval.
        void submitted() noexcept
        {
            if (waiting == 0)
            {
                return;
            }
            waiting = 0;
            copies.clear();
            copyBytes = 0;
            for (Block& block : onCard)
            {
                block.readable = false;
            }
        }

    private:

        static size_t aligned(size_t bytes) noexcept
        {
            return (bytes + kAlign - 1) / kAlign * kAlign;
        }

        // Posledni blok, nebo novy. Nove bloky rostou s tim, kolik uz je
        // zabrano: maly program nedrzi pamet navic a velky jich ma par.
        Block& blockFor(std::vector<Block>& blocks, size_t& total, D3D12_HEAP_TYPE heap, size_t bytes, const std::string& what)
        {
            if (!blocks.empty())
            {
                Block& last = blocks.back();
                if (last.used <= last.size && bytes <= last.size - last.used)
                {
                    return last;
                }
            }
            Block fresh;
            fresh.size = std::max(bytes, std::clamp(total, kSmallestBlock, kLargestBlock));
            verifyD3D12(createBufferD3D12(device, heap, fresh.size, fresh.buffer), what);
            if (heap == D3D12_HEAP_TYPE_UPLOAD)
            {
                const D3D12_RANGE nothing{ 0, 0 };   // procesor z ni necte
                void* mapped = nullptr;
                verifyD3D12(fresh.buffer->Map(0, &nothing, &mapped), what);
                fresh.data = static_cast<uint8_t*>(mapped);
            }
            blocks.push_back(std::move(fresh));
            total += blocks.back().size;
            return blocks.back();
        }
    };

}
