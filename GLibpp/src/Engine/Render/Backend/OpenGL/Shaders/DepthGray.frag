#version 460 core
// convertDepthToGrayScalar (DepthToGray.h); karta uklada hloubku 0..1 misto
// NDC -1..1, takze (1 - z) / 2 je tady 1 - hloubka
layout(binding = 0) uniform sampler2D depth;
layout(location = 0) out vec4 color;
void main()
{
    float t = clamp(1.0 - texelFetch(depth, ivec2(gl_FragCoord.xy), 0).r, 0.0, 1.0);
    color = vec4(vec3(floor(sqrt(sqrt(t)) * 255.0)) / 255.0, 1.0);
}
