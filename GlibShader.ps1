# Shader v GLSL -> hlavicka C++, ktera jeho text vlozi do exe (backlog Engine-26).
# Z Mesh.vert vznikne Mesh.vert.h s konstantou GLibpp::Assets::Glsl::Mesh_vert.
#
# Pri prekladu ho vola polozka CustomBuild (nastaveni v GlibEngine.props), jen
# kdyz se shader zmenil. Hlavicka lezi v pomocne slozce projektu, do gitu nepatri.
#   ... -In soubor -Out hlavicka     jeden shader
#   ... -OutDir slozka               vsechny shadery enginu i klientu (kontrolni skripty)
#   ... -Check                       zkontroluje shadery nastrojem glslangValidator (Vulkan SDK),
#                                    i s vertex shadery klientu; bez nej se preskoci
#
# Shader je cisty ASCII bez BOM: prekladace GLSL nic jineho nezarucuji.
# Skript musi zustat cisty ASCII taky (Windows PowerShell 5.1).
param([string]$In = "", [string]$Out = "", [string]$OutDir = "", [switch]$Check)
$ErrorActionPreference = "Stop"

# chyba tak, aby ji Visual Studio ukazalo v seznamu chyb
function Stop-Shader([string]$file, [int]$line, [string]$text) {
    Write-Output ("{0}({1}): error GLIB1: {2}" -f $file, $line, $text)
    exit 1
}

function Convert-Shader([string]$source, [string]$target) {
    # ze jmena vznikne konstanta C++ a jmeno hlavicky; oboji sdili engine s klientem
    $name = [System.IO.Path]::GetFileName($source)
    if ($name -notmatch '^[A-Za-z_][A-Za-z0-9_]*\.[a-z]+$') { Stop-Shader $source 1 "jmeno shaderu smi mit jen pismena, cislice a podtrzitko" }
    $engine = "$PSScriptRoot\GLibpp\src\"
    if (-not $source.StartsWith($engine, "OrdinalIgnoreCase") -and (Get-ChildItem $engine -Recurse -File -Filter $name)) {
        Stop-Shader $source 1 "shader tohoto jmena uz ma engine, prejmenuj ho"
    }

    $bytes = [System.IO.File]::ReadAllBytes($source)
    $line = 1
    foreach ($b in $bytes) {
        if ($b -gt 126) { Stop-Shader $source $line "shader smi obsahovat jen ASCII (bez diakritiky a bez BOM)" }
        if ($b -eq 10) { $line++ }
    }
    $text = [System.Text.Encoding]::ASCII.GetString($bytes).Replace("`r`n", "`n")
    if ($text.Contains(')glsl"')) { Stop-Shader $source 1 'shader nesmi obsahovat text )glsl"' }
    if (-not $text.EndsWith("`n")) { $text += "`n" }

    # MSVC dovoli v jednom literalu asi 16 KB (delsi text = vic literalu za sebou)
    # a dohromady asi 64 KB
    if ($text.Length -gt 60000) { Stop-Shader $source 1 "shader je delsi nez 60 KB, rozdel ho pres #include" }
    $parts = New-Object System.Text.StringBuilder
    $chunk = New-Object System.Text.StringBuilder
    foreach ($l in $text.Substring(0, $text.Length - 1).Split("`n")) {
        if ($chunk.Length -gt 0 -and $chunk.Length + $l.Length -gt 8000) {
            [void]$parts.Append("R`"glsl(" + $chunk + ")glsl`"`n"); [void]$chunk.Clear()
        }
        [void]$chunk.Append($l + "`n")
    }
    [void]$parts.Append("R`"glsl(" + $chunk + ")glsl`"")

    $header = "// Vygenerovano z $name (GlibShader.ps1) - neupravovat.`n#pragma once`n`n#include `"GlslFile.h`"`n`n" +
              "namespace GLibpp::Assets::Glsl {`n`n    inline constexpr GlslFile $($name.Replace('.', '_')){ `"$name`",`n$parts };`n`n}`n"
    New-Item -ItemType Directory -Force ([System.IO.Path]::GetDirectoryName($target)) | Out-Null
    [System.IO.File]::WriteAllText($target, $header, (New-Object System.Text.ASCIIEncoding))
}

# .NET nezna aktualni slozku PowerShellu
function Get-FullPath([string]$p) { return $ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($p) }

if ($Check) {
    $tool = Get-Command glslangValidator -ErrorAction SilentlyContinue
    if (-not $tool) { Write-Output "PRESKOCENO: glslangValidator neni v PATH (je ve Vulkan SDK)"; exit 0 }
    $shaders = "$PSScriptRoot\GLibpp\src\Engine\Render\Backend\OpenGL\Shaders"
    $assets = "$PSScriptRoot\GLibpp\src\Engine\Assets"
    $work = "$PSScriptRoot\work\shadery"   # sem prijde vertex shader klienta pod jmenem VertexProgram.glsl
    New-Item -ItemType Directory -Force $work | Out-Null
    $bad = 0
    $programs = @("$assets\VertexProgram.glsl") + @(Get-ChildItem "$PSScriptRoot\Examples\*\src\*.glsl" | ForEach-Object { $_.FullName })
    $stages = @(, @("Axis.vert", "Axis.frag")) + @(, @("Fullscreen.vert", "DepthGray.frag"))
    foreach ($program in $programs) {
        Copy-Item $program "$work\VertexProgram.glsl" -Force
        foreach ($files in $stages + @(, @("Mesh.vert", "Mesh.frag")) + @(, @("TriangleCount.comp"))) {
            $output = & $tool.Source -l "-I$work" "-I$shaders" @($files | ForEach-Object { "$shaders\$_" })
            if ($LASTEXITCODE -ne 0) {
                $bad++
                Write-Output ("FAIL  {0} ({1})" -f ($files -join " + "), [System.IO.Path]::GetFileName($program))
                $output | Select-String "ERROR" | ForEach-Object { Write-Output ("      " + $_.Line) }
            }
        }
        $stages = @()   # na vertex shaderu nezavisi, staci jednou
    }
    if ($bad -gt 0) { exit 1 }
    Write-Output "PASS: shadery prijal glslangValidator, vertex shaderu: $($programs.Count)"
    exit 0
}
if ($OutDir) {
    $roots = @("$PSScriptRoot\GLibpp\src") + @(Get-ChildItem "$PSScriptRoot\Examples" -Directory | ForEach-Object { "$($_.FullName)\src" } | Where-Object { Test-Path $_ })
    foreach ($f in Get-ChildItem $roots -Recurse -File | Where-Object { $_.Extension -in '.glsl', '.vert', '.frag', '.comp' }) {
        Convert-Shader $f.FullName (Join-Path (Get-FullPath $OutDir) ($f.Name + ".h"))
    }
}
else {
    if (-not $In -or -not $Out) { Write-Output "GlibShader.ps1: zadej -In a -Out, nebo -OutDir"; exit 1 }
    Convert-Shader ([System.IO.Path]::GetFullPath((Get-FullPath $In))) (Get-FullPath $Out)
}
exit 0
