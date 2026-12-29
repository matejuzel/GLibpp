#version 460 core
#extension GL_GOOGLE_include_directive : require
#include "MeshCommon.glsl"

// Barvy se pocitaji v celych urovnich 0..255 jako na DIB. Rozdil je jen ve
// filtraci: misto RIP-map vybira uroven a vzorkuje sama karta.

layout(binding = 0) uniform sampler2D image;

flat in vec4 vColor;
flat in float vIntensity;
in vec3 vNormal;
in vec2 vUv;
layout(location = 0) out vec4 color;

ivec4 levels(vec4 c) { return ivec4(c * 255.0 + 0.5); }

ivec4 surface()
{
    int id = shaderId();
    ivec4 base = ivec4(vColor);
    if (id == kUvDebug) return ivec4(ivec2(gl_FragCoord.xy * u[5].xy * 255.0) & 255, 0, 255);
    if (id == kLambert) return ivec4(vColor.rgb * vIntensity, base.a);
    if (id == kSmooth) {
        float len = length(vNormal);
        return ivec4(vColor.rgb * lambert(len > 0.0 ? vNormal / len : vec3(0.0)), base.a);
    }
    if (u[5].z == 0.0) return id == kTexturedLit ? ivec4(vColor.rgb * vIntensity, base.a) : base;

    if (id == kTextured) {
        ivec2 size = textureSize(image, 0);
        return levels(texelFetch(image, min(ivec2(fract(vUv) * vec2(size)), size - 1), 0));
    }
    if (id == kBilinear) return levels(textureLod(image, vUv, 0.0));
    if (id == kAniso) return levels(texture(image, vUv));
    if (id == kTexturedLit) {
        ivec3 lit = (levels(texture(image, vUv)).rgb * int(vIntensity * 256.0)) >> 8;
        return ivec4((lit * (ivec3(u[6].rgb) + 1)) >> 8, 255);
    }
    return base;
}

float fogLevel(float level) { return max(level, -60.0); }

// fogAmount (Fog.h)
float fogAmount()
{
    vec2 p = floor(gl_FragCoord.xy);
    vec2 ray = u[8].xz + p * u[8].yw;
    float w = 1.0 / gl_FragCoord.w;
    float ray2 = 1.0 + dot(ray, ray);
    float thickness = u[7].w * w * sqrt(ray2);
    if (u[2].x > 0.0) {
        float rise = w * (u[3].x + dot(p, u[3].yz));
        rise += u[2].w * (w * w * ray2 - rise * rise);
        float pointLevel = fogLevel(u[2].y + rise * u[2].x);
        float stepLevel = pointLevel - fogLevel(u[2].y);
        float pointExp = exp(-pointLevel);
        thickness *= abs(stepLevel) < 0.02 ? 0.5 * (u[2].z + pointExp) : (u[2].z - pointExp) / stepLevel;
    }
    float amount = 1.0 - exp(-thickness);
    return amount > 0.0 ? amount : 0.0;   // NaN = bez mlhy, jako Fog.h
}

void main()
{
    ivec4 c = surface();
    if (u[7].w > 0.0) {
        int weight = int(fogAmount() * 256.0 + 0.5);
        c.rgb = (c.rgb * (256 - weight) + ivec3(u[7].rgb) * weight) >> 8;
    }
    color = vec4(c) / 255.0;
}
