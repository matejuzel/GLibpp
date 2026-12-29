# Kontrolni preklad hlavicek enginu (backlog Build-3): kazda hlavicka enginu
# se musi prelozit SAMA - jako jediny #include v prekladove jednotce - a jen
# se slozkami enginu v cestach (bez slozek klientu). Hlavicka, ktera spoleha na to,
# ze ji nekdo neco vlozi predem, tu neprojde. Za hlavickou se v teze jednotce
# prelozi i std::max(...) a std::min(...): hlavicka, ktera po sobe necha makra
# min/max (<windows.h> nebo jina hlavicka Windows bez NOMINMAX), neprojde
# taky - jinak by zalezelo na poradi #include.
#
# Pouziti (z korene repa):
#   powershell -NoProfile -ExecutionPolicy Bypass -File .claude\skills\glib-check-headers\check.ps1
#   ... -Filter Backend    jen hlavicky, jejichz jmeno obsahuje text
# Navratovy kod 0 = vsechny hlavicky se prelozily bez chyb a varovani.
#
# Hlavicky CUDA backendu (Backend\CUDA) se prekladaji jen s CUDA toolkitem
# (CUDA_PATH); bez nej se preskoci a skript to vypise.
#
# Skript je cisty ASCII: Windows PowerShell 5.1 cte .ps1 bez BOM jako ANSI.
param(
    [string]$Filter = "",
    [string]$VcVars = "C:\Program Files\Microsoft Visual Studio\2022\Community\VC\Auxiliary\Build\vcvars64.bat"
)

$ErrorActionPreference = "Stop"
$repoRoot = (Resolve-Path (Join-Path $PSScriptRoot "..\..\..")).Path
Set-Location $repoRoot

if (-not (Test-Path $VcVars)) { Write-Output "FAIL: vcvars64.bat nenalezen: $VcVars (predej -VcVars)"; exit 1 }

# slozky enginu: presne seznam GlibEngineIncludeDirs z Directory.Build.props
$props = [System.IO.File]::ReadAllText((Join-Path $repoRoot "Directory.Build.props"))
$dirs = @()
foreach ($m in [regex]::Matches($props, '<GlibEngineIncludeDirs>[^<]*?\$\(GlibSrc\)([^<;]*)</GlibEngineIncludeDirs>')) {
    $dirs += ("GLibpp\src" + $m.Groups[1].Value)
}
if ($dirs.Count -lt 5) { Write-Output "FAIL: v Directory.Build.props se nenasel seznam slozek enginu"; exit 1 }
if ($props -match '<GlibEngineIncludeDirs>[^<]*Examples') { Write-Output "FAIL: seznam slozek enginu obsahuje slozku klienta z Examples"; exit 1 }

$cudaPath = $env:CUDA_PATH
$hasCuda = $cudaPath -and (Test-Path (Join-Path $cudaPath "include\cuda_runtime.h"))

$include = ($dirs | ForEach-Object { "/I `"$_`"" }) -join " "
$shaders = Join-Path $repoRoot "work\shadery-hlavicky"   # hlavicky vygenerovane z GLSL
& (Join-Path $repoRoot "GlibShader.ps1") -OutDir $shaders
if ($LASTEXITCODE -ne 0) { exit 1 }
$include += " /I `"$shaders`""
$defines = "/D_DEBUG /D_CONSOLE /DUNICODE /D_UNICODE"
# volby jako sdilene nastaveni prekladu (Directory.Build.props, Debug|x64)
$options = "/nologo /std:c++20 /utf-8 /W4 /wd4324 /sdl /EHsc /permissive-"
# kod pro CUDA na urovni 4 jeste nikdo nevycistil (Build-2), kontroluje se na W3
$optionsCuda = $options.Replace("/W4", "/W3")
if ($hasCuda) {
    $include += " /I `"$cudaPath\include`""
    $defines += " /DGLIB_HAS_CUDA"
}

# hlavicky: jen primo v kazde slozce (podslozky jsou v seznamu zvlast)
$headers = @()
$skipped = @()
foreach ($d in $dirs) {
    foreach ($h in Get-ChildItem -Path (Join-Path $repoRoot $d) -Filter *.h -File) {
        if ($Filter -and $h.Name -notlike "*$Filter*") { continue }
        if ($d -match 'Backend\\CUDA$' -and -not $hasCuda) { $skipped += $h.Name; continue }
        # telo kernelu: patri jen do souboru .cu, prelozi ho nvcc (GlibCuda.targets), cl ne
        if ($h.Name -eq 'VertexKernelCUDA.h') { Write-Output 'PRESKOCENO  VertexKernelCUDA.h (jen pro soubory .cu, preklada ji nvcc)'; continue }
        $headers += [pscustomobject]@{ Name = $h.Name; Dir = $d }
    }
}
if ($headers.Count -eq 0) { Write-Output "FAIL: zadna hlavicka ke kontrole (filtr '$Filter'?)"; exit 1 }

# includy jsou ploche: dve hlavicky stejneho jmena by se navzajem zastinily
$dupes = @($headers | Group-Object Name | Where-Object { $_.Count -gt 1 })
foreach ($g in $dupes) { Write-Output ("FAIL  hlavicka " + $g.Name + " je vickrat: " + (($g.Group | ForEach-Object { $_.Dir }) -join ", ")) }
if ($dupes.Count -gt 0) { exit 1 }

$outDir = Join-Path $repoRoot "work\hlavicky"
if (Test-Path $outDir) { Remove-Item -Recurse -Force $outDir }
New-Item -ItemType Directory -Force $outDir | Out-Null
$utf8Bom = New-Object System.Text.UTF8Encoding $true

# jeden .bat: prostredi MSVC se nastavi jednou, kazda hlavicka ma svuj
# preklad a svuj log (stejne volby jako sdilene nastaveni prekladu)
$bat = New-Object System.Text.StringBuilder
[void]$bat.AppendLine("@echo off")
[void]$bat.AppendLine("call `"$VcVars`" >nul 2>nul")
foreach ($h in $headers) {
    $stem = "h_" + [System.IO.Path]::GetFileNameWithoutExtension($h.Name)
    $cpp = Join-Path $outDir "$stem.cpp"
    $tu = "#include `"$($h.Name)`"`r`n" +
          "#include <algorithm>`r`n" +
          "// hlavicka nesmi zanechat makra min/max (<windows.h> bez NOMINMAX)`r`n" +
          "inline int glib_minmax_probe() { return std::max(1, 2) + std::min(1, 2); }`r`n"
    [System.IO.File]::WriteAllText($cpp, $tu, $utf8Bom)
    # HostBackends.h s toolkitem hlavicky CUDA vklada
    $level = if ($h.Dir -match 'Backend\\CUDA$' -or ($hasCuda -and $h.Name -eq 'HostBackends.h')) { $optionsCuda } else { $options }
    [void]$bat.AppendLine("cl $level $defines /c $include /Fo`"$outDir\$stem.obj`" `"$cpp`" > `"$outDir\$stem.log`" 2>&1")
}
$batPath = Join-Path $outDir "preklad.bat"
[System.IO.File]::WriteAllText($batPath, $bat.ToString(), (New-Object System.Text.ASCIIEncoding))
cmd /c "`"$batPath`"" | Out-Null

$failed = 0
foreach ($h in $headers) {
    $stem = "h_" + [System.IO.Path]::GetFileNameWithoutExtension($h.Name)
    $log = Join-Path $outDir "$stem.log"
    # cl pise do presmerovaneho vystupu podle prostredi bud UTF-8, nebo kodovou
    # stranku konzole (OEM) - zkusi se UTF-8 a pri neplatnych bajtech OEM
    $lines = @("log chybi")
    if (Test-Path $log) {
        $bytes = [System.IO.File]::ReadAllBytes($log)
        try { $text = (New-Object System.Text.UTF8Encoding($false, $true)).GetString($bytes) }
        catch { $text = [System.Text.Encoding]::GetEncoding([System.Globalization.CultureInfo]::CurrentCulture.TextInfo.OEMCodePage).GetString($bytes) }
        $lines = $text -split "`r?`n"
    }
    $problems = @($lines | Select-String -Pattern ": (fatal )?error |: warning ")
    $obj = Test-Path (Join-Path $outDir "$stem.obj")
    if (-not $obj -or $problems.Count -gt 0) {
        $failed++
        Write-Output "FAIL  $($h.Dir)\$($h.Name)"
        $problems | Select-Object -First 4 | ForEach-Object { Write-Output ("      " + $_.Line.Trim()) }
    }
}

foreach ($s in $skipped) { Write-Output "PRESKOCENO  $s (bez CUDA toolkitu)" }
if ($failed -gt 0) { Write-Output "FAIL: $failed z $($headers.Count) hlavicek se samo neprelozilo (logy: work\hlavicky)"; exit 1 }
Write-Output "PASS: vsech $($headers.Count) hlavicek enginu se prelozi samo, bez slozek klientu v cestach"
exit 0
