#pragma once

#include "DrawingState.h"
#include "Fog.h"
#include "FragmentShaderId.h"
#include "MeshDrawItem.h"
#include "Mtx4.h"
#include "PointLight.h"
#include "ShadowMap.h"
#include "VertexProgram.h"
#include "Viewport.h"

#include <algorithm>
#include <cstdint>
#include <cstring>

namespace GLibpp::Render
{

    // Konstanty jednoho kresleni pro backendy, kde kresli karta (OpenGL, Direct3D
    // 12). Shadery obou je ctou jako pole ctveric u[] se stejnym rozlozenim.

    // u: 0 viewport -> target (meritko xy, posun zw), 1 smer ke svetlu + sila normalove mapy (0 = bez ni),
    // 2 invFalloff, cameraLevel, cameraExp, groundBend, 3 rise0, riseDX, riseDY, posun U,
    // 4 x = shader, y = drateny model, z = prah alfa testu (0 = vypnuty), w = mesh ma normaly,
    // 5 xy = 1 / rozmer viewportu, z = je textura, w = mesh ma barvy vrcholu,
    // 6 ladici odstin 0..255 + posun V, 7 barva mlhy 0..255 + hustota,
    // 8 paprsek pixelu (rayX0, rayDX, rayY0, rayDY),
    // 9 barva svetla ze smeru + vzorku na pixel (0 = kresli se mapa stinu, x je pak Material::shadowOpacity), 10 barva svetla odevsad (0..1) + cteni mapy pro mekky stin,
    // 11 az 13 Block vertex shaderu (Assets::VertexBlock),
    // 14 az 28 stiny (ShadowMap::constants); u[27].x = 0 bez nich,
    // 29 az 32 bodova svetla (PointLights::constants); u[29].x = jejich pocet,
    // 33 x = odlesk (0 = bez nej), y = jeho ostrost,
    // z = kolik vlastnich hodnot ma vrchol (MeshData::customCount), w = Material::nearFadeEnd,
    // 34 mekky okraj (Material::softDistance, 0 = vypnuty); y, z = prvky projekce, ze
    // kterych se z hloubky spocte vzdalenost: z / (hloubka v NDC + y);
    // w = Material::nearFadeStart, u michaneho povrchu zaporne (0 = u kamery se nic neztraci).
    // 35 zkresleni obrazu za povrchem (Material::distortion): x, y = posun v pixelech na
    // jednotku odklonu normaly ve vzdalenosti 1 (0 = vypnuto), z = hloubka sceny jde cist,
    // 36 stredy krajnich pixelu viewportu (vlevo, nahore, vpravo, dole), dal obraz nesaha,
    // 37 druha vrstva normalove mapy: x = meritko (0 = neni), yz = posun UV pricteny po zvetseni;
    // w = hloubka povrchu v obraze (Material::parallaxDepth, 0 = vypnuta, zaporna = bez perspektivy; zatim ji cte jen Direct3D 12),
    // 38 posunuti povrchu (DrawingState::displacement, 0 = vypnute), 1 / displacementTile, dosah, nejkratsi hrana,
    // 39 xyz = odkud se dosah meri, v prostoru pohledu (ve stinovem pruchodu kamera videna ze svetla),
    // 40 namereny povrch (Material::measured): x, z, 1 / sirka, 1 / hloubka, 41 x = jeho rozsah vysek (0 = bez nej).
    inline constexpr int kVertexBlockRow = 11;
    inline constexpr int kShadowRow = 14;
    inline constexpr int kPointLightRow = kShadowRow + ShadowMap::kConstantRows;
    inline constexpr int kSpecularRow = kPointLightRow + PointLights::kConstantRows;
    inline constexpr int kSoftRow = kSpecularRow + 1;
    inline constexpr int kDistortionRow = kSoftRow + 1;
    inline constexpr int kSecondNormalRow = kDistortionRow + 2;
    inline constexpr int kDisplacementRow = kSecondNormalRow + 1;
    inline constexpr int kMeasuredRow = kDisplacementRow + 2;
    inline constexpr int kMeshConstantRows = kMeasuredRow + 2;
    static_assert(kMeshConstantRows == 42);   // u[42] v MeshCommon.glsl a MeshCommon.hlsli
    static_assert(sizeof(Assets::VertexBlock) == (kShadowRow - kVertexBlockRow) * 4 * sizeof(float));

    struct MeshConstants
    {
        float u[kMeshConstantRows][4] = {};
    };

    // u ladicich os: 0 az 3 matice, 4 viewport -> target
    inline constexpr int kAxisConstantRows = 5;

    struct AxisConstants
    {
        float u[kAxisConstantRows][4];
        int32_t left, top, right, bottom;   // viewport uvnitr targetu, mimo nej se nekresli
    };

    // 2D pres obraz: u[] shaderu Overlay
    inline constexpr int kOverlayConstantRows = 2;

    struct OverlayConstants
    {
        float u[kOverlayConstantRows][4];
    };

    inline OverlayConstants overlayConstants(const Viewport& viewport, uint32_t targetWidth, uint32_t targetHeight, bool hasImage) noexcept
    {
        return OverlayConstants{ {
            { float(viewport.x), float(viewport.y), float(targetWidth), float(targetHeight) },
            { hasImage ? 1.0f : 0.0f, 0.0f, 0.0f, 0.0f },
        } };
    }

    // Jedna instance v bufferu instanci; matice po radcich, barva 0..255.
    // Ve stinovem pruchodu je color[3] = detail::sieveShift a modelView
    // (pohled svetla) jen tam, kde se vrcholy hybou (vertex shader, posunuti povrchu); jinak nuly.
    struct InstanceData
    {
        float mvp[16];
        float modelView[16];
        float color[4];
    };

    static_assert(sizeof(InstanceData) == 36 * sizeof(float));

    // cisla shaderu v MeshCommon.glsl a MeshCommon.hlsli
    static_assert(int(Assets::FragmentShaderId::Solid) == 0 && int(Assets::FragmentShaderId::Lambert) == 1
        && int(Assets::FragmentShaderId::UvDebug) == 2 && int(Assets::FragmentShaderId::Textured) == 3
        && int(Assets::FragmentShaderId::TexturedBilinear) == 4 && int(Assets::FragmentShaderId::TexturedAniso) == 5
        && int(Assets::FragmentShaderId::TexturedLit) == 6 && int(Assets::FragmentShaderId::SmoothLambert) == 7
        && int(Assets::FragmentShaderId::TexturedLitColored) == 8
        && int(Assets::FragmentShaderId::Count) == 9, "novy shader: doplnit do MeshCommon a Mesh.frag / Mesh.ps.hlsl obou backendu");

    namespace detail
    {

        inline void set(float (&row)[4], float x, float y, float z, float w) noexcept
        {
            row[0] = x;
            row[1] = y;
            row[2] = z;
            row[3] = w;
        }

        // slozky ARGB barvy 0..255
        inline void setRgb(float (&row)[4], uint32_t argb, float w) noexcept
        {
            set(row, float((argb >> 16) & 0xFFu), float((argb >> 8) & 0xFFu), float(argb & 0xFFu), w);
        }

        // O kolik posunout sito poloprusvitneho stinu (Mesh.frag), 0 az 8, vertex shader k tomu pricte poradi ctyruhelniku: podle
        // umisteni objektu ve svete, at dva objekty za sebou nezakryji tytez texely.
        inline float sieveShift(const Mtx4& world) noexcept
        {
            uint32_t mixed = 0;
            for (int i = 0; i < 12; ++i)
            {
                const float at = world.at(i / 4, i % 4);
                uint32_t bits = 0;
                std::memcpy(&bits, &at, sizeof(bits));
                mixed = (mixed ^ bits) * 2654435761u;
                mixed ^= mixed >> 15;
            }
            return float(mixed % 9u);
        }

        // NDC viewportu -> NDC celeho targetu: meritko x, y a posun x, y
        inline void viewportToTarget(const Viewport& v, float width, float height, float (&out)[4]) noexcept
        {
            out[0] = float(v.width) / width;
            out[1] = float(v.height) / height;
            out[2] = (2.0f * float(v.x) + float(v.width)) / width - 1.0f;
            out[3] = 1.0f - (2.0f * float(v.y) + float(v.height)) / height;   // y viewportu roste dolu
        }

    }

    // Co maji vsechny instance kresleni spolecne; width a height = rozmer targetu.
    inline MeshConstants meshConstants(const DrawingState& drawingState, uint32_t width, uint32_t height,
                                       bool normals, bool colors, uint32_t customCount, bool textured, bool normalMapped, bool wired, uint32_t samples) noexcept
    {
        using detail::set;
        using detail::setRgb;
        MeshConstants out;
        auto& u = out.u;
        const Viewport area = drawingState.getViewport();
        detail::viewportToTarget(area, float(width), float(height), u[0]);
        // alfa test: jeho prah 1 az 255, 0 = vypnuty
        const bool alphaTested = drawingState.alphaTest && !drawingState.blend && !wired;
        set(u[4], float(drawingState.fragmentShader), wired ? 1.0f : 0.0f,
            alphaTested ? float(drawingState.alphaTestLevel) : 0.0f, normals ? 1.0f : 0.0f);
        set(u[5], 1.0f / float(area.width), 1.0f / float(area.height), textured ? 1.0f : 0.0f, colors ? 1.0f : 0.0f);
        u[3][3] = drawingState.uvOffset.u;
        u[6][3] = drawingState.uvOffset.v;
        const Assets::VertexBlock block = drawingState.vertexBlock(*drawingState.vertexShader);
        std::memcpy(u[kVertexBlockRow], block.data, sizeof(block.data));
        if (drawingState.movesSurface())
        {
            set(u[kDisplacementRow], drawingState.displacement, 1.0f / drawingState.displacementTile,
                drawingState.displacementReach, drawingState.displacementFinest);
            const Assets::Material::MeasuredSurface& measured = drawingState.measured;
            if (measured.heightRange > 0.0f)
            {
                set(u[kMeasuredRow], measured.x, measured.z, 1.0f / measured.width, 1.0f / measured.depth);
                u[kMeasuredRow + 1][0] = measured.heightRange;
            }
            if (drawingState.shadowPass)
            {
                const Vec4 viewer = drawingState.getModelView(Mtx4::Identity()) * drawingState.shadowViewer;
                set(u[kDisplacementRow + 1], viewer.x, viewer.y, viewer.z, 0.0f);
            }
        }
        if (drawingState.shadowPass)
        {
            u[9][0] = drawingState.shadowOpacity;
            u[kSpecularRow][2] = float(customCount);   // vrcholy se hybou i ve stinu
            return out;   // jen hloubka: svetlo, mlha ani stiny se nectou
        }

        drawingState.lightDirectionView(u[1][0], u[1][1], u[1][2]);
        const bool lit = !wired && Assets::usesNormalMap(drawingState.fragmentShader);
        u[1][3] = normalMapped && lit ? drawingState.normalStrength : 0.0f;
        set(u[kSpecularRow], lit ? std::clamp(drawingState.specular, 0.0f, 1.0f) : 0.0f,
            std::clamp(drawingState.shininess, 1.0f, 1000.0f), float(customCount), 0.0f);
        if (drawingState.blend && !wired && drawingState.softDistance > 0.0f)
        {
            // projekce je po radcich: z radku hloubky meritko a posun. Vzorec plati
            // jen pro perspektivu (w = vzdalenost), jinak okraj zustane vypnuty.
            const Mtx4 projection = drawingState.getProjection();
            const bool perspective = projection.at(3, 2) != 0.0f;
            if (perspective)
            {
                set(u[kSoftRow], drawingState.softDistance, projection.at(2, 2), projection.at(2, 3), 0.0f);
            }
        }
        if (u[1][3] != 0.0f && drawingState.secondNormalScale > 0.0f)
        {
            // UV v pixel shaderu uz maji posun prvni vrstvy; druha ho mit nema
            const float scale = drawingState.secondNormalScale;
            const float offsetU = drawingState.secondNormalOffset.u - drawingState.uvOffset.u * scale;
            const float offsetV = drawingState.secondNormalOffset.v - drawingState.uvOffset.v * scale;
            set(u[kSecondNormalRow], scale, offsetU, offsetV, 0.0f);
        }
        if (u[1][3] != 0.0f && !drawingState.alphaTest && !drawingState.distorts(wired))
        {
            const bool perspective = drawingState.getProjection().at(3, 2) != 0.0f;
            const float parallaxDepth = std::min(drawingState.parallaxDepth, 1.0f);   // nasobek od hry muze pretect
            u[kSecondNormalRow][3] = perspective ? parallaxDepth : -parallaxDepth;
        }
        if (drawingState.distorts(wired))
        {
            const Mtx4 projection = drawingState.getProjection();
            const float pixelsAcross = 0.5f * float(area.width) * projection.at(0, 0);
            const float pixelsDown = -0.5f * float(area.height) * projection.at(1, 1);
            set(u[kDistortionRow], drawingState.distortion * pixelsAcross, drawingState.distortion * pixelsDown, 1.0f, 0.0f);
            const float right = std::min(float(area.x) + float(area.width), float(width));
            const float bottom = std::min(float(area.y) + float(area.height), float(height));
            set(u[kDistortionRow + 1], float(area.x) + 0.5f, float(area.y) + 0.5f, right - 0.5f, bottom - 0.5f);
        }
        if (!wired && drawingState.nearFadeStart > 0.0f)
        {
            u[kSoftRow][3] = drawingState.blend ? -drawingState.nearFadeStart : drawingState.nearFadeStart;
            u[kSpecularRow][3] = drawingState.nearFadeEnd;
        }
        const LightColor& diffuse = drawingState.lightDiffuse;
        const LightColor& ambient = drawingState.lightAmbient;
        set(u[9], diffuse.r, diffuse.g, diffuse.b, float(samples));
        set(u[10], ambient.r, ambient.g, ambient.b, float(drawingState.softShadowSamples));
        if (drawingState.shadows.enabled())
        {
            drawingState.shadows.constants(drawingState.getModelView(Mtx4::Identity()), u + kShadowRow);
        }
        if (drawingState.pointLights.count > 0)
        {
            drawingState.pointLights.constants(drawingState.getModelView(Mtx4::Identity()), u + kPointLightRow);
        }
        setRgb(u[6], drawingState.textureTint, drawingState.uvOffset.v);
        if (const Fog fog = drawingState.fog(); fogEnabled(fog))
        {
            setRgb(u[7], fog.color, fog.density);
            set(u[8], fog.rayX0, fog.rayDX, fog.rayY0, fog.rayDY);
            set(u[2], fog.invFalloff, fog.cameraLevel, fog.cameraExp, fog.groundBend);
            set(u[3], fog.rise0, fog.riseDX, fog.riseDY, drawingState.uvOffset.u);
        }
        return out;
    }

    inline void writeInstance(InstanceData& out, const DrawingState& drawingState, const MeshDrawItem& item) noexcept
    {
        std::memcpy(out.mvp, drawingState.getModelViewProjection(item.transform).getRawData(), sizeof(out.mvp));
        if (drawingState.shadowPass)
        {
            // osvetleni se nepocita, polohu v prostoru svetla cte jen shader s vlastnim posunem
            if (drawingState.vertexShader->moves || drawingState.movesSurface())
            {
                std::memcpy(out.modelView, drawingState.getModelView(item.transform).getRawData(), sizeof(out.modelView));
            }
            else
            {
                std::memset(out.modelView, 0, sizeof(out.modelView));
            }
            detail::set(out.color, 0.0f, 0.0f, 0.0f, drawingState.shadowOpacity < 1.0f ? detail::sieveShift(item.transform) : 0.0f);
            return;
        }
        std::memcpy(out.modelView, drawingState.getModelView(item.transform).getRawData(), sizeof(out.modelView));
        detail::set(out.color, float(item.color.r), float(item.color.g), float(item.color.b), float(item.color.a));
    }

    inline AxisConstants axisConstants(const DrawingState& drawingState, uint32_t targetWidth, uint32_t targetHeight, const Mtx4& transform) noexcept
    {
        AxisConstants out;
        std::memcpy(out.u[0], drawingState.getModelViewProjection(transform).getRawData(), 16 * sizeof(float));
        const Viewport area = drawingState.getViewport();
        detail::viewportToTarget(area, float(targetWidth), float(targetHeight), out.u[4]);

        const int64_t width = targetWidth, height = targetHeight;
        out.left = int32_t(std::min<int64_t>(area.x, width));
        out.top = int32_t(std::min<int64_t>(area.y, height));
        out.right = int32_t(std::min<int64_t>(int64_t(area.x) + area.width, width));
        out.bottom = int32_t(std::min<int64_t>(int64_t(area.y) + area.height, height));
        return out;
    }

}
