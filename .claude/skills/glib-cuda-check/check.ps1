# Nahradni kontrola prekladu CUDA vetve na stroji BEZ CUDA toolkitu.
#
# Soubory, ktere GLibpp.vcxproj preklada jen s toolkitem (podmineny ItemGroup,
# polozky ClCompile - dnes tri kontroly explicitni instanciaci), se tu prelozi
# s DeviceDIB dosazenym misto DeviceCUDA. Overi to sablony enginu (Renderer,
# FramePipeline, Host::run) a hru dema proti rozhrani zarizeni - NE kod CUDA
# backendu samotneho (DeviceCUDA.h, .cu). Skutecny preklad jde jen na stroji
# s toolkitem.
#
# Pouziti (z korene repa):
#   powershell -NoProfile -ExecutionPolicy Bypass -File .claude\skills\glib-cuda-check\check.ps1
# Navratovy kod 0 = vsechny soubory se prelozily bez chyb a varovani.
#
# Skript je cisty ASCII: Windows PowerShell 5.1 cte .ps1 bez BOM jako ANSI.
param(
    [string]$VcVars = "C:\Program Files\Microsoft Visual Studio\2022\Community\VC\Auxiliary\Build\vcvars64.bat"
)

$ErrorActionPreference = "Stop"
$repoRoot = (Resolve-Path (Join-Path $PSScriptRoot "..\..\..")).Path
Set-Location $repoRoot

if (-not (Test-Path $VcVars)) { Write-Output "FAIL: vcvars64.bat nenalezen: $VcVars (predej -VcVars)"; exit 1 }

# slozky s hlavickami: stejne jako Directory.Build.props + slozka aplikace
$props = [System.IO.File]::ReadAllText((Join-Path $repoRoot "Directory.Build.props"))
$dirs = @()
foreach ($m in [regex]::Matches($props, '\$\(GlibSrc\)([^<;]*)</GlibEngineIncludeDirs>')) {
    $dirs += ("GLibpp\src" + $m.Groups[1].Value)
}
if ($dirs.Count -lt 5) { Write-Output "FAIL: v Directory.Build.props se nenasel seznam slozek enginu"; exit 1 }
$dirs += "GLibpp\src\App"
$include = ($dirs | Where-Object { $_ -notmatch 'Backend\\CUDA$' } | ForEach-Object { "/I `"$_`"" }) -join " "

# soubory z podmineneho ItemGroup pro CUDA, ktere preklada cl (ne nvcc)
$vcxproj = [System.IO.File]::ReadAllText((Join-Path $repoRoot "GLibpp\GLibpp.vcxproj"))
$group = [regex]::Match($vcxproj, '(?s)<ItemGroup Condition="[^"]*GlibHasCuda[^"]*">(.*?)</ItemGroup>')
if (-not $group.Success) { Write-Output "FAIL: v GLibpp.vcxproj se nenasel podmineny ItemGroup pro CUDA"; exit 1 }
$files = @([regex]::Matches($group.Groups[1].Value, '<ClCompile Include="([^"]+)"') | ForEach-Object { $_.Groups[1].Value })
if ($files.Count -eq 0) { Write-Output "FAIL: v ItemGroup pro CUDA neni zadny ClCompile"; exit 1 }

$outDir = Join-Path $repoRoot "work\cuda-nahrada"
New-Item -ItemType Directory -Force $outDir | Out-Null
$utf8Bom = New-Object System.Text.UTF8Encoding $true
$failed = 0

foreach ($f in $files) {
    $name = [System.IO.Path]::GetFileNameWithoutExtension($f)
    $source = [System.IO.File]::ReadAllText((Join-Path $repoRoot ("GLibpp\" + $f)))
    if ($source -notmatch "DeviceCUDA") { Write-Output "POZOR: $f neobsahuje DeviceCUDA - neni co dosazovat"; }
    $standin = Join-Path $outDir "$name.cpp"
    [System.IO.File]::WriteAllText($standin, $source.Replace("DeviceCUDA", "DeviceDIB"), $utf8Bom)

    # stejne volby jako sdilene nastaveni prekladu (C++20, /utf-8, W3, Debug)
    $cmd = "`"$VcVars`" >nul 2>nul && cl /nologo /std:c++20 /utf-8 /W3 /EHsc /permissive- /D_DEBUG /D_CONSOLE /c $include /Fo`"$outDir\$name.obj`" `"$standin`" 2>&1"
    $output = cmd /c $cmd
    $code = $LASTEXITCODE
    $problems = @($output | Select-String -Pattern "error|warning")
    if ($code -ne 0 -or $problems.Count -gt 0) {
        $failed++
        Write-Output "FAIL  $f"
        $problems | Select-Object -First 8 | ForEach-Object { Write-Output ("      " + $_.Line) }
    }
    else {
        Write-Output "OK    $f"
    }
}

if ($failed -gt 0) { Write-Output "FAIL: $failed z $($files.Count) souboru se s DIB zarizenim neprelozilo"; exit 1 }
Write-Output "PASS: $($files.Count) souboru prelozeno s DeviceDIB misto DeviceCUDA (skutecny preklad s CUDA to nenahrazuje)"
exit 0
