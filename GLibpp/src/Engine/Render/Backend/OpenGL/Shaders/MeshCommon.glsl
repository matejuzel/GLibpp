// Spolecne pro vsechny shadery meshe. Rozlozeni u popisuje DrawConstants.h.

layout(location = 0) uniform vec4 u[22];

const int kLambert = 1, kUvDebug = 2, kTextured = 3, kBilinear = 4, kAniso = 5, kTexturedLit = 6, kSmooth = 7,
          kTexturedLitColored = 8;

// vzorku na pixel
int samples()
{
    return int(u[9].w);
}

int shaderId()
{
    return int(u[4].x);
}

// osvetleni po slozkach (lightOn ve FragmentShader.h)
vec3 lambert(vec3 n)
{
    return min(u[10].rgb + clamp(dot(n, u[1].xyz), 0.0, 1.0) * u[9].rgb, vec3(1.0));
}
