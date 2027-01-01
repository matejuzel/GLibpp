# Shader -> hlavicka C++, ktera ho vlozi do exe.
#
# GLSL (backlog Engine-26) se vklada jako text, preklada ho ovladac pri startu:
# z Mesh.vert vznikne Mesh.vert.h s konstantou GLibpp::Assets::Glsl::Mesh_vert.
#
# HLSL (Funkce-5) se preklada uz tady nastrojem dxc z Windows SDK do DXIL: z
# Mesh.ps.hlsl vznikne Mesh.ps.hlsl.h s konstantou GLibpp::Assets::Hlsl::Mesh_ps_hlsl.
# Druh shaderu je ve jmene (.vs.hlsl, .ps.hlsl, .hs.hlsl, .ds.hlsl, .cs.hlsl); soubor .hlsl bez nej je vertex
# shader materialu (funkce vertexPosition) a prelozi se spolu s MeshVertex.hlsli.
# Vkladane casti jsou .hlsli a hlavicku nemaji.
#
# Pri prekladu ho vola polozka CustomBuild (nastaveni v GlibEngine.props), jen
# kdyz se shader zmenil. Hlavicka lezi v pomocne slozce projektu, do gitu nepatri.
#   ... -In soubor -Out hlavicka     jeden shader
#   ... -OutDir slozka               vsechny shadery enginu i klientu (kontrolni skripty)
#   ... -Check                       zkontroluje shadery nastrojem glslangValidator (Vulkan SDK),
#                                    i s vertex shadery klientu; bez nej se preskoci
#
# Shader je cisty ASCII bez BOM: prekladace nic jineho nezarucuji.
# Skript musi zustat cisty ASCII taky (Windows PowerShell 5.1).
param([string]$In = "", [string]$Out = "", [string]$OutDir = "", [switch]$Check)
$ErrorActionPreference = "Stop"

# chyba tak, aby ji Visual Studio ukazalo v seznamu chyb
function Stop-Shader([string]$file, [int]$line, [string]$text) {
    [Console]::Out.WriteLine(("{0}({1}): error GLIB1: {2}" -f $file, $line, $text))   # ne Write-Output: skoncilo by ve vysledku funkce, ktera to vola
    exit 1
}

function Convert-Shader([string]$source, [string]$target) {
    # ze jmena vznikne konstanta C++ a jmeno hlavicky; oboji sdili engine s klientem
    $name = [System.IO.Path]::GetFileName($source)
    if ($name -notmatch '^[A-Za-z_][A-Za-z0-9_]*(\.[a-z]+){1,2}$') { Stop-Shader $source 1 "jmeno shaderu smi mit jen pismena, cislice a podtrzitko" }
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
    if ($name.EndsWith(".hlsl")) { Convert-Hlsl $source $name $target; return }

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
    Write-Header $target $header
}

function Write-Header([string]$target, [string]$header) {
    New-Item -ItemType Directory -Force ([System.IO.Path]::GetDirectoryName($target)) | Out-Null
    [System.IO.File]::WriteAllText($target, $header, (New-Object System.Text.ASCIIEncoding))
}

# dxc nejnovejsiho nainstalovaneho Windows SDK
function Find-Dxc {
    $kits = (Get-ItemProperty "HKLM:\SOFTWARE\WOW6432Node\Microsoft\Windows Kits\Installed Roots" -ErrorAction SilentlyContinue).KitsRoot10
    if (-not $kits) { return $null }
    return Get-ChildItem "$kits\bin\*\x64\dxc.exe" -ErrorAction SilentlyContinue |
        Where-Object { $_.Directory.Parent.Name -as [version] } |
        Sort-Object { [version]$_.Directory.Parent.Name } | Select-Object -Last 1 -ExpandProperty FullName
}

function Convert-Hlsl([string]$source, [string]$name, [string]$target) {
    $dxc = Find-Dxc
    if (-not $dxc) { Stop-Shader $source 1 "chybi dxc.exe - je v kazdem Windows SDK 10, doinstaluj ho ve Visual Studio Installeru" }
    New-Item -ItemType Directory -Force ([System.IO.Path]::GetDirectoryName($target)) | Out-Null
    $constant = $name.Replace('.', '_')
    if ($name -match '\.(vs|ps|cs|hs|ds)\.hlsl$') {
        $code = (Get-Dxil $dxc $Matches[1] $source $source $target "$($constant)_bytes") +
            "    inline constexpr DxilShader $constant{ `"$name`", $($constant)_bytes, sizeof($($constant)_bytes) };`n"
    }
    else {
        # vertex shader materialu: prelozi se s kreslenim, se statistikou trojuhelniku a s posunutim povrchu;
        # jmena a poradi jsou cleny DxilVertexProgram
        $code = ""
        $uses = @(
            @("draw", "vs", "MeshVertex.hlsli"),
            @("count", "cs", "TriangleCount.hlsli"),
            @("displacedVertex", "vs", "MeshDisplaced.vs.hlsli"),
            @("displacedHull", "hs", "MeshDisplaced.hs.hlsli"),
            @("displacedDomain", "ds", "MeshDisplaced.ds.hlsli"))
        foreach ($use in $uses) {
            $whole = "$target.$($use[0]).hlsl"
            Write-Header $whole ("#include `"$($use[2])`"`n#include `"$($source.Replace('\', '/'))`"`n")
            $code += Get-Dxil $dxc $use[1] $whole $source $target "$($constant)_$($use[0])"
        }
        $code += "    inline constexpr DxilVertexProgram $constant{`n"
        foreach ($use in $uses) {
            $array = "$($constant)_$($use[0])"
            $code += "        .$($use[0]) = { `"$name`", $array, sizeof($array) },`n"
        }
        $code += "    };`n"
    }
    Write-Header $target ("// Vygenerovano z $name (GlibShader.ps1) - neupravovat.`n#pragma once`n`n#include `"DxilShader.h`"`n`n" +
        "namespace GLibpp::Assets::Hlsl {`n`n$code`n}`n")
}

# prelozi jeden shader a vrati definici pole $array s jeho bajty; $source je soubor, ktery se hlasi pri chybe
function Get-Dxil([string]$dxc, [string]$stage, [string]$compiled, [string]$source, [string]$target, [string]$array) {
    $shaders = "$PSScriptRoot\GLibpp\src\Engine\Render\Backend\D3D12\Shaders"
    $binary = "$target.dxil"
    # -WX: varovani je chyba. Do jednoho retezce: PowerShell 5.1 by z chyboveho vystupu dxc udelal vyjimku.
    $ErrorActionPreference = "Continue"
    $output = & $dxc -nologo -T "$($stage)_6_0" -E main -WX -O3 -I $shaders -Fo $binary $compiled 2>&1 | ForEach-Object { "$_" }
    $failed = $LASTEXITCODE -ne 0
    $ErrorActionPreference = "Stop"
    if ($failed) {
        # tvar dxc "soubor:radek:sloupec: error: text" -> tvar, ktery zna Visual Studio; primo na vystup skriptu, ne do vysledku funkce
        $output | ForEach-Object { [Console]::Out.WriteLine(($_ -replace '^(.+?):(\d+):(\d+): (fatal )?(error|warning): ', '$1($2,$3): $5 HLSL: ')) }
        Stop-Shader $source 1 "shader nejde prelozit"
    }
    $bytes = [System.IO.File]::ReadAllBytes($binary)
    Remove-Item $binary
    $rows = New-Object System.Text.StringBuilder
    for ($i = 0; $i -lt $bytes.Length; $i += 32) {
        [void]$rows.Append(($bytes[$i..([Math]::Min($i + 31, $bytes.Length - 1))] -join ",") + ",`n")
    }
    return "    inline constexpr unsigned char $array[] = {`n$rows};`n"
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
    $stages = @(, @("Axis.vert", "Axis.frag")) + @(, @("Fullscreen.vert", "DepthGray.frag")) + @(, @("Fullscreen.vert", "DepthGraySamples.frag")) + @(, @("Fullscreen.vert", "DepthPanel.frag")) + @(, @("Fullscreen.vert", "DepthPanelSamples.frag")) + @(, @("ShadowPanel.vert", "ShadowPanel.frag")) + @(, @("Overlay.vert", "Overlay.frag"))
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
    foreach ($f in Get-ChildItem $roots -Recurse -File | Where-Object { $_.Extension -in '.glsl', '.vert', '.frag', '.comp', '.hlsl' }) {
        Convert-Shader $f.FullName (Join-Path (Get-FullPath $OutDir) ($f.Name + ".h"))
    }
}
else {
    if (-not $In -or -not $Out) { Write-Output "GlibShader.ps1: zadej -In a -Out, nebo -OutDir"; exit 1 }
    Convert-Shader ([System.IO.Path]::GetFullPath((Get-FullPath $In))) (Get-FullPath $Out)
}
exit 0
