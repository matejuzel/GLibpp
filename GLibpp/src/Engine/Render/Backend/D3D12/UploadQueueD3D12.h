#pragma once

#include "D3D12Api.h"

#include <memory>
#include <mutex>

namespace GLibpp::Render
{

    // Jedina fronta, kterou se za behu nahravaji textury i site. Umi jen kopirovat: vedle
    // kresleni karta nic nepocita a kopie ruznych nahravacu provadi jednu po druhe.
    // Prikazy si kazdy nahravac zapisuje a ceka na ne sam (CommandQueueD3D12), predavat
    // je do fronty smi vic vlaken najednou.
    class UploadQueueD3D12
    {
        ComPtr<ID3D12CommandQueue> queue;
        ID3D12Device* device;   // fronta ho drzi pri zivote

    public:

        explicit UploadQueueD3D12(ID3D12Device& device) : device(&device)
        {
            const D3D12_COMMAND_QUEUE_DESC desc{ .Type = D3D12_COMMAND_LIST_TYPE_COPY };
            verifyD3D12(device.CreateCommandQueue(&desc, IID_PPV_ARGS(&queue)), "fronta pro nahravani nejde vytvorit");
        }

        // Fronta zarizeni; zije, dokud ji nektery nahravac drzi. Z kterehokoli vlakna, hazi.
        static std::shared_ptr<UploadQueueD3D12> of(ID3D12Device& device)
        {
            // jen slaby odkaz: kdo drzi zarizeni, brani zotaveni po ztrate karty
            static std::mutex guard;
            static std::weak_ptr<UploadQueueD3D12> last;
            const std::lock_guard lock(guard);
            std::shared_ptr<UploadQueueD3D12> shared = last.lock();
            if (!shared || shared->device != &device)
            {
                shared = std::make_shared<UploadQueueD3D12>(device);
                last = shared;
            }
            return shared;
        }

        ID3D12CommandQueue& onCard() const noexcept
        {
            return *queue.Get();
        }
    };

}
