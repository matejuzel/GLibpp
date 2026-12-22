#pragma once

#include "StableRegistry.h"
#include "MeshData.h"

// dopredna deklarace - vnoreny Handle na typu T nezavisi
namespace GLibpp::Geometry { struct MeshInstance; }
namespace GLibpp::Assets { struct TextureData; }

namespace GLibpp::Assets {

// jednotny handle system: Core::Handle<T> (Handle.h), vydava ho StableRegistry<T>
// (typova bezpecnost zdarma - MeshHandle nelze priradit do TargetHandle apod.)
using MeshHandle         = Core::StableRegistry<Geometry::MeshData>::Handle;
using MeshInstanceHandle = Core::StableRegistry<Geometry::MeshInstance>::Handle;
using TextureHandle      = Core::StableRegistry<TextureData>::Handle;

inline constexpr MeshHandle         MESH_HANDLE_INVALID          = Core::StableRegistry<Geometry::MeshData>::INVALID;
inline constexpr MeshInstanceHandle MESH_INSTANCE_HANDLE_INVALID = Core::StableRegistry<Geometry::MeshInstance>::INVALID;
inline constexpr TextureHandle      TEXTURE_HANDLE_INVALID       = Core::StableRegistry<TextureData>::INVALID;

}
