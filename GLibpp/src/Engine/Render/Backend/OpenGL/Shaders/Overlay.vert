#version 460 core
// 2D pres obraz: obdelniky v pixelech od rohu viewportu (OverlayQuad v Overlay.h)
struct Quad
{
    vec4 corners;   // vlevo, nahore, vpravo, dole
    vec4 part;      // u0, v0, u1, v1
    vec4 color;
};

layout(std430, binding = 0) readonly buffer Quads
{
    Quad quads[];
};

// u[0] = roh viewportu, rozmer targetu; u[1].x = 1 s obrazkem
layout(location = 0) uniform vec4 u[2];

out vec2 vUv;
flat out vec4 vPart;
flat out vec4 vColor;

void main()
{
    const vec2 kCorners[6] = vec2[](vec2(0, 0), vec2(1, 0), vec2(0, 1), vec2(0, 1), vec2(1, 0), vec2(1, 1));
    Quad quad = quads[gl_InstanceID];
    vec2 corner = kCorners[gl_VertexID];
    vec2 pixel = u[0].xy + mix(quad.corners.xy, quad.corners.zw, corner);
    vec2 clip = pixel / u[0].zw * 2.0 - 1.0;
    gl_Position = vec4(clip.x, -clip.y, 0.0, 1.0);
    vUv = mix(quad.part.xy, quad.part.zw, corner);
    vPart = vec4(min(quad.part.xy, quad.part.zw), max(quad.part.xy, quad.part.zw));
    vColor = quad.color;
}
