# Preklad skutecneho kodu CUDA (BackendCUDA.h a vsechny .cu) prekladacem cl s
# nahradnimi hlavickami ze slozky nahrada. Najde preklepy, chybejici jmena a
# spatne typy i na stroji bez toolkitu. Nenajde nic o GPU: co smi na zarizeni,
# pamet, vysledek ani rychlost; vynechane jsou i argumenty <<<...>>>. Konec 0 = vse se prelozilo bez varovani.
param([string]$VcVars = "C:\Program Files\Microsoft Visual Studio\2022\Community\VC\Auxiliary\Build\vcvars64.bat")
$ErrorActionPreference = "Stop"
$repoRoot = (Resolve-Path (Join-Path $PSScriptRoot "..\..\..")).Path
Set-Location $repoRoot
$props = [System.IO.File]::ReadAllText((Join-Path $repoRoot "Directory.Build.props"))
$dirs = @([regex]::Matches($props, '\$\(GlibSrc\)([^<;]*)</GlibEngineIncludeDirs>') | ForEach-Object { "GLibpp\src" + $_.Groups[1].Value })
if (-not ($dirs -match 'CUDA$')) { $dirs += "GLibpp\src\Engine\Render\Backend\CUDA" }

$files = @(Get-ChildItem "GLibpp\src", "Examples" -Recurse -Include *.cu | ForEach-Object { $_.FullName })
$headers = @(Get-ChildItem "GLibpp\src\Engine\Render\Backend\CUDA" -Filter *.h | ForEach-Object { $_.FullName })
$files += (Join-Path $repoRoot "GLibpp\src\Engine\Render\Backend\CUDA\InstantiateCUDA.cpp")
$files += (Join-Path $repoRoot "GLibpp\src\Engine\Host\InstantiateHostCUDA.cpp")   # hostitel nad GuardedBackendCUDA
$files += (Join-Path $repoRoot "Examples\Auto\src\DemoGameCUDA.cpp")               # hra nad GuardedBackendCUDA
$out = Join-Path $repoRoot "work\cuda-nahrada"
$outHeaders = Join-Path $out "hlavicky"   # kopie bez volani na GPU, na ceste pred originaly
New-Item -ItemType Directory -Force $outHeaders | Out-Null
$bom = New-Object System.Text.UTF8Encoding $true
$sources = @()
foreach ($f in $files + $headers) {
    $isHeader = $f.EndsWith(".h")
    $copy = if ($isHeader) { Join-Path $outHeaders ([System.IO.Path]::GetFileName($f)) }
            else { Join-Path $out ("skutecny_" + [System.IO.Path]::GetFileNameWithoutExtension($f) + ".cpp") }
    $text = [regex]::Replace([System.IO.File]::ReadAllText($f), '(?s)<<<.*?>>>(?=\s*\()', '')
    [System.IO.File]::WriteAllText($copy, "#line 1 `"$($f.Replace('\', '/'))`"`r`n" + $text, $bom)
    if (-not $isHeader) { $sources += "`"$copy`"" }
}
$shaders = Join-Path $repoRoot "work\shadery-cuda"   # hlavicky vygenerovane z GLSL
& (Join-Path $repoRoot "GlibShader.ps1") -OutDir $shaders
if ($LASTEXITCODE -ne 0) { exit 1 }
$own = @($files | ForEach-Object { Split-Path $_ } | Sort-Object -Unique)
$include = ((@($outHeaders) + @(Join-Path $PSScriptRoot "nahrada") + $dirs + $own + @($shaders)) | ForEach-Object { "/I `"$_`"" }) -join " "
$cmd = "`"$VcVars`" >nul 2>nul && cl /nologo /MP /std:c++20 /utf-8 /W4 /wd4324 /wd4505 /wd4100 /wd4189 /wd4068 /EHsc /permissive- /D_DEBUG /D_CONSOLE /c $include /Fo`"$out\\`" $($sources -join ' ') 2>&1"
$output = cmd /c $cmd
$code = $LASTEXITCODE
$problems = @($output | Select-String -Pattern ": (error|warning|fatal)|error C|warning C")
$problems | Select-Object -Unique -First 25 | ForEach-Object { Write-Output ("  " + $_.Line) }
if ($code -ne 0 -or $problems.Count -gt 0) { Write-Output "FAIL: kod CUDA se s nahradnimi hlavickami neprelozil"; exit 1 }
Write-Output "PASS: $($files.Count) souboru CUDA prelozeno s nahradnimi hlavickami (na GPU neoveruje nic)"
exit 0
