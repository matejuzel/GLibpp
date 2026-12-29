# Nahradni kontrola prekladu CUDA vetve na stroji BEZ CUDA toolkitu.
#
# Soubory, ktere se prekladaji jen s toolkitem (ClCompile z GlibCuda.targets
# a z podmineneho ItemGroup v Auto.vcxproj - dnes tri kontroly explicitni
# instanciaci), se tu prelozi
# s GuardedBackendDIB dosazenym misto GuardedBackendCUDA. Overi to sablony enginu (Renderer,
# FramePipeline, Host::run) a hru dema proti rozhrani backendu - NE kod CUDA
# backendu samotneho (BackendCUDA.h, .cu). Skutecny preklad jde jen na stroji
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
# kontroly enginu (sdilene - preklada je kazdy klient)
# jen se slozkami enginu; kontrola dema i se slozkou aplikace
$engineDirs = @($dirs | Where-Object { $_ -notmatch 'Backend\\CUDA$' })
$shaders = Join-Path $repoRoot "work\shadery-cuda"   # hlavicky vygenerovane z GLSL
& (Join-Path $repoRoot "GlibShader.ps1") -OutDir $shaders
if ($LASTEXITCODE -ne 0) { exit 1 }
$includeEngine = "/I `"$shaders`" " + ($engineDirs | ForEach-Object { "/I `"$_`"" }) -join " "
$includeApp = "/I `"$shaders`" " + (($engineDirs + "Examples\Auto\src") | ForEach-Object { "/I `"$_`"" }) -join " "

# soubory, ktere s toolkitem preklada cl (ne nvcc): kontroly enginu ze
# sdileneho GlibCuda.targets a kontrola dema z podmineneho ItemGroup
# v Auto.vcxproj (backlog Build-12). Cesty relativne ke koreni repa.
$files = @()   # polozky: cesta relativne ke koreni repa a zda patri demu (jeho src na ceste)
$targets = [System.IO.File]::ReadAllText((Join-Path $repoRoot "GlibCuda.targets"))
$srcDef = [regex]::Match($targets, '<GlibCudaSrc>\$\(MSBuildThisFileDirectory\)GLibpp\\([^<]+)</GlibCudaSrc>')
if (-not $srcDef.Success) { Write-Output "FAIL: v GlibCuda.targets se nenasla definice GlibCudaSrc (`$(MSBuildThisFileDirectory)GLibpp\...)"; exit 1 }
$engineCount = 0
foreach ($m in [regex]::Matches($targets, '<ClCompile Include="\$\(GlibCudaSrc\)\\([^"]+)"')) {
    $files += [pscustomobject]@{ Path = ("GLibpp\" + $srcDef.Groups[1].Value + "\" + $m.Groups[1].Value); App = $false }
    $engineCount++
}
if ($engineCount -eq 0) { Write-Output "FAIL: v GlibCuda.targets neni zadna kontrola enginu (ClCompile Include=`"`$(GlibCudaSrc)\...`")"; exit 1 }
$vcxproj = [System.IO.File]::ReadAllText((Join-Path $repoRoot "Examples\Auto\Auto.vcxproj"))
$group = [regex]::Match($vcxproj, '(?s)<ItemGroup Condition="[^"]*GlibHasCuda[^"]*">(.*?)</ItemGroup>')
if (-not $group.Success) { Write-Output "FAIL: v Auto.vcxproj se nenasel podmineny ItemGroup s kontrolou dema pro CUDA"; exit 1 }
foreach ($m in [regex]::Matches($group.Groups[1].Value, '<ClCompile Include="([^"]+)"')) {
    $files += [pscustomobject]@{ Path = ("Examples\Auto\" + $m.Groups[1].Value); App = $true }
}

$outDir = Join-Path $repoRoot "work\cuda-nahrada"
New-Item -ItemType Directory -Force $outDir | Out-Null
$utf8Bom = New-Object System.Text.UTF8Encoding $true
$failed = 0

foreach ($item in $files) {
    $f = $item.Path
    $include = if ($item.App) { $includeApp } else { $includeEngine }
    $name = [System.IO.Path]::GetFileNameWithoutExtension($f)
    $fullPath = Join-Path $repoRoot $f
    if (-not (Test-Path $fullPath)) { $failed++; Write-Output "FAIL  $f neexistuje"; continue }
    $source = [System.IO.File]::ReadAllText($fullPath)
    if ($source -notmatch "GuardedBackendCUDA") { Write-Output "POZOR: $f neobsahuje GuardedBackendCUDA - neni co dosazovat"; }
    $standin = Join-Path $outDir "$name.cpp"
    [System.IO.File]::WriteAllText($standin, $source.Replace("GuardedBackendCUDA", "GuardedBackendDIB"), $utf8Bom)

    # stejne volby jako sdilene nastaveni prekladu (C++20, /utf-8, W4, Debug)
    $cmd = "`"$VcVars`" >nul 2>nul && cl /nologo /std:c++20 /utf-8 /W4 /wd4324 /EHsc /permissive- /D_DEBUG /D_CONSOLE /c $include /Fo`"$outDir\$name.obj`" `"$standin`" 2>&1"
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

if ($failed -gt 0) { Write-Output "FAIL: $failed z $($files.Count) souboru se s DIB backendem neprelozilo"; exit 1 }
Write-Output "PASS: $($files.Count) souboru prelozeno s GuardedBackendDIB misto GuardedBackendCUDA (skutecny preklad s CUDA to nenahrazuje)"

# skutecny kod CUDA s nahradnimi hlavickami
& (Join-Path $PSScriptRoot "nahrada.ps1") -VcVars $VcVars
exit $LASTEXITCODE
