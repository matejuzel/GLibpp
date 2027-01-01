#pragma once

#include "Camera.h"
#include "Vec4.h"
#include "WorldPosition.h"

#include <algorithm>
#include <cmath>

namespace GLibpp::Geometry
{

    // Volny pohled (Engine-39): odkud a kam se clovek diva, kdyz se rozhlizi
    // mysi a leti nebo chodi. Obycejna hodnota do stavu hry; o klavesach ani o
    // mysi nevi, hra ji rika o kolik se otocit a sama posouva position.
    //
    //   look.turn(motionX * sensitivity, -motionY * sensitivity);
    //   look.position = look.position + look.direction(ahead, sideways, up) * step;
    //   out.setCamera(look.camera(fov, 0.1f, 500.0f), frame.viewport);
    struct FreeLook
    {
        static constexpr float kMaxPitch = 1.55f;   // rad, kousek pred kolmym pohledem

        WorldPosition position;
        float yaw = 0.0f;     // rad, 0 = pohled do -Z, kladny doprava; nezalamuje se
        float pitch = 0.0f;   // rad, 0 = vodorovne, kladny nahoru

        // Otoci pohled o right doprava a o up nahoru (radiany). Pres kolmy pohled nejde.
        void turn(float right, float up) noexcept
        {
            yaw += right;
            setPitch(pitch + up);
        }

        void setPitch(float wanted) noexcept
        {
            pitch = std::clamp(wanted, -kMaxPitch, kMaxPitch);
        }

        // Smery pohledu, jednotkove (w = 0); right je vzdy vodorovny.
        Vec4 forward() const noexcept
        {
            const float horizontal = std::cos(pitch);
            return Vec4(std::sin(yaw) * horizontal, std::sin(pitch), -std::cos(yaw) * horizontal, 0.0f);
        }

        Vec4 right() const noexcept
        {
            return Vec4(std::cos(yaw), 0.0f, std::sin(yaw), 0.0f);
        }

        Vec4 up() const noexcept
        {
            const float tilt = std::sin(pitch);
            return Vec4(-std::sin(yaw) * tilt, std::cos(pitch), std::cos(yaw) * tilt, 0.0f);
        }

        // Kam se jde: ahead ve smeru pohledu, sideways doprava, upward svisle ve
        // svete. Delka vysledku nic neznamena (nula = stat), rychlost dava hra.
        Vec4 direction(float ahead, float sideways, float upward) const noexcept
        {
            return forward() * ahead + right() * sideways + Vec4(0.0f, upward, 0.0f, 0.0f);
        }

        // Totez po zemi: sklon pohledu chuzi nezpomali.
        Vec4 levelDirection(float ahead, float sideways) const noexcept
        {
            FreeLook level = *this;
            level.pitch = 0.0f;
            return level.direction(ahead, sideways, 0.0f);
        }

        // fovRad = svisly zorny uhel v radianech, viz Camera
        Camera camera(float fovRad, float nearZ, float farZ) const
        {
            return Camera::along(position, forward(), Vec4(0.0f, 1.0f, 0.0f, 0.0f), fovRad, nearZ, farZ);
        }

        // Mezi dvema kroky logiky; yaw se nezalamuje, takze jde rovnou.
        friend FreeLook Lerp(const FreeLook& a, const FreeLook& b, float t)
        {
            FreeLook result;
            result.position = Lerp(a.position, b.position, t);
            result.yaw = a.yaw + (b.yaw - a.yaw) * t;
            result.pitch = a.pitch + (b.pitch - a.pitch) * t;
            return result;
        }
    };

}
