// Spolecne pro vsechny shadery meshe. Rozlozeni u popisuje DrawConstants.h.

layout(location = 0) uniform vec4 u[12];

const int kLambert = 1, kUvDebug = 2, kTextured = 3, kBilinear = 4, kAniso = 5, kTexturedLit = 6, kSmooth = 7,
          kTexturedLitColored = 8;
int shaderId() { return int(u[4].x); }

float lambert(vec3 n) { return u[1].w + clamp(dot(n, u[1].xyz), 0.0, 1.0) * (1.0 - u[1].w); }
