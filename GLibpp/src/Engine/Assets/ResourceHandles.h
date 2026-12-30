#pragma once

#include "StableRegistry.h"
#include "MeshData.h"

// dopredna deklarace - vnoreny Handle na typu T nezavisi
namespace GLibpp::Assets
{
    struct TextureData;
    struct Material;
    struct StaticSet;
}

namespace GLibpp::Assets
{

// jednotny handle system: Core::Handle<T> (Handle.h), vydava ho StableRegistry<T>
// (typova bezpecnost zdarma - MeshHandle nelze priradit do TargetHandle apod.)
using MeshHandle         = Core::StableRegistry<Geometry::MeshData>::Handle;
using TextureHandle      = Core::StableRegistry<TextureData>::Handle;
using MaterialHandle     = Core::StableRegistry<Material>::Handle;
using StaticSetHandle    = Core::StableRegistry<StaticSet>::Handle;

inline constexpr MeshHandle         MESH_HANDLE_INVALID          = Core::StableRegistry<Geometry::MeshData>::INVALID;
inline constexpr TextureHandle      TEXTURE_HANDLE_INVALID       = Core::StableRegistry<TextureData>::INVALID;
inline constexpr MaterialHandle     MATERIAL_HANDLE_INVALID      = Core::StableRegistry<Material>::INVALID;
inline constexpr StaticSetHandle    STATIC_SET_HANDLE_INVALID    = Core::StableRegistry<StaticSet>::INVALID;

}
