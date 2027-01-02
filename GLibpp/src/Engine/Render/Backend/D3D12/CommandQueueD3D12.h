#pragma once

#include "D3D12Api.h"
#include "Log.h"

#include <cstdint>
#include <memory>
#include <new>
#include <utility>
#include <vector>

namespace GLibpp::Render
{

    // Prikazy pro kartu. Direct3D 12 nic neprovadi hned: volani se zapisuji do
    // seznamu a karta je dostane az v submitAndWait(), ktere pocka, az je dokonci.
    //
    // Plati proto: mimo submitAndWait karta nic nedela. Zdroj, na ktery se
    // odkazuji uz zapsane prikazy, smi zaniknout az po dalsim submitAndWait.
    // Vsechno z jednoho vlakna (render, u nahravace pracovni).
    //
    // Cekani ma mez: karta, ktera do longestWaitMs neodpovi, se prohlasi za ztracenou
    // (ID3D12Device5::RemoveDevice). Tim skonci cekani vsech vlaken a dal plati totez,
    // jako kdyby ji odpojily samy Windows (BackendD3D12::deviceLost).
    class CommandQueueD3D12
    {
        ComPtr<ID3D12CommandQueue> queue;
        ComPtr<ID3D12CommandAllocator> memory;
        ComPtr<ID3D12GraphicsCommandList> commands;
        ComPtr<ID3D12Fence> fence;
        struct CloseEvent
        {
            void operator()(HANDLE event) const noexcept
            {
                CloseHandle(event);
            }
        };
        std::unique_ptr<void, CloseEvent> reached;   // Windows ji nastavi, kdyz karta dojde k pocitadlu
        uint32_t longestWaitMs;
        uint64_t submitted = 0;
        bool recording = false;
        std::vector<std::shared_ptr<void>> kept;

    public:

        // Kdyz se karta neozvala ani po odebrani, zustane az do konce programu v pameti
        // schvalne to, co fronta vlastni a co drzi keep. Za ostatni (targety, bloky meshu,
        // pamet snimku) neruci: to patri backendu a ten ho uvolni, karta uz je odebrana.
        ~CommandQueueD3D12()
        {
            if (fence && !isIdle()) [[unlikely]]
            {
                Core::Log::error("Direct3D 12: karta prace nedokoncila, jeji pamet se neuvolni");
                new (std::nothrow) std::vector<std::shared_ptr<void>>(std::move(kept));
                (void)queue.Detach();
                (void)memory.Detach();
                (void)commands.Detach();
                (void)fence.Detach();
                (void)reached.release();   // cekani, ktere se vzdalo, ji ma u pocitadla porad prihlasenou
            }
        }

        // Skoncila karta se vsim, co kdy dostala?
        bool isIdle() const noexcept
        {
            return fence->GetCompletedValue() >= submitted;
        }

        // Windows samy zasahnou po 2 s; sem se dojde, jen kdyz se jim to nepovede.
        static constexpr uint32_t kLongestWaitMs = 10000;

        // vlastni fronta, ktera umi i kreslit
        explicit CommandQueueD3D12(ID3D12Device& device, uint32_t longestWaitMs = kLongestWaitMs)
            : longestWaitMs(longestWaitMs)
        {
            const D3D12_COMMAND_QUEUE_DESC desc{ .Type = D3D12_COMMAND_LIST_TYPE_DIRECT };
            verifyD3D12(device.CreateCommandQueue(&desc, IID_PPV_ARGS(&queue)), "fronta prikazu nejde vytvorit");
            open(device, L"kresleni");
        }

        // seznam prikazu do fronty, kterou pouziva i nekdo jiny (UploadQueueD3D12); name jde do reportLostDeviceD3D12
        CommandQueueD3D12(ID3D12Device& device, ID3D12CommandQueue& shared, const wchar_t* name)
            : queue(&shared), longestWaitMs(kLongestWaitMs)
        {
            open(device, name);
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
            if (isIdle())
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

        void open(ID3D12Device& device, const wchar_t* name)
        {
            const D3D12_COMMAND_LIST_TYPE type = queue->GetDesc().Type;
            verifyD3D12(device.CreateCommandAllocator(type, IID_PPV_ARGS(&memory)), "pamet pro prikazy nejde vytvorit");
            verifyD3D12(device.CreateCommandList(0, type, memory.Get(), nullptr, IID_PPV_ARGS(&commands)), "seznam prikazu nejde vytvorit");
            verifyD3D12(device.CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&fence)), "pocitadlo hotove prace nejde vytvorit");
            reached.reset(CreateEventW(nullptr, FALSE, FALSE, nullptr));
            if (!reached)
            {
                verifyD3D12(HRESULT_FROM_WIN32(GetLastError()), "udalost pro cekani na kartu nejde vytvorit");
            }
            kept.reserve(64);   // at bezny snimek nealokuje
            recording = true;
            commands->SetName(name);
        }

        // Karta, ktera zmizi behem cekani, pocitadlo nastavi na nejvyssi hodnotu.
        HRESULT wait() noexcept
        {
            const ULONGLONG start = GetTickCount64();
            const bool notified = SUCCEEDED(fence->SetEventOnCompletion(submitted, reached.get()));
            while (fence->GetCompletedValue() < submitted)
            {
                const ULONGLONG waited = GetTickCount64() - start;
                if (waited >= longestWaitMs) [[unlikely]]
                {
                    giveUpCard();
                    break;
                }
                // udalost muze byt nastavena jeste z cekani, ktere se vzdalo; rozhoduje pocitadlo
                WaitForSingleObject(reached.get(), notified ? DWORD(longestWaitMs - waited) : 1);
            }
            const uint64_t completed = fence->GetCompletedValue();
            if (completed == UINT64_MAX)
            {
                return DXGI_ERROR_DEVICE_REMOVED;
            }
            return completed < submitted ? DXGI_ERROR_DEVICE_HUNG : S_OK;
        }

        void giveUpCard() noexcept
        {
            Core::Log::error("Direct3D 12: karta neodpovedela do %u ms, povazuje se za ztracenou", longestWaitMs);
            ComPtr<ID3D12Device5> device;
            if (FAILED(queue->GetDevice(IID_PPV_ARGS(&device))))
            {
                return;
            }
            device->RemoveDevice();
            // pocitadla se na odebrane karte dokonci, nikde ale neni receno, ze hned
            constexpr ULONGLONG kLongestRemovalMs = 2000;
            const ULONGLONG start = GetTickCount64();
            while (!isIdle() && GetTickCount64() - start < kLongestRemovalMs)
            {
                Sleep(1);
            }
        }

        HRESULT reopen() noexcept
        {
            // pamet prikazu, ktere karta mozna jeste cte, se prepsat nesmi
            if (!isIdle())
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
