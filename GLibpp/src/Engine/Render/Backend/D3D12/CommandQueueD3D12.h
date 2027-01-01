#pragma once

#include "D3D12Api.h"

#include <cstdint>
#include <memory>
#include <utility>
#include <vector>

namespace GLibpp::Render
{

    // Prikazy pro kartu. Direct3D 12 nic neprovadi hned: volani se zapisuji do
    // seznamu a karta je dostane az v submitAndWait(), ktere pocka, az je dokonci.
    //
    // Plati proto: mimo submitAndWait karta nic nedela. Zdroj, na ktery se
    // odkazuji uz zapsane prikazy, smi zaniknout az po dalsim submitAndWait.
    // Vsechno z jednoho vlakna (render, u nahravace textur pracovni).
    class CommandQueueD3D12
    {
        ComPtr<ID3D12CommandQueue> queue;
        ComPtr<ID3D12CommandAllocator> memory;
        ComPtr<ID3D12GraphicsCommandList> commands;
        ComPtr<ID3D12Fence> fence;
        uint64_t submitted = 0;
        bool recording = false;
        std::vector<std::shared_ptr<void>> kept;

    public:

        // COMPUTE = jen kopie a vypocty; karta je dela soubezne s kreslenim jine fronty
        explicit CommandQueueD3D12(ID3D12Device& device, D3D12_COMMAND_LIST_TYPE type = D3D12_COMMAND_LIST_TYPE_DIRECT)
        {
            const D3D12_COMMAND_QUEUE_DESC desc{ .Type = type };
            verifyD3D12(device.CreateCommandQueue(&desc, IID_PPV_ARGS(&queue)), "fronta prikazu nejde vytvorit");
            verifyD3D12(device.CreateCommandAllocator(desc.Type, IID_PPV_ARGS(&memory)), "pamet pro prikazy nejde vytvorit");
            verifyD3D12(device.CreateCommandList(0, desc.Type, memory.Get(), nullptr, IID_PPV_ARGS(&commands)), "seznam prikazu nejde vytvorit");
            verifyD3D12(device.CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&fence)), "pocitadlo hotove prace nejde vytvorit");
            recording = true;
            commands->SetName(type == D3D12_COMMAND_LIST_TYPE_COMPUTE ? L"nahravani textur" : L"kresleni");   // do reportLostDeviceD3D12
        }

        CommandQueueD3D12(const CommandQueueD3D12&) = delete;
        CommandQueueD3D12& operator=(const CommandQueueD3D12&) = delete;

        // fronta sama, pro swap chain (PresenterD3D12)
        ID3D12CommandQueue& queueOnCard() noexcept
        {
            return *queue.Get();
        }

        // Seznam, do ktereho se prave zapisuje; nullptr = predchozi submitAndWait
        // selhal a novy seznam neotevrel (ztracena karta) - kresleni se preskoci.
        ID3D12GraphicsCommandList* list() noexcept
        {
            return recording ? commands.Get() : nullptr;
        }

        // Preda zapsane prikazy karte, pocka na ne a otevre novy seznam. Pri
        // neuspechu prikazy propadnou a pristi volani to zkusi znovu; kdyz se
        // mezitim nemelo kam zapisovat (list() == nullptr), je neuspech i to.
        // Co drzi keep, pri tom zanikne.
        HRESULT submitAndWait() noexcept
        {
            HRESULT result = E_FAIL;
            if (recording)
            {
                recording = false;
                result = commands->Close();
                if (SUCCEEDED(result))
                {
                    ID3D12CommandList* const lists[] = { commands.Get() };
                    queue->ExecuteCommandLists(1, lists);
                    result = queue->Signal(fence.Get(), ++submitted);
                    if (SUCCEEDED(result))
                    {
                        result = wait();
                    }
                }
            }
            if (fence->GetCompletedValue() >= submitted)
            {
                kept.clear();
            }
            const HRESULT reopened = reopen();
            return FAILED(result) ? result : reopened;
        }

        // Podrzi objekt, na ktery odkazuji zapsane prikazy, do konce pristiho
        // submitAndWait. Bez pameti na zapis ho dokonci hned.
        void keep(std::shared_ptr<void> object) noexcept
        {
            if (!object)
            {
                return;
            }
            try
            {
                kept.push_back(std::move(object));
            }
            catch (...)
            {
                submitAndWait();
            }
        }

    private:

        // Karta, ktera zmizi behem cekani, pocitadlo nastavi na nejvyssi hodnotu.
        HRESULT wait() noexcept
        {
            // bez udalosti: volani se vrati, az karta dojde az sem
            if (FAILED(fence->SetEventOnCompletion(submitted, nullptr)))
            {
                while (fence->GetCompletedValue() < submitted)
                {
                    Sleep(1);
                }
            }
            return fence->GetCompletedValue() == UINT64_MAX ? DXGI_ERROR_DEVICE_REMOVED : S_OK;
        }

        HRESULT reopen() noexcept
        {
            // pamet prikazu, ktere karta mozna jeste cte, se prepsat nesmi
            if (fence->GetCompletedValue() < submitted)
            {
                return DXGI_ERROR_WAS_STILL_DRAWING;
            }
            HRESULT result = memory->Reset();
            if (SUCCEEDED(result))
            {
                result = commands->Reset(memory.Get(), nullptr);
            }
            recording = SUCCEEDED(result);
            return result;
        }
    };

}
