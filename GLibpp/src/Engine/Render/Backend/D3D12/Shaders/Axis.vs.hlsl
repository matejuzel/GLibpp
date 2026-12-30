// ladici osy: usecky z pocatku, u 0-3 mvp, 4 viewport -> target
cbuffer Axis : register(b0)
{
    float4 u[5];
};

struct Varyings
{
    float4 position : SV_Position;
    nointerpolation float4 color : COLOR;
};

[RootSignature("CBV(b0)")]
Varyings main(uint id : SV_VertexID)
{
    float3 axis = float3(id / 2 == 0, id / 2 == 1, id / 2 == 2);
    float4 p = float4(axis * float(id % 2), 1.0);
    float4 clip = float4(dot(u[0], p), dot(u[1], p), dot(u[2], p), dot(u[3], p));
    clip.xy = clip.xy * u[4].xy + clip.w * u[4].zw;
    clip.z = 0.5 * (clip.z + clip.w);   // projekce enginu ma hloubku -1..1, Direct3D 0..1
    Varyings v;
    v.position = clip;
    v.color = float4(axis, 1.0);
    return v;
}
