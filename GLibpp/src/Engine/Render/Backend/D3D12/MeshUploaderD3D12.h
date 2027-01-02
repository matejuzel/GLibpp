#pragma once

#include "CommandQueueD3D12.h"
#include "D3D12Api.h"
#include "MeshD3D12.h"
#include "MeshData.h"
#include "UploadQueueD3D12.h"

#include <memory>

namespace GLibpp::Render
{

    // Nahravac siti pro BackendD3D12 (backlog Streaming-20, kontrakt v MeshStreaming.h).
    // Jako TextureUploaderD3D12 ma vlastni spojeni a seznam prikazu, frontu maji spolecnou
    // (UploadQueueD3D12) a zarizeni je tentyz objekt jako v backendu. Spojeni vznika s prvni siti a po selhani znovu.
    template <D3D12Context Context>
    class MeshUploaderD3D12
    {

        struct Connection
        {
            Context context;
            std::shared_ptr<UploadQueueD3D12> queue = UploadQueueD3D12::of(context.device());
            CommandQueueD3D12 commands{ context.device(), queue->onCard(), L"nahravani siti" };
        };
        std::unique_ptr<Connection> connection;

    public:

        MeshUploaderD3D12() noexcept = default;

        MeshUploaderD3D12(const MeshUploaderD3D12&) = delete;
        MeshUploaderD3D12& operator=(const MeshUploaderD3D12&) = delete;

        // Pracovni vlakno; vrati se, az je sit na karte cela. Selhani hazi.
        std::shared_ptr<MeshD3D12> stage(const Geometry::MeshData& mesh)
        {
            try
            {
                if (!connection)
                {
                    connection = std::make_unique<Connection>();
                }
                verifyVideoMemoryD3D12(connection->context, MeshD3D12::bytesOf(mesh), "streamovana sit");
                return std::make_shared<MeshD3D12>(connection->context.device(), connection->commands, mesh);
            }
            catch (...)
            {
                connection.reset();
                throw;
            }
        }
    };

}
