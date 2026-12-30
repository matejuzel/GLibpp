// Castice, tyz vypocet jako position ve VertexParticles.h (tam je popis).
// custom = roh obdelniku v metrech, faze zivota, nahodne cislo castice.
// block(0) = cas v zivotech, delka zivota, meritka projekce x a y; block(1) =
// rychlost a jeji nahodna cast; block(2) = zrychleni nahoru, rust, otaceni, dohled.
Vertex vertexPosition(vec4 p, vec4 custom, uint instance)
{
    float age = fract(block(0).x + custom.z);
    float seconds = age * block(0).y;
    vec3 chance = 2.0 * fract(custom.w * vec3(113.1, 271.7, 419.3)) - 1.0;
    vec3 velocity = block(1).xyz + chance * block(1).w * vec3(1.0, 0.4, 1.0);
    p.xyz += velocity * seconds;
    p.y += 0.5 * block(2).x * seconds * seconds;

    Vertex v = transformed(p, instance);
    float away = -v.view.z;
    float size = length(custom.xy);
    v.opacity = clamp(age * 4.0, 0.0, 1.0) * clamp((1.0 - age) * 2.0, 0.0, 1.0)
        * clamp((away - 0.4) / (1.0 + size), 0.0, 1.0) * clamp((block(2).w - away) / (0.3 * block(2).w), 0.0, 1.0);

    float angle = chance.y * 3.14159 + chance.x * block(2).z * seconds;
    float s = sin(angle * step(0.0001, block(2).z));
    float c = cos(angle * step(0.0001, block(2).z));
    vec2 corner = vec2(custom.x * c - custom.y * s, custom.x * s + custom.y * c) * mix(1.0, block(2).y, age);
    corner *= step(0.002, v.opacity);   // neviditelna se nekresli
    v.view.xy += corner;
    v.clip.xy += block(0).zw * corner;
    return v;
}
