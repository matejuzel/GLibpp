#version 460 core
// DepthPanel.frag pro hloubku s vic vzorky na pixel (bere prvni)
// u: 0 image, 1 source (x, y, sirka, vyska), 2 near, far, stupnice (DepthPanel::Constants)
layout(location = 0) uniform vec4 u[3];
layout(binding = 0) uniform sampler2DMS depth;
layout(location = 0) out vec4 color;

// DistanceGray (DepthRange.h): logaritmicka stupnice vzdalenosti, near bila
float gray(ivec2 texel)
{
    float d = clamp(texelFetch(depth, texel, 0).r, 0.0, 1.0);
    float far01 = u[2].z > 0.0 ? log(u[2].y / (u[2].y - d * (u[2].y - u[2].x))) * u[2].z : d;
    return clamp(1.0 - far01, 0.0, 1.0);
}

void main()
{
    vec2 inside = (gl_FragCoord.xy - u[0].xy) / u[0].zw;
    if (u[0].z < 1.0 || any(lessThan(inside, vec2(0.0))) || any(greaterThanEqual(inside, vec2(1.0))))
    {
        color = vec4(0.0, 0.0, 0.0, 1.0);
        return;
    }
    // prumer 4 x 4 mist pixelu, at zmenseny obrazek nezrni
    ivec2 first = ivec2(u[1].xy), last = first + ivec2(u[1].zw) - 1;
    float sum = 0.0;
    for (int i = 0; i < 16; ++i)
    {
        vec2 at = inside + (vec2(i % 4, i / 4) - 1.5) / (4.0 * u[0].zw);
        ivec2 texel = clamp(ivec2(u[1].xy + at * u[1].zw), first, last);
        sum += gray(texel);
    }
    color = vec4(vec3(sum / 16.0), 1.0);
}
