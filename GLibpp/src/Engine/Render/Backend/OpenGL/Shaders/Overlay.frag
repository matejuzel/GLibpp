#version 460 core
layout(location = 0) uniform vec4 u[2];
layout(binding = 0) uniform sampler2D image;

in vec2 vUv;
flat in vec4 vPart;
flat in vec4 vColor;
layout(location = 0) out vec4 color;

void main()
{
    color = vColor;
    if (u[1].x > 0.0)
    {
        // filtr nesmi na okraji sahnout na sousedni znak ani na protejsi stranu obrazku
        vec2 halfTexel = 0.5 / vec2(textureSize(image, 0));
        color *= texture(image, clamp(vUv, vPart.xy + halfTexel, vPart.zw - halfTexel));
    }
}
