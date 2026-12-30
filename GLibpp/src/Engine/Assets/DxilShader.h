#pragma once

#include <cstddef>

namespace GLibpp::Assets
{

    // Shader v HLSL prelozeny pri prekladu programu do DXIL, jak ho bere Direct3D
    // 12. Konstanty tohoto typu generuje GlibShader.ps1: z Mesh.ps.hlsl vznikne
    // Hlsl::Mesh_ps_hlsl v hlavicce "Mesh.ps.hlsl.h".
    struct DxilShader
    {
        const char* name;   // jmeno souboru, do hlaseni chyb
        const unsigned char* bytes;
        size_t size;
    };

    // Vertex shader materialu, prelozeny dvakrat: pro kresleni a pro pocitani
    // trojuhelniku (statistika). Z MujShader.hlsl vznikne Hlsl::MujShader_hlsl.
    struct DxilVertexProgram
    {
        DxilShader draw;
        DxilShader count;
    };

}
