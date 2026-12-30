#pragma once

// Vertex shader jako kernel CUDA. Jen pro soubory .cu (nvcc): vklada ho
// RasterizerCUDA.cu a klient s vlastnim shaderem. Ten do sveho projektu prida
// soubor .cu (CudaCompile, jen s toolkitem) s jednim radkem:
//
//     #include "VertexKernelCUDA.h"
//     #include "MujShader.h"
//     static const GLibpp::Render::VertexKernelCUDA<MujShader> kMujKernel;
//
// Bez nej backend pri startu ohlasi, ze shader nema kernel
// (BackendCUDA::vertexShaderRegister).

#include "RasterizerCUDA.h"

#include "ProjectVertex.h"
#include "VertexNormal.h"
#include "VertexProgram.h"

#include <cuda_runtime.h>
#include <cstdint>

namespace GLibpp::Render
{

    // Radek tabulky, do ktereho patri prvek `index` davky: posledni radek,
    // jehoz zacatek (vertexBase nebo triBase) je <= index. Radky jsou
    // serazene podle obou prefixu; radek s nulovym poctem se preskoci
    // tim, ze ho nasledujici radek se stejnym zacatkem prebije.
    template <bool ByVertex>
    __device__ __forceinline__ uint32_t findEntry(const DrawEntryCUDA* __restrict__ entries,
                                                  uint32_t count, uint32_t index)
    {
        uint32_t lo = 0, hi = count;   // hledame prvni radek se zacatkem > index
        while (lo < hi)
        {
            const uint32_t mid = (lo + hi) >> 1;
            const uint32_t start = ByVertex ? entries[mid].vertexBase : entries[mid].triBase;
            if (start <= index)
            {
                lo = mid + 1;
            }
            else
            {
                hi = mid;
            }
        }
        return lo - 1u;   // index < soucet, takze lo >= 1
    }

    // Vrcholova faze (zrcadli GeometryPipelineDIB::transformVertices).
    // Vlakno = vrchol davky gv (index do scratche). Radek tabulky najde
    // binarnim vyhledanim, mesh-lokalni vrchol je gv - vertexBase.
    // Matice se ctou z tabulky v device pameti - vlakna tehoz radku ctou
    // tytez floaty (broadcast z cache).
    template <Assets::VertexShader Shader>
    __global__ void kVertexTransform(VertexParamsCUDA p)
    {
        const uint32_t gv = blockIdx.x * blockDim.x + threadIdx.x;   // index do scratche
        if (gv >= p.totalVertices)
        {
            return;
        }

        const DrawEntryCUDA* __restrict__ entries = p.entries;
        const DrawEntryCUDA& I = entries[findEntry<true>(entries, p.entryCount, gv)];
        const uint32_t vi = gv - I.vertexBase;

        const Assets::VertexUniforms uni{ I.mvp, I.mv };
        Assets::VertexInput in{ I.positions[4 * vi], I.positions[4 * vi + 1], I.positions[4 * vi + 2], I.positions[4 * vi + 3] };
        // pevny pocet pruchodu: rozbali se a pole zustane v registrech
#pragma unroll
        for (uint32_t c = 0; c < 4; ++c)
        {
            if (c < I.customCount)
            {
                in.custom[c] = I.custom[vi * I.customCount + c];
            }
        }
        const Assets::VertexPosition out = Shader::position(in, uni,
            *reinterpret_cast<const typename Shader::Block*>(I.vertexBlock));

        // clip-space pozice si schovavame pro clipper (na rozdil od DIB,
        // kde se pro vzacny orezavany trojuhelnik levne prepocita, tady
        // by prepocet znamenal cist matice a pozice znovu v kazdem bloku)
        p.clipPos[4 * gv] = out.clipX;
        p.clipPos[4 * gv + 1] = out.clipY;
        p.clipPos[4 * gv + 2] = out.clipZ;
        p.clipPos[4 * gv + 3] = out.clipW;

        uint32_t outcode = 0;
        const ScreenVertex v = projectVertex(out, ScreenArea{ float(p.vpX), float(p.vpY), float(p.vpW), float(p.vpH) }, outcode);
        p.outcode[gv] = uint8_t(outcode);
        p.invW[gv] = v.invW;
        p.scrPos[3 * gv] = v.x;
        p.scrPos[3 * gv + 1] = v.y;
        p.scrPos[3 * gv + 2] = v.z;

        // view-space pozice pro vypocet ploche normaly
        p.viewPos[3 * gv] = out.viewX;
        p.viewPos[3 * gv + 1] = out.viewY;
        p.viewPos[3 * gv + 2] = out.viewZ;

        // normala vrcholu: jen radky, ktere ji maji (ostatni ji nectou)
        if (p.viewNormal && I.normals)
        {
            const VertexNormal n = transformNormal(I.mv,
                VertexNormal{ I.normals[3 * vi], I.normals[3 * vi + 1], I.normals[3 * vi + 2] });
            p.viewNormal[3 * gv] = n.x;
            p.viewNormal[3 * gv + 1] = n.y;
            p.viewNormal[3 * gv + 2] = n.z;
        }
    }

    template <Assets::VertexShader Shader>
    void launchVertexTransform(cudaStream_t stream, const VertexParamsCUDA& p)
    {
        constexpr int kBlock = 256;
        kVertexTransform<Shader><<<uint32_t((p.totalVertices + kBlock - 1) / kBlock), kBlock, 0, stream>>>(p);
    }

    // Prihlasi kernel shaderu; staci jedna staticka promenna v souboru .cu.
    template <Assets::VertexShader Shader>
    struct VertexKernelCUDA
    {
        VertexKernelCUDA()
        {
            cudaVertexKernelAdd(Assets::kVertexProgram<Shader>, &launchVertexTransform<Shader>);
        }
    };

}
