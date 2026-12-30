#pragma once

namespace GLibpp::Assets
{

    // Shader v GLSL vlozeny do programu pri prekladu. Konstanty tohoto typu
    // generuje GlibShader.ps1: z Mesh.vert vznikne Glsl::Mesh_vert v hlavicce
    // "Mesh.vert.h".
    struct GlslFile
    {
        const char* name;   // jmeno souboru, do hlaseni chyb
        const char* text;
    };

}
