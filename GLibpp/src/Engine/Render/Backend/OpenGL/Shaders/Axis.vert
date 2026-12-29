#version 460 core
// ladici osy: usecky z pocatku, u 0-3 mvp, 4 viewport -> target
layout(location = 0) uniform vec4 u[5];
flat out vec4 vColor;
void main()
{
    vec3 axis = vec3(equal(ivec3(gl_VertexID / 2), ivec3(0, 1, 2)));
    vec4 p = vec4(axis * float(gl_VertexID % 2), 1.0);
    vec4 clip = vec4(dot(u[0], p), dot(u[1], p), dot(u[2], p), dot(u[3], p));
    clip.xy = clip.xy * u[4].xy + clip.w * u[4].zw;
    gl_Position = clip;
    vColor = vec4(axis, 1.0);
}
