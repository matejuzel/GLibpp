#version 460 core
// mapa stinu jako obrazek: nejbliz svetlu bila, nejdal tmava, prazdno cerne
// u: 0 image, 1 source (x, y, sirka, vyska), 2 near, far, stupnice (DepthPanel::Constants)
layout(location = 0) uniform vec4 u[3];
layout(binding = 0) uniform sampler2D depth;
flat in vec4 nearest;
flat in vec4 farthest;
layout(location = 0) out vec4 color;

float gray(ivec2 texel)
{
    float d = texelFetch(depth, texel, 0).r;
    if (d >= 1.0)
    {
        return 0.0;
    }
    if (u[2].y > 0.0)
    {
        // bodova svetla: vzdalenost od svetla ku dosahu (DepthRange::distance)
        return 1.0 - 0.9 * clamp(u[2].x / (u[2].y - d * (u[2].y - u[2].x)), 0.0, 1.0);
    }
    ivec2 tile = texel / (ivec2(u[1].zw) / 2);
    int i = tile.x + 2 * tile.y;
    float span = farthest[i] - nearest[i];
    float far01 = span > 0.0 ? clamp((d - nearest[i]) / span, 0.0, 1.0) : 0.0;
    return 1.0 - 0.9 * far01;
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
