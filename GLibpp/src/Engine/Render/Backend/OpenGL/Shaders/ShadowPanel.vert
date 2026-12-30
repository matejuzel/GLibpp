#version 460 core
// mapa stinu jako obrazek: rozsah hloubky kazdeho ze ctyr pasem
// u: 0 image, 1 source (x, y, sirka, vyska), 2 near, far, stupnice (DepthPanel::Constants)
layout(location = 0) uniform vec4 u[3];
layout(binding = 0) uniform sampler2D depth;
flat out vec4 nearest;
flat out vec4 farthest;

void main()
{
    gl_Position = vec4(gl_VertexID == 1 ? 3.0 : -1.0, gl_VertexID == 2 ? 3.0 : -1.0, 0.0, 1.0);
    nearest = vec4(1.0);
    farthest = vec4(0.0);
    if (u[0].z < 1.0 || u[2].y > 0.0)   // bodova svetla rozsah nepotrebuji
    {
        return;
    }
    // kazdy nekolikaty texel staci; pasma jsou 2 x 2 (ShadowMap::tile)
    const int kSteps = 64;
    ivec2 size = ivec2(u[1].zw) / 2;
    for (int i = 0; i < 4; ++i)
    {
        for (int j = 0; j < kSteps * kSteps; ++j)
        {
            ivec2 texel = ivec2(i % 2, i / 2) * size + ivec2(j % kSteps, j / kSteps) * size / kSteps;
            float d = texelFetch(depth, texel, 0).r;
            if (d < 1.0)
            {
                nearest[i] = min(nearest[i], d);
                farthest[i] = max(farthest[i], d);
            }
        }
    }
}
