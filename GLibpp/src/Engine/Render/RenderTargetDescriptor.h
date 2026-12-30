#pragma once

#include <cstdint>
#include "TextureFormat.h"
#include "TextureUsage.h"

namespace GLibpp::Render
{

    struct RenderTargetDescriptor
    {
        // NSDMI jsou nutne: default-konstruovany descriptor drive nesl neurcitou
        // velikost i format a target z nej postaveny mel garbage rozmery
        uint32_t width = 0;
        uint32_t height = 0;
        TextureFormat format = TextureFormat::RGBA8;
        TextureUsage usage = TextureUsage::ColorAttachment;
        // Vzorku na pixel (vyhlazovani hran, Funkce-40): pozadavek, ne slib.
        // Backend da nejvetsi mocninu dvou, kterou umi a ktera ho nepresahuje
        // (ovladac OpenGL smi i vic); tady je pak skutecny. DIB a CUDA kresli vzdy s jednim, textury taky.
        uint32_t samples = 1;

        RenderTargetDescriptor() = default;

        RenderTargetDescriptor(uint32_t w, uint32_t h,
            TextureFormat fmt,
            TextureUsage use)
            : width(w), height(h),
            format(fmt), usage(use)
        {
        }

        // 32 bpp barva = 8 bitu na kanal (tak ji cte i GDI);
        // RGBA32F by byl 128 bpp float per pixel - drive tu bylo omylem prave to
        static RenderTargetDescriptor FramebufferRGBA32bit(uint32_t width, uint32_t height)
        {
            return RenderTargetDescriptor(
                width, height,
                TextureFormat::RGBA8,
                TextureUsage::ColorAttachment
            );
        }

        // textura pro sampling ve fragment shaderu - u DIB backendu texely
        // v pameti bez GDI (viz RenderTargetDIB)
        static RenderTargetDescriptor Texture(uint32_t width, uint32_t height)
        {
            return RenderTargetDescriptor(
                width, height,
                TextureFormat::RGBA8,
                TextureUsage::ShaderResource
            );
        }

        // hloubka jako float - DIB backend testuje NDC z (viz kDepthFar v GuardedBackendDIB);
        // usage byl drive copy-paste ColorAttachment
        static RenderTargetDescriptor Depthbuffer32F(uint32_t width, uint32_t height)
        {
            return RenderTargetDescriptor(
                width, height,
                TextureFormat::Depth32F,
                TextureUsage::DepthAttachment
            );
        }

        // Hloubka, ktera se mezi kreslenim cte v shaderu (mapa stinu, ShadowMap.h)
        static RenderTargetDescriptor ShadowMap32F(uint32_t width, uint32_t height)
        {
            return RenderTargetDescriptor(width, height, TextureFormat::Depth32F, TextureUsage::ShaderResource);
        }
    };

}