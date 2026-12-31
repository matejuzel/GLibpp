cbuffer Overlay : register(b0)
{
    float4 u[2];
};

Texture2D<float4> image : register(t1);
SamplerState smooth : register(s0);

float4 main(float4 position : SV_Position, float2 uv : UV, nointerpolation float4 part : PART,
            nointerpolation float4 color : COLOR) : SV_Target
{
    if (u[1].x > 0.0)
    {
        // filtr nesmi na okraji sahnout na sousedni znak ani na protejsi stranu obrazku
        float2 size;
        image.GetDimensions(size.x, size.y);
        float2 halfTexel = 0.5 / size;
        color *= image.Sample(smooth, clamp(uv, part.xy + halfTexel, part.zw - halfTexel));
    }
    return color;
}
