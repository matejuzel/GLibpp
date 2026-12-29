#pragma once

#include "Axis.frag.h"
#include "Axis.vert.h"
#include "DepthGray.frag.h"
#include "FragmentShaderId.h"
#include "Fullscreen.vert.h"
#include "GlslFile.h"
#include "Mesh.frag.h"
#include "Mesh.vert.h"
#include "MeshCommon.glsl.h"
#include "MeshGeometry.glsl.h"
#include "TriangleCount.comp.h"
#include "VertexProgram.glsl.h"
#include "VertexProgram.h"

#include <cstdint>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace GLibpp::Render {

    // Shadery backendu OpenGL (GLSL 4.60) jsou ve Shaders/. Prepis spolecnych
    // shaderu z Backend/Common/Shaders a mlhy z Fog.h - pri zmene tam se musi
    // zmenit i Shaders/; shodu s DIB hlida test_opengl.cpp. Text se vklada do exe
    // pri prekladu (hlavicky *.vert.h, *.frag.h, ... generuje GlibShader.ps1).
    //
    // Jeden program umi vsechny shadery materialu a mlhu; vybira uniform, ktery
    // je pro cele kresleni stejny, takze vetveni nic nestoji.
    //
    // Vrcholy se ctou z bufferu podle gl_VertexID, bez vertex array: kazdy roh
    // vidi cely trojuhelnik, takze plocha normala i osvetleni vyjdou jednou na
    // trojuhelnik jako v ShaderLambert::setup, bez derivaci a geometry shaderu.

    // u: 0 viewport -> target (meritko xy, posun zw), 1 smer ke svetlu + ambient,
    // 2 invFalloff, cameraLevel, cameraExp, groundBend, 3 rise0, riseDX, riseDY,
    // 4 x = shader, y = drateny model, w = mesh ma normaly,
    // 5 xy = 1 / rozmer viewportu, z = je textura,
    // 6 ladici odstin 0..255, 7 barva mlhy 0..255 + hustota,
    // 8 paprsek pixelu (rayX0, rayDX, rayY0, rayDY),
    // 9 az 11 Block vertex shaderu (Assets::VertexBlock).
    inline constexpr int kVertexBlockRowGL = 9;
    inline constexpr int kMeshUniformCountGL = 12;
    static_assert(sizeof(Assets::VertexBlock) == (kMeshUniformCountGL - kVertexBlockRowGL) * 4 * sizeof(float));

    // cisla shaderu v Shaders/MeshCommon.glsl
    static_assert(int(Assets::FragmentShaderId::Solid) == 0 && int(Assets::FragmentShaderId::Lambert) == 1
        && int(Assets::FragmentShaderId::UvDebug) == 2 && int(Assets::FragmentShaderId::Textured) == 3
        && int(Assets::FragmentShaderId::TexturedBilinear) == 4 && int(Assets::FragmentShaderId::TexturedAniso) == 5
        && int(Assets::FragmentShaderId::TexturedLit) == 6 && int(Assets::FragmentShaderId::SmoothLambert) == 7
        && int(Assets::FragmentShaderId::Count) == 8, "novy shader: doplnit do MeshCommon.glsl a Mesh.frag");

    // u ladicich os (Axis.vert)
    inline constexpr int kAxisUniformCountGL = 5;

    // TriangleCount.comp
    inline constexpr uint32_t kTrianglesPerGroupGL = 64;
    inline constexpr uint32_t kMaxGroupsGL = 65535;   // tolik zarucuje norma

    // Co se vlozi za #include "name"; file se smi jmenovat jinak.
    struct ShaderIncludeGL {
        const char* name;
        const Assets::GlslFile* file;
    };

    // Shader pro ovladac: #include uz je dosazeny.
    struct ShaderTextGL {
        std::string text;
        std::vector<std::string> files;   // jmeno souboru podle cisla v #line
    };

    namespace detail {

        inline void appendGlslGL(ShaderTextGL& out, const Assets::GlslFile& file, std::span<const ShaderIncludeGL> includes, int depth)
        {
            constexpr int kMaxDepth = 16;
            if (depth > kMaxDepth) throw std::runtime_error(std::string("OpenGL: shader '") + file.name + "' se vklada v kruhu nebo moc hluboko");

            const std::string number = std::to_string(out.files.size());
            out.files.push_back(file.name);
            if (depth > 0) out.text += "#line 1 " + number + "\n";

            int line = 0;
            for (std::string_view rest = file.text; !rest.empty();)
            {
                const size_t end = rest.find('\n');
                const std::string_view row = rest.substr(0, end);
                rest.remove_prefix(end == rest.npos ? rest.size() : end + 1);
                ++line;

                const std::string_view code = row.substr(row.find_first_not_of(" \t") == row.npos ? row.size() : row.find_first_not_of(" \t"));
                if (code.starts_with("#include"))
                {
                    const size_t from = code.find('"');
                    const size_t to = from == code.npos ? code.npos : code.find('"', from + 1);
                    const std::string_view name = to == code.npos ? std::string_view() : code.substr(from + 1, to - from - 1);
                    const Assets::GlslFile* found = nullptr;
                    for (const ShaderIncludeGL& i : includes) if (name == i.name) found = i.file;
                    if (!found) throw std::runtime_error("OpenGL: " + std::string(file.name) + "(" + std::to_string(line) + "): neznamy soubor '" + std::string(name) + "'");
                    appendGlslGL(out, *found, includes, depth + 1);
                    out.text += "#line " + std::to_string(line + 1) + " " + number + "\n";
                }
                else
                {
                    // rozsireni jen pro nastroje; ovladac ho znat nemusi
                    if (!code.starts_with("#extension GL_GOOGLE_include_directive")) out.text += row;
                    out.text += '\n';
                }
            }
        }

    }

    // Dosadi do shaderu soubory z #include "jmeno" (GLSL samo vkladat neumi) a
    // prida #line, aby hlaseni ovladace ukazovalo do puvodniho souboru. Radek
    // #extension GL_GOOGLE_include_directive (je pro nastroje) vynecha. Jen cely
    // radek s #include na zacatku; #if ani komentare /* */ se neposuzuji. Neznamy
    // soubor a vkladani v kruhu = vyjimka.
    inline ShaderTextGL shaderTextGL(const Assets::GlslFile& shader, std::span<const ShaderIncludeGL> includes)
    {
        ShaderTextGL out;
        detail::appendGlslGL(out, shader, includes, 0);
        return out;
    }

    // Shader ze slozky Shaders; vertexProgram = GLSL vertex shaderu materialu,
    // vlozi se misto VertexProgram.glsl.
    inline ShaderTextGL shaderTextGL(const Assets::GlslFile& shader, const Assets::GlslFile& vertexProgram = Assets::Glsl::VertexProgram_glsl)
    {
        const ShaderIncludeGL includes[] = {
            { "MeshCommon.glsl", &Assets::Glsl::MeshCommon_glsl },
            { "MeshGeometry.glsl", &Assets::Glsl::MeshGeometry_glsl },
            { "VertexProgram.glsl", &vertexProgram },
        };
        return shaderTextGL(shader, includes);
    }

    // Hlaseni ovladace se jmenem souboru misto jeho cisla. Zna oba bezne tvary,
    // "ERROR: 2:15: ..." i "2(15) : error ..."; jiny radek necha byt.
    inline std::string shaderLogWithFilesGL(std::string_view log, const std::vector<std::string>& files)
    {
        const auto digit = [&](size_t i) { return i < log.size() && log[i] >= '0' && log[i] <= '9'; };
        std::string out;
        while (!log.empty())
        {
            size_t at = 0;
            for (const std::string_view prefix : { std::string_view("ERROR: "), std::string_view("WARNING: ") })
                if (log.starts_with(prefix)) at = prefix.size();
            size_t after = at, number = 0;
            for (; digit(after) && number < files.size(); ++after) number = number * 10 + size_t(log[after] - '0');
            if (after > at && number < files.size() && after < log.size() && (log[after] == ':' || log[after] == '(') && digit(after + 1)) {
                out += log.substr(0, at);
                out += files[number];
                log.remove_prefix(after);
            }
            const size_t end = log.find('\n');
            const size_t length = end == log.npos ? log.size() : end + 1;
            out += log.substr(0, length);
            log.remove_prefix(length);
        }
        return out;
    }

}
